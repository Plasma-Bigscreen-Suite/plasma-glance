// The overlay queue and the presentation state machine (contracts, section 2). Pure: time comes from
// an injected clock, and nothing here maps a window or talks to D-Bus.
#pragma once

#include "request.h"

#include <QJsonObject>
#include <QList>
#include <QString>

#include <functional>
#include <optional>

namespace glance {

inline constexpr int kMaxQueued = 8;
// Fullscreen overlays that wait, one below the other, for the one that interrupted them.
inline constexpr int kMaxSuspended = 4;

// Milliseconds since the Unix epoch.
using Clock = std::function<qint64()>;

// Who asked: a person (remote, voice, command line) or an automation (Home Assistant through the
// bridge). A focused overlay a person opened or expanded is preempted only while it is fullscreen,
// and only by another fullscreen overlay.
enum class Origin { Person, Automation };

struct Overlay {
    QString id;
    ShowSpec spec;
    // The presentation it is shown in now; differs from spec.presentation while expanded.
    Presentation presentation = Presentation::Passive;
    // A person opened or expanded it.
    bool person = false;
    // Bumped every time a show with its key replaced the content.
    int revision = 0;
    // Time left before it is dismissed; -1: until dismissed. Counts down only while `running`.
    qint64 remainingMs = -1;
    // Clock time at which `remainingMs` was last measured while running; -1 while paused.
    qint64 runningSince = -1;
    // Clock time at which it is dismissed whatever its state, also expanded or waiting: the
    // references of a card are good until then. -1: none.
    qint64 deadline = -1;
    // Fullscreen when another overlay took the screen: it comes back right after that one, before
    // everything else that waits.
    bool suspended = false;

    bool focused() const { return presentation != Presentation::Passive; }
    bool overdue(qint64 now) const { return deadline >= 0 && now >= deadline; }
    bool expanded() const { return presentation != spec.presentation; }
    // What a show replaces it by: its own key, else glance.<id> (a refresh of its camera URLs).
    QString key() const { return spec.key.isEmpty() ? QStringLiteral("glance.") + id : spec.key; }
};

struct Outcome {
    std::optional<Error> error;
    QJsonObject result;
};

// Content the contract refuses while the session is locked (section 9): everything that shows a
// picture, a stream, controls, or text. Every overlay type in version 1 falls in one of those.
bool refusedWhileLocked(const Content &content);

class Engine {
public:
    Engine(Clock clock, QString idPrefix);

    Outcome show(const ShowSpec &spec, Origin origin);
    Outcome expand(const QString &overlayId, Origin origin);
    Outcome minimize(const QString &overlayId);
    Outcome dismiss(const QString &overlayId, bool all);
    Outcome toggle(Origin origin);
    // Back on the remote, pressed on overlay `shown`: one step back, the same as minimize. When that
    // one is interrupted but still on screen, it takes its step back in the queue.
    Outcome back(const QString &shown = QString());

    // Dismisses the visible overlay when its time ran out, and every waiting one whose deadline
    // passed. True when any was.
    bool expire();
    // Milliseconds until the visible overlay runs out; -1 when it never does.
    qint64 msUntilExpiry() const;
    // The same for whichever overlay goes first, shown or waiting.
    qint64 msUntilNextExpiry() const;
    // Whether any overlay, shown or waiting, has a deadline.
    bool hasDeadline() const;
    // Time the visible overlay has left, also while its countdown is paused; -1: until dismissed
    // (or nothing is visible).
    qint64 msLeft() const;

    // Whether the visible overlay's time runs: not while it waits to get on screen. An expanded one
    // never counts down. A deadline is not held up by either.
    void setCounting(bool counting);

    // Locking dismisses everything; while locked every show is refused. True when that changed
    // what is shown.
    bool setLocked(bool locked);
    bool locked() const { return m_locked; }
    qint64 now() const { return m_clock(); }

    // The id of the overlay shown or waiting whose request had `key`; empty when there is none.
    QString idOfKey(const QString &key) const;

    // The overlay with this id, shown or waiting; null when it is gone.
    const Overlay *find(const QString &id) const;
    const Overlay *active() const { return m_active ? &*m_active : nullptr; }
    const QList<Overlay> &queue() const { return m_queue; }
    // idle, passive, interactive or fullscreen.
    QString stateName() const;
    // The part of get_state this class owns: state, active, queued, experience.
    QJsonObject stateJson() const;

private:
    Outcome fail(ErrorCode code, const QString &message) const;
    Outcome ok(const QJsonObject &result = {}) const;
    void pause(Overlay &overlay) const;
    void resume(Overlay &overlay) const;
    void activate(Overlay overlay);
    // Shows what waits next and still has time.
    void promoteNext();
    bool dropOverdue();
    // Its time starts anew, by what its request asked for.
    void restart(Overlay &overlay) const;
    void enqueue(Overlay overlay);
    // Whether an overlay shown as `spec` takes the screen from the visible one.
    bool preempts(const ShowSpec &spec) const;
    // New content for an overlay shown or waiting.
    void replace(Overlay &overlay, const ShowSpec &spec, Origin origin) const;
    Overlay *findVisibleOrFail(const QString &overlayId, Outcome *failure);

    Clock m_clock;
    QString m_idPrefix;
    int m_counter = 0;
    bool m_locked = false;
    std::optional<Overlay> m_active;
    // The suspended ones first, the last one interrupted at the head.
    QList<Overlay> m_queue;
};

} // namespace glance
