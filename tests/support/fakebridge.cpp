#include "fakebridge.h"

#include <QDBusConnectionInterface>
#include <QJsonDocument>

namespace testing {

namespace {

const QString kPath = QStringLiteral("/org/bigscreen/Bridge");

} // namespace

FakeInterruptions::FakeInterruptions(FakeBridge *bridge) : QDBusAbstractAdaptor(bridge), m_bridge(bridge) {}

QString FakeInterruptions::refuse(const QDBusMessage &message, const QString &error) {
    message.setDelayedReply(true);
    const QDBusMessage reply = message.createErrorReply(error, QStringLiteral("refused"));
    if (m_bridge->holdErrors)
        m_bridge->m_held.append(reply);
    else
        m_bridge->m_bus.send(reply);
    return QString();
}

QString FakeInterruptions::start(const QString &method, const QDBusMessage &message, bool withOptions) {
    record(QStringLiteral("bridge.") + method);
    const QVariantList arguments = message.arguments();
    m_bridge->begins.append(arguments.at(1).toString() +
                            (withOptions ? QLatin1Char(' ') + arguments.at(2).toString() : QString()));
    if (!m_bridge->beginError.isEmpty())
        return refuse(message, m_bridge->beginError);
    if (withOptions && m_bridge->noOptions)
        return refuse(message, QStringLiteral("org.freedesktop.DBus.Error.UnknownMethod"));
    if (withOptions && m_bridge->noResume && arguments.at(2).toString().contains(QLatin1String("resume")))
        return refuse(message, QStringLiteral("org.freedesktop.DBus.Error.InvalidArgs"));
    const QString id = QStringLiteral("i%1").arg(++m_bridge->interruptions);
    m_bridge->active.append({{QStringLiteral("id"), id},
                             {QStringLiteral("owner"), arguments.at(0).toString()},
                             {QStringLiteral("reason"), arguments.at(1).toString()},
                             {QStringLiteral("players"), QJsonArray()}});
    QString result = id;
    if (withOptions) {
        QJsonArray players;
        for (const QJsonValue &released : std::as_const(m_bridge->released))
            players.append(
                QJsonObject{{QStringLiteral("player"), QStringLiteral("mpris:player%1").arg(players.size())},
                            {QStringLiteral("app"), QStringLiteral("stremio")},
                            {QStringLiteral("released"), released}});
        result = QString::fromUtf8(QJsonDocument(QJsonObject{{QStringLiteral("interruption_id"), id},
                                                             {QStringLiteral("players"), players}})
                                       .toJson(QJsonDocument::Compact));
    }
    if (withOptions && !m_bridge->beginReply.isEmpty())
        result = m_bridge->beginReply;
    if (m_bridge->silentBegin) {
        message.setDelayedReply(true);
        return QString();
    }
    if (m_bridge->holdBegin) {
        message.setDelayedReply(true);
        m_bridge->m_held.append(message.createReply(result));
        return QString();
    }
    return result;
}

QString FakeInterruptions::Begin(const QString &, const QString &, const QDBusMessage &message) {
    return start(QStringLiteral("Begin"), message, false);
}

QString FakeInterruptions::Begin(const QString &, const QString &, const QString &,
                                 const QDBusMessage &message) {
    return start(QStringLiteral("Begin"), message, true);
}

QString FakeInterruptions::Guard(const QString &, const QString &, const QDBusMessage &message) {
    if (!m_bridge->interfaces.guard)
        return refuse(message, QStringLiteral("org.freedesktop.DBus.Error.UnknownMethod"));
    return start(QStringLiteral("Guard"), message, false);
}

void FakeInterruptions::End(const QString &id, const QDBusMessage &message) {
    record(QStringLiteral("bridge.End ") + id);
    m_bridge->ended.append(id);
    m_bridge->active.removeIf(
        [&id](const QJsonObject &entry) { return entry.value(QStringLiteral("id")) == id; });
    if (m_bridge->silentEnd)
        message.setDelayedReply(true);
}

void FakeInterruptions::End(const QString &id, const QString &, const QDBusMessage &message) {
    End(id, message);
}

QString FakeInterruptions::List(const QDBusMessage &message) {
    record(QStringLiteral("bridge.List"));
    if (!m_bridge->listError.isEmpty())
        return refuse(message, m_bridge->listError);
    if (!m_bridge->listReply.isEmpty())
        return m_bridge->listReply;
    QJsonArray list;
    for (const QJsonObject &entry : std::as_const(m_bridge->active))
        list.append(entry);
    return QString::fromUtf8(QJsonDocument(list).toJson(QJsonDocument::Compact));
}

FakeRequests::FakeRequests(FakeBridge *bridge) : QDBusAbstractAdaptor(bridge), m_bridge(bridge) {}

QString FakeRequests::Glance(const QString &request, const QDBusMessage &message) {
    record(QStringLiteral("bridge.Requests"));
    m_bridge->requests.append(request);
    return m_bridge->answer(message, m_bridge->requestsReply);
}

FakeStatus::FakeStatus(FakeBridge *bridge) : QDBusAbstractAdaptor(bridge), m_bridge(bridge) {
    setAutoRelaySignals(true);
}

QString FakeStatus::Status() {
    record(QStringLiteral("bridge.Status"));
    return QString::fromUtf8(QJsonDocument(QJsonObject{{QStringLiteral("snapshot"), m_bridge->snapshot}})
                                 .toJson(QJsonDocument::Compact));
}

FakeControl::FakeControl(FakeBridge *bridge) : QDBusAbstractAdaptor(bridge), m_bridge(bridge) {}

QString FakeControl::Execute(const QString &request, const QDBusMessage &message) {
    record(QStringLiteral("bridge.Control"));
    m_bridge->controls.append(request);
    return m_bridge->answer(message, m_bridge->controlReply);
}

QString FakeBridge::answer(const QDBusMessage &message, const QString &reply) {
    if (!reply.startsWith(QLatin1String("org.")))
        return reply;
    message.setDelayedReply(true);
    if (reply != QLatin1String("org.silent"))
        m_bus.send(message.createErrorReply(reply, QStringLiteral("fake error")));
    return QString();
}

FakeBridge::FakeBridge(BridgeInterfaces interfaces, const QString &connectionName)
    : interfaces(interfaces),
      m_bus(QDBusConnection::connectToBus(QDBusConnection::SessionBus, connectionName)),
      m_connectionName(connectionName) {
    if (interfaces.interruptions)
        new FakeInterruptions(this);
    if (interfaces.requests)
        new FakeRequests(this);
    if (interfaces.status)
        new FakeStatus(this);
    if (interfaces.control)
        new FakeControl(this);
}

FakeBridge::~FakeBridge() {
    stop();
    QDBusConnection::disconnectFromBus(m_connectionName);
}

bool FakeBridge::start() {
    return m_bus.registerObject(kPath, this, QDBusConnection::ExportAdaptors) &&
           m_bus.registerService(QStringLiteral("org.bigscreen.Bridge"));
}

bool FakeBridge::startQueued() {
    if (!m_bus.registerObject(kPath, this, QDBusConnection::ExportAdaptors))
        return false;
    const auto reply = m_bus.interface()->registerService(QStringLiteral("org.bigscreen.Bridge"),
                                                          QDBusConnectionInterface::QueueService,
                                                          QDBusConnectionInterface::DontAllowReplacement);
    return reply.isValid() && reply.value() == QDBusConnectionInterface::ServiceQueued;
}

void FakeBridge::stop() {
    m_bus.unregisterService(QStringLiteral("org.bigscreen.Bridge"));
    m_bus.unregisterObject(kPath);
}

void FakeBridge::release() {
    for (const QDBusMessage &reply : std::exchange(m_held, {}))
        m_bus.send(reply);
}

void FakeBridge::announceStatus() {
    m_bus.send(QDBusMessage::createSignal(kPath, QStringLiteral("org.bigscreen.Bridge.Status"),
                                          QStringLiteral("StatusChanged")));
}

} // namespace testing
