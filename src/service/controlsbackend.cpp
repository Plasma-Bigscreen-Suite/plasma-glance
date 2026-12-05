#include "controlsbackend.h"

#include "bridgeclient.h"
#include "logging.h"
#include "settingsstore.h"

#include <QDBusConnectionInterface>
#include <QDBusMessage>
#include <QDBusPendingCallWatcher>
#include <QDBusServiceWatcher>
#include <QJsonDocument>
#include <QPointer>
#include <QUuid>

namespace glance {

namespace {

bool timedOut(const QDBusMessage &reply) {
    return reply.errorName() == QLatin1String("org.freedesktop.DBus.Error.NoReply") ||
           reply.errorName() == QLatin1String("org.freedesktop.DBus.Error.Timeout");
}

std::optional<Error> mprisError(const QDBusMessage &reply) {
    if (reply.type() == QDBusMessage::ReplyMessage)
        return std::nullopt;
    if (timedOut(reply))
        return Error{ErrorCode::Timeout, QStringLiteral("The player did not answer in time")};
    return Error{ErrorCode::Unavailable, QStringLiteral("The player could not do that")};
}

std::optional<Error> ambientError(const QDBusMessage &reply) {
    if (reply.type() == QDBusMessage::ReplyMessage)
        return envelopeError(reply.arguments().value(0).toString(),
                             QStringLiteral("Plasma Ambient gave an answer that is not understood"));
    if (timedOut(reply))
        return Error{ErrorCode::Timeout, QStringLiteral("Plasma Ambient did not answer in time")};
    return Error{ErrorCode::Unavailable, QStringLiteral("Plasma Ambient is not running")};
}

} // namespace

ControlsBackend::ControlsBackend(const QDBusConnection &bus, BridgeClient *bridge,
                                 const SettingsStore *settings, int timeoutMs, int refreshMs, QObject *parent)
    : QObject(parent), m_bus(bus), m_bridge(bridge), m_settings(settings), m_timeoutMs(timeoutMs) {
    m_refresh.setInterval(refreshMs);
    connect(&m_refresh, &QTimer::timeout, this, &ControlsBackend::refresh);
    const QString ambient = QLatin1String(kAmbientService);
    m_watcher = new QDBusServiceWatcher(ambient, m_bus, QDBusServiceWatcher::WatchForOwnerChange, this);
    connect(m_watcher, &QDBusServiceWatcher::serviceOwnerChanged, this,
            [this](const QString &, const QString &, const QString &owner) {
                m_ambient = !owner.isEmpty();
                update();
            });
    m_ambient = m_bus.interface()->isServiceRegistered(ambient).value();
    connect(m_bridge, &BridgeClient::presentChanged, this, &ControlsBackend::refresh);
    connect(m_bridge, &BridgeClient::featuresChanged, this, &ControlsBackend::refresh);
    connect(m_bridge, &BridgeClient::statusChanged, this, &ControlsBackend::refresh);
    connect(m_settings, &SettingsStore::changed, this, &ControlsBackend::update);
    update();
}

void ControlsBackend::setActive(bool active) {
    if (active == m_active)
        return;
    m_active = active;
    if (active) {
        m_refresh.start();
        refresh();
        return;
    }
    m_refresh.stop();
    setSnapshot(QJsonObject());
}

void ControlsBackend::refresh() {
    if (!m_active || !m_bridge->present()) {
        // What a bridge that went away said is no longer true.
        setSnapshot(QJsonObject());
        return;
    }
    const QPointer<ControlsBackend> self(this);
    m_bridge->status([self](const std::optional<QJsonObject> &snapshot) {
        if (self && self->m_active)
            self->setSnapshot(snapshot.value_or(QJsonObject()));
    });
}

void ControlsBackend::setSnapshot(const QJsonObject &snapshot) {
    m_snapshot = snapshot;
    update();
}

void ControlsBackend::update() {
    ControlsInput next;
    next.bridgePresent = m_bridge->present();
    next.bridgeControl = m_bridge->features().control;
    next.bridgeRequests = m_bridge->features().requests;
    next.snapshot = m_snapshot;
    next.ambientPresent = m_ambient;
    next.cameras = m_settings->settings().cameras;
    if (next == m_input)
        return;
    m_input = next;
    Q_EMIT changed();
}

void ControlsBackend::run(const ControlAction &action, std::function<void(std::optional<Error>)> done) {
    const QPointer<ControlsBackend> self(this);
    // A change shows at once rather than at the next StatusChanged.
    auto finished = [self, done](const std::optional<Error> &error) {
        if (error)
            qCInfo(lcControls) << "control failed:" << errorCodeName(error->code);
        else if (self)
            self->refresh();
        done(error);
    };
    switch (action.kind) {
    case ControlAction::Mpris: {
        QVariantList arguments;
        if (action.method == QLatin1String("Seek"))
            arguments.append(QVariant::fromValue(static_cast<qlonglong>(action.seekOffsetUs)));
        call(action.busName, QStringLiteral("/org/mpris/MediaPlayer2"),
             QStringLiteral("org.mpris.MediaPlayer2.Player"), action.method, arguments,
             [finished](const QDBusMessage &reply) { finished(mprisError(reply)); });
        return;
    }
    case ControlAction::BridgeControl:
        m_bridge->control(action.command, finished);
        return;
    case ControlAction::AmbientStart: {
        const QJsonObject request{{QStringLiteral("id"), QUuid::createUuid().toString(QUuid::WithoutBraces)},
                                  {QStringLiteral("command"), QStringLiteral("start")},
                                  {QStringLiteral("reason"), QStringLiteral("tv_controls")}};
        call(QLatin1String(kAmbientService), QLatin1String(kAmbientPath), QLatin1String(kAmbientService),
             QStringLiteral("Execute"),
             {QString::fromUtf8(QJsonDocument(request).toJson(QJsonDocument::Compact))},
             [finished](const QDBusMessage &reply) { finished(ambientError(reply)); });
        return;
    }
    case ControlAction::None:
    case ControlAction::OpenCamera:
        break;
    }
    done(std::nullopt);
}

void ControlsBackend::call(const QString &service, const QString &path, const QString &interface,
                           const QString &method, const QVariantList &arguments,
                           std::function<void(const QDBusMessage &reply)> done) {
    QDBusMessage message = QDBusMessage::createMethodCall(service, path, interface, method);
    message.setAutoStartService(false);
    message.setArguments(arguments);
    auto *watcher = new QDBusPendingCallWatcher(m_bus.asyncCall(message, m_timeoutMs), this);
    connect(watcher, &QDBusPendingCallWatcher::finished, this, [done](QDBusPendingCallWatcher *pending) {
        pending->deleteLater();
        done(pending->reply());
    });
}

} // namespace glance
