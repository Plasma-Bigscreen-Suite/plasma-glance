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
    // older bridge is asked for what it knows. `done` gets nothing when the bridge is absent, failed
    // or did not answer in time; a Begin that was not answered is never repeated.
    void take(const QString &reason, std::function<void(std::optional<Hold>)> done);
    // Guard with owner "glance": the players are recorded, nothing is paused.
    void guard(const QString &reason, std::function<void(std::optional<Hold>)> done);
    // End(id), once. `done` (which may be empty) is called when the bridge answered, failed or did
    // not answer in time.
    void end(const QString &id, std::function<void()> done);
    // Ends every interruption List shows with owner "glance" that is not in `held`.
    void reconcile(const QSet<QString> &held);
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
    // reconcile() with the ids held.
    void reconcileNeeded();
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
    // Begin or Guard. `done` gets the reply, or an error once `timeoutMs` passed; an answer that
    // comes after that is looked up with List.
    void begin(int timeoutMs, const char *method, const QVariantList &arguments,
               std::function<void(const QDBusMessage &reply)> done);
    // The hold a Begin or Guard without options began, or nothing.
    std::optional<Hold> plainHold(const QDBusMessage &reply);
    // The Begin or Guard failed. What it may have begun all the same is looked up.
    std::nullopt_t failed(const QDBusMessage &reply);
    // Asks for a reconcile() as soon as every Begin and Guard has given its id to its caller.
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
    // The ids whose End is on its way.
    QSet<QString> m_ending;
};

} // namespace glance
