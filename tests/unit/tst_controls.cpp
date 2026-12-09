#include "controls.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QSet>
#include <QTest>

using namespace glance;

namespace {

QJsonObject json(const char *text) {
    return QJsonDocument::fromJson(QByteArray(text)).object();
}

// A bridge snapshot with an MPRIS player playing, a hook player paused, audio and applications.
QJsonObject snapshot() {
    return json(R"({
        "active_app": "stremio",
        "now_playing": {"app": "sendspin", "state": "playing", "title": "Song"},
        "sessions": [
            {"id": "app:stremio", "app": "stremio", "state": "paused",
             "capabilities": ["play", "pause", "stop", "seek"], "media": {"position": 20}},
            {"id": "mpris:sendspin", "app": "sendspin", "state": "playing",
             "bus_name": "org.mpris.MediaPlayer2.sendspin",
             "capabilities": ["play", "pause", "stop", "seek"]}
        ],
        "audio": {"available": true, "volume": 0.5, "muted": false,
                  "capabilities": ["set_volume", "mute", "unmute"]},
        "apps": [
            {"id": "stremio", "name": "Stremio TV", "installed": true, "running": true},
            {"id": "flimmer", "name": "", "installed": true},
            {"id": "gone", "name": "Gone", "installed": false},
            {"name": "No id", "installed": true}
        ]
    })");
}

ControlsInput full() {
    ControlsInput input;
    input.bridgePresent = true;
    input.bridgeControl = true;
    input.bridgeRequests = true;
    input.snapshot = snapshot();
    input.ambientPresent = true;
    input.cameras = {QStringLiteral("camera.front_door")};
    return input;
}

const ControlItem *findItem(const QList<ControlRow> &rows, const QString &id) {
    for (const ControlRow &row : rows) {
        for (const ControlItem &item : row.items) {
            if (item.id == id)
                return &item;
        }
    }
    return nullptr;
}

QString reasonOf(const ControlsInput &input, const QString &id) {
    const QList<ControlRow> rows = buildControls(input);
    const ControlItem *item = findItem(rows, id);
    return item ? item->reason : QStringLiteral("<missing>");
}

QStringList rowIds(const QList<ControlRow> &rows) {
    QStringList ids;
    for (const ControlRow &row : rows)
        ids.append(row.id);
    return ids;
}

} // namespace

class ControlsTest : public QObject {
    Q_OBJECT

private Q_SLOTS:
    void noBridge() {
        ControlsInput input;
        const QList<ControlRow> rows = buildControls(input);
        QCOMPARE(rowIds(rows), (QStringList{QStringLiteral("playback"), QStringLiteral("volume"),
                                            QStringLiteral("cameras"), QStringLiteral("ambient")}));
        for (const QString &id : {QStringLiteral("playpause"), QStringLiteral("stop"), QStringLiteral("back"),
                                  QStringLiteral("forward"), QStringLiteral("volume_down"),
                                  QStringLiteral("mute"), QStringLiteral("volume_up")}) {
            QCOMPARE(reasonOf(input, id), QStringLiteral("Bigscreen Bridge is not running"));
            QVERIFY(!findItem(buildControls(input), id)->enabled);
        }
        QCOMPARE(reasonOf(input, QStringLiteral("cameras_none")), QStringLiteral("No cameras are set up"));
        QCOMPARE(reasonOf(input, QStringLiteral("ambient")),
                 QStringLiteral("Plasma Ambient is not installed"));
        // Without a bridge, the snapshot (stale) is not trusted for actions either.
        input.snapshot = snapshot();
        input.cameras = {QStringLiteral("camera.porch")};
        QCOMPARE(reasonOf(input, QStringLiteral("app:stremio")),
                 QStringLiteral("Bigscreen Bridge is not running"));
        QCOMPARE(reasonOf(input, QStringLiteral("camera:camera.porch")),
                 QStringLiteral("Bigscreen Bridge is not running"));
        QCOMPARE(actionFor(input, QStringLiteral("playpause")).kind, ControlAction::None);
    }

    void oldBridge() {
        ControlsInput input = full();
        input.bridgeControl = false;
        input.bridgeRequests = false;
        // The MPRIS player plays and works without Control.
        QCOMPARE(reasonOf(input, QStringLiteral("playpause")), QString());
        QVERIFY(findItem(buildControls(input), QStringLiteral("playpause"))->enabled);
        QCOMPARE(reasonOf(input, QStringLiteral("volume_up")),
                 QStringLiteral("Needs a newer Bigscreen Bridge"));
        QCOMPARE(reasonOf(input, QStringLiteral("mute")), QStringLiteral("Needs a newer Bigscreen Bridge"));
        QCOMPARE(reasonOf(input, QStringLiteral("app:stremio")),
                 QStringLiteral("Needs a newer Bigscreen Bridge"));
        QCOMPARE(reasonOf(input, QStringLiteral("camera:camera.front_door")),
                 QStringLiteral("Needs Home Assistant through Bigscreen Bridge"));
        // A hook player needs Control.
        input.snapshot.insert(QStringLiteral("now_playing"), json(R"({"app": "stremio"})"));
        QCOMPARE(reasonOf(input, QStringLiteral("stop")), QStringLiteral("Needs a newer Bigscreen Bridge"));
    }

    void fullBridge() {
        const ControlsInput input = full();
        const QList<ControlRow> rows = buildControls(input);
        QCOMPARE(rowIds(rows),
                 (QStringList{QStringLiteral("playback"), QStringLiteral("volume"), QStringLiteral("apps"),
                              QStringLiteral("cameras"), QStringLiteral("ambient")}));
        for (const ControlRow &row : rows) {
            for (const ControlItem &item : row.items)
                QVERIFY2(item.enabled, qPrintable(item.id + QLatin1Char(' ') + item.reason));
        }
        QCOMPARE(rows.at(0).title, QStringLiteral("Playback"));
        const ControlItem *playPause = findItem(rows, QStringLiteral("playpause"));
        QCOMPARE(playPause->label, QStringLiteral("Pause"));
        QCOMPARE(playPause->icon, QStringLiteral("media-playback-pause"));
        QCOMPARE(findItem(rows, QStringLiteral("mute"))->label, QStringLiteral("Mute"));
        QCOMPARE(findItem(rows, QStringLiteral("camera:camera.front_door"))->label,
                 QStringLiteral("front door"));
        QCOMPARE(glance::nowPlayingText(input), QStringLiteral("sendspin: Song (playing)"));
    }

    void nothingPlaying() {
        ControlsInput input = full();
        input.snapshot.remove(QStringLiteral("now_playing"));
        QJsonArray sessions;
        sessions.append(json(R"({"id": "app:stremio", "app": "stremio", "state": "paused"})"));
        input.snapshot.insert(QStringLiteral("sessions"), sessions);
        QCOMPARE(reasonOf(input, QStringLiteral("playpause")), QStringLiteral("Nothing is playing"));
        QCOMPARE(findItem(buildControls(input), QStringLiteral("playpause"))->label, QStringLiteral("Play"));
        QCOMPARE(glance::nowPlayingText(input), QString());
        // Without now_playing, the playing session is the one.
        sessions.append(json(R"({"id": "mpris:x", "app": "x", "state": "playing",
                                 "bus_name": "org.mpris.MediaPlayer2.x", "capabilities": ["pause"]})"));
        input.snapshot.insert(QStringLiteral("sessions"), sessions);
        QCOMPARE(reasonOf(input, QStringLiteral("playpause")), QString());
        QCOMPARE(actionFor(input, QStringLiteral("playpause")).busName,
                 QStringLiteral("org.mpris.MediaPlayer2.x"));
    }

    void capabilitiesRespected() {
        ControlsInput input = full();
        QJsonArray sessions;
        sessions.append(json(R"({"id": "mpris:x", "app": "sendspin", "state": "playing",
                                 "bus_name": "org.mpris.MediaPlayer2.x", "capabilities": ["pause"]})"));
        input.snapshot.insert(QStringLiteral("sessions"), sessions);
        QCOMPARE(reasonOf(input, QStringLiteral("playpause")), QString());
        QCOMPARE(reasonOf(input, QStringLiteral("stop")), QStringLiteral("This player cannot do that"));
        QCOMPARE(reasonOf(input, QStringLiteral("forward")), QStringLiteral("This player cannot do that"));
        QJsonObject audio = input.snapshot.value(QStringLiteral("audio")).toObject();
        audio.insert(QStringLiteral("capabilities"), QJsonArray{QStringLiteral("mute")});
        audio.insert(QStringLiteral("muted"), true);
        input.snapshot.insert(QStringLiteral("audio"), audio);
        QCOMPARE(reasonOf(input, QStringLiteral("volume_up")), QStringLiteral("This player cannot do that"));
        // Muted: the item unmutes, and the bridge cannot.
        QCOMPARE(findItem(buildControls(input), QStringLiteral("mute"))->label, QStringLiteral("Unmute"));
        QCOMPARE(reasonOf(input, QStringLiteral("mute")), QStringLiteral("This player cannot do that"));
        audio.insert(QStringLiteral("available"), false);
        audio.insert(QStringLiteral("capabilities"), QJsonArray{QStringLiteral("unmute")});
        input.snapshot.insert(QStringLiteral("audio"), audio);
        QCOMPARE(reasonOf(input, QStringLiteral("mute")), QStringLiteral("This player cannot do that"));
    }

    void mprisBusNameValidated() {
        ControlsInput input = full();
        QJsonArray sessions;
        sessions.append(json(R"({"id": "mpris:x", "app": "sendspin", "state": "playing",
                                 "bus_name": "org.freedesktop.DBus", "capabilities": ["pause"]})"));
        input.snapshot.insert(QStringLiteral("sessions"), sessions);
        QCOMPARE(reasonOf(input, QStringLiteral("playpause")), QStringLiteral("This player cannot do that"));
        QCOMPARE(actionFor(input, QStringLiteral("playpause")).kind, ControlAction::None);
    }

    void appsListedWhenInstalled() {
        const QList<ControlRow> rows = buildControls(full());
        const ControlRow &apps = rows.at(2);
        QCOMPARE(apps.title, QStringLiteral("Applications"));
        QCOMPARE(apps.items.size(), 2);
        QCOMPARE(apps.items.at(0).id, QStringLiteral("app:stremio"));
        QCOMPARE(apps.items.at(0).label, QStringLiteral("Stremio TV"));
        QVERIFY(apps.items.at(0).active);
        // Without a name, the id.
        QCOMPARE(apps.items.at(1).label, QStringLiteral("flimmer"));
        QVERIFY(!apps.items.at(1).active);
    }

    void camerasFromSettings() {
        ControlsInput input = full();
        input.cameras = {QStringLiteral("camera.a"), QStringLiteral("camera.back_yard")};
        const QList<ControlRow> rows = buildControls(input);
        const ControlRow &cameras = rows.at(3);
        QCOMPARE(cameras.items.size(), 2);
        QCOMPARE(cameras.items.at(1).label, QStringLiteral("back yard"));
        const ControlAction action = actionFor(input, QStringLiteral("camera:camera.back_yard"));
        QCOMPARE(action.kind, ControlAction::OpenCamera);
        QCOMPARE(action.entity, QStringLiteral("camera.back_yard"));
        QVERIFY(action.closesPanel);
        input.cameras.clear();
        QCOMPARE(actionFor(input, QStringLiteral("cameras_none")).kind, ControlAction::None);
    }

    void ambientRow() {
        ControlsInput input = full();
        const ControlAction action = actionFor(input, QStringLiteral("ambient"));
        QCOMPARE(action.kind, ControlAction::AmbientStart);
        QVERIFY(action.closesPanel);
        input.ambientPresent = false;
        QCOMPARE(actionFor(input, QStringLiteral("ambient")).kind, ControlAction::None);
    }

    void actionForMpris() {
        const ControlsInput input = full();
        ControlAction action = actionFor(input, QStringLiteral("playpause"));
        QCOMPARE(action.kind, ControlAction::Mpris);
        QCOMPARE(action.busName, QStringLiteral("org.mpris.MediaPlayer2.sendspin"));
        QCOMPARE(action.method, QStringLiteral("PlayPause"));
        QCOMPARE(action.seekOffsetUs, 0);
        QVERIFY(!action.closesPanel);
        QCOMPARE(actionFor(input, QStringLiteral("stop")).method, QStringLiteral("Stop"));
        action = actionFor(input, QStringLiteral("back"));
        QCOMPARE(action.method, QStringLiteral("Seek"));
        QCOMPARE(action.seekOffsetUs, -30000000);
        QCOMPARE(actionFor(input, QStringLiteral("forward")).seekOffsetUs, 30000000);
    }

    void actionForHookPlayer() {
        ControlsInput input = full();
        input.snapshot.insert(QStringLiteral("now_playing"), json(R"({"app": "stremio"})"));
        QCOMPARE(actionFor(input, QStringLiteral("playpause")).command,
                 json(R"({"command": "play", "app": "stremio"})"));
        QCOMPARE(actionFor(input, QStringLiteral("stop")).command,
                 json(R"({"command": "stop", "app": "stremio"})"));
        QCOMPARE(actionFor(input, QStringLiteral("forward")).command,
                 json(R"({"command": "seek", "app": "stremio", "position": 50})"));
        // Never before the start.
        QCOMPARE(actionFor(input, QStringLiteral("back")).command,
                 json(R"({"command": "seek", "app": "stremio", "position": 0})"));
        QCOMPARE(actionFor(input, QStringLiteral("back")).kind, ControlAction::BridgeControl);
        // Playing: pause.
        QJsonArray sessions;
        sessions.append(json(R"({"id": "app:stremio", "app": "stremio", "state": "playing",
                                 "capabilities": ["pause"]})"));
        input.snapshot.insert(QStringLiteral("sessions"), sessions);
        QCOMPARE(actionFor(input, QStringLiteral("playpause")).command,
                 json(R"({"command": "pause", "app": "stremio"})"));
    }

    void actionForBridgeItems() {
        ControlsInput input = full();
        QCOMPARE(actionFor(input, QStringLiteral("volume_up")).command,
                 json(R"({"command": "set_volume", "volume_level": 0.55})"));
        QCOMPARE(actionFor(input, QStringLiteral("volume_down")).command,
                 json(R"({"command": "set_volume", "volume_level": 0.45})"));
        QCOMPARE(actionFor(input, QStringLiteral("mute")).command, json(R"({"command": "mute"})"));
        const ControlAction focus = actionFor(input, QStringLiteral("app:flimmer"));
        QCOMPARE(focus.kind, ControlAction::BridgeControl);
        QCOMPARE(focus.command, json(R"({"command": "focus", "app": "flimmer"})"));
        QVERIFY(focus.closesPanel);
        QCOMPARE(actionFor(input, QStringLiteral("nope")).kind, ControlAction::None);
        QJsonObject audio = input.snapshot.value(QStringLiteral("audio")).toObject();
        audio.insert(QStringLiteral("muted"), true);
        input.snapshot.insert(QStringLiteral("audio"), audio);
        QCOMPARE(actionFor(input, QStringLiteral("mute")).command, json(R"({"command": "unmute"})"));
    }

    void volumeStepsClamp() {
        ControlsInput input = full();
        QJsonObject audio = input.snapshot.value(QStringLiteral("audio")).toObject();
        audio.insert(QStringLiteral("volume"), 0.98);
        input.snapshot.insert(QStringLiteral("audio"), audio);
        QCOMPARE(actionFor(input, QStringLiteral("volume_up")).command.value(QStringLiteral("volume_level")),
                 1.0);
        audio.insert(QStringLiteral("volume"), 0.02);
        input.snapshot.insert(QStringLiteral("audio"), audio);
        QCOMPARE(
            actionFor(input, QStringLiteral("volume_down")).command.value(QStringLiteral("volume_level")),
            0.0);
    }

    // The first level: seven tiles in a fixed order, so the page never changes shape.
    void menuFirstLevel() {
        const QList<MenuTile> menu = buildMenu(full());
        QStringList ids;
        QStringList labels;
        for (const MenuTile &tile : menu) {
            ids.append(tile.item.id);
            labels.append(tile.item.label);
            QVERIFY2(tile.item.enabled, qPrintable(tile.item.id));
            QVERIFY(!tile.item.icon.isEmpty());
        }
        QCOMPARE(ids, (QStringList{QStringLiteral("playpause"), QStringLiteral("mute"),
                                   QStringLiteral("group:playback"), QStringLiteral("group:volume"),
                                   QStringLiteral("group:apps"), QStringLiteral("group:cameras"),
                                   QStringLiteral("ambient")}));
        QCOMPARE(labels,
                 (QStringList{QStringLiteral("Pause"), QStringLiteral("Mute"), QStringLiteral("Playback"),
                              QStringLiteral("Volume"), QStringLiteral("Apps"), QStringLiteral("Cameras"),
                              QStringLiteral("Screensaver")}));
        QCOMPARE(menu.size(), kMenuTiles);
        QVERIFY(!menu.at(0).group());
        QVERIFY(menu.at(2).group());
        // The second levels hold every action of the inventory.
        const auto childIds = [&menu](int index) {
            QStringList ids;
            for (const ControlItem &child : menu.at(index).children)
                ids.append(child.id);
            return ids;
        };
        QCOMPARE(childIds(2), (QStringList{QStringLiteral("back"), QStringLiteral("forward"),
                                           QStringLiteral("playpause"), QStringLiteral("stop")}));
        QCOMPARE(childIds(3), (QStringList{QStringLiteral("volume_down"), QStringLiteral("volume_up"),
                                           QStringLiteral("mute")}));
        QCOMPARE(childIds(4), (QStringList{QStringLiteral("app:stremio"), QStringLiteral("app:flimmer")}));
        QVERIFY(menu.at(4).children.first().active);
        QCOMPARE(childIds(5), QStringList{QStringLiteral("camera:camera.front_door")});
        // The screensaver tile does what the inventory's item does.
        QCOMPARE(actionFor(full(), menu.at(6).item.id).kind, ControlAction::AmbientStart);
        // A group is not an action of its own.
        QCOMPARE(actionFor(full(), QStringLiteral("group:volume")).kind, ControlAction::None);
    }

    // Nothing reachable: every tile says why, and a group gives its tiles' reason.
    void menuWithoutBridge() {
        ControlsInput input;
        const QList<MenuTile> menu = buildMenu(input);
        QCOMPARE(menu.size(), kMenuTiles);
        for (const MenuTile &tile : menu) {
            QVERIFY2(!tile.item.enabled, qPrintable(tile.item.id));
            QVERIFY(!tile.item.reason.isEmpty());
        }
        QCOMPARE(menu.at(2).item.reason, QStringLiteral("Bigscreen Bridge is not running"));
        QCOMPARE(menu.at(4).item.reason, QStringLiteral("Bigscreen Bridge is not running"));
        QVERIFY(menu.at(4).children.isEmpty());
        QCOMPARE(menu.at(5).item.reason, QStringLiteral("No cameras are set up"));
        QCOMPARE(menu.at(6).item.reason, QStringLiteral("Plasma Ambient is not installed"));
        QCOMPARE(firstEnabled(menu.at(5).children), 0);

        input.bridgePresent = true;
        QCOMPARE(buildMenu(input).at(4).item.reason, QStringLiteral("Needs a newer Bigscreen Bridge"));
        input.bridgeControl = true;
        QCOMPARE(buildMenu(input).at(4).item.reason, QStringLiteral("No applications are known"));
        // A group with one enabled tile is enabled.
        input.ambientPresent = true;
        input.snapshot = snapshot();
        QJsonObject audio = input.snapshot.value(QStringLiteral("audio")).toObject();
        audio.insert(QStringLiteral("capabilities"), QJsonArray{QStringLiteral("mute")});
        input.snapshot.insert(QStringLiteral("audio"), audio);
        const QList<MenuTile> partly = buildMenu(input);
        QVERIFY(partly.at(3).item.enabled);
        QCOMPARE(firstEnabled(partly.at(3).children), 2);
    }

    // Opening focuses a useful tile: the first enabled one.
    void firstEnabledTile() {
        QList<MenuTile> menu = buildMenu(full());
        QList<ControlItem> items;
        for (const MenuTile &tile : menu)
            items.append(tile.item);
        QCOMPARE(firstEnabled(items), 0);
        ControlsInput input;
        input.ambientPresent = true;
        items.clear();
        for (const MenuTile &tile : buildMenu(input))
            items.append(tile.item);
        QCOMPARE(firstEnabled(items), 6);
        QCOMPARE(firstEnabled({}), 0);
    }

    // Seven tiles in two columns: rows of two, two, two, one.
    void gridMovesAndStopsAtEdges() {
        const int count = kMenuTiles;
        const int columns = kMenuColumns;
        GridFocus focus;
        QCOMPARE(moveGridFocus(count, columns, focus, Qt::Key_Up), (GridFocus{0, 0}));
        QCOMPARE(moveGridFocus(count, columns, focus, Qt::Key_Left), (GridFocus{0, 0}));
        focus = moveGridFocus(count, columns, focus, Qt::Key_Right);
        QCOMPARE(focus, (GridFocus{0, 1}));
        QCOMPARE(gridIndex(count, columns, focus), 1);
        // No wrapping at the right edge.
        QCOMPARE(moveGridFocus(count, columns, focus, Qt::Key_Right), (GridFocus{0, 1}));
        focus = moveGridFocus(count, columns, focus, Qt::Key_Down);
        focus = moveGridFocus(count, columns, focus, Qt::Key_Down);
        QCOMPARE(gridIndex(count, columns, focus), 5);
        // Down to the short last row: its only tile, and the column is remembered.
        focus = moveGridFocus(count, columns, focus, Qt::Key_Down);
        QCOMPARE(focus, (GridFocus{3, 1}));
        QCOMPARE(gridIndex(count, columns, focus), 6);
        QCOMPARE(moveGridFocus(count, columns, focus, Qt::Key_Down), focus);
        focus = moveGridFocus(count, columns, focus, Qt::Key_Up);
        QCOMPARE(gridIndex(count, columns, focus), 5);
        // On the short row, Right goes nowhere and Left stops at the edge.
        focus = moveGridFocus(count, columns, GridFocus{3, 1}, Qt::Key_Right);
        QCOMPARE(focus, (GridFocus{3, 0}));
        QCOMPARE(moveGridFocus(count, columns, GridFocus{3, 1}, Qt::Key_Left), (GridFocus{3, 0}));
        // Every tile is reachable, none is skipped: a walk visits all seven.
        QSet<int> seen;
        focus = GridFocus();
        for (int row = 0; row < 4; ++row) {
            seen.insert(gridIndex(count, columns, focus));
            seen.insert(gridIndex(count, columns, moveGridFocus(count, columns, focus, Qt::Key_Right)));
            focus = moveGridFocus(count, columns, focus, Qt::Key_Down);
        }
        QCOMPARE(seen.size(), count);
        // Other keys keep it; a focus outside a grid that shrank comes back inside.
        QCOMPARE(moveGridFocus(count, columns, GridFocus{1, 1}, Qt::Key_Return), (GridFocus{1, 1}));
        QCOMPARE(moveGridFocus(3, columns, GridFocus{9, 9}, Qt::Key_A), (GridFocus{1, 1}));
        QCOMPARE(gridIndex(3, columns, GridFocus{1, 1}), 2);
        QCOMPARE(gridIndex(3, columns, GridFocus{-4, -4}), 0);
        QCOMPARE(moveGridFocus(0, columns, GridFocus{2, 2}, Qt::Key_Down), GridFocus());
        QCOMPARE(gridIndex(0, columns, GridFocus{2, 2}), 0);
        QCOMPARE(gridFocusAt(columns, 5), (GridFocus{2, 1}));
        QCOMPARE(gridFocusAt(columns, 6), (GridFocus{3, 0}));
    }

    void visibleRowsFollowTheFocus() {
        // Everything fits: always from the top.
        QCOMPARE(firstVisibleRow(4, 6, 3, 2), 0);
        QCOMPARE(firstVisibleRow(4, 0, 3, 2), 0);
        // Ten rows, four visible.
        QCOMPARE(firstVisibleRow(10, 4, 0, 0), 0);
        QCOMPARE(firstVisibleRow(10, 4, 3, 0), 0);
        QCOMPARE(firstVisibleRow(10, 4, 4, 0), 1);
        QCOMPARE(firstVisibleRow(10, 4, 9, 1), 6);
        QCOMPARE(firstVisibleRow(10, 4, 5, 6), 5);
        QCOMPARE(firstVisibleRow(10, 4, 7, 6), 6);
        QCOMPARE(firstVisibleRow(10, 4, 7, 99), 6);
    }

    void nowPlaying_data() {
        QTest::addColumn<QByteArray>("object");
        QTest::addColumn<QString>("text");
        QTest::newRow("name from apps")
            << QByteArray(R"({"app": "stremio", "title": "Film", "state": "paused"})")
            << QStringLiteral("Stremio TV: Film (paused)");
        QTest::newRow("no app") << QByteArray(R"({"title": "Film"})") << QStringLiteral("Film");
        QTest::newRow("nameless app")
            << QByteArray(R"({"app": "flimmer", "title": "Film"})") << QStringLiteral("flimmer: Film");
        QTest::newRow("no title") << QByteArray(R"({"app": "stremio"})") << QString();
    }

    void nowPlaying() {
        QFETCH(QByteArray, object);
        QFETCH(QString, text);
        ControlsInput input = full();
        input.snapshot.insert(QStringLiteral("now_playing"), QJsonDocument::fromJson(object).object());
        QCOMPARE(glance::nowPlayingText(input), text);
    }

    void garbageSnapshotIsSafe() {
        ControlsInput input = full();
        input.snapshot = json(R"({
            "active_app": 5, "now_playing": [1], "sessions": {"a": 1},
            "audio": "loud", "apps": [1, "x", null, {"id": 3, "installed": "yes"}]
        })");
        const QList<ControlRow> rows = buildControls(input);
        QCOMPARE(rowIds(rows), (QStringList{QStringLiteral("playback"), QStringLiteral("volume"),
                                            QStringLiteral("cameras"), QStringLiteral("ambient")}));
        QCOMPARE(reasonOf(input, QStringLiteral("playpause")), QStringLiteral("Nothing is playing"));
        QCOMPARE(reasonOf(input, QStringLiteral("volume_up")), QStringLiteral("This player cannot do that"));
        QCOMPARE(glance::nowPlayingText(input), QString());
        input.snapshot = json(R"({"sessions": [7, {"id": "mpris:x", "state": "playing", "bus_name": 4,
                                   "capabilities": "all"}]})");
        QCOMPARE(reasonOf(input, QStringLiteral("playpause")), QStringLiteral("This player cannot do that"));
        input.snapshot =
            json(R"({"sessions": [{"id": "app:x", "state": "playing", "capabilities": [1, "pause"],
                                   "media": "x"}]})");
        QCOMPARE(reasonOf(input, QStringLiteral("playpause")), QString());
        QCOMPARE(actionFor(input, QStringLiteral("forward")).kind, ControlAction::None);
    }
};

QTEST_MAIN(ControlsTest)
#include "tst_controls.moc"
