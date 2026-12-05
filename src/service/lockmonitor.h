// Whether the session is locked: org.freedesktop.ScreenSaver GetActive and ActiveChanged.
#pragma once

#include <QDBusConnection>
#include <QObject>

class QDBusServiceWatcher;

namespace glance {

class LockMonitor : public QObject {
    Q_OBJECT

public:
    explicit LockMonitor(const QDBusConnection &bus, QObject *parent = nullptr);
    bool locked() const { return m_locked; }

Q_SIGNALS:
    void lockedChanged(bool locked);

private Q_SLOTS:
    void setLocked(bool locked);

private:
    void query();

    QDBusConnection m_bus;
    bool m_locked = false;
    QDBusServiceWatcher *m_watcher;
};

} // namespace glance
