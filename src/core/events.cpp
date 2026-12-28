#include "events.h"

#include <QJsonArray>

namespace glance {

namespace {

QJsonValue orNull(const QString &text) {
    return text.isEmpty() ? QJsonValue(QJsonValue::Null) : QJsonValue(text);
}

const Overlay *find(const QList<Overlay> &overlays, const QString &id) {
    for (const Overlay &overlay : overlays) {
        if (overlay.id == id)
            return &overlay;
    }
    return nullptr;
}

} // namespace

Snapshot snapshotOf(const Engine &engine) {
    Snapshot snapshot;
    if (engine.active())
        snapshot.active = *engine.active();
    snapshot.queue = engine.queue();
    snapshot.at = engine.now();
    return snapshot;
}

QJsonObject overlayEvent(const QString &event, const Overlay &overlay, const QString &reason) {
    const Content &content = overlay.spec.content;
    QJsonArray cameras;
    for (const Camera &camera : content.cameras)
        cameras.append(camera.entity);
    const bool single = content.type == QLatin1String("camera") && !content.cameras.isEmpty();
    return {
        {QStringLiteral("event"), event},
        {QStringLiteral("overlay_id"), overlay.id},
        {QStringLiteral("key"), orNull(overlay.spec.key)},
        {QStringLiteral("content_type"), content.type},
        {QStringLiteral("presentation"), presentationName(overlay.presentation)},
        {QStringLiteral("camera"),
         single ? orNull(content.cameras.first().entity) : QJsonValue(QJsonValue::Null)},
        {QStringLiteral("cameras"), cameras},
        {QStringLiteral("experience"), orNull(content.experience)},
        {QStringLiteral("reason"), orNull(reason)},
    };
}

QList<QJsonObject> overlayEvents(const Snapshot &before, const Snapshot &after, const QString &reason) {
    QList<QJsonObject> events;
    const Overlay *was = before.active ? &*before.active : nullptr;
    const Overlay *now = after.active ? &*after.active : nullptr;
    const auto dismissed = [&](const Overlay &overlay) {
        return overlayEvent(QStringLiteral("dismissed"), overlay,
                            overlay.overdue(after.at) ? reason::timeout : reason);
    };
    const bool same = was && now && was->id == now->id;
    if (was && !same) {
        if (find(after.queue, was->id))
            events.append(overlayEvent(QStringLiteral("hidden"), *was, reason::preempted));
        else
            events.append(dismissed(*was));
    }
    if (same) {
        if (now->revision != was->revision)
            events.append(overlayEvent(QStringLiteral("updated"), *now));
        if (now->presentation != was->presentation)
            events.append(overlayEvent(now->presentation > was->presentation ? QStringLiteral("expanded")
                                                                             : QStringLiteral("minimized"),
                                       *now));
    } else if (now) {
        events.append(overlayEvent(QStringLiteral("shown"), *now));
    }
    for (const Overlay &queued : before.queue) {
        if (!find(after.queue, queued.id) && !(now && now->id == queued.id))
            events.append(dismissed(queued));
    }
    return events;
}

} // namespace glance
