#include "engine.h"

#include <QJsonValue>

#include <algorithm>

namespace glance {

namespace {

QJsonValue orNull(const QString &text) {
    return text.isEmpty() ? QJsonValue(QJsonValue::Null) : QJsonValue(text);
}

// The shorter of two times left, where -1 is no end.
qint64 sooner(qint64 a, qint64 b) {
    if (a < 0 || b < 0)
        return qMax(a, b);
    return qMin(a, b);
}

qint64 untilDeadline(const Overlay &overlay, qint64 now) {
    return overlay.deadline < 0 ? -1 : qMax<qint64>(0, overlay.deadline - now);
}

} // namespace

bool refusedWhileLocked(const Content &content) {
    // A notification is refused when it carries text; the parser requires a title, so in practice
    // every one does. Sensors always show labels and values.
    if (content.type == QLatin1String("notification"))
        return !content.title.isEmpty() || !content.message.isEmpty();
    return true;
}

Engine::Engine(Clock clock, QString idPrefix) : m_clock(std::move(clock)), m_idPrefix(std::move(idPrefix)) {}

Outcome Engine::fail(ErrorCode code, const QString &message) const {
    return Outcome{Error{code, message}, {}};
}

Outcome Engine::ok(const QJsonObject &result) const {
    return Outcome{std::nullopt, result};
}

void Engine::pause(Overlay &overlay) const {
    if (overlay.runningSince < 0)
        return;
    if (overlay.remainingMs >= 0)
        overlay.remainingMs = qMax<qint64>(0, overlay.remainingMs - (m_clock() - overlay.runningSince));
    overlay.runningSince = -1;
}

void Engine::resume(Overlay &overlay) const {
    if (overlay.runningSince < 0)
        overlay.runningSince = m_clock();
}

void Engine::activate(Overlay overlay) {
    // The time only runs while the overlay is shown as it was asked for; an expanded one waits.
    if (overlay.expanded())
        pause(overlay);
    else
        resume(overlay);
    overlay.suspended = false;
    m_active = overlay;
}

void Engine::promoteNext() {
    m_active.reset();
    dropOverdue();
    if (!m_queue.isEmpty())
        activate(m_queue.takeFirst());
}

bool Engine::dropOverdue() {
    return m_queue.removeIf([now = m_clock()](const Overlay &overlay) { return overlay.overdue(now); }) > 0;
}

void Engine::restart(Overlay &overlay) const {
    const int expires = overlay.spec.content.card.expires;
    overlay.remainingMs = overlay.spec.duration > 0 ? overlay.spec.duration * 1000LL : -1;
    overlay.runningSince = -1;
    overlay.deadline = expires > 0 ? m_clock() + expires * 1000LL : -1;
}

void Engine::enqueue(Overlay overlay) {
    overlay.suspended = false;
    // Behind the suspended ones; highest priority first, first-in first-out within a priority.
    qsizetype index = m_queue.size();
    while (index > 0 && !m_queue.at(index - 1).suspended)
        --index;
    while (index < m_queue.size() && m_queue.at(index).spec.priority >= overlay.spec.priority)
        ++index;
    m_queue.insert(index, overlay);
}

bool Engine::preempts(const ShowSpec &spec) const {
    if (spec.priority <= m_active->spec.priority)
        return false;
    if (m_active->presentation != Presentation::Fullscreen)
        return !(m_active->focused() && m_active->person);
    if (m_active->person && spec.presentation != Presentation::Fullscreen)
        return false;
    const auto suspended = std::count_if(m_queue.cbegin(), m_queue.cend(),
                                         [](const Overlay &overlay) { return overlay.suspended; });
    return suspended < kMaxSuspended;
}

void Engine::replace(Overlay &overlay, const ShowSpec &spec, Origin origin) const {
    // New content for an overlay a person expanded (a camera whose signed URLs were refreshed) stays
    // expanded, unless the new content may not be.
    const bool keepExpanded = overlay.expanded() && spec.expandable;
    overlay.spec = spec;
    ++overlay.revision;
    if (!keepExpanded) {
        overlay.presentation = spec.presentation;
        overlay.person = origin == Origin::Person;
    }
    restart(overlay);
}

Outcome Engine::show(const ShowSpec &spec, Origin origin) {
    if (m_locked && refusedWhileLocked(spec.content))
        return fail(ErrorCode::Locked, QStringLiteral("the session is locked"));

    // An experience that is already shown or waiting is not opened a second time: a remote button
    // pressed twice opens one menu, not two. A show with a key replaces in place instead (below).
    if (!spec.content.experience.isEmpty() && spec.key.isEmpty()) {
        if (m_active && m_active->spec.content == spec.content) {
            if (origin == Origin::Person)
                m_active->person = true;
            return ok({{QStringLiteral("overlay_id"), m_active->id}});
        }
        for (const Overlay &queued : std::as_const(m_queue)) {
            if (queued.spec.content == spec.content)
                return ok({{QStringLiteral("overlay_id"), queued.id}});
        }
    }

    if (!spec.key.isEmpty()) {
        if (m_active && m_active->key() == spec.key) {
            Overlay replaced = *m_active;
            replace(replaced, spec, origin);
            activate(replaced);
            return ok({{QStringLiteral("overlay_id"), replaced.id}});
        }
        for (qsizetype i = 0; i < m_queue.size(); ++i) {
            if (m_queue.at(i).key() != spec.key)
                continue;
            replace(m_queue[i], spec, origin);
            const Overlay replaced = m_queue.at(i);
            // Only what is fullscreen waits in the stack; anything else queues like a new one.
            if (replaced.suspended && replaced.presentation != Presentation::Fullscreen) {
                m_queue.removeAt(i);
                enqueue(replaced);
            }
            return ok({{QStringLiteral("overlay_id"), replaced.id}});
        }
    }

    Overlay overlay;
    overlay.spec = spec;
    overlay.presentation = spec.presentation;
    overlay.person = origin == Origin::Person;
    restart(overlay);

    if (!m_active) {
        overlay.id = QStringLiteral("%1-%2").arg(m_idPrefix).arg(++m_counter);
        activate(overlay);
        return ok({{QStringLiteral("overlay_id"), overlay.id}});
    }
    if (preempts(spec)) {
        overlay.id = QStringLiteral("%1-%2").arg(m_idPrefix).arg(++m_counter);
        Overlay preempted = *m_active;
        pause(preempted);
        preempted.suspended = preempted.presentation == Presentation::Fullscreen;
        // Back to the head of the queue with its remaining time. It was accepted before, so it
        // may take the queue past its limit.
        m_queue.prepend(preempted);
        activate(overlay);
        return ok({{QStringLiteral("overlay_id"), overlay.id}});
    }
    if (m_queue.size() >= kMaxQueued)
        return fail(ErrorCode::Busy, QStringLiteral("%1 overlays are already waiting").arg(kMaxQueued));
    overlay.id = QStringLiteral("%1-%2").arg(m_idPrefix).arg(++m_counter);
    enqueue(overlay);
    return ok({{QStringLiteral("overlay_id"), overlay.id}});
}

Overlay *Engine::findVisibleOrFail(const QString &overlayId, Outcome *failure) {
    if (!m_active) {
        *failure = fail(ErrorCode::NotFound, QStringLiteral("nothing is shown"));
        return nullptr;
    }
    if (!overlayId.isEmpty() && overlayId != m_active->id) {
        for (const Overlay &queued : std::as_const(m_queue)) {
            if (queued.id == overlayId) {
                *failure = fail(ErrorCode::NotFound, QStringLiteral("the overlay is waiting, not shown"));
                return nullptr;
            }
        }
        *failure = fail(ErrorCode::NotFound, QStringLiteral("no such overlay"));
        return nullptr;
    }
    return &*m_active;
}

Outcome Engine::expand(const QString &overlayId, Origin origin) {
    Outcome failure;
    Overlay *overlay = findVisibleOrFail(overlayId, &failure);
    if (!overlay)
        return failure;
    if (overlay->presentation == Presentation::Fullscreen)
        return ok();
    if (!overlay->spec.expandable)
        return fail(ErrorCode::InvalidRequest, QStringLiteral("the overlay is not expandable"));
    pause(*overlay);
    overlay->presentation = Presentation::Fullscreen;
    if (origin == Origin::Person)
        overlay->person = true;
    return ok();
}

Outcome Engine::minimize(const QString &overlayId) {
    Outcome failure;
    Overlay *overlay = findVisibleOrFail(overlayId, &failure);
    if (!overlay)
        return failure;
    if (overlay->expanded()) {
        overlay->presentation = overlay->spec.presentation;
        resume(*overlay);
        return ok();
    }
    if (overlay->focused()) {
        // Opened directly as interactive or fullscreen: there is nothing smaller to go back to.
        promoteNext();
    }
    return ok();
}

Outcome Engine::back(const QString &shown) {
    const auto it = std::find_if(m_queue.cbegin(), m_queue.cend(),
                                 [&shown](const Overlay &overlay) { return overlay.id == shown; });
    if (it == m_queue.cend())
        return minimize(QString());
    Overlay overlay = *it;
    m_queue.erase(it);
    if (overlay.expanded()) {
        overlay.presentation = overlay.spec.presentation;
        enqueue(overlay);
    }
    return ok();
}

Outcome Engine::dismiss(const QString &overlayId, bool all) {
    if (all) {
        m_queue.clear();
        m_active.reset();
        return ok();
    }
    if (m_active && (overlayId.isEmpty() || overlayId == m_active->id)) {
        promoteNext();
        return ok();
    }
    for (qsizetype i = 0; i < m_queue.size(); ++i) {
        if (!overlayId.isEmpty() && m_queue.at(i).id == overlayId) {
            m_queue.removeAt(i);
            return ok();
        }
    }
    return fail(ErrorCode::NotFound,
                overlayId.isEmpty() ? QStringLiteral("nothing is shown") : QStringLiteral("no such overlay"));
}

Outcome Engine::toggle(Origin origin) {
    if (!m_active)
        return fail(ErrorCode::NotFound, QStringLiteral("nothing is shown"));
    if (m_active->focused())
        return minimize(QString());
    return expand(QString(), origin);
}

QString Engine::idOfKey(const QString &key) const {
    if (key.isEmpty())
        return {};
    if (m_active && m_active->spec.key == key)
        return m_active->id;
    for (const Overlay &queued : m_queue) {
        if (queued.spec.key == key)
            return queued.id;
    }
    return {};
}

const Overlay *Engine::find(const QString &id) const {
    if (m_active && m_active->id == id)
        return &*m_active;
    const auto queued = std::find_if(m_queue.cbegin(), m_queue.cend(),
                                     [&id](const Overlay &overlay) { return overlay.id == id; });
    return queued == m_queue.cend() ? nullptr : &*queued;
}

bool Engine::expire() {
    const bool dropped = dropOverdue();
    if (msUntilExpiry() != 0)
        return dropped;
    promoteNext();
    return true;
}

qint64 Engine::msUntilExpiry() const {
    if (!m_active)
        return -1;
    const qint64 now = m_clock();
    qint64 left = -1;
    if (m_active->remainingMs >= 0 && m_active->runningSince >= 0)
        left = qMax<qint64>(0, m_active->remainingMs - (now - m_active->runningSince));
    return sooner(left, untilDeadline(*m_active, now));
}

qint64 Engine::msUntilNextExpiry() const {
    qint64 left = msUntilExpiry();
    for (const Overlay &queued : m_queue)
        left = sooner(left, untilDeadline(queued, m_clock()));
    return left;
}

bool Engine::hasDeadline() const {
    return (m_active && m_active->deadline >= 0) ||
           std::any_of(m_queue.begin(), m_queue.end(),
                       [](const Overlay &queued) { return queued.deadline >= 0; });
}

qint64 Engine::msLeft() const {
    if (m_active && m_active->runningSince < 0)
        return sooner(m_active->remainingMs, untilDeadline(*m_active, m_clock()));
    return msUntilExpiry();
}

void Engine::setCounting(bool counting) {
    if (!m_active)
        return;
    if (counting && !m_active->expanded())
        resume(*m_active);
    else
        pause(*m_active);
}

bool Engine::setLocked(bool locked) {
    m_locked = locked;
    if (!locked || (!m_active && m_queue.isEmpty()))
        return false;
    m_queue.clear();
    m_active.reset();
    return true;
}

QString Engine::stateName() const {
    return m_active ? presentationName(m_active->presentation) : QStringLiteral("idle");
}

QJsonObject Engine::stateJson() const {
    QJsonValue active(QJsonValue::Null);
    QJsonValue experience(QJsonValue::Null);
    if (m_active) {
        const ShowSpec &spec = m_active->spec;
        const qint64 left = msUntilExpiry();
        active = QJsonObject{
            {QStringLiteral("overlay_id"), m_active->id},
            {QStringLiteral("key"), orNull(spec.key)},
            {QStringLiteral("content_type"), spec.content.type},
            {QStringLiteral("presentation"), presentationName(m_active->presentation)},
            {QStringLiteral("title"), orNull(spec.content.title)},
            {QStringLiteral("priority"), spec.priority},
            {QStringLiteral("expandable"), spec.expandable},
            // The camera entity of a single camera, so a client can tell which one is showing.
            {QStringLiteral("camera"),
             spec.content.type == QLatin1String("camera") && !spec.content.cameras.isEmpty()
                 ? orNull(spec.content.cameras.first().entity)
                 : QJsonValue(QJsonValue::Null)},
            {QStringLiteral("expires_at"),
             left < 0 ? QJsonValue(QJsonValue::Null) : QJsonValue((m_clock() + left) / 1000)},
        };
        if (m_active->presentation == Presentation::Fullscreen && !spec.content.experience.isEmpty())
            experience = spec.content.experience;
    }
    return {
        {QStringLiteral("state"), stateName()},
        {QStringLiteral("active"), active},
        {QStringLiteral("queued"), m_queue.size()},
        {QStringLiteral("experience"), experience},
    };
}

} // namespace glance
