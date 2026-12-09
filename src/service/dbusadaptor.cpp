#include "dbusadaptor.h"

#include "glanceservice.h"

#include <QDBusConnectionInterface>
#include <QJsonDocument>

namespace glance {

DBusAdaptor::DBusAdaptor(GlanceService *service, const QDBusConnection &bus, const QString &version)
    : QDBusAbstractAdaptor(service), m_service(service), m_bus(bus), m_version(version) {
    setAutoRelaySignals(false);
    connect(service, &GlanceService::stateChanged, this, &DBusAdaptor::StateChanged);
    connect(service, &GlanceService::stateNameChanged, this, &DBusAdaptor::announceState);
    connect(service, &GlanceService::overlayEvent, this, [this](const QJsonObject &event) {
        Q_EMIT OverlayEvent(QString::fromUtf8(QJsonDocument(event).toJson(QJsonDocument::Compact)));
    });
}

uint DBusAdaptor::protocol() const {
    return kProtocol;
}

QString DBusAdaptor::state() const {
    return m_service->state();
}

QString DBusAdaptor::Execute(const QString &request, const QDBusMessage &message) {
    message.setDelayedReply(true);
    QDBusConnection bus = m_bus;
    m_service->execute(request.toUtf8(), message.service(), [bus, message](const QString &reply) mutable {
        bus.send(message.createReply(reply));
    });
    return QString();
}

void DBusAdaptor::announceState(const QString &state) {
    QDBusMessage signal = QDBusMessage::createSignal(QLatin1String(kGlancePath),
                                                     QStringLiteral("org.freedesktop.DBus.Properties"),
                                                     QStringLiteral("PropertiesChanged"));
    signal << QLatin1String(kGlanceService) << QVariantMap{{QStringLiteral("State"), state}} << QStringList();
    m_bus.send(signal);
}

LocalAdaptor::LocalAdaptor(QObject *service, const QDBusConnection &bus, std::function<bool()> openSettings,
                           std::function<void()> closeSettings)
    : QDBusAbstractAdaptor(service), m_bus(bus), m_openSettings(std::move(openSettings)),
      m_closeSettings(std::move(closeSettings)) {}

void LocalAdaptor::CloseSettings() {
    m_closeSettings();
}

void LocalAdaptor::OpenSettings(const QDBusMessage &message) {
    if (m_openSettings())
        return;
    message.setDelayedReply(true);
    m_bus.send(message.createErrorReply(QStringLiteral("org.bigscreen.Glance.Error.Locked"),
                                        QStringLiteral("the session is locked")));
}

Registration registerOnBus(QDBusConnection &bus, QObject *service) {
    if (!bus.registerObject(QLatin1String(kGlancePath), service, QDBusConnection::ExportAdaptors))
        return Registration::Failed;
    const QDBusReply<QDBusConnectionInterface::RegisterServiceReply> reply = bus.interface()->registerService(
        QLatin1String(kGlanceService), QDBusConnectionInterface::DontQueueService,
        QDBusConnectionInterface::DontAllowReplacement);
    if (reply.isValid() && reply.value() == QDBusConnectionInterface::ServiceRegistered)
        return Registration::Registered;
    bus.unregisterObject(QLatin1String(kGlancePath));
    return reply.isValid() ? Registration::NameTaken : Registration::Failed;
}

int reportRegistration(Registration registration, FILE *out, FILE *err) {
    if (registration == Registration::NameTaken) {
        std::fprintf(out, "plasma-glance is already running\n");
        return 0;
    }
    std::fprintf(err, "plasma-glance-service: cannot register on the session bus\n");
    return 3;
}

} // namespace glance
