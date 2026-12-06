// A fake user systemd (org.freedesktop.systemd1) on its own connection to the test's private bus:
// the Manager methods the settings window and the update triggers use, every call recorded. And a
// fake logind that only announces suspend and wake.
#pragma once

#include <QDBusAbstractAdaptor>
#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusObjectPath>
#include <QStringList>

namespace testing {

class FakeSystemd;

class FakeSystemdManager : public QDBusAbstractAdaptor {
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.freedesktop.systemd1.Manager")
public:
    FakeSystemdManager(QObject *parent, FakeSystemd *systemd);
public Q_SLOTS:
    QString GetUnitFileState(const QString &unit, const QDBusMessage &message);
    bool EnableUnitFiles(const QStringList &units, bool runtime, bool force, const QDBusMessage &message);
    bool DisableUnitFiles(const QStringList &units, bool runtime, const QDBusMessage &message);
    QDBusObjectPath StartUnit(const QString &unit, const QString &mode, const QDBusMessage &message);
    QDBusObjectPath StopUnit(const QString &unit, const QString &mode, const QDBusMessage &message);
    void Reload(const QDBusMessage &message);

private:
    // Records the call; true when it is refused (an error reply was sent).
    bool refused(const QString &call, const QDBusMessage &message);
    FakeSystemd *m_systemd;
};

class FakeSystemd : public QObject {
    Q_OBJECT

public:
    FakeSystemd()
        : m_bus(QDBusConnection::connectToBus(QDBusConnection::SessionBus, QStringLiteral("fake-systemd"))) {
        new FakeSystemdManager(this, this);
    }
    ~FakeSystemd() override {
        m_bus.unregisterService(QStringLiteral("org.freedesktop.systemd1"));
        m_bus.unregisterObject(QStringLiteral("/org/freedesktop/systemd1"));
        QDBusConnection::disconnectFromBus(QStringLiteral("fake-systemd"));
    }
    bool start() {
        return m_bus.registerObject(QStringLiteral("/org/freedesktop/systemd1"), this,
                                    QDBusConnection::ExportAdaptors) &&
               m_bus.registerService(QStringLiteral("org.freedesktop.systemd1"));
    }

    // The timer's unit file state; empty: the unit does not exist.
    QString timerState = QStringLiteral("enabled");
    // Methods that answer with an error.
    QStringList refuse;
    QStringList calls;

private:
    QDBusConnection m_bus;
    friend class FakeSystemdManager;
};

inline FakeSystemdManager::FakeSystemdManager(QObject *parent, FakeSystemd *systemd)
    : QDBusAbstractAdaptor(parent), m_systemd(systemd) {}

inline bool FakeSystemdManager::refused(const QString &call, const QDBusMessage &message) {
    m_systemd->calls.append(call);
    const QString method = call.section(QLatin1Char(' '), 0, 0);
    if (!m_systemd->refuse.contains(method))
        return false;
    message.setDelayedReply(true);
    m_systemd->m_bus.send(message.createErrorReply(QStringLiteral("org.freedesktop.systemd1.NoSuchUnit"),
                                                   QStringLiteral("no")));
    return true;
}

inline QString FakeSystemdManager::GetUnitFileState(const QString &unit, const QDBusMessage &message) {
    if (m_systemd->timerState.isEmpty())
        m_systemd->refuse.append(QStringLiteral("GetUnitFileState"));
    if (refused(QStringLiteral("GetUnitFileState ") + unit, message))
        return {};
    return m_systemd->timerState;
}

inline bool FakeSystemdManager::EnableUnitFiles(const QStringList &units, bool, bool,
                                                const QDBusMessage &message) {
    if (refused(QStringLiteral("EnableUnitFiles ") + units.join(QLatin1Char(',')), message))
        return false;
    m_systemd->timerState = QStringLiteral("enabled");
    return false;
}

inline bool FakeSystemdManager::DisableUnitFiles(const QStringList &units, bool,
                                                 const QDBusMessage &message) {
    if (refused(QStringLiteral("DisableUnitFiles ") + units.join(QLatin1Char(',')), message))
        return false;
    m_systemd->timerState = QStringLiteral("disabled");
    return false;
}

inline QDBusObjectPath FakeSystemdManager::StartUnit(const QString &unit, const QString &mode,
                                                     const QDBusMessage &message) {
    refused(QStringLiteral("StartUnit ") + unit + QLatin1Char(' ') + mode, message);
    return QDBusObjectPath(QStringLiteral("/org/freedesktop/systemd1/job/1"));
}

inline QDBusObjectPath FakeSystemdManager::StopUnit(const QString &unit, const QString &mode,
                                                    const QDBusMessage &message) {
    refused(QStringLiteral("StopUnit ") + unit + QLatin1Char(' ') + mode, message);
    return QDBusObjectPath(QStringLiteral("/org/freedesktop/systemd1/job/2"));
}

inline void FakeSystemdManager::Reload(const QDBusMessage &message) {
    refused(QStringLiteral("Reload"), message);
}

// org.freedesktop.login1 on its own connection to the test's private bus (standing in for the
// system bus): sends PrepareForSleep.
class FakeLogind {
public:
    FakeLogind()
        : m_bus(QDBusConnection::connectToBus(QDBusConnection::SessionBus, QStringLiteral("fake-logind"))) {}
    ~FakeLogind() {
        m_bus.unregisterService(QStringLiteral("org.freedesktop.login1"));
        QDBusConnection::disconnectFromBus(QStringLiteral("fake-logind"));
    }
    bool start() { return m_bus.registerService(QStringLiteral("org.freedesktop.login1")); }
    // `sleeping` false: the computer woke up.
    void prepareForSleep(bool sleeping) {
        QDBusMessage signal = QDBusMessage::createSignal(QStringLiteral("/org/freedesktop/login1"),
                                                         QStringLiteral("org.freedesktop.login1.Manager"),
                                                         QStringLiteral("PrepareForSleep"));
        signal << sleeping;
        m_bus.send(signal);
    }

private:
    QDBusConnection m_bus;
};

} // namespace testing
