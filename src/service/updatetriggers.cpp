#include "updatetriggers.h"

#include "logging.h"
#include "updatetimer.h"

namespace glance {

UpdateTriggers::UpdateTriggers(UpdateTimer &updates, const QDBusConnection &systemBus, Clock clock,
                               QObject *parent)
    : QObject(parent), m_updates(updates), m_clock(std::move(clock)) {
    m_listening = QDBusConnection(systemBus).connect(
        QStringLiteral("org.freedesktop.login1"), QStringLiteral("/org/freedesktop/login1"),
        QStringLiteral("org.freedesktop.login1.Manager"), QStringLiteral("PrepareForSleep"), this,
        SLOT(prepareForSleep(bool)));
    if (!m_listening)
        qCInfo(lcService) << "no system bus: a staged update is not tried on wake";
}

void UpdateTriggers::prepareForSleep(bool sleeping) {
    if (!sleeping)
        m_updates.startIfOn(QStringLiteral("woke from suspend"));
}

void UpdateTriggers::glanceStateChanged(const QString &state) {
    if (state != QLatin1String("idle")) {
        m_busy = true;
        return;
    }
    if (!m_busy)
        return;
    m_busy = false;
    if (m_updates.waiting().isEmpty())
        return;
    const qint64 now = m_clock();
    if (m_lastTry && now - *m_lastTry < kIdleUpdateIntervalMs)
        return;
    m_lastTry = now;
    m_updates.startIfOn(QStringLiteral("idle again, a staged release is waiting"));
}

} // namespace glance
