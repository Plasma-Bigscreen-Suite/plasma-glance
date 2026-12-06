#include "lockmonitor.h"

#include "logging.h"

#include <QDBusMessage>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>
#include <QDBusServiceWatcher>

namespace glance {

namespace {

const QString kService = QStringLiteral("org.freedesktop.ScreenSaver");
const QString kPath = QStringLiteral("/ScreenSaver");

} // namespace

LockMonitor::LockMonitor(const QDBusConnection &bus, QObject *parent)
    : QObject(parent), m_bus(bus),
      m_watcher(new QDBusServiceWatcher(kService, bus, QDBusServiceWatcher::WatchForRegistration, this)) {
    m_bus.connect(kService, kPath, kService, QStringLiteral("ActiveChanged"), this, SLOT(setLocked(bool)));
    connect(m_watcher, &QDBusServiceWatcher::serviceRegistered, this, &LockMonitor::query);
    query();
}

void LockMonitor::query() {
    QDBusMessage message =
        QDBusMessage::createMethodCall(kService, kPath, kService, QStringLiteral("GetActive"));
    message.setAutoStartService(false);
    auto *watcher = new QDBusPendingCallWatcher(m_bus.asyncCall(message, 2000), this);
    connect(watcher, &QDBusPendingCallWatcher::finished, this, [this](QDBusPendingCallWatcher *call) {
        call->deleteLater();
        const QDBusPendingReply<bool> reply = *call;
        // Without a screen saver service the session is taken as unlocked.
        setLocked(!reply.isError() && reply.value());
    });
}

void LockMonitor::setLocked(bool locked) {
    if (locked == m_locked)
        return;
    m_locked = locked;
    qCInfo(lcService) << "session" << (locked ? "locked" : "unlocked");
    Q_EMIT lockedChanged(locked);
}

} // namespace glance
