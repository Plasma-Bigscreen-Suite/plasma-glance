#include "fakebridge.h"

#include <QDBusConnectionInterface>
#include <QJsonDocument>

namespace testing {

namespace {

const QString kPath = QStringLiteral("/org/bigscreen/Bridge");

} // namespace

FakeInterruptions::FakeInterruptions(FakeBridge *bridge) : QDBusAbstractAdaptor(bridge), m_bridge(bridge) {}

QString FakeInterruptions::start(const QString &method, const QDBusMessage &message) {
    record(QStringLiteral("bridge.") + method);
    const QString id = QStringLiteral("i%1").arg(++m_bridge->interruptions);
    if (!m_bridge->beginError.isEmpty()) {
        message.setDelayedReply(true);
        m_bridge->m_bus.send(message.createErrorReply(m_bridge->beginError, QStringLiteral("refused")));
        return QString();
    }
    if (m_bridge->silentBegin) {
        message.setDelayedReply(true);
        return QString();
    }
    if (m_bridge->holdBegin) {
        message.setDelayedReply(true);
        m_bridge->m_held.append(message.createReply(id));
        return QString();
    }
    return id;
}

QString FakeInterruptions::Begin(const QString &owner, const QString &reason, const QDBusMessage &message) {
    Q_UNUSED(owner);
    Q_UNUSED(reason);
    return start(QStringLiteral("Begin"), message);
}

QString FakeInterruptions::Guard(const QString &owner, const QString &reason, const QDBusMessage &message) {
    Q_UNUSED(owner);
    Q_UNUSED(reason);
    if (!m_bridge->interfaces.guard) {
        message.setDelayedReply(true);
        m_bridge->m_bus.send(message.createErrorReply(
            QStringLiteral("org.freedesktop.DBus.Error.UnknownMethod"), QStringLiteral("no")));
        return QString();
    }
    return start(QStringLiteral("Guard"), message);
}

void FakeInterruptions::End(const QString &id) {
    record(QStringLiteral("bridge.End ") + id);
    m_bridge->ended.append(id);
}

QString FakeInterruptions::List() {
    return QStringLiteral("[]");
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
