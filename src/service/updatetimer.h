// The nightly update (plasma-glance-update.timer) as the settings window sees it: whether it is on,
// turning it on or off, running the update now, and what the updater did last (update-state.json in
// the data directory). Talks to the user's systemd over D-Bus (org.freedesktop.systemd1 on the
// session bus); nothing is spawned. Every call is asynchronous.
#pragma once

#include "update.h"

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

    // `dataDir`: where the updater keeps its record; `installed`: the running version.
    explicit UpdateTimer(const QDBusConnection &bus, int timeoutMs = 5000, const QString &dataDir = QString(),
                         const QString &installed = QString(), QObject *parent = nullptr);

    State state() const { return m_state; }
    // Reads the timer's state again.
    void refresh();
    // Enables and starts, or stops and disables, the timer. `done` gets whether systemd agreed.
    void setEnabled(bool enabled, std::function<void(bool ok)> done);
    // Starts plasma-glance-update.service once. `done` gets whether systemd agreed.
    void updateNow(std::function<void(bool ok)> done);
    // Starts plasma-glance-update.service if the timer is on (asked again, not remembered): for the
    // moments a waiting release may be switched to. `why` goes to the log.
    void startIfOn(const QString &why);

    QString installed() const { return m_installed; }
    // What the updater did last, read now.
    UpdateRecord record() const;
    // The staged release still waiting to be switched to; empty when none.
    QString waiting() const;

Q_SIGNALS:
    void stateChanged();

private:
    // Calls a method of systemd's manager; `done` gets whether it answered without an error.
    void call(const QString &method, const QVariantList &arguments, std::function<void(bool ok)> done);
    void setState(State state);
    // Asks systemd for the timer's state; `done` gets it.
    void readState(std::function<void(State)> done);

    QDBusConnection m_bus;
    int m_timeoutMs;
    QString m_dataDir;
    QString m_installed;
    State m_state = State::Unknown;
};

} // namespace glance
