#include "fakehttpserver.h"
#include "media/httpfetch.h"

#include <QLoggingCategory>
#include <QNetworkAccessManager>
#include <QSignalSpy>
#include <QTest>

using namespace testing;
using glance::FetchLimits;
using glance::HttpFetch;

namespace {

QStringList g_log;

void capture(QtMsgType, const QMessageLogContext &, const QString &message) {
    g_log.append(message);
}

} // namespace

class HttpFetchTest : public QObject {
    Q_OBJECT

private:
    // Runs a whole-body fetch to its end: the body, or "!" and the reason.
    QString fetch(const QUrl &url, const FetchLimits &limits = {}, QStringList trusted = {}) {
        if (trusted.isEmpty())
            trusted = {server.origin()};
        HttpFetch fetch(&network);
        QString result;
        connect(&fetch, &HttpFetch::finished, this,
                [&](const QByteArray &body) { result = QString::fromUtf8(body); });
        connect(&fetch, &HttpFetch::failed, this,
                [&](const QString &reason) { result = QStringLiteral("!") + reason; });
        fetch.get(url, trusted, limits);
        if (!QTest::qWaitFor([&] { return !result.isNull(); }, 10000))
            return QStringLiteral("(no answer)");
        return result;
    }

    QNetworkAccessManager network;
    FakeHttpServer server;

private Q_SLOTS:
    void ok() {
        server.route(QStringLiteral("/a"), body("hello"));
        QCOMPARE(fetch(server.url(QStringLiteral("/a"))), QStringLiteral("hello"));
    }

    void status401() {
        HttpResponse response = body("no");
        response.status = 401;
        server.route(QStringLiteral("/secret"), response);
        QCOMPARE(fetch(server.url(QStringLiteral("/secret"))), QStringLiteral("!http_401"));
    }

    void timeout() {
        HttpResponse response;
        response.hang = true;
        server.route(QStringLiteral("/hang"), response);
        QCOMPARE(fetch(server.url(QStringLiteral("/hang")), {glance::kMaxImageBytes, 200}),
                 QStringLiteral("!timeout"));
    }

    void tooLarge() {
        HttpResponse response = body(QByteArray(600, 'x'));
        response.chunks.append(QByteArray(600, 'y'));
        response.delayMs = 20;
        server.route(QStringLiteral("/big"), response);
        QCOMPARE(fetch(server.url(QStringLiteral("/big")), {1000, 5000}), QStringLiteral("!too_large"));
    }

    void truncated() {
        HttpResponse response = body(QByteArray(1000, 'x'));
        response.closeAfter = 10;
        server.route(QStringLiteral("/cut"), response);
        QCOMPARE(fetch(server.url(QStringLiteral("/cut"))), QStringLiteral("!truncated"));
    }

    void networkError() {
        QCOMPARE(
            fetch(QUrl(QStringLiteral("http://127.0.0.1:1/x")), {}, {QStringLiteral("http://127.0.0.1:1")}),
            QStringLiteral("!network"));
    }

    void redirectToTrustedFollowed() {
        server.route(QStringLiteral("/target"), body("there"));
        server.route(QStringLiteral("/relative"), redirect(QStringLiteral("/target")));
        server.route(QStringLiteral("/absolute"),
                     redirect(server.origin() + QStringLiteral("/relative"), 301));
        QCOMPARE(fetch(server.url(QStringLiteral("/absolute"))), QStringLiteral("there"));
    }

    void redirectToUntrustedRefused() {
        server.requested.clear();
        // Same machine, but "localhost" is not the trusted origin.
        server.route(QStringLiteral("/away"), redirect(server.origin().replace(QStringLiteral("127.0.0.1"),
                                                                               QStringLiteral("localhost")) +
                                                       QStringLiteral("/target")));
        QCOMPARE(fetch(server.url(QStringLiteral("/away"))), QStringLiteral("!redirect"));
        QCOMPARE(server.requested, QStringList{QStringLiteral("/away")});
    }

    void fourthRedirectRefused() {
        server.route(QStringLiteral("/r1"), redirect(QStringLiteral("/r2")));
        server.route(QStringLiteral("/r2"), redirect(QStringLiteral("/r3")));
        server.route(QStringLiteral("/r3"), redirect(QStringLiteral("/target")));
        server.route(QStringLiteral("/target"), body("there"));
        QCOMPARE(fetch(server.url(QStringLiteral("/r1"))), QStringLiteral("there"));
        server.route(QStringLiteral("/r0"), redirect(QStringLiteral("/r1")));
        QCOMPARE(fetch(server.url(QStringLiteral("/r0"))), QStringLiteral("!redirect"));
    }

    void noRedirectWhereNoneIsAllowed() {
        server.route(QStringLiteral("/target"), body("there"));
        server.route(QStringLiteral("/once"), redirect(QStringLiteral("/target")));
        server.requested.clear();
        FetchLimits limits;
        limits.maxRedirects = 0;
        QCOMPARE(fetch(server.url(QStringLiteral("/once")), limits), QStringLiteral("!redirect"));
        QCOMPARE(server.requested, QStringList{QStringLiteral("/once")});
    }

    // Neither what this machine is nor what the server said before; an ordinary fetch sends the cookie.
    void anonymousSaysNothing() {
        HttpResponse response = body("hello");
        response.headers.emplaceBack("Set-Cookie", "who=me");
        server.route(QStringLiteral("/cookie"), response);
        const auto head = [&](const FetchLimits &limits) {
            server.heads.clear();
            fetch(server.url(QStringLiteral("/cookie")), limits);
            return server.heads.value(0).toLower();
        };
        FetchLimits anonymous;
        anonymous.anonymous = true;
        head(anonymous);
        QVERIFY(!head({}).contains("cookie:"));
        QVERIFY(head({}).contains("cookie: who=me"));
        const QByteArray sent = head(anonymous);
        for (const char *name : {"cookie:", "authorization:", "referer:", "glance"})
            QVERIFY2(!sent.contains(name), sent.constData());
        QVERIFY2(sent.contains("accept-language: *\r\n"), sent.constData());
        QVERIFY2(sent.contains("accept-encoding: identity\r\n"), sent.constData());
    }

    void streamDeliversChunks() {
        HttpResponse response = body("one", "multipart/x-mixed-replace;boundary=b");
        response.chunks.append("two");
        response.delayMs = 30;
        server.route(QStringLiteral("/stream"), response);
        HttpFetch fetch(&network);
        QSignalSpy type(&fetch, &HttpFetch::response);
        QByteArray received;
        connect(&fetch, &HttpFetch::data, this, [&](const QByteArray &chunk) { received += chunk; });
        QSignalSpy failed(&fetch, &HttpFetch::failed);
        fetch.stream(server.url(QStringLiteral("/stream")), {server.origin()});
        QVERIFY(fetch.running());
        QVERIFY(failed.wait(5000));
        QCOMPARE(failed.first().first().toString(), QStringLiteral("ended"));
        QCOMPARE(type.size(), 1);
        QCOMPARE(type.first().first().toByteArray(), QByteArray("multipart/x-mixed-replace;boundary=b"));
        QCOMPARE(received, QByteArray("onetwo"));
        QVERIFY(!fetch.running());
    }

    void abortStops() {
        HttpResponse response = body("frame");
        response.repeat = true;
        response.delayMs = 10;
        server.route(QStringLiteral("/live"), response);
        HttpFetch fetch(&network);
        QSignalSpy data(&fetch, &HttpFetch::data);
        QSignalSpy failed(&fetch, &HttpFetch::failed);
        fetch.stream(server.url(QStringLiteral("/live")), {server.origin()});
        QVERIFY(data.wait(5000));
        fetch.abort();
        fetch.abort();
        const qsizetype seen = data.size();
        QTest::qWait(100);
        QCOMPARE(data.size(), seen);
        QCOMPARE(failed.size(), 0);
        QTRY_COMPARE(server.open(), 0);
    }

    void stoppedFromResponse() {
        server.route(QStringLiteral("/a"), body("hello"));
        HttpFetch fetch(&network);
        QSignalSpy data(&fetch, &HttpFetch::data);
        connect(&fetch, &HttpFetch::response, &fetch, &HttpFetch::abort);
        fetch.stream(server.url(QStringLiteral("/a")), {server.origin()});
        QTRY_VERIFY(!fetch.running());
        QCOMPARE(data.size(), 0);
    }

    void restartAbortsThePrevious() {
        HttpResponse hang;
        hang.hang = true;
        server.route(QStringLiteral("/hang"), hang);
        server.route(QStringLiteral("/a"), body("hello"));
        HttpFetch fetch(&network);
        QSignalSpy finished(&fetch, &HttpFetch::finished);
        fetch.get(server.url(QStringLiteral("/hang")), {server.origin()});
        fetch.get(server.url(QStringLiteral("/a")), {server.origin()});
        QVERIFY(finished.wait(5000));
        QCOMPARE(finished.size(), 1);
    }

    void logsAreRedacted() {
        QLoggingCategory::setFilterRules(QStringLiteral("glance.media.debug=true"));
        const QtMessageHandler previous = qInstallMessageHandler(capture);
        HttpResponse response = body("x");
        response.status = 500;
        server.route(QStringLiteral("/api/camera_proxy/camera.door?token=s3cr3t"), response);
        const QString result =
            fetch(server.url(QStringLiteral("/api/camera_proxy/camera.door?token=s3cr3t")));
        qInstallMessageHandler(previous);
        QLoggingCategory::setFilterRules(QString());
        QCOMPARE(result, QStringLiteral("!http_500"));
        QVERIFY(!g_log.isEmpty());
        const QString all = g_log.join(QLatin1Char('\n'));
        QVERIFY2(!all.contains(QStringLiteral("s3cr3t")), qPrintable(all));
        QVERIFY2(!all.contains(QStringLiteral("camera.door")), qPrintable(all));
        QVERIFY2(all.contains(QStringLiteral("/api/camera_proxy/")), qPrintable(all));
    }
};

QTEST_MAIN(HttpFetchTest)
#include "tst_httpfetch.moc"
