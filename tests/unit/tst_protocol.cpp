#include "protocol.h"

#include <QJsonDocument>
#include <QTest>

using namespace glance;

class ProtocolTest : public QObject {
    Q_OBJECT

private Q_SLOTS:
    void errorCodesAreTheClosedList() {
        const QStringList expected{
            QStringLiteral("invalid_request"), QStringLiteral("unsupported"), QStringLiteral("not_ready"),
            QStringLiteral("not_found"),       QStringLiteral("busy"),        QStringLiteral("unavailable"),
            QStringLiteral("locked"),          QStringLiteral("untrusted"),   QStringLiteral("timeout"),
            QStringLiteral("internal")};
        for (int i = 0; i < expected.size(); ++i) {
            QCOMPARE(errorCodeName(static_cast<ErrorCode>(i)), expected.at(i));
            QCOMPARE(errorCodeFromName(expected.at(i)), std::optional<ErrorCode>(static_cast<ErrorCode>(i)));
        }
        QVERIFY(!errorCodeFromName(QStringLiteral("oops")));
    }

    void replies() {
        const QString ok = encodeReply(okReply(QStringLiteral("a"), {{QStringLiteral("x"), 1}}));
        QCOMPARE(QJsonDocument::fromJson(ok.toUtf8()).object(),
                 QJsonObject({{QStringLiteral("id"), QStringLiteral("a")},
                              {QStringLiteral("ok"), true},
                              {QStringLiteral("result"), QJsonObject{{QStringLiteral("x"), 1}}}}));
        QVERIFY(!ok.contains(QLatin1Char('\n')));
        const QJsonObject error = errorReply(QString(), Error{ErrorCode::Busy, QStringLiteral("m")});
        QCOMPARE(error.value(QStringLiteral("id")).toString(), QString());
        QCOMPARE(error.value(QStringLiteral("ok")).toBool(), false);
        QCOMPARE(error.value(QStringLiteral("error")).toObject().value(QStringLiteral("code")).toString(),
                 QStringLiteral("busy"));
        QCOMPARE(error.value(QStringLiteral("error")).toObject().value(QStringLiteral("message")).toString(),
                 QStringLiteral("m"));
    }

    void untrustedRepliesNameTheOrigin() {
        const QJsonObject reply =
            errorReply(QStringLiteral("a"), Error{ErrorCode::Untrusted, QStringLiteral("m")},
                       QStringLiteral("http://ha.lan:8123"));
        const QJsonObject error = reply.value(QStringLiteral("error")).toObject();
        QCOMPARE(error.value(QStringLiteral("code")).toString(), QStringLiteral("untrusted"));
        QCOMPARE(error.value(QStringLiteral("message")).toString(), QStringLiteral("m"));
        QCOMPARE(error.value(QStringLiteral("origin")).toString(), QStringLiteral("http://ha.lan:8123"));
        QCOMPARE(reply.value(QStringLiteral("id")).toString(), QStringLiteral("a"));
        // The plain reply has no origin.
        QVERIFY(!errorReply(QStringLiteral("a"), Error{ErrorCode::Untrusted, QStringLiteral("m")})
                     .value(QStringLiteral("error"))
                     .toObject()
                     .contains(QStringLiteral("origin")));
    }

    void envelopeErrors() {
        const QString odd = QStringLiteral("odd");
        QVERIFY(!envelopeError(encodeReply(okReply(QStringLiteral("a"), {})), odd));
        const auto locked =
            envelopeError(encodeReply(errorReply(QStringLiteral("a"),
                                                 Error{ErrorCode::Locked, QString(300, QLatin1Char('m'))})),
                          odd);
        QCOMPARE(locked->code, ErrorCode::Locked);
        QCOMPARE(locked->message, QString(200, QLatin1Char('m')));
        for (const QString &text : {QStringLiteral("not json"), QStringLiteral("{\"ok\":false}"),
                                    QStringLiteral("{\"ok\":false,\"error\":{\"code\":\"weird\"}}")}) {
            const auto error = envelopeError(text, odd);
            QCOMPARE(error->code, ErrorCode::Unavailable);
            QCOMPARE(error->message, odd);
        }
    }

    void cacheKeepsTheLast128() {
        ReplyCache cache;
        for (int i = 0; i < 130; ++i)
            cache.insert(QString::number(i), QStringLiteral("reply %1").arg(i));
        QCOMPARE(cache.size(), 128);
        QVERIFY(!cache.find(QStringLiteral("0")));
        QVERIFY(!cache.find(QStringLiteral("1")));
        QCOMPARE(*cache.find(QStringLiteral("2")), QStringLiteral("reply 2"));
        QCOMPARE(*cache.find(QStringLiteral("129")), QStringLiteral("reply 129"));
    }

    void firstReplyWins() {
        ReplyCache cache(2);
        cache.insert(QStringLiteral("a"), QStringLiteral("first"));
        cache.insert(QStringLiteral("a"), QStringLiteral("second"));
        QCOMPARE(*cache.find(QStringLiteral("a")), QStringLiteral("first"));
        QCOMPARE(cache.size(), 1);
    }
};

QTEST_GUILESS_MAIN(ProtocolTest)
#include "tst_protocol.moc"
