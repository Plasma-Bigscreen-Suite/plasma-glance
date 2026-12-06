// org.bigscreen.Glance at /org/bigscreen/Glance (contracts, section 1).
#pragma once

#include <cstdio>

#include <QDBusAbstractAdaptor>
#include <QDBusConnection>
#include <QDBusMessage>

namespace glance {

class GlanceService;

inline constexpr auto kGlanceService = "org.bigscreen.Glance";
inline constexpr auto kGlancePath = "/org/bigscreen/Glance";

class DBusAdaptor : public QDBusAbstractAdaptor {
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.bigscreen.Glance")
    Q_PROPERTY(uint Protocol READ protocol)
    Q_PROPERTY(QString Version READ version)
    Q_PROPERTY(QString State READ state)

public:
    // `service` must be the object registered at kGlancePath (the adaptor's parent).
    DBusAdaptor(GlanceService *service, const QDBusConnection &bus, const QString &version);

    uint protocol() const;
    QString version() const { return m_version; }
    QString state() const;

public Q_SLOTS:
    QString Execute(const QString &request, const QDBusMessage &message);

Q_SIGNALS:
    void StateChanged();

private:
    void announceState(const QString &state);

    GlanceService *m_service;
    QDBusConnection m_bus;
    QString m_version;
};

enum class Registration { Registered, NameTaken, Failed };

// Registers the object, then the name without queueing.
Registration registerOnBus(QDBusConnection &bus, QObject *service);

// Prints why a registration did not succeed and returns the exit status: 0 when another instance
// already runs (starting twice is not an error), 3 when the bus refused.
int reportRegistration(Registration registration, FILE *out, FILE *err);

} // namespace glance
