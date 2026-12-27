#include "settings.h"

#include <QJsonArray>
#include <QJsonDocument>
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

    void showDefaultsAndTextScale() {
        Settings settings = parseSettings("{}");
        QCOMPARE(settings.defaultPosition, QStringLiteral("top_right"));
        QCOMPARE(settings.defaultDuration, 30);
        QVERIFY(settings.defaultPauseMedia);
        QCOMPARE(settings.textScale, 1.0);
        settings = parseSettings(R"({"default_position": "bottom_left", "default_duration": 0,
                                     "default_pause_media": false, "text_scale": 1.25})");
        QCOMPARE(settings.defaultPosition, QStringLiteral("bottom_left"));
        QCOMPARE(settings.defaultDuration, 0);
        QVERIFY(!settings.defaultPauseMedia);
        QCOMPARE(settings.textScale, 1.25);
        QVERIFY(settings.warnings.isEmpty());
        // Wrong values keep the default, each with a warning; a boolean is never a number.
        settings = parseSettings(R"({"default_position": "middle", "default_duration": 12.5,
                                     "default_pause_media": "yes", "text_scale": 2})");
        QCOMPARE(settings.defaultPosition, QStringLiteral("top_right"));
        QCOMPARE(settings.defaultDuration, 30);
        // Except this one: a file that has the key means what it always meant, Off unless it says true.
        QVERIFY(!settings.defaultPauseMedia);
        QCOMPARE(settings.textScale, 1.0);
        QCOMPARE(settings.warnings.size(), 4);
        settings = parseSettings(R"({"default_duration": true, "text_scale": 0.7})");
        QCOMPARE(settings.defaultDuration, 30);
        QCOMPARE(settings.warnings.size(), 2);
        QVERIFY(parseSettings(R"({"default_duration": 3601})").warnings.size() == 1);
    }

    void limitsAreWarned() {
        QJsonArray origins;
        for (int i = 0; i < 34; ++i)
            origins.append(QStringLiteral("https://h%1.lan").arg(i));
        const Settings settings =
            parseSettings(QJsonDocument(QJsonObject{{QStringLiteral("trusted_origins"), origins}}).toJson());
        QCOMPARE(settings.trustedOrigins.size(), kMaxTrustedOrigins);
        // Once, not once per dropped entry.
        QCOMPARE(settings.warnings,
                 QStringList{QStringLiteral("trusted_origins: at most 32 entries; the rest are ignored")});
    }

    void toJsonRoundTrips() {
        Settings settings;
        settings.trustedOrigins = {QStringLiteral("https://ha.lan:443")};
        settings.overscan = 0.1;
        settings.motion = QStringLiteral("none");
        settings.cameras = {QStringLiteral("camera.door")};
        settings.defaultPosition = QStringLiteral("center");
        settings.defaultDuration = 120;
        settings.defaultPauseMedia = false;
        settings.textScale = 1.5;
        settings.warnings = {QStringLiteral("left out")};
        const QJsonObject json = settingsToJson(settings);
        QCOMPARE(json.size(), 8);
        QVERIFY(!json.contains(QStringLiteral("warnings")));
        const Settings back = parseSettings(QJsonDocument(json).toJson());
        QCOMPARE(settingsToJson(back), json);
        QVERIFY(back.warnings.isEmpty());
    }

    void changeIsStrict() {
        Settings current;
        current.motion = QStringLiteral("reduced");
        current.warnings = {QStringLiteral("old")};
        SettingsChange change = changeSettings(
            current, {{QStringLiteral("overscan"), 0.0},
                      {QStringLiteral("default_position"), QStringLiteral("center")},
                      {QStringLiteral("trusted_origins"), QJsonArray{QStringLiteral("HTTPS://HA.lan")}}});
        QVERIFY(change.ok());
        QCOMPARE(change.settings.overscan, 0.0);
        QCOMPARE(change.settings.defaultPosition, QStringLiteral("center"));
        QCOMPARE(change.settings.trustedOrigins, QStringList{QStringLiteral("https://ha.lan:443")});
        // Untouched keys stay; the old warnings do not travel.
        QCOMPARE(change.settings.motion, QStringLiteral("reduced"));
        QVERIFY(change.settings.warnings.isEmpty());

        // One bad entry refuses the whole change and nothing moves.
        change =
            changeSettings(current, {{QStringLiteral("motion"), QStringLiteral("none")},
                                     {QStringLiteral("cameras"),
                                      QJsonArray{QStringLiteral("camera.ok"), QStringLiteral("light.x")}}});
        QVERIFY(!change.ok());
        QCOMPARE(change.problem, QStringLiteral("cameras: ignored an entry that is not a camera entity"));
        QCOMPARE(change.settings.motion, QStringLiteral("reduced"));
        QVERIFY(change.settings.cameras.isEmpty());

        change = changeSettings(current, {{QStringLiteral("colour"), QStringLiteral("red")}});
        QCOMPARE(change.problem, QStringLiteral("colour: not a setting"));
        change = changeSettings(current, {{QStringLiteral("text_scale"), 3}});
        QCOMPARE(change.problem, QStringLiteral("text_scale: must be a number from 0.8 to 1.5"));
        change = changeSettings(current, {{QStringLiteral("default_pause_media"), 1}});
        QCOMPARE(change.problem, QStringLiteral("default_pause_media: must be true or false"));
        QVERIFY(change.settings.defaultPauseMedia);
        QJsonArray tooMany;
        for (int i = 0; i <= kMaxCameras; ++i)
            tooMany.append(QStringLiteral("camera.c%1").arg(i));
        QVERIFY(!changeSettings(current, {{QStringLiteral("cameras"), tooMany}}).ok());
    }

    void cameraEntities() {
        QVERIFY(isCameraEntity(QStringLiteral("camera.front_door")));
        QVERIFY(!isCameraEntity(QStringLiteral("Camera.front_door")));
        QVERIFY(!isCameraEntity(QStringLiteral("camera.")));
        QVERIFY(!isCameraEntity(QStringLiteral("light.x")));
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
