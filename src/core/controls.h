// The TV controls (the quick menu) as data: every action from what the bridge reports (rows), the
// one-page menu of tiles they are arranged in, what activating an item means, and how the arrow
// keys move the focus over a grid of tiles. No I/O here.
#pragma once

#include <QJsonObject>
#include <QList>
#include <QString>
#include <QStringList>

namespace glance {

struct ControlItem {
    QString id;
    QString label;
    QString icon;
    bool enabled = true;
    // Why it is disabled (a fixed sentence); shown when the item has the focus.
    QString reason;
    // The application in front, for example.
    bool active = false;
};

struct ControlRow {
    QString id;
    QString title;
    QList<ControlItem> items;
};

struct ControlsInput {
    bool bridgePresent = false;
    bool bridgeControl = false;
    bool bridgeRequests = false;
    // Status().snapshot; empty when unknown.
    QJsonObject snapshot;
    bool ambientPresent = false;
    // settings.cameras
    QStringList cameras;

    bool operator==(const ControlsInput &) const = default;
};

// Every action the panel offers, by row (playback, volume, applications, cameras, screensaver).
QList<ControlRow> buildControls(const ControlsInput &input);

// A tile of the menu's first level. A tile with `children` is a group: OK opens it as the second
// level, whose tiles are `children`. A group is enabled when one of its tiles is; when none is, it
// gives the reason of its first tile (or its own when it has none).
struct MenuTile {
    ControlItem item;
    QList<ControlItem> children;

    bool group() const { return item.id.startsWith(QLatin1String("group:")); }
};

// The first level, in reading order over kMenuColumns columns: Play/Pause and Mute first (what a
// person reaches for while a programme runs), then the Playback and Volume groups, Applications and
// Cameras, and the screensaver. Always kMenuTiles tiles, so the page never changes shape.
QList<MenuTile> buildMenu(const ControlsInput &input);
inline constexpr int kMenuColumns = 2;
inline constexpr int kMenuTiles = 7;
// "Stremio TV: Film (playing)"; empty when nothing plays or nothing is known.
QString nowPlayingText(const ControlsInput &input);

struct ControlAction {
    enum Kind { None, Mpris, BridgeControl, AmbientStart, OpenCamera };
    Kind kind = None;
    // Mpris: the player's bus name and method (PlayPause, Stop, Seek).
    QString busName;
    QString method;
    qint64 seekOffsetUs = 0;
    // BridgeControl: the command for Control.Execute, without id.
    QJsonObject command;
    // OpenCamera
    QString entity;
    bool closesPanel = false;
};

// What activating `itemId` does now; None for a disabled or unknown item.
ControlAction actionFor(const ControlsInput &input, const QString &itemId);

// The focus on a grid of `count` tiles laid out row by row in `columns` columns. `column` is the
// column the person last chose: on a shorter last row the focus sits on its last tile, and going
// up again returns to that column.
struct GridFocus {
    int row = 0;
    int column = 0;
    bool operator==(const GridFocus &) const = default;
};

// The tile a focus is on; 0 for an empty grid.
int gridIndex(int count, int columns, GridFocus focus);
// The focus on tile `index`.
GridFocus gridFocusAt(int columns, int index);
// Arrow keys (Qt::Key_Up and so on) move one tile; at an edge the focus stops (no wrapping). Other
// keys, and a focus left outside a grid that shrank, bring the focus back inside.
GridFocus moveGridFocus(int count, int columns, GridFocus focus, int key);
// The first enabled tile; 0 when none is.
int firstEnabled(const QList<ControlItem> &items);
// The first row to show of a grid of `rows` rows of which `visibleRows` fit, so that `focusRow`
// is visible and the view moves as little as possible from `first`.
int firstVisibleRow(int rows, int visibleRows, int focusRow, int first);

inline constexpr double kVolumeStep = 0.05;
inline constexpr int kSeekSeconds = 30;

} // namespace glance
