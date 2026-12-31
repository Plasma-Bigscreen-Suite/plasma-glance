// What happened to overlays between two moments, for others to follow (the OverlayEvent signal):
// shown, updated, expanded, minimized, hidden, dismissed, each with why. Pure: the service takes a
// snapshot before a change and compares it with the engine after it.
#pragma once

#include "engine.h"

#include <QJsonObject>
#include <QList>

#include <optional>

namespace glance {

// Why overlays went away (or, for "hidden", left the screen for a while).
namespace reason {
// Its duration ran out, or a card came to its `expires`.
inline const QString timeout = QStringLiteral("timeout");
// A person: Back on the remote, or a command from the remote, voice, the command line or Glance's
// own controls.
inline const QString user = QStringLiteral("user");
// An automation: a command that came through the bridge (Home Assistant).
inline const QString command = QStringLiteral("command");
// The session was locked.
inline const QString locked = QStringLiteral("locked");
// Its camera delivered no picture for kCameraGiveUpMs.
inline const QString error = QStringLiteral("error");
// A higher priority overlay took the screen; this one waits at the head of the queue.
inline const QString preempted = QStringLiteral("preempted");
} // namespace reason

struct Snapshot {
    std::optional<Overlay> active;
    QList<Overlay> queue;
    // When it was taken, by the engine's clock.
    qint64 at = 0;
};

Snapshot snapshotOf(const Engine &engine);

// One event: {"event", "overlay_id", "key", "content_type", "presentation", "camera", "cameras",
// "experience", "reason"}; every field is always there, null when it does not apply.
QJsonObject overlayEvent(const QString &event, const Overlay &overlay, const QString &reason = QString());

// The events from `before` to `after`, in the order they happened: what left the screen, what
// changed on it, what came onto it, then what was removed from the queue. `reason` is why anything
// was dismissed, except what had passed its deadline by then: that went for `timeout`.
QList<QJsonObject> overlayEvents(const Snapshot &before, const Snapshot &after, const QString &reason);

} // namespace glance
