#include "controls.h"

#include <QJsonArray>
#include <QRegularExpression>

#include <algorithm>
#include <cmath>

namespace glance {

namespace {

const QString kNoBridge = QStringLiteral("Bigscreen Bridge is not running");
const QString kOldBridge = QStringLiteral("Needs a newer Bigscreen Bridge");
const QString kNothingPlaying = QStringLiteral("Nothing is playing");
const QString kCannot = QStringLiteral("This player cannot do that");
const QString kNoAmbient = QStringLiteral("Plasma Ambient is not installed");
const QString kNoRequests = QStringLiteral("Needs Home Assistant through Bigscreen Bridge");
const QString kNoCameras = QStringLiteral("No cameras are set up");

// The player the playback row drives: the session of the app that is playing (now_playing),
// else any playing session.
QJsonObject playbackSession(const QJsonObject &snapshot) {
    const QJsonArray sessions = snapshot.value(QStringLiteral("sessions")).toArray();
    const QString app =
        snapshot.value(QStringLiteral("now_playing")).toObject().value(QStringLiteral("app")).toString();
    QJsonObject playing;
    for (const QJsonValue &value : sessions) {
        const QJsonObject session = value.toObject();
        if (!app.isEmpty() && session.value(QStringLiteral("app")).toString() == app)
            return session;
        if (playing.isEmpty() &&
            session.value(QStringLiteral("state")).toString() == QLatin1String("playing"))
            playing = session;
    }
    return playing;
}

bool isMpris(const QJsonObject &session) {
    static const QRegularExpression busName(QStringLiteral("^org\\.mpris\\.MediaPlayer2\\.[A-Za-z0-9_.-]+$"));
    return session.value(QStringLiteral("id")).toString().startsWith(QLatin1String("mpris:")) &&
           busName.match(session.value(QStringLiteral("bus_name")).toString()).hasMatch();
}

bool isHook(const QJsonObject &session) {
    return session.value(QStringLiteral("id")).toString().startsWith(QLatin1String("app:"));
}

QStringList capabilitiesOf(const QJsonObject &object) {
    QStringList capabilities;
    for (const QJsonValue &value : object.value(QStringLiteral("capabilities")).toArray())
        capabilities.append(value.toString());
    return capabilities;
}

// Why the playback item that needs `capability` cannot run; empty when it can.
QString playbackReason(const ControlsInput &input, const QJsonObject &session,
                       const QStringList &capabilities) {
    if (!input.bridgePresent)
        return kNoBridge;
    if (session.isEmpty())
        return kNothingPlaying;
    if (!isMpris(session) && !isHook(session))
        return kCannot;
    if (isHook(session) && !input.bridgeControl)
        return kOldBridge;
    const QStringList listed = capabilitiesOf(session);
    for (const QString &capability : capabilities) {
        if (listed.contains(capability))
            return QString();
    }
    return kCannot;
}

QJsonObject audioOf(const ControlsInput &input) {
    return input.snapshot.value(QStringLiteral("audio")).toObject();
}

QString volumeReason(const ControlsInput &input, const QString &capability) {
    if (!input.bridgePresent)
        return kNoBridge;
    if (!input.bridgeControl)
        return kOldBridge;
    const QJsonObject audio = audioOf(input);
    if (audio.value(QStringLiteral("available")) != QJsonValue(true) ||
        !capabilitiesOf(audio).contains(capability))
        return kCannot;
    return QString();
}

ControlItem item(const QString &id, const QString &label, const QString &icon, const QString &reason) {
    ControlItem made;
    made.id = id;
    made.label = label;
    made.icon = icon;
    made.enabled = reason.isEmpty();
    made.reason = reason;
    return made;
}

bool playing(const QJsonObject &session) {
    return session.value(QStringLiteral("state")).toString() == QLatin1String("playing");
}

bool muted(const ControlsInput &input) {
    return audioOf(input).value(QStringLiteral("muted")).toBool();
}

QList<QJsonObject> installedApps(const ControlsInput &input) {
    QList<QJsonObject> apps;
    for (const QJsonValue &value : input.snapshot.value(QStringLiteral("apps")).toArray()) {
        const QJsonObject app = value.toObject();
        if (app.value(QStringLiteral("installed")) == QJsonValue(true) &&
            !app.value(QStringLiteral("id")).toString().isEmpty())
            apps.append(app);
    }
    return apps;
}

} // namespace

QList<ControlRow> buildControls(const ControlsInput &input) {
    QList<ControlRow> rows;
    const QJsonObject session = playbackSession(input.snapshot);
    const bool isPlaying = playing(session);
    ControlRow playback{QStringLiteral("playback"), QStringLiteral("Playback"), {}};
    const QString playPauseReason =
        playbackReason(input, session, {isPlaying ? QStringLiteral("pause") : QStringLiteral("play")});
    playback.items.append(
        item(QStringLiteral("playpause"), isPlaying ? QStringLiteral("Pause") : QStringLiteral("Play"),
             isPlaying ? QStringLiteral("media-playback-pause") : QStringLiteral("media-playback-start"),
             playPauseReason));
    const QString stopReason = playbackReason(input, session, {QStringLiteral("stop")});
    playback.items.append(item(QStringLiteral("stop"), QStringLiteral("Stop"),
                               QStringLiteral("media-playback-stop"), stopReason));
    const QString seekReason = playbackReason(input, session, {QStringLiteral("seek")});
    playback.items.append(item(QStringLiteral("back"), QStringLiteral("Back 30 s"),
                               QStringLiteral("media-seek-backward"), seekReason));
    playback.items.append(item(QStringLiteral("forward"), QStringLiteral("Forward 30 s"),
                               QStringLiteral("media-seek-forward"), seekReason));
    rows.append(playback);

    const bool isMuted = muted(input);
    ControlRow volume{QStringLiteral("volume"), QStringLiteral("Volume"), {}};
    const QString setVolumeReason = volumeReason(input, QStringLiteral("set_volume"));
    volume.items.append(item(QStringLiteral("volume_down"), QStringLiteral("Quieter"),
                             QStringLiteral("audio-volume-low"), setVolumeReason));
    const QString muteReason =
        volumeReason(input, isMuted ? QStringLiteral("unmute") : QStringLiteral("mute"));
    volume.items.append(item(QStringLiteral("mute"),
                             isMuted ? QStringLiteral("Unmute") : QStringLiteral("Mute"),
                             QStringLiteral("audio-volume-muted"), muteReason));
    volume.items.append(item(QStringLiteral("volume_up"), QStringLiteral("Louder"),
                             QStringLiteral("audio-volume-high"), setVolumeReason));
    rows.append(volume);

    ControlRow apps{QStringLiteral("apps"), QStringLiteral("Applications"), {}};
    const QString appReason = !input.bridgePresent   ? kNoBridge
                              : !input.bridgeControl ? kOldBridge
                                                     : QString();
    const QString active = input.snapshot.value(QStringLiteral("active_app")).toString();
    for (const QJsonObject &app : installedApps(input)) {
        const QString id = app.value(QStringLiteral("id")).toString();
        const QString name = app.value(QStringLiteral("name")).toString();
        ControlItem made = item(QStringLiteral("app:") + id, name.isEmpty() ? id : name.left(64),
                                QStringLiteral("applications-multimedia"), appReason);
        made.active = id == active;
        apps.items.append(made);
    }
    if (!apps.items.isEmpty())
        rows.append(apps);

    ControlRow cameras{QStringLiteral("cameras"), QStringLiteral("Cameras"), {}};
    const QString cameraReason = !input.bridgePresent    ? kNoBridge
                                 : !input.bridgeRequests ? kNoRequests
                                                         : QString();
    for (const QString &entity : input.cameras)
        cameras.items.append(item(QStringLiteral("camera:") + entity,
                                  entity.mid(7).replace(QLatin1Char('_'), QLatin1Char(' ')),
                                  QStringLiteral("camera-web"), cameraReason));
    if (cameras.items.isEmpty())
        cameras.items.append(item(QStringLiteral("cameras_none"), QStringLiteral("Cameras"),
                                  QStringLiteral("camera-web"), kNoCameras));
    rows.append(cameras);

    rows.append({QStringLiteral("ambient"),
                 QStringLiteral("Screensaver"),
                 {item(QStringLiteral("ambient"), QStringLiteral("Start the screensaver"),
                       QStringLiteral("preferences-desktop-screensaver"),
                       input.ambientPresent ? QString() : kNoAmbient)}});
    return rows;
}

QString nowPlayingText(const ControlsInput &input) {
    const QJsonObject now = input.snapshot.value(QStringLiteral("now_playing")).toObject();
    const QString title = now.value(QStringLiteral("title")).toString().left(200);
    if (title.isEmpty())
        return QString();
    QString app = now.value(QStringLiteral("app")).toString();
    for (const QJsonObject &entry : installedApps(input)) {
        if (entry.value(QStringLiteral("id")).toString() == app &&
            !entry.value(QStringLiteral("name")).toString().isEmpty())
            app = entry.value(QStringLiteral("name")).toString().left(64);
    }
    const QString state = now.value(QStringLiteral("state")).toString().left(16);
    QString text = app.isEmpty() ? title : app + QStringLiteral(": ") + title;
    if (!state.isEmpty())
        text += QStringLiteral(" (") + state + QLatin1Char(')');
    return text;
}

ControlAction actionFor(const ControlsInput &input, const QString &itemId) {
    ControlAction action;
    const QList<ControlRow> rows = buildControls(input);
    const ControlItem *found = nullptr;
    for (const ControlRow &row : rows) {
        for (const ControlItem &candidate : row.items) {
            if (candidate.id == itemId)
                found = &candidate;
        }
        if (found)
            break;
    }
    if (!found || !found->enabled)
        return action;

    const QJsonObject session = playbackSession(input.snapshot);
    if (itemId == QLatin1String("playpause") || itemId == QLatin1String("stop") ||
        itemId == QLatin1String("back") || itemId == QLatin1String("forward")) {
        const int direction = itemId == QLatin1String("back") ? -1 : 1;
        if (isMpris(session)) {
            action.kind = ControlAction::Mpris;
            action.busName = session.value(QStringLiteral("bus_name")).toString();
            action.method = itemId == QLatin1String("playpause") ? QStringLiteral("PlayPause")
                            : itemId == QLatin1String("stop")    ? QStringLiteral("Stop")
                                                                 : QStringLiteral("Seek");
            if (action.method == QLatin1String("Seek"))
                action.seekOffsetUs = direction * qint64(kSeekSeconds) * 1000000;
            return action;
        }
        action.kind = ControlAction::BridgeControl;
        const QString app = session.value(QStringLiteral("app")).toString();
        if (itemId == QLatin1String("playpause")) {
            action.command = {{QStringLiteral("command"),
                               playing(session) ? QStringLiteral("pause") : QStringLiteral("play")},
                              {QStringLiteral("app"), app}};
        } else if (itemId == QLatin1String("stop")) {
            action.command = {{QStringLiteral("command"), QStringLiteral("stop")},
                              {QStringLiteral("app"), app}};
        } else {
            const double position = session.value(QStringLiteral("media"))
                                        .toObject()
                                        .value(QStringLiteral("position"))
                                        .toDouble();
            action.command = {
                {QStringLiteral("command"), QStringLiteral("seek")},
                {QStringLiteral("app"), app},
                {QStringLiteral("position"), std::max(0.0, position + direction * kSeekSeconds)}};
        }
        return action;
    }
    action.kind = ControlAction::BridgeControl;
    if (itemId == QLatin1String("volume_down") || itemId == QLatin1String("volume_up")) {
        const double volume = audioOf(input).value(QStringLiteral("volume")).toDouble();
        const double step = itemId == QLatin1String("volume_up") ? kVolumeStep : -kVolumeStep;
        const double level = std::clamp(std::round((volume + step) * 100) / 100, 0.0, 1.0);
        action.command = {{QStringLiteral("command"), QStringLiteral("set_volume")},
                          {QStringLiteral("volume_level"), level}};
    } else if (itemId == QLatin1String("mute")) {
        action.command = {
            {QStringLiteral("command"), muted(input) ? QStringLiteral("unmute") : QStringLiteral("mute")}};
    } else if (itemId.startsWith(QLatin1String("app:"))) {
        action.command = {{QStringLiteral("command"), QStringLiteral("focus")},
                          {QStringLiteral("app"), itemId.mid(4)}};
        action.closesPanel = true;
    } else if (itemId.startsWith(QLatin1String("camera:"))) {
        action.kind = ControlAction::OpenCamera;
        action.entity = itemId.mid(7);
        action.closesPanel = true;
    } else {
        action.kind = ControlAction::AmbientStart;
        action.closesPanel = true;
    }
    return action;
}

Focus moveFocus(const QList<ControlRow> &rows, Focus focus, int key) {
    if (rows.isEmpty())
        return {};
    switch (key) {
    case Qt::Key_Up:
        focus.row = std::max(0, focus.row - 1);
        break;
    case Qt::Key_Down:
        focus.row = std::min(static_cast<int>(rows.size()) - 1, focus.row + 1);
        break;
    case Qt::Key_Left:
        focus.column = std::max(0, focus.column - 1);
        break;
    case Qt::Key_Right:
        ++focus.column;
        break;
    default:
        break;
    }
    focus.row = std::clamp(focus.row, 0, static_cast<int>(rows.size()) - 1);
    focus.column = std::clamp(focus.column, 0, static_cast<int>(rows.at(focus.row).items.size()) - 1);
    return focus;
}

} // namespace glance
