#include "bridgeclient.h"

#include "logging.h"

#include <QDBusMessage>
#include <QDBusPendingCallWatcher>
#include <QDBusServiceWatcher>
#include <QJsonArray>
#include <QJsonDocument>
#include <QTimer>
#include <QUuid>
#include <QXmlStreamReader>

#include <memory>
#include <utility>

namespace glance {

namespace {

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

constexpr auto kInterruptions = "org.bigscreen.Bridge.Interruptions";
const QString kOwner = QStringLiteral("glance");
const QString kUnknownMethod = QStringLiteral("org.freedesktop.DBus.Error.UnknownMethod");
const QString kBusy = QStringLiteral("org.bigscreen.Bridge.Error.Busy");
const QString kInvalidArgs = QStringLiteral("org.freedesktop.DBus.Error.InvalidArgs");

bool isError(const QDBusMessage &reply) {
    return reply.type() != QDBusMessage::ReplyMessage;
}

// What a Begin or Guard began; no id when that is not understood. With options the bridge answers a JSON
// object that also says whether the players let go of the sound output, otherwise only the id.
Hold holdFromReply(const QDBusMessage &reply, bool withOptions) {
    const QString text = isError(reply) ? QString() : reply.arguments().value(0).toString();
    if (!withOptions)
        return {text};
    const QJsonObject result = QJsonDocument::fromJson(text.toUtf8()).object();
    Hold hold{result.value(QStringLiteral("interruption_id")).toString(), true, Hold::Free};
    for (const QJsonValue &player : result.value(QStringLiteral("players")).toArray()) {
        const QJsonValue released = player.toObject().value(QStringLiteral("released"));
        if (!released.isBool())
            hold.output = hold.output == Hold::Busy ? Hold::Busy : Hold::Unknown;
        else if (!released.toBool())
            hold.output = Hold::Busy;
    }
    return hold;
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

BridgeClient::BridgeClient(const QDBusConnection &bus, int timeoutMs, int takeTimeoutMs, QObject *parent)
    : QObject(parent), m_bus(bus), m_timeoutMs(timeoutMs), m_takeTimeoutMs(takeTimeoutMs) {
    const QString service = QLatin1String(kBridgeService);
    m_watcher = new QDBusServiceWatcher(service, bus, QDBusServiceWatcher::WatchForOwnerChange, this);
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
    m_ended.clear();
    m_late.clear();
    m_postponed = false;
    if (was) {
        m_unsettled = false;
        Q_EMIT ownerLost();
    }
    qCInfo(lcBridge) << "Bigscreen Bridge" << (owner.isEmpty() ? "left the bus" : "is on the bus");
    // A new owner (also one that replaced the old without a gap) may be another version.
    if (present()) {
        introspect();
        // At start-up it may still hold what an earlier run of Glance began.
        if (!std::exchange(m_seen, true)) {
            m_unsettled = true;
            settle();
        }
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
    callFor(m_timeoutMs, interface, method, arguments, std::move(done));
}

void BridgeClient::callFor(int timeoutMs, const char *interface, const char *method,
                           const QVariantList &arguments,
                           std::function<void(const QDBusMessage &reply)> done) {
    QDBusMessage message =
        QDBusMessage::createMethodCall(QLatin1String(kBridgeService), QLatin1String(kBridgePath),
                                       QLatin1String(interface), QLatin1String(method));
    // The bridge is a systemd service, not D-Bus activated: never start anything.
    message.setAutoStartService(false);
    message.setArguments(arguments);
    auto *watcher = new QDBusPendingCallWatcher(m_bus.asyncCall(message, timeoutMs), this);
    connect(watcher, &QDBusPendingCallWatcher::finished, this, [done](QDBusPendingCallWatcher *pending) {
        pending->deleteLater();
        done(pending->reply());
    });
}

void BridgeClient::begin(quint64 call, int timeoutMs, const char *method, const QVariantList &arguments,
                         std::function<void(const QDBusMessage &reply)> done) {
    ++m_begun;
    ++m_waiting;
    const auto answer = [this, method, done](const QDBusMessage &reply) {
        if (!isError(reply))
            qCInfo(lcBridge) << "media interruption begun:" << method;
        --m_waiting;
        done(reply);
        settle();
    };
    const auto deadline = std::make_shared<QTimer>();
    deadline->setSingleShot(true);
    deadline->setTimerType(Qt::PreciseTimer);
    connect(deadline.get(), &QTimer::timeout, this, [answer] {
        answer(QDBusMessage::createError(QDBusError::NoReply, QStringLiteral("not answered in time")));
    });
    deadline->start(timeoutMs);
    const bool withOptions = arguments.size() > 2;
    callFor(timeoutMs + kLateReplyMs, kInterruptions, method, arguments,
            [this, call, answer, deadline, withOptions](const QDBusMessage &reply) {
                if (deadline->isActive()) {
                    deadline->stop();
                    answer(reply);
                    return;
                }
                // Without an id nothing is known, and the call stays unanswered.
                const Hold hold = holdFromReply(reply, withOptions);
                if (hold.id.isEmpty())
                    return;
                qCInfo(lcBridge) << "a media interruption was answered too late";
                m_late.remove(call);
                Q_EMIT answeredLate(call, hold);
                settle();
            });
}

void BridgeClient::forget(quint64 call) {
    if (!m_late.remove(call))
        return;
    m_unsettled = present();
    settle();
}

std::optional<Hold> BridgeClient::holdOf(quint64 call, const QDBusMessage &reply, bool withOptions) {
    const Hold hold = holdFromReply(reply, withOptions);
    if (!hold.id.isEmpty())
        return hold;
    qCInfo(lcBridge) << "no media interruption:" << reply.errorName();
    // Refused, so nothing began. After anything else (no answer in time, most of all) something may
    // have begun or still begin: that is known when the call is answered or forgotten.
    const QStringList refusals{kUnknownMethod, kInvalidArgs, kBusy};
    if (refusals.contains(reply.errorName()))
        m_refused = call;
    else if (present())
        m_late.insert(call);
    return std::nullopt;
}

quint64 BridgeClient::take(const QString &reason, std::function<void(std::optional<Hold>)> done,
                           std::function<bool()> wanted) {
    const quint64 call = ++m_calls;
    const auto withOptions = [this, call, done](const QDBusMessage &reply) {
        done(holdOf(call, reply, true));
    };
    begin(call, m_takeTimeoutMs, "Begin",
          {kOwner, reason, QStringLiteral(R"({"release_audio":true,"resume":true})")},
          [this, call, reason, done, wanted, withOptions](const QDBusMessage &reply) {
              const bool older = reply.errorName() == kUnknownMethod;
              if (!older && reply.errorName() != kInvalidArgs)
                  withOptions(reply);
              else if (!wanted())
                  done(std::nullopt); // refused, so nothing began
              else if (older)
                  begin(call, m_timeoutMs, "Begin", {kOwner, reason},
                        [this, call, done](const QDBusMessage &plain) { done(holdOf(call, plain, false)); });
              else
                  begin(call, m_takeTimeoutMs, "Begin",
                        {kOwner, reason, QStringLiteral(R"({"release_audio":true})")}, withOptions);
          });
    return call;
}

quint64 BridgeClient::guard(const QString &reason, std::function<void(std::optional<Hold>)> done) {
    const quint64 call = ++m_calls;
    begin(call, m_timeoutMs, "Guard", {kOwner, reason},
          [this, call, done](const QDBusMessage &reply) { done(holdOf(call, reply, false)); });
    return call;
}

void BridgeClient::end(const QString &id, std::function<void()> done) {
    if (m_ended.contains(id)) {
        if (done)
            done();
        return;
    }
    m_ended.insert(id);
    qCInfo(lcBridge) << "media interruption ended";
    callFor(kEndTimeoutMs, kInterruptions, "End", {id}, [this, done](const QDBusMessage &reply) {
        if (isError(reply))
            qCWarning(lcBridge) << "the bridge did not confirm the end:" << reply.errorName();
        if (done)
            done();
        settle();
    });
}

void BridgeClient::retryReconcile() {
    if (!m_postponed || m_waiting > 0 || !m_late.isEmpty())
        return;
    m_postponed = false;
    m_unsettled = true;
    settle();
}

void BridgeClient::settle() {
    if (!m_unsettled || m_waiting > 0 || !m_late.isEmpty())
        return;
    m_unsettled = false;
    m_postponed = false;
    Q_EMIT reconcileNeeded();
}

void BridgeClient::reconcile(const QSet<QString> &held) {
    call(kInterruptions, "List", {}, [this, held, begun = m_begun](const QDBusMessage &reply) {
        if (isError(reply)) {
            qCInfo(lcBridge) << "what the bridge holds is not known:" << reply.errorName();
            postponeReconcile();
            return;
        }
        // The list may show an interruption that began since, whose id `held` cannot have.
        if (m_begun != begun) {
            m_unsettled = true;
            settle();
            return;
        }
        const QByteArray list = reply.arguments().value(0).toString().toUtf8();
        for (const QJsonValue &value : QJsonDocument::fromJson(list).array()) {
            const QJsonObject entry = value.toObject();
            const QString id = entry.value(QStringLiteral("id")).toString();
            if (entry.value(QStringLiteral("owner")) == kOwner && !id.isEmpty() && !held.contains(id))
                end(id, {});
        }
    });
}

void BridgeClient::forward(const QJsonObject &request, std::function<void(std::optional<Error>)> done) {
    const QString text = QString::fromUtf8(QJsonDocument(request).toJson(QJsonDocument::Compact));
    call("org.bigscreen.Bridge.Requests", "Glance", {text}, [done](const QDBusMessage &reply) {
        if (reply.type() != QDBusMessage::ReplyMessage) {
            done(callError(reply));
            return;
        }
        done(envelopeError(reply.arguments().value(0).toString(),
                           QStringLiteral("the bridge gave an answer that is not understood")));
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
        done(envelopeError(reply.arguments().value(0).toString(),
                           QStringLiteral("the bridge gave an answer that is not understood")));
    });
}

} // namespace glance
