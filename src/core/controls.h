// The TV controls panel as data: its rows and items from what the bridge reports, what activating
// an item means, and how the arrow keys move the focus. No I/O here.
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

QList<ControlRow> buildControls(const ControlsInput &input);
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

struct Focus {
    int row = 0;
    int column = 0;
    bool operator==(const Focus &) const = default;
};

// Arrow keys (Qt::Key_Up and so on): moves within the rows, clamps at the edges, keeps the column
// where it can. Other keys leave the focus as it is.
Focus moveFocus(const QList<ControlRow> &rows, Focus focus, int key);

inline constexpr double kVolumeStep = 0.05;
inline constexpr int kSeekSeconds = 30;

} // namespace glance
