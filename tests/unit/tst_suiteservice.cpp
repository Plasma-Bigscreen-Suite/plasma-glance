#include "suiteservice.h"

#include <QDir>
#include <QTest>

using namespace glance;

class SuiteServiceTest : public QObject {
    Q_OBJECT

private Q_SLOTS:
    void readsWhatTheSuitePrints() {
        const SuiteUnit on = parseSuiteUnit(0, R"({"name": "plasma-glance-update.timer",
            "load": "loaded", "active": "waiting", "enabled": true, "backend": "xdg-supervisor"})");
        QVERIFY(on.installed);
        QVERIFY(on.enabled);
        // Known, and not up.
        const SuiteUnit off =
            parseSuiteUnit(3, R"({"load": "loaded", "active": "inactive", "enabled": false})");
        QVERIFY(off.installed);
        QVERIFY(!off.enabled);
    }

    void installedIsOnlyWhatTheSuiteSaysTwice_data() {
        QTest::addColumn<int>("code");
        QTest::addColumn<QByteArray>("printed");
        const QByteArray loaded = R"({"load": "loaded", "enabled": true})";
        QTest::newRow("it failed") << 1 << loaded;
        QTest::newRow("it was stopped") << -1 << loaded;
        QTest::newRow("unknown by status only") << 4 << loaded;
        QTest::newRow("unknown") << 4 << QByteArray(R"({"load": "not-found"})");
        QTest::newRow("unknown by text only") << 0 << QByteArray(R"({"load": "not-found"})");
        QTest::newRow("nothing") << 0 << QByteArray();
        QTest::newRow("no JSON") << 0 << QByteArray("loaded");
        QTest::newRow("no object") << 0 << QByteArray("[]");
    }

    void installedIsOnlyWhatTheSuiteSaysTwice() {
        QFETCH(int, code);
        QFETCH(QByteArray, printed);
        const SuiteUnit unit = parseSuiteUnit(code, printed);
        QVERIFY(!unit.installed);
        QVERIFY(!unit.enabled);
    }

    void theCommandIsWhereTheSuitePutsIt() {
        QCOMPARE(suiteCommand(), QDir::homePath() + QStringLiteral("/.local/bin/bigscreen-suite"));
    }
};

QTEST_GUILESS_MAIN(SuiteServiceTest)
#include "tst_suiteservice.moc"
