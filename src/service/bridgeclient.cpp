#include "bridgeclient.h"

#include "logging.h"

#include <QDBusMessage>
#include <QDBusPendingCallWatcher>
#include <QDBusServiceWatcher>
#include <QJsonDocument>
#include <QUuid>
#include <QXmlStreamReader>

namespace glance {

namespace {

// The error of a section 1 reply envelope, or nothing when it is `ok`.
std::optional<Error> envelopeError(const QString &text) {
    const QJsonObject reply = QJsonDocument::fromJson(text.toUtf8()).object();
    if (reply.value(QStringLiteral("ok")) == QJsonValue(true))
        return std::nullopt;
    const QJsonObject error = reply.value(QStringLiteral("error")).toObject();
    const auto code = errorCodeFromName(error.value(QStringLiteral("code")).toString());
    if (!code)
        return Error{ErrorCode::Unavailable,
                     QStringLiteral("the bridge gave an answer that is not understood")};
    // The bridge's own fixed message, cut short; it never carries a secret.
    return Error{*code, error.value(QStringLiteral("message")).toString().left(200)};
}

Error callError(const QDBusMessage &reply) {
    const QString name = reply.errorName();
    if (name == QLatin1String("org.freedesktop.DBus.Error.NoReply") ||
        name == QLatin1String("org.freedesktop.DBus.Error.Timeout"))
        return {ErrorCode::Timeout, QStringLiteral("the bridge did not answer in time")};
    if (name == QLatin1String("org.freedesktop.DBus.Error.UnknownMethod") ||
        name == QLatin1String("org.freedesktop.DBus.Error.UnknownInterface") ||
        name == QLatin1String("org.freedesktop.DBus.Error.UnknownObject"))
        return {ErrorCode::Unsupported, QStringLiteral("this version of Bigscreen Bridge cannot do that")};
    return {ErrorCode::Unavailable, QStringLiteral("Bigscreen Bridge is not running")};
}

} // namespace

BridgeFeatures featuresFromIntrospection(const QString &xml) {
    BridgeFeatures features;
    QXmlStreamReader reader(xml);
    while (!reader.atEnd()) {
        if (reader.readNext() != QXmlStreamReader::StartElement ||
            reader.name() != QLatin1String("interface"))
            continue;
        const QStringView name = reader.attributes().value(QLatin1String("name"));
        if (name == QLatin1String("org.bigscreen.Bridge.Interruptions"))
            features.interruptions = true;
        else if (name == QLatin1String("org.bigscreen.Bridge.Requests"))
            features.requests = true;
        else if (name == QLatin1String("org.bigscreen.Bridge.Control"))
            features.control = true;
        else if (name == QLatin1String("org.bigscreen.Bridge.Status"))
            features.status = true;
    }
    return features;
}

BridgeClient::BridgeClient(const QDBusConnection &bus, int timeoutMs, QObject *parent)
    : QObject(parent), m_bus(bus), m_timeoutMs(timeoutMs) {
    m_watcher = new QDBusServiceWatcher(QLatin1String(kBridgeService), bus,
                                        QDBusServiceWatcher::WatchForOwnerChange, this);
    connect(m_watcher, &QDBusServiceWatcher::serviceOwnerChanged, this,
            [this](const QString &, const QString &, const QString &owner) { setOwner(owner); });
    m_bus.connect(QLatin1String(kBridgeService), QLatin1String(kBridgePath),
                  QStringLiteral("org.bigscreen.Bridge.Status"), QStringLiteral("StatusChanged"), this,
                  SIGNAL(statusChanged()));
    QDBusMessage query = QDBusMessage::createMethodCall(
        QStringLiteral("org.freedesktop.DBus"), QStringLiteral("/org/freedesktop/DBus"),
        QStringLiteral("org.freedesktop.DBus"), QStringLiteral("GetNameOwner"));
    query << QLatin1String(kBridgeService);
    auto *watcher = new QDBusPendingCallWatcher(m_bus.asyncCall(query, m_timeoutMs), this);
    connect(watcher, &QDBusPendingCallWatcher::finished, this, [this](QDBusPendingCallWatcher *pending) {
        pending->deleteLater();
        const QDBusMessage reply = pending->reply();
        // An owner change seen meanwhile is newer than this answer.
        if (reply.type() == QDBusMessage::ReplyMessage && m_owner.isEmpty())
            setOwner(reply.arguments().value(0).toString());
    });
}

void BridgeClient::setOwner(const QString &owner) {
    const bool was = present();
    m_owner = owner;
    qCInfo(lcBridge) << "Bigscreen Bridge" << (owner.isEmpty() ? "left the bus" : "is on the bus");
    // A new owner (also one that replaced the old without a gap) may be another version.
    if (present()) {
        introspect();
    } else if (m_features != BridgeFeatures()) {
        m_features = {};
        Q_EMIT featuresChanged();
    }
    if (was != present())
        Q_EMIT presentChanged(present());
}

void BridgeClient::introspect() {
    QDBusMessage message = QDBusMessage::createMethodCall(
        QLatin1String(kBridgeService), QLatin1String(kBridgePath),
        QStringLiteral("org.freedesktop.DBus.Introspectable"), QStringLiteral("Introspect"));
    message.setAutoStartService(false);
    auto *watcher = new QDBusPendingCallWatcher(m_bus.asyncCall(message, m_timeoutMs), this);
    connect(watcher, &QDBusPendingCallWatcher::finished, this, [this](QDBusPendingCallWatcher *pending) {
        pending->deleteLater();
        const QDBusMessage reply = pending->reply();
        const BridgeFeatures features =
            present() ? featuresFromIntrospection(reply.arguments().value(0).toString()) : BridgeFeatures();
        if (features == m_features)
            return;
        m_features = features;
        qCInfo(lcBridge) << "bridge interfaces: interruptions" << features.interruptions << "requests"
                         << features.requests << "control" << features.control << "status" << features.status;
        Q_EMIT featuresChanged();
    });
}

bool BridgeClient::isBridge(const QString &sender) const {
    return !sender.isEmpty() && sender == m_owner;
}

void BridgeClient::call(const char *interface, const char *method, const QVariantList &arguments,
                        std::function<void(const QDBusMessage &reply)> done) {
    QDBusMessage message =
        QDBusMessage::createMethodCall(QLatin1String(kBridgeService), QLatin1String(kBridgePath),
                                       QLatin1String(interface), QLatin1String(method));
    // The bridge is a systemd service, not D-Bus activated: never start anything.
    message.setAutoStartService(false);
    message.setArguments(arguments);
    auto *watcher = new QDBusPendingCallWatcher(m_bus.asyncCall(message, m_timeoutMs), this);
    connect(watcher, &QDBusPendingCallWatcher::finished, this, [done](QDBusPendingCallWatcher *pending) {
        pending->deleteLater();
        done(pending->reply());
    });
}

void BridgeClient::begin(Interruption kind, const QString &reason,
                         std::function<void(const QString &id)> done) {
    const char *method = kind == Interruption::Pause ? "Begin" : "Guard";
    call("org.bigscreen.Bridge.Interruptions", method, {QStringLiteral("glance"), reason},
         [done, method](const QDBusMessage &reply) {
             if (reply.type() != QDBusMessage::ReplyMessage) {
                 qCInfo(lcBridge) << "no media interruption:" << method << reply.errorName();
                 done(QString());
                 return;
             }
             qCInfo(lcBridge) << "media interruption begun:" << method;
             done(reply.arguments().value(0).toString());
         });
}

void BridgeClient::end(const QString &id) {
    QDBusMessage message = QDBusMessage::createMethodCall(
        QLatin1String(kBridgeService), QLatin1String(kBridgePath),
        QStringLiteral("org.bigscreen.Bridge.Interruptions"), QStringLiteral("End"));
    message.setAutoStartService(false);
    message << id;
    m_bus.send(message);
    qCInfo(lcBridge) << "media interruption ended";
}

void BridgeClient::forward(const QJsonObject &request, std::function<void(std::optional<Error>)> done) {
    const QString text = QString::fromUtf8(QJsonDocument(request).toJson(QJsonDocument::Compact));
    call("org.bigscreen.Bridge.Requests", "Glance", {text}, [done](const QDBusMessage &reply) {
        if (reply.type() != QDBusMessage::ReplyMessage) {
            done(callError(reply));
            return;
        }
        done(envelopeError(reply.arguments().value(0).toString()));
    });
}

void BridgeClient::status(std::function<void(std::optional<QJsonObject>)> done) {
    call("org.bigscreen.Bridge.Status", "Status", {}, [done](const QDBusMessage &reply) {
        const QJsonObject status =
            QJsonDocument::fromJson(reply.arguments().value(0).toString().toUtf8()).object();
        const QJsonValue snapshot = status.value(QStringLiteral("snapshot"));
        if (reply.type() != QDBusMessage::ReplyMessage || !snapshot.isObject()) {
            done(std::nullopt);
            return;
        }
        done(snapshot.toObject());
    });
}

void BridgeClient::control(const QJsonObject &command, std::function<void(std::optional<Error>)> done) {
    QJsonObject request = command;
    request.insert(QStringLiteral("id"), QUuid::createUuid().toString(QUuid::WithoutBraces));
    const QString text = QString::fromUtf8(QJsonDocument(request).toJson(QJsonDocument::Compact));
    call("org.bigscreen.Bridge.Control", "Execute", {text}, [done](const QDBusMessage &reply) {
        if (reply.type() != QDBusMessage::ReplyMessage) {
            done(callError(reply));
            return;
        }
        done(envelopeError(reply.arguments().value(0).toString()));
    });
}

} // namespace glance
