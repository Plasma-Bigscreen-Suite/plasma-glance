#include "update.h"

#include <QTest>

using namespace glance;

class UpdateTest : public QObject {
    Q_OBJECT

private Q_SLOTS:
    void newer_data() {
        QTest::addColumn<QString>("candidate");
        QTest::addColumn<QString>("installed");
        QTest::addColumn<bool>("newer");
        QTest::newRow("minor") << QStringLiteral("0.2.0") << QStringLiteral("0.1.9") << true;
        QTest::newRow("tag") << QStringLiteral("v0.2.0") << QStringLiteral("0.1.9") << true;
        QTest::newRow("numeric, not text") << QStringLiteral("v0.10.0") << QStringLiteral("0.9.0") << true;
        QTest::newRow("equal") << QStringLiteral("v0.2.0") << QStringLiteral("0.2.0") << false;
        QTest::newRow("older") << QStringLiteral("v0.1.0") << QStringLiteral("0.2.0") << false;
        QTest::newRow("major") << QStringLiteral("v1.0.0") << QStringLiteral("0.99.99") << true;
        QTest::newRow("dev is older than all")
            << QStringLiteral("v0.0.1") << QStringLiteral("0.0.0-dev") << true;
        QTest::newRow("never to dev") << QStringLiteral("0.0.0-dev") << QStringLiteral("0.0.0-dev") << false;
        QTest::newRow("garbage candidate") << QStringLiteral("latest") << QStringLiteral("0.1.0") << false;
        QTest::newRow("garbage installed") << QStringLiteral("v0.2.0") << QStringLiteral("unknown") << false;
        QTest::newRow("two parts") << QStringLiteral("v1.2") << QStringLiteral("0.1.0") << false;
    }

    void newer() {
        QFETCH(QString, candidate);
        QFETCH(QString, installed);
        QFETCH(bool, newer);
        QCOMPARE(newerVersion(candidate, installed), newer);
    }

    void tagFromReleaseUrl_data() {
        QTest::addColumn<QString>("url");
        QTest::addColumn<QString>("tag");
        const QString base =
            QStringLiteral("https://github.com/Plasma-Bigscreen-Suite/plasma-glance/releases");
        QTest::newRow("good") << base + QStringLiteral("/tag/v1.2.3") << QStringLiteral("v1.2.3");
        QTest::newRow("not redirected") << base + QStringLiteral("/latest") << QString();
        QTest::newRow("extra path") << base + QStringLiteral("/tag/v1.2.3/x") << QString();
        QTest::newRow("two parts") << base + QStringLiteral("/tag/v1.2") << QString();
        QTest::newRow("not https") << QStringLiteral("http://github.com/x/releases/tag/v1.2.3") << QString();
        QTest::newRow("empty") << QString() << QString();
        QTest::newRow("300 characters")
            << QStringLiteral("https://github.com/") + QString(260, QLatin1Char('a')) +
                   QStringLiteral("/releases/tag/v1.2.3")
            << QString();
    }

    void tagFromReleaseUrl() {
        QFETCH(QString, url);
        QFETCH(QString, tag);
        QCOMPARE(glance::tagFromReleaseUrl(url).value_or(QString()), tag);
    }

    void decide() {
        QCOMPARE(decideUpdate(QStringLiteral("0.2.0"), QStringLiteral("v0.2.0"), QString()),
                 UpdateDecision::UpToDate);
        QCOMPARE(decideUpdate(QStringLiteral("0.2.0"), QStringLiteral("v0.1.0"), QString()),
                 UpdateDecision::UpToDate);
        QCOMPARE(decideUpdate(QStringLiteral("0.1.0"), QStringLiteral("v0.2.0"), QStringLiteral("0.2.0")),
                 UpdateDecision::SkipFailed);
        QCOMPARE(decideUpdate(QStringLiteral("0.1.0"), QStringLiteral("v0.2.0"), QStringLiteral("0.1.5")),
                 UpdateDecision::Install);
        QCOMPARE(decideUpdate(QStringLiteral("0.1.0"), QStringLiteral("v0.2.0"), QString()),
                 UpdateDecision::Install);
    }

    void recordRoundTrip() {
        UpdateRecord record;
        record.checked = QStringLiteral("2026-12-06T04:41:00Z");
        record.result = QStringLiteral("v0.2.0 is staged");
        record.staged = QStringLiteral("v0.2.0");
        record.reason = QStringLiteral("waiting until nothing is showing");
        const UpdateRecord back = parseUpdateRecord(updateRecordToJson(record));
        QCOMPARE(back.checked, record.checked);
        QCOMPARE(back.result, record.result);
        QCOMPARE(back.staged, record.staged);
        QCOMPARE(back.reason, record.reason);
        QVERIFY(updateRecordToJson(record).contains("\"staged\""));
        QCOMPARE(QString::fromLatin1(kUpdateStateFile), QStringLiteral("update-state.json"));
    }

    void recordFromAnything() {
        // Not JSON, not an object, wrong types, a staged value that is not a release: nothing.
        for (const QByteArray &bytes :
             {QByteArray(), QByteArray("not json"), QByteArray("[1]"),
              QByteArray("{\"checked\": 1, \"result\": [], \"staged\": \"../../etc\", \"reason\": {}}")}) {
            const UpdateRecord record = parseUpdateRecord(bytes);
            QVERIFY(record.checked.isEmpty());
            QVERIFY(record.result.isEmpty());
            QVERIFY(record.staged.isEmpty());
            QVERIFY(record.reason.isEmpty());
        }
        // A reason never comes without a staged release.
        const UpdateRecord record = parseUpdateRecord("{\"reason\": \"busy\"}");
        QVERIFY(record.reason.isEmpty());
        // Overlong text is cut; what an installer says of missing packages is longer than a line.
        const UpdateRecord longOne =
            parseUpdateRecord(QByteArray("{\"result\": \"") + QByteArray(2000, 'x') + QByteArray("\"}"));
        QCOMPARE(longOne.result.size(), 1000);
    }

    void waiting() {
        UpdateRecord record;
        QCOMPARE(waitingRelease(record, QStringLiteral("0.1.0"), QString()), QString());
        record.staged = QStringLiteral("v0.2.0");
        QCOMPARE(waitingRelease(record, QStringLiteral("0.1.0"), QString()), QStringLiteral("v0.2.0"));
        // Installed since, by hand or by a later run.
        QCOMPARE(waitingRelease(record, QStringLiteral("0.2.0"), QString()), QString());
        QCOMPARE(waitingRelease(record, QStringLiteral("0.3.0"), QString()), QString());
        // It failed its health check: never again.
        QCOMPARE(waitingRelease(record, QStringLiteral("0.1.0"), QStringLiteral("0.2.0")), QString());
        QCOMPARE(waitingRelease(record, QStringLiteral("0.1.0"), QStringLiteral("0.1.5")),
                 QStringLiteral("v0.2.0"));
        QCOMPARE(releaseDirectoryName(QStringLiteral("v0.2.0")), QStringLiteral("0.2.0"));
        QCOMPARE(releaseDirectoryName(QStringLiteral("0.2.0")), QStringLiteral("0.2.0"));
    }
};

QTEST_GUILESS_MAIN(UpdateTest)
#include "tst_update.moc"
