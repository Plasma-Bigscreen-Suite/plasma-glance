// The nightly update (plasma-glance-update.timer) as the settings window sees it: whether it is on,
// turning it on or off, and running the update now. Talks to the user's systemd over D-Bus
// (org.freedesktop.systemd1 on the session bus); nothing is spawned. Every call is asynchronous.
#pragma once

#include <QDBusConnection>
#include <QObject>

#include <functional>

namespace glance {

inline constexpr auto kUpdateTimerUnit = "plasma-glance-update.timer";
inline constexpr auto kUpdateServiceUnit = "plasma-glance-update.service";

class UpdateTimer : public QObject {
    Q_OBJECT

public:
    enum class State { Unknown, On, Off, Missing };
    Q_ENUM(State)

    explicit UpdateTimer(const QDBusConnection &bus, int timeoutMs = 5000, QObject *parent = nullptr);

    State state() const { return m_state; }
    // Reads the timer's state again.
    void refresh();
    // Enables and starts, or stops and disables, the timer. `done` gets whether systemd agreed.
    void setEnabled(bool enabled, std::function<void(bool ok)> done);
    // Starts plasma-glance-update.service once. `done` gets whether systemd agreed.
    void updateNow(std::function<void(bool ok)> done);

Q_SIGNALS:
    void stateChanged();

private:
    // Calls a method of systemd's manager; `done` gets whether it answered without an error.
    void call(const QString &method, const QVariantList &arguments, std::function<void(bool ok)> done);
    void setState(State state);

    QDBusConnection m_bus;
    int m_timeoutMs;
    State m_state = State::Unknown;
};

} // namespace glance
