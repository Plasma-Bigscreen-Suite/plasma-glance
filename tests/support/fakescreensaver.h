// A fake org.freedesktop.ScreenSaver on its own connection.
#pragma once

#include <QDBusAbstractAdaptor>
#include <QDBusConnection>
#include <QDBusMessage>

namespace testing {

class FakeScreenSaverAdaptor : public QDBusAbstractAdaptor {
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.freedesktop.ScreenSaver")
public:
    explicit FakeScreenSaverAdaptor(QObject *parent, bool *active)
        : QDBusAbstractAdaptor(parent), m_active(active) {}
public Q_SLOTS:
    bool GetActive() { return *m_active; }

private:
    bool *m_active;
};

class FakeScreenSaver : public QObject {
    Q_OBJECT

public:
    explicit FakeScreenSaver(bool active = false)
        : active(active),
          m_bus(QDBusConnection::connectToBus(QDBusConnection::SessionBus, QStringLiteral("fake-ss"))) {
        new FakeScreenSaverAdaptor(this, &this->active);
    }
    ~FakeScreenSaver() override {
        m_bus.unregisterService(QStringLiteral("org.freedesktop.ScreenSaver"));
        m_bus.unregisterObject(QStringLiteral("/ScreenSaver"));
        QDBusConnection::disconnectFromBus(QStringLiteral("fake-ss"));
    }
    bool start() {
        return m_bus.registerObject(QStringLiteral("/ScreenSaver"), this, QDBusConnection::ExportAdaptors) &&
               m_bus.registerService(QStringLiteral("org.freedesktop.ScreenSaver"));
    }
    void setActive(bool value) {
        active = value;
        QDBusMessage signal = QDBusMessage::createSignal(QStringLiteral("/ScreenSaver"),
                                                         QStringLiteral("org.freedesktop.ScreenSaver"),
                                                         QStringLiteral("ActiveChanged"));
        signal << value;
        m_bus.send(signal);
    }

    bool active;

private:
    QDBusConnection m_bus;
};

} // namespace testing
