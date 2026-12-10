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

QString focusedId(const ControlsProvider &panel) {
    return panel.tiles().value(panel.focusIndex()).toMap().value(QStringLiteral("id")).toString();
}

QStringList tileIds(const ControlsProvider &panel) {
    QStringList ids;
    for (const QVariant &tile : panel.tiles())
        ids.append(tile.toMap().value(QStringLiteral("id")).toString());
    return ids;
}

} // namespace

class ControlsProviderTest : public QObject {
    Q_OBJECT

private Q_SLOTS:
    void keysMoveOpenGroupsAndActivate() {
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
        QTRY_COMPARE(panel->nowPlaying(), QStringLiteral("test: Song"));
        QCOMPARE(panel->title(), QStringLiteral("Quick menu"));
        QVERIFY(!panel->secondLevel());
        QCOMPARE(tileIds(*panel), (QStringList{QStringLiteral("playpause"), QStringLiteral("mute"),
                                               QStringLiteral("group:playback"),
                                               QStringLiteral("group:volume"), QStringLiteral("group:apps"),
                                               QStringLiteral("group:cameras"), QStringLiteral("ambient")}));
        QVERIFY(!panel->moreAbove());
        QVERIFY(!panel->moreBelow());
        // Opened on Pause, which plays.
        QCOMPARE(focusedId(*panel), QStringLiteral("playpause"));
        const QVariantMap pause = panel->tiles().first().toMap();
        QCOMPARE(pause.value(QStringLiteral("label")).toString(), QStringLiteral("Pause"));
        QCOMPARE(pause.value(QStringLiteral("enabled")).toBool(), true);
        QCOMPARE(pause.value(QStringLiteral("group")).toBool(), false);
        QCOMPARE(panel->tiles().at(2).toMap().value(QStringLiteral("group")).toBool(), true);
        QCOMPARE(panel->hint(), QString());
        press(*panel, Qt::Key_Return);
        QTRY_COMPARE(player.calls, QStringList{QStringLiteral("PlayPause ")});

        // Mute cannot work here: the tile says why, and OK does nothing.
        QSignalSpy changed(panel.get(), &ControlsProvider::changed);
        press(*panel, Qt::Key_Right);
        QCOMPARE(focusedId(*panel), QStringLiteral("mute"));
        QVERIFY(changed.size() >= 1);
        QCOMPARE(panel->hint(), QStringLiteral("This player cannot do that"));
        press(*panel, Qt::Key_Return);

        // Volume opens its second level on its first useful tile.
        press(*panel, Qt::Key_Down);
        QCOMPARE(focusedId(*panel), QStringLiteral("group:volume"));
        press(*panel, Qt::Key_Return);
        QVERIFY(panel->secondLevel());
        QCOMPARE(panel->title(), QStringLiteral("Volume"));
        QCOMPARE(tileIds(*panel), (QStringList{QStringLiteral("volume_down"), QStringLiteral("volume_up"),
                                               QStringLiteral("mute")}));
        QCOMPARE(focusedId(*panel), QStringLiteral("volume_down"));
        QCOMPARE(panel->hint(), QStringLiteral("Back returns to the quick menu"));
        press(*panel, Qt::Key_Right);
        press(*panel, Qt::Key_Select);
        QTRY_COMPARE(fake.controls.size(), 1);
        QVERIFY(fake.controls.first().contains(QStringLiteral("0.55")));
        // Back goes up one level, to the tile it came from; on the first level it is not consumed.
        press(*panel, Qt::Key_Escape);
        QVERIFY(!panel->secondLevel());
        QCOMPARE(focusedId(*panel), QStringLiteral("group:volume"));
        QVERIFY(!panel->handleKey(Qt::Key_Escape));
        QVERIFY(!panel->handleKey(Qt::Key_Back));
        QVERIFY(!panel->handleKey(Qt::Key_A));

        // Playback: seek back first, as on the remote's left.
        press(*panel, Qt::Key_Left);
        press(*panel, Qt::Key_Enter);
        QCOMPARE(tileIds(*panel), (QStringList{QStringLiteral("back"), QStringLiteral("forward"),
                                               QStringLiteral("playpause"), QStringLiteral("stop")}));
        press(*panel, Qt::Key_Return);
        QTRY_COMPARE(player.calls.size(), 2);
        QCOMPARE(player.calls.last(), QStringLiteral("Seek -30000000"));
        press(*panel, Qt::Key_Back);
        QCOMPARE(focusedId(*panel), QStringLiteral("group:playback"));
        QVERIFY(s.executed.isEmpty());
        QCOMPARE(panel->message(), QString());
        panel->stop();
        QVERIFY(!s.backend->active());
    }

    void metricsFollowTheScreen() {
        Setup s;
        auto panel = s.panel();
        QCOMPARE(panel->metrics().value(QStringLiteral("tileWidth")).toInt(), MenuMetrics::tileWidth);
        QCOMPARE(panel->metrics().value(QStringLiteral("columns")).toInt(), kMenuColumns);
        QCOMPARE(panel->metrics().value(QStringLiteral("scale")).toDouble(), 1.0);
        panel->setScreen(QSize(1280, 720), 0.05);
        const MenuLayout layout = menuLayout(QSize(1280, 720), 0.05);
        const QVariantMap metrics = panel->metrics();
        QCOMPARE(metrics.value(QStringLiteral("tileWidth")).toInt(), layout.tileWidth);
        QCOMPARE(metrics.value(QStringLiteral("tileHeight")).toInt(), layout.tileHeight);
        QCOMPARE(metrics.value(QStringLiteral("padding")).toInt(), layout.padding);
        QCOMPARE(metrics.value(QStringLiteral("headerHeight")).toInt(), layout.headerHeight);
        QCOMPARE(metrics.value(QStringLiteral("footerHeight")).toInt(), layout.footerHeight);
        QCOMPARE(metrics.value(QStringLiteral("spacing")).toInt(), layout.spacing);
        QCOMPARE(metrics.value(QStringLiteral("gap")).toInt(), layout.gap);
        // Every first-level tile is still on the page.
        QCOMPARE(panel->tiles().size(), kMenuTiles);
    }

    void disabledTilesDoNothing() {
        Setup s;
        auto panel = s.panel();
        // No bridge, no Ambient: nothing works, and the first tile says why.
        QCOMPARE(panel->tiles().size(), kMenuTiles);
        QCOMPARE(panel->nowPlaying(), QString());
        QCOMPARE(panel->focusIndex(), 0);
        QCOMPARE(panel->hint(), QStringLiteral("Bigscreen Bridge is not running"));
        press(*panel, Qt::Key_Return);
        // A disabled group does not open.
        press(*panel, Qt::Key_Down, 2);
        QCOMPARE(focusedId(*panel), QStringLiteral("group:apps"));
        press(*panel, Qt::Key_Return);
        QVERIFY(!panel->secondLevel());
        QCOMPARE(panel->hint(), QStringLiteral("Bigscreen Bridge is not running"));
        QTest::qWait(50);
        QVERIFY(s.executed.isEmpty());
    }

    void withoutBackend() {
        ProviderContext context;
        ControlsProvider panel(context);
        panel.start();
        QCOMPARE(panel.status(), QStringLiteral("error"));
        QCOMPARE(panel.errorText(), QStringLiteral("The TV controls are not available"));
        QVERIFY(!panel.handleKey(Qt::Key_Return));
        QCOMPARE(panel.nowPlaying(), QString());
        QCOMPARE(panel.hint(), QString());
        QVERIFY(panel.tiles().isEmpty());
        panel.stop();
    }

    // The status arrives after the menu opened: until the person moves, the focus follows the
    // first useful tile.
    void focusFollowsTheStatusUntilMoved() {
        FakeBridge fake;
        QVERIFY(fake.start());
        FakeMpris player;
        QVERIFY(player.start());
        Setup s("{\"cameras\": [\"camera.front_door\"]}");
        QTRY_VERIFY(s.backend->input().bridgeRequests);
        auto panel = s.panel();
        QTRY_COMPARE(focusedId(*panel), QStringLiteral("group:cameras"));
        fake.snapshot = bridgeSnapshot();
        fake.announceStatus();
        QTRY_COMPARE(focusedId(*panel), QStringLiteral("playpause"));
        press(*panel, Qt::Key_Down);
        QCOMPARE(focusedId(*panel), QStringLiteral("group:playback"));
        fake.snapshot = QJsonObject();
        fake.announceStatus();
        QTRY_COMPARE(panel->nowPlaying(), QString());
        QCOMPARE(focusedId(*panel), QStringLiteral("group:playback"));
    }

    // The applications went away while their level was open: back to the first level.
    void emptiedGroupGoesBack() {
        FakeBridge fake;
        fake.snapshot = bridgeSnapshot();
        QVERIFY(fake.start());
        Setup s;
        QTRY_VERIFY(s.backend->input().bridgeControl);
        auto panel = s.panel();
        QTRY_COMPARE(panel->nowPlaying(), QStringLiteral("test: Song"));
        press(*panel, Qt::Key_Down, 2);
        press(*panel, Qt::Key_Return);
        QCOMPARE(panel->title(), QStringLiteral("Apps"));
        QCOMPARE(tileIds(*panel), QStringList{QStringLiteral("app:stremio")});
        QJsonObject snapshot = bridgeSnapshot();
        snapshot.remove(QStringLiteral("apps"));
        fake.snapshot = snapshot;
        fake.announceStatus();
        QTRY_VERIFY(!panel->secondLevel());
        QCOMPARE(focusedId(*panel), QStringLiteral("group:apps"));
        QCOMPARE(panel->hint(), QStringLiteral("No applications are known"));
    }

    // Twelve cameras do not fit a small page: the rows follow the focus, with arrows for more.
    void longSecondLevelScrolls() {
        FakeBridge fake;
        QVERIFY(fake.start());
        QStringList cameras;
        for (int i = 0; i < 12; ++i)
            cameras.append(QStringLiteral("\"camera.c%1\"").arg(i));
        Setup s("{\"cameras\": [" + cameras.join(QLatin1Char(',')).toUtf8() + "]}");
        QTRY_VERIFY(s.backend->input().bridgeRequests);
        auto panel = s.panel();
        const QSize screen(1280, 720);
        panel->setScreen(screen, 0.15);
        const int fit = menuLayout(screen, 0.15).rowsFit;
        QVERIFY(fit < 6);
        QTRY_COMPARE(focusedId(*panel), QStringLiteral("group:cameras"));
        press(*panel, Qt::Key_Return);
        QCOMPARE(panel->tiles().size(), fit * kMenuColumns);
        QVERIFY(!panel->moreAbove());
        QVERIFY(panel->moreBelow());
        press(*panel, Qt::Key_Down, 5);
        QCOMPARE(focusedId(*panel), QStringLiteral("camera:camera.c10"));
        QVERIFY(panel->moreAbove());
        QVERIFY(!panel->moreBelow());
        QCOMPARE(panel->focusIndex(), 10 - (6 - fit) * kMenuColumns);
        press(*panel, Qt::Key_Right);
        QCOMPARE(focusedId(*panel), QStringLiteral("camera:camera.c11"));
        press(*panel, Qt::Key_Escape);
        QCOMPARE(panel->tiles().size(), kMenuTiles);
        QVERIFY(!panel->moreAbove());
    }

    void openCameraDismissesThenOpens() {
        FakeBridge fake;
        QVERIFY(fake.start());
        Setup s("{\"cameras\": [\"camera.front_door\"]}");
        QTRY_VERIFY(s.backend->input().bridgeRequests);
        auto panel = s.panel();
        // Nothing plays: the cameras are the first useful tile.
        QTRY_COMPARE(focusedId(*panel), QStringLiteral("group:cameras"));
        press(*panel, Qt::Key_Return);
        QCOMPARE(focusedId(*panel), QStringLiteral("camera:camera.front_door"));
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
        QTRY_VERIFY(s.backend->input().ambientPresent);
        auto panel = s.panel();
        QCOMPARE(focusedId(*panel), QStringLiteral("ambient"));
        QCOMPARE(panel->tiles().last().toMap().value(QStringLiteral("label")).toString(),
                 QStringLiteral("Screensaver"));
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
        QTRY_COMPARE(panel->nowPlaying(), QStringLiteral("test: Song"));
        press(*panel, Qt::Key_Down, 2);
        press(*panel, Qt::Key_Return);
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
        QTRY_COMPARE(panel->nowPlaying(), QStringLiteral("test: Song"));
        press(*panel, Qt::Key_Down, 2);
        press(*panel, Qt::Key_Return);
        press(*panel, Qt::Key_Return);
        QTRY_COMPARE(panel->message(), QStringLiteral("No such app"));
        QCOMPARE(panel->hint(), QStringLiteral("No such app"));
        QVERIFY(s.executed.isEmpty());
        // A failure without words still clears the last message.
        fake.controlReply = QStringLiteral("{\"id\":\"\",\"ok\":false,\"error\":{\"code\":\"busy\"}}");
        press(*panel, Qt::Key_Return);
        QTRY_COMPARE(fake.controls.size(), 2);
        QTest::qWait(200);
        QCOMPARE(panel->message(), QString());
        QCOMPARE(panel->hint(), QStringLiteral("Back returns to the quick menu"));
    }

    void goneBeforeTheAnswer() {
        FakeBridge fake;
        fake.snapshot = bridgeSnapshot();
        fake.controlReply = QStringLiteral("org.silent");
        QVERIFY(fake.start());
        Setup s(QByteArray(), 300);
        QTRY_VERIFY(s.backend->input().bridgeControl);
        auto panel = s.panel();
        QTRY_COMPARE(panel->nowPlaying(), QStringLiteral("test: Song"));
        press(*panel, Qt::Key_Down, 2);
        press(*panel, Qt::Key_Return);
        press(*panel, Qt::Key_Return);
        panel->stop();
        panel.reset();
        QTest::qWait(600);
        QVERIFY(s.executed.isEmpty());
    }
};

QTEST_MAIN(ControlsProviderTest)
#include "tst_controlsprovider.moc"
