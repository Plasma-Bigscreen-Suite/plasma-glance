// What Glance asks of the bridge (contracts, sections 5 and 6): media interruptions, requests only
// Home Assistant can resolve, the read-only status and the local command interface used by the TV
// controls. Every call is asynchronous with a short timeout and never starts the bridge; a missing
// bridge or interface is an ordinary answer, never a hang.
#pragma once

#include "protocol.h"
#include "transition.h"

#include <QDBusConnection>
#include <QJsonObject>
#include <QObject>

#include <functional>
#include <optional>

class QDBusServiceWatcher;

namespace glance {

inline constexpr auto kBridgeService = "org.bigscreen.Bridge";
inline constexpr auto kBridgePath = "/org/bigscreen/Bridge";

// The bridge's interfaces, read by introspection whenever the bridge (re)appears.
struct BridgeFeatures {
    bool interruptions = false;
    bool requests = false;
    bool control = false;
    bool status = false;

    bool operator==(const BridgeFeatures &) const = default;
};

// The interfaces named in an introspection document of the bridge's object.
BridgeFeatures featuresFromIntrospection(const QString &xml);

class BridgeClient : public QObject {
    Q_OBJECT

public:
    explicit BridgeClient(const QDBusConnection &bus, int timeoutMs = 1500, QObject *parent = nullptr);

    // Begin (Pause) or Guard (Guard) with owner "glance". `done` gets the interruption id, or an
    // empty id when the bridge or the method is absent, failed or did not answer in time.
    void begin(Interruption kind, const QString &reason, std::function<void(const QString &id)> done);
    // End(id), without waiting for an answer.
    void end(const QString &id);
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
    void featuresChanged();
    // The bridge's Status interface announced a change.
    void statusChanged();

private:
    void setOwner(const QString &owner);
    void introspect();
    void call(const char *interface, const char *method, const QVariantList &arguments,
              std::function<void(const QDBusMessage &reply)> done);

    QDBusConnection m_bus;
    int m_timeoutMs;
    QString m_owner;
    BridgeFeatures m_features;
    QDBusServiceWatcher *m_watcher = nullptr;
};

} // namespace glance
