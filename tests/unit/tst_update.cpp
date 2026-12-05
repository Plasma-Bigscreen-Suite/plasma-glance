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
};

QTEST_GUILESS_MAIN(UpdateTest)
#include "tst_update.moc"
