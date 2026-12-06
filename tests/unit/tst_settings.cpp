#include "settings.h"

#include <QTest>

using namespace glance;

class SettingsTest : public QObject {
    Q_OBJECT

private Q_SLOTS:
    void defaults() {
        for (const QByteArray &text : {QByteArray(), QByteArray("  \n"), QByteArray("{}")}) {
            const Settings settings = parseSettings(text);
            QVERIFY(settings.trustedOrigins.isEmpty());
            QCOMPARE(settings.overscan, 0.05);
            QCOMPARE(settings.motion, QStringLiteral("full"));
            QVERIFY(settings.cameras.isEmpty());
            QVERIFY(settings.warnings.isEmpty());
        }
    }

    void everySetting() {
        const Settings settings =
            parseSettings("{ \"trusted_origins\": [\"https://HA.local:8123/\", \"http://10.0.0.2\", "
                          "\"https://ha.local:8123\"], \"overscan\": 0.0, \"motion\": \"reduced\", "
                          "\"cameras\": [\"camera.front_door\", \"camera.garage\", \"camera.front_door\"] }");
        QCOMPARE(settings.trustedOrigins, (QStringList{QStringLiteral("https://ha.local:8123"),
                                                       QStringLiteral("http://10.0.0.2:80")}));
        QCOMPARE(settings.overscan, 0.0);
        QCOMPARE(settings.motion, QStringLiteral("reduced"));
        QCOMPARE(settings.cameras,
                 (QStringList{QStringLiteral("camera.front_door"), QStringLiteral("camera.garage")}));
        QVERIFY(settings.warnings.isEmpty());
    }

    void badValuesFallBackWithWarnings() {
        const Settings settings =
            parseSettings("{ \"trusted_origins\": [\"ftp://x\", 3, \"https://a.b/path\"], \"overscan\": 0.5, "
                          "\"motion\": \"fast\", \"cameras\": \"camera.x\", \"colour\": \"red\" }");
        QVERIFY(settings.trustedOrigins.isEmpty());
        QCOMPARE(settings.overscan, 0.05);
        QCOMPARE(settings.motion, QStringLiteral("full"));
        QVERIFY(settings.cameras.isEmpty());
        QCOMPARE(settings.warnings.size(), 7);
    }

    void badCameraEntries() {
        const Settings settings = parseSettings(R"({"cameras": ["light.x", 4, "camera.ok"]})");
        QCOMPARE(settings.cameras, QStringList{QStringLiteral("camera.ok")});
        QCOMPARE(settings.warnings.size(), 2);
    }

    void limits() {
        QByteArray origins = "[";
        QByteArray cameras = "[";
        for (int i = 0; i < 40; ++i) {
            origins += "\"https://h" + QByteArray::number(i) + ".lan\",";
            cameras += "\"camera.c" + QByteArray::number(i) + "\",";
        }
        origins.chop(1);
        cameras.chop(1);
        const Settings settings =
            parseSettings("{\"trusted_origins\": " + origins + "], \"cameras\": " + cameras + "]}");
        QCOMPARE(settings.trustedOrigins.size(), 32);
        QCOMPARE(settings.cameras.size(), 12);
    }

    void notAnObject() {
        const Settings settings = parseSettings("[1]");
        QCOMPARE(settings.warnings.size(), 1);
        QCOMPARE(settings.motion, QStringLiteral("full"));
    }

    void motionDurations() {
        QCOMPARE(motionDuration(QStringLiteral("full")), 240);
        QCOMPARE(motionDuration(QStringLiteral("reduced")), 120);
        QCOMPARE(motionDuration(QStringLiteral("none")), 0);
    }
};

QTEST_GUILESS_MAIN(SettingsTest)
#include "tst_settings.moc"
