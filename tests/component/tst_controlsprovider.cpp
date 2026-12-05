// The TV controls provider over a real ControlsBackend, a fake bridge, MPRIS player and Ambient.
#include "bridgeclient.h"
#include "controlsbackend.h"
#include "fakebridge.h"
#include "fakeplayers.h"
#include "providers/controlsprovider.h"
#include "settingsstore.h"

#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>

using namespace testing;
using namespace glance;

namespace {

QJsonObject bridgeSnapshot() {
    const QJsonObject player{
        {QStringLiteral("id"), QStringLiteral("mpris:test")},
        {QStringLiteral("app"), QStringLiteral("test")},
        {QStringLiteral("state"), QStringLiteral("playing")},
        {QStringLiteral("bus_name"), QStringLiteral("org.mpris.MediaPlayer2.test")},
        {QStringLiteral("capabilities"),
         QJsonArray{QStringLiteral("pause"), QStringLiteral("stop"), QStringLiteral("seek")}}};
    const QJsonObject audio{{QStringLiteral("available"), true},
                            {QStringLiteral("volume"), 0.5},
                            {QStringLiteral("capabilities"), QJsonArray{QStringLiteral("set_volume")}}};
    const QJsonObject app{{QStringLiteral("id"), QStringLiteral("stremio")},
                          {QStringLiteral("name"), QStringLiteral("Stremio TV")},
                          {QStringLiteral("installed"), true}};
    return {{QStringLiteral("now_playing"), QJsonObject{{QStringLiteral("app"), QStringLiteral("test")},
                                                        {QStringLiteral("title"), QStringLiteral("Song")}}},
            {QStringLiteral("sessions"), QJsonArray{player}},
            {QStringLiteral("audio"), audio},
            {QStringLiteral("apps"), QJsonArray{app}}};
}

struct Setup {
    explicit Setup(const QByteArray &settingsJson = QByteArray(), int timeoutMs = 1500) {
        if (!settingsJson.isEmpty()) {
            QFile file(dir.path() + QStringLiteral("/settings.json"));
            if (file.open(QIODevice::WriteOnly))
                file.write(settingsJson);
        }
        settings = std::make_unique<SettingsStore>(dir.path());
        bridge = std::make_unique<BridgeClient>(QDBusConnection::sessionBus(), timeoutMs);
        backend = std::make_unique<ControlsBackend>(QDBusConnection::sessionBus(), bridge.get(),
                                                    settings.get(), timeoutMs);
        context.controls = backend.get();
        context.execute = [this](const QJsonObject &request) { executed.append(request); };
    }

    std::unique_ptr<ControlsProvider> panel() {
        auto made = std::make_unique<ControlsProvider>(context);
        made->start();
        return made;
    }

    QTemporaryDir dir;
    std::unique_ptr<SettingsStore> settings;
    std::unique_ptr<BridgeClient> bridge;
    std::unique_ptr<ControlsBackend> backend;
    ProviderContext context;
    QList<QJsonObject> executed;
};

QJsonObject dismiss() {
    return {{QStringLiteral("command"), QStringLiteral("dismiss")}};
}

void press(ControlsProvider &panel, int key, int times = 1) {
    for (int i = 0; i < times; ++i)
        QVERIFY(panel.handleKey(key));
}

} // namespace

class ControlsProviderTest : public QObject {
    Q_OBJECT

private Q_SLOTS:
    void keysMoveAndActivate() {
        FakeBridge fake;
        fake.snapshot = bridgeSnapshot();
        QVERIFY(fake.start());
        FakeMpris player;
        QVERIFY(player.start());
        Setup s;
        QTRY_VERIFY(s.backend->input().bridgeControl);
        auto panel = s.panel();
        QCOMPARE(panel->view().fileName(), QStringLiteral("ControlsView.qml"));
        QCOMPARE(panel->status(), QStringLiteral("ready"));
        QVERIFY(s.backend->active());
        QTRY_COMPARE(panel->rows().size(), 5);
        QCOMPARE(panel->nowPlaying(), QStringLiteral("test: Song"));
        const QVariantMap first = panel->rows().first().toMap();
        QCOMPARE(first.value(QStringLiteral("title")).toString(), QStringLiteral("Playback"));
        const QVariantMap pause = first.value(QStringLiteral("items")).toList().first().toMap();
        QCOMPARE(pause.value(QStringLiteral("label")).toString(), QStringLiteral("Pause"));
        QCOMPARE(pause.value(QStringLiteral("enabled")).toBool(), true);

        QSignalSpy focus(panel.get(), &ControlsProvider::focusChanged);
        press(*panel, Qt::Key_Return);
        QTRY_COMPARE(player.calls, QStringList{QStringLiteral("PlayPause ")});
        press(*panel, Qt::Key_Right, 5);
        QCOMPARE(panel->focusColumn(), 3);
        press(*panel, Qt::Key_Enter);
        QTRY_COMPARE(player.calls.size(), 2);
        QCOMPARE(player.calls.last(), QStringLiteral("Seek 30000000"));
        press(*panel, Qt::Key_Down);
        QCOMPARE(panel->focusRow(), 1);
        QCOMPARE(panel->focusColumn(), 2);
        press(*panel, Qt::Key_Select);
        QTRY_COMPARE(fake.controls.size(), 1);
        QVERIFY(fake.controls.first().contains(QStringLiteral("set_volume")));
        // Back is never consumed, nor anything else.
        QVERIFY(!panel->handleKey(Qt::Key_Escape));
        QVERIFY(!panel->handleKey(Qt::Key_A));
        QCOMPARE(focus.size(), 4);
        QVERIFY(s.executed.isEmpty());
        QCOMPARE(panel->message(), QString());
        panel->stop();
        QVERIFY(!s.backend->active());
    }

    void disabledItemDoesNothing() {
        Setup s;
        auto panel = s.panel();
        // No bridge: playback is disabled.
        QCOMPARE(panel->rows().size(), 4);
        QCOMPARE(panel->nowPlaying(), QString());
        press(*panel, Qt::Key_Return);
        press(*panel, Qt::Key_Down, 2);
        // cameras_none
        press(*panel, Qt::Key_Return);
        QTest::qWait(50);
        QVERIFY(s.executed.isEmpty());
        QCOMPARE(panel->message(), QString());
    }

    void withoutBackend() {
        ProviderContext context;
        ControlsProvider panel(context);
        panel.start();
        QCOMPARE(panel.status(), QStringLiteral("error"));
        QCOMPARE(panel.errorText(), QStringLiteral("The TV controls are not available"));
        QVERIFY(!panel.handleKey(Qt::Key_Return));
        QCOMPARE(panel.nowPlaying(), QString());
        panel.stop();
    }

    void openCameraDismissesThenOpens() {
        FakeBridge fake;
        QVERIFY(fake.start());
        Setup s("{\"cameras\": [\"camera.front_door\"]}");
        QTRY_VERIFY(s.backend->input().bridgeRequests);
        auto panel = s.panel();
        // playback, volume, cameras, ambient
        QTRY_COMPARE(panel->rows().size(), 4);
        press(*panel, Qt::Key_Down, 2);
        press(*panel, Qt::Key_Return);
        const QJsonObject open{
            {QStringLiteral("command"), QStringLiteral("open")},
            {QStringLiteral("experience"), QStringLiteral("camera")},
            {QStringLiteral("params"),
             QJsonObject{{QStringLiteral("entity"), QStringLiteral("camera.front_door")}}}};
        QCOMPARE(s.executed, (QList<QJsonObject>{dismiss(), open}));
    }

    void ambientStartAfterDismiss() {
        FakeAmbient ambient;
        QVERIFY(ambient.start());
        Setup s;
        auto panel = s.panel();
        press(*panel, Qt::Key_Down, 3);
        press(*panel, Qt::Key_Return);
        QCOMPARE(s.executed, QList<QJsonObject>{dismiss()});
        QTRY_COMPARE(ambient.calls.size(), 1);
    }

    void launchClosesPanelOnSuccess() {
        FakeBridge fake;
        fake.snapshot = bridgeSnapshot();
        QVERIFY(fake.start());
        Setup s;
        QTRY_VERIFY(s.backend->input().bridgeControl);
        auto panel = s.panel();
        QTRY_COMPARE(panel->rows().size(), 5);
        press(*panel, Qt::Key_Down, 2);
        press(*panel, Qt::Key_Return);
        QTRY_COMPARE(s.executed, QList<QJsonObject>{dismiss()});
        QVERIFY(fake.controls.first().contains(QStringLiteral("focus")));
    }

    void errorsAreShown() {
        FakeBridge fake;
        fake.snapshot = bridgeSnapshot();
        fake.controlReply = QStringLiteral(
            "{\"id\":\"\",\"ok\":false,\"error\":{\"code\":\"not_found\",\"message\":\"no such app\"}}");
        QVERIFY(fake.start());
        Setup s;
        QTRY_VERIFY(s.backend->input().bridgeControl);
        auto panel = s.panel();
        QTRY_COMPARE(panel->rows().size(), 5);
        QSignalSpy message(panel.get(), &ControlsProvider::messageChanged);
        press(*panel, Qt::Key_Down, 2);
        press(*panel, Qt::Key_Return);
        QTRY_COMPARE(panel->message(), QStringLiteral("No such app"));
        QVERIFY(s.executed.isEmpty());
        // A failure without words still clears the last message.
        fake.controlReply = QStringLiteral("{\"id\":\"\",\"ok\":false,\"error\":{\"code\":\"busy\"}}");
        press(*panel, Qt::Key_Return);
        QTRY_COMPARE(fake.controls.size(), 2);
        QTest::qWait(200);
        QCOMPARE(message.size(), 2);
        QCOMPARE(panel->message(), QString());
    }

    void goneBeforeTheAnswer() {
        FakeBridge fake;
        fake.snapshot = bridgeSnapshot();
        fake.controlReply = QStringLiteral("org.silent");
        QVERIFY(fake.start());
        Setup s(QByteArray(), 300);
        QTRY_VERIFY(s.backend->input().bridgeControl);
        auto panel = s.panel();
        QTRY_COMPARE(panel->rows().size(), 5);
        press(*panel, Qt::Key_Down, 2);
        press(*panel, Qt::Key_Return);
        panel->stop();
        panel.reset();
        QTest::qWait(600);
        QVERIFY(s.executed.isEmpty());
    }
};

QTEST_MAIN(ControlsProviderTest)
#include "tst_controlsprovider.moc"
