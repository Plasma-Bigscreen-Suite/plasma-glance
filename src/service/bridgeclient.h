// What Glance asks of the bridge (contracts, sections 5 and 6): media interruptions, requests only
// Home Assistant can resolve, the read-only status and the local command interface used by the TV
// controls. Every call is asynchronous with a short timeout and never starts the bridge; a missing
// bridge or interface is an ordinary answer, never a hang.
#pragma once

#include "protocol.h"

#include <QDBusConnection>
#include <QJsonObject>
#include <QObject>
#include <QSet>
#include <QString>

#include <functional>
#include <optional>

class QDBusServiceWatcher;

namespace glance {

inline constexpr auto kBridgeService = "org.bigscreen.Bridge";
inline constexpr auto kBridgePath = "/org/bigscreen/Bridge";
// The bridge answers a Begin that asks for the sound output within 3 s, a plain Begin or a Guard
// within 1 s (contracts, section 5).
inline constexpr int kTakeTimeoutMs = 4500;
inline constexpr int kEndTimeoutMs = 5000;
// How long an answer that did not come in time is still waited for before List is asked what the
// bridge began.
inline constexpr int kLateReplyMs = 30000;

// The bridge's interfaces, read by introspection whenever the bridge (re)appears.
struct BridgeFeatures {
    bool interruptions = false;
    bool requests = false;
    bool control = false;
    bool status = false;

    bool operator==(const BridgeFeatures &) const = default;
};

// An interruption the bridge holds for Glance.
struct Hold {
    QString id;
    // The bridge knew the options, so `output` is what it saw.
    bool options = false;
    // Whether the players let go of the television's sound output.
    enum Output { Free, Busy, Unknown } output = Unknown;
};

// The interfaces named in an introspection document of the bridge's object.
BridgeFeatures featuresFromIntrospection(const QString &xml);

class BridgeClient : public QObject {
    Q_OBJECT

public:
    explicit BridgeClient(const QDBusConnection &bus, int timeoutMs = 1500,
                          int takeTimeoutMs = kTakeTimeoutMs, QObject *parent = nullptr);

    // Begin with owner "glance", asking that what plays pauses and lets go of the sound output; an
    // older bridge is asked for what it knows, if the takeover is still `wanted` by then. `done` gets
    // nothing when the bridge is absent, failed or did not answer in time; a Begin that was not
    // answered is never repeated. Returns the number of the call, for awaits() and forget().
    quint64 take(
        const QString &reason, std::function<void(std::optional<Hold>)> done,
        std::function<bool()> wanted = [] { return true; });
    // Guard with owner "glance": the players are recorded, nothing is paused.
    quint64 guard(const QString &reason, std::function<void(std::optional<Hold>)> done);
    // Whether the call was not answered in time, or in a way that does not say whether something
    // began; an answer may still come, with answeredLate(). Until then reconcileNeeded() is not
    // emitted: List would show its interruption as one that nobody holds.
    bool awaits(quint64 call) const { return m_late.contains(call); }
    // Whether the bridge refused the call, so nothing began: it is at its limit (Busy), or does not
    // know the method or its options. Not when the call was not sent, or no bridge was there. For the
    // call whose `done` is running.
    bool refused(quint64 call) const { return call == m_refused; }
    // What made the call is over: what the bridge began for it is looked up now. An answer that
    // arrives all the same is still announced with answeredLate().
    void forget(quint64 call);
    // End(id). An id is sent once for as long as the same bridge runs, also when that failed. `done`
    // (which may be empty) is called when the bridge answered, failed or did not answer in time.
    void end(const QString &id, std::function<void()> done);
    // Ends every interruption List shows with owner "glance" that is not in `held` and was not ended
    // before.
    void reconcile(const QSet<QString> &held);
    // Not now: an overlay without an interruption of its own is shown, and ending an older one would
    // let what it paused go on. Also after List failed (contracts, section 5): asked for again only
    // by retryReconcile(), never because something begins or an End completes.
    void postponeReconcile() { m_postponed = present(); }
    // What was shown ended: asks for what was postponed, unless a Begin or Guard is on its way.
    void retryReconcile();
    // Requests.Glance with {"request_id","command","arguments"}. `done` gets nothing when the bridge
    // delivered it, else the error to reply with.
    void forward(const QJsonObject &request, std::function<void(std::optional<Error>)> done);
    // Status.Status(): the bridge's state snapshot, or nothing.
    void status(std::function<void(std::optional<QJsonObject> snapshot)> done);
    // Control.Execute with a command (without id). `done` gets nothing on success, else the error.
    void control(const QJsonObject &command, std::function<void(std::optional<Error>)> done);

    // Whether a D-Bus sender is the bridge, so its requests come from an automation.
    bool isBridge(const QString &sender) const;
    bool present() const { return !m_owner.isEmpty(); }
    BridgeFeatures features() const { return m_features; }
    int timeoutMs() const { return m_timeoutMs; }

Q_SIGNALS:
    void presentChanged(bool present);
    // The bridge left the bus or another took its place: what it held for Glance is forgotten.
    void ownerLost();
    // The bridge may hold an interruption whose id is not known here (also when it is first seen):
    // reconcile() with the ids held, or postponeReconcile().
    void reconcileNeeded();
    // A call whose `done` got nothing for want of time was answered: what it began.
    void answeredLate(quint64 call, const Hold &hold);
    void featuresChanged();
    // The bridge's Status interface announced a change.
    void statusChanged();

private:
    void setOwner(const QString &owner);
    void introspect();
    void call(const char *interface, const char *method, const QVariantList &arguments,
              std::function<void(const QDBusMessage &reply)> done);
    void callFor(int timeoutMs, const char *interface, const char *method, const QVariantList &arguments,
                 std::function<void(const QDBusMessage &reply)> done);
    // Begin or Guard, for call number `call`. `done` gets the reply, or an error once `timeoutMs`
    // passed; an answer that comes after that is announced with answeredLate().
    void begin(quint64 call, int timeoutMs, const char *method, const QVariantList &arguments,
               std::function<void(const QDBusMessage &reply)> done);
    // The hold a Begin or Guard began, or nothing: it failed. What it may have begun all the same is
    // looked up once the call is forgotten.
    std::optional<Hold> holdOf(quint64 call, const QDBusMessage &reply, bool withOptions);
    // Asks for a reconcile() as soon as no Begin or Guard is waited for.
    void settle();

    QDBusConnection m_bus;
    int m_timeoutMs;
    int m_takeTimeoutMs;
    QString m_owner;
    // A bridge was on the bus since Glance started.
    bool m_seen = false;
    BridgeFeatures m_features;
    QDBusServiceWatcher *m_watcher = nullptr;
    // Begin and Guard calls: made so far, and those whose caller still waits.
    quint64 m_begun = 0;
    int m_waiting = 0;
    // The bridge may hold something for Glance that nobody here knows.
    bool m_unsettled = false;
    // The same, but it is looked up only after what is shown ended.
    bool m_postponed = false;
    // The last call number given out, and the calls awaits() is true for.
    quint64 m_calls = 0;
    QSet<quint64> m_late;
    // The last call the bridge refused.
    quint64 m_refused = 0;
    // The ids sent to End since this bridge took its name.
    QSet<QString> m_ended;
};

} // namespace glance
