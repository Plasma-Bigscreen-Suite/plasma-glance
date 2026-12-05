// What the TV controls panel reads and does (plan D9): the bridge's Status snapshot, whether
// Ambient is on the bus, the cameras from the settings; MPRIS calls to players, Control.Execute on
// the bridge and Execute on Ambient. Every call is asynchronous with a short timeout and never
// starts anything.
#pragma once

#include "controls.h"
#include "protocol.h"

#include <QDBusConnection>
#include <QObject>
#include <QTimer>

#include <functional>
#include <optional>

class QDBusServiceWatcher;

namespace glance {

class BridgeClient;
class SettingsStore;

inline constexpr auto kAmbientService = "org.bigscreen.Ambient";
inline constexpr auto kAmbientPath = "/org/bigscreen/Ambient";

class ControlsBackend : public QObject {
    Q_OBJECT

public:
    ControlsBackend(const QDBusConnection &bus, BridgeClient *bridge, const SettingsStore *settings,
                    int timeoutMs = 1500, int refreshMs = 10000, QObject *parent = nullptr);

    const ControlsInput &input() const { return m_input; }
    // While a panel is open the status is read at once, on every StatusChanged and every
    // `refreshMs`; while none is, nothing is read.
    void setActive(bool active);
    bool active() const { return m_active; }
    // Runs an Mpris, BridgeControl or AmbientStart action; `done` gets nothing on success, else the
    // error, with a fixed sentence as its message. Other kinds do nothing and succeed.
    void run(const ControlAction &action, std::function<void(std::optional<Error>)> done);

Q_SIGNALS:
    // input() changed.
    void changed();

private:
    void refresh();
    void update();
    void setSnapshot(const QJsonObject &snapshot);
    void call(const QString &service, const QString &path, const QString &interface, const QString &method,
              const QVariantList &arguments, std::function<void(const QDBusMessage &reply)> done);

    QDBusConnection m_bus;
    BridgeClient *m_bridge;
    const SettingsStore *m_settings;
    int m_timeoutMs;
    bool m_active = false;
    bool m_ambient = false;
    QJsonObject m_snapshot;
    ControlsInput m_input;
    QTimer m_refresh;
    QDBusServiceWatcher *m_watcher = nullptr;
};

} // namespace glance
