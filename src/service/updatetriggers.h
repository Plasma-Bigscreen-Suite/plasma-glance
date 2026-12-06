// The moments, besides the nightly timer and the start of the session, at which a release the
// updater staged but could not switch to is tried again:
//  - the computer wakes from suspend (logind's PrepareForSleep(false) on the system bus): the update
//    service is started, which also looks for a newer release;
//  - Glance becomes idle after having been busy, while a staged release waits: the update service
//    is started, at most once per 10 minutes.
// Each start goes through UpdateTimer::startIfOn, so nothing happens while the timer is off. A
// missing system bus or logind only means there is no wake trigger.
#pragma once

#include "engine.h"

#include <QDBusConnection>
#include <QObject>

#include <optional>

namespace glance {

class UpdateTimer;

inline constexpr qint64 kIdleUpdateIntervalMs = 10 * 60 * 1000;

class UpdateTriggers : public QObject {
    Q_OBJECT

public:
    UpdateTriggers(UpdateTimer &updates, const QDBusConnection &systemBus, Clock clock,
                   QObject *parent = nullptr);

    // Whether the wake trigger is there (a system bus to listen on).
    bool listening() const { return m_listening; }

public Q_SLOTS:
    // Glance's State ("idle", or what it shows).
    void glanceStateChanged(const QString &state);

private Q_SLOTS:
    void prepareForSleep(bool sleeping);

private:
    UpdateTimer &m_updates;
    Clock m_clock;
    bool m_listening = false;
    bool m_busy = false;
    // When the idle trigger last started the update; none yet.
    std::optional<qint64> m_lastTry;
};

} // namespace glance
