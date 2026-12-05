#include "urls.h"

#include <QTest>

using namespace glance;

class UrlsTest : public QObject {
    Q_OBJECT

private Q_SLOTS:
    void origins()
    {
        QCOMPARE(originOf(QUrl(QStringLiteral("HTTPS://Ha.Local/x"))), QStringLiteral("https://ha.local:443"));
        QCOMPARE(originOf(QUrl(QStringLiteral("http://ha.local:8123/x"))), QStringLiteral("http://ha.local:8123"));
        QCOMPARE(originOf(QUrl(QStringLiteral("ftp://ha.local/x"))), QString());
        QCOMPARE(originOf(QUrl(QStringLiteral("http:///x"))), QString());
    }

    void normalize_data()
    {
        QTest::addColumn<QString>("entry");
        QTest::addColumn<QString>("origin");
        QTest::newRow("bare") << "https://ha.local:8123" << "https://ha.local:8123";
        QTest::newRow("slash") << "http://10.0.0.2/" << "http://10.0.0.2:80";
        QTest::newRow("path") << "https://ha.local/api" << "";
        QTest::newRow("query") << "https://ha.local/?a=1" << "";
        QTest::newRow("fragment") << "https://ha.local/#a" << "";
        QTest::newRow("user") << "https://u@ha.local" << "";
        QTest::newRow("invalid") << "https://ha local" << "";
        QTest::newRow("scheme") << "ws://ha.local" << "";
    }

    void normalize()
    {
        QFETCH(QString, entry);
        QFETCH(QString, origin);
        QCOMPARE(normalizeOrigin(entry), origin);
    }

    void check_data()
    {
        QTest::addColumn<QString>("url");
        QTest::addColumn<int>("verdict");
        QTest::newRow("trusted") << "https://ha.local:8123/api/x?authSig=1" << int(UrlVerdict::Ok);
        QTest::newRow("other port") << "https://ha.local/api" << int(UrlVerdict::Untrusted);
        QTest::newRow("other host") << "https://evil.example:8123/" << int(UrlVerdict::Untrusted);
        QTest::newRow("http") << "http://ha.local:8123/" << int(UrlVerdict::Untrusted);
        QTest::newRow("empty") << "" << int(UrlVerdict::Invalid);
        QTest::newRow("long") << QStringLiteral("https://ha.local:8123/") + QString(2100, QLatin1Char('a'))
                              << int(UrlVerdict::Invalid);
        QTest::newRow("user info") << "https://me@ha.local:8123/" << int(UrlVerdict::Invalid);
        QTest::newRow("file") << "file:///etc/passwd" << int(UrlVerdict::Invalid);
        QTest::newRow("javascript") << "javascript:alert(1)" << int(UrlVerdict::Invalid);
        QTest::newRow("broken") << "https://ha local:8123/" << int(UrlVerdict::Invalid);
    }

    void check()
    {
        QFETCH(QString, url);
        QFETCH(int, verdict);
        QUrl parsed;
        QCOMPARE(int(checkUrl(url, {QStringLiteral("https://ha.local:8123")}, &parsed)), verdict);
        QCOMPARE(parsed.isEmpty(), verdict != int(UrlVerdict::Ok));
        QCOMPARE(int(checkUrl(url, {QStringLiteral("https://ha.local:8123")})), verdict);
    }

    void redact_data()
    {
        QTest::addColumn<QString>("url");
        QTest::addColumn<QString>("logged");
        QTest::newRow("hls") << "https://ha.local:8123/api/hls/9f8e7d6c5b4a/master_playlist.m3u8"
                             << "https://ha.local:8123/api/hls/***/***";
        QTest::newRow("signed") << "https://u:p@ha.local:8123/api/camera_proxy_stream/camera.front_door?authSig=abc#x"
                                << "https://ha.local:8123/api/camera_proxy_stream/***";
        QTest::newRow("root") << "http://ha.local" << "http://ha.local:80";
        QTest::newRow("not http") << "file:///etc/passwd" << "<redacted>";
    }

    void redact()
    {
        QFETCH(QString, url);
        QFETCH(QString, logged);
        QCOMPARE(redactUrl(url), logged);
    }
};

QTEST_GUILESS_MAIN(UrlsTest)
#include "tst_urls.moc"
