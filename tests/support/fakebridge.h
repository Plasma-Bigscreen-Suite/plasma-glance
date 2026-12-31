// A fake Bigscreen Bridge on its own connection to the test's private bus: the interfaces Glance
// uses (Interruptions, Requests, Status, Control), each switchable, every call recorded.
#pragma once

#include "seq.h"

#include <QDBusAbstractAdaptor>
#include <QDBusConnection>
#include <QDBusMessage>
#include <QJsonArray>
#include <QJsonObject>
#include <QList>
#include <QObject>

namespace testing {

class FakeBridge;

class FakeInterruptions : public QDBusAbstractAdaptor {
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.bigscreen.Bridge.Interruptions")
public:
    FakeInterruptions(FakeBridge *bridge);
public Q_SLOTS:
    QString Begin(const QString &owner, const QString &reason, const QDBusMessage &message);
    QString Begin(const QString &owner, const QString &reason, const QString &options,
                  const QDBusMessage &message);
    QString Guard(const QString &owner, const QString &reason, const QDBusMessage &message);
    void End(const QString &id, const QDBusMessage &message);
    void End(const QString &id, const QString &options, const QDBusMessage &message);
    QString List(const QDBusMessage &message);

private:
    // Begins an interruption and answers with its id, or with the result of a Begin with options.
    QString start(const QString &method, const QDBusMessage &message, bool withOptions);
    QString refuse(const QDBusMessage &message, const QString &error);
    FakeBridge *m_bridge;
};

class FakeRequests : public QDBusAbstractAdaptor {
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.bigscreen.Bridge.Requests")
public:
    FakeRequests(FakeBridge *bridge);
public Q_SLOTS:
    QString Glance(const QString &request, const QDBusMessage &message);

private:
    FakeBridge *m_bridge;
};

class FakeStatus : public QDBusAbstractAdaptor {
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.bigscreen.Bridge.Status")
public:
    FakeStatus(FakeBridge *bridge);
public Q_SLOTS:
    QString Status();
Q_SIGNALS:
    void StatusChanged();

private:
    FakeBridge *m_bridge;
};

class FakeControl : public QDBusAbstractAdaptor {
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.bigscreen.Bridge.Control")
public:
    FakeControl(FakeBridge *bridge);
public Q_SLOTS:
    QString Execute(const QString &request, const QDBusMessage &message);

private:
    FakeBridge *m_bridge;
};

struct BridgeInterfaces {
    bool interruptions = true;
    bool guard = true;
    bool requests = true;
    bool status = true;
    bool control = true;
};

class FakeBridge : public QObject {
    Q_OBJECT

public:
    explicit FakeBridge(BridgeInterfaces interfaces = {},
                        const QString &connectionName = QStringLiteral("fake-bridge"));
    ~FakeBridge() override;

    // Takes org.bigscreen.Bridge; false when that failed.
    bool start();
    // Waits in the queue for the name, so it takes over without a gap when the owner stops.
    bool startQueued();
    // Gives the name up (the bridge stopped).
    void stop();
    QString uniqueName() const { return m_bus.baseService(); }

    // Begin/Guard answers are held until release() while true.
    bool holdBegin = false;
    // So are errors, which are not held otherwise.
    bool holdErrors = false;
    // Begin/Guard never answer (the caller times out) while true.
    bool silentBegin = false;
    // Begin/Guard fail with this D-Bus error name when set.
    QString beginError;
    // A bridge before 0.14: Begin takes no options.
    bool noOptions = false;
    // Bridge 0.14: Begin does not know the option `resume`.
    bool noResume = false;
    // What the playing players answer a Begin that asks for the sound output: true, false or null.
    QJsonArray released;
    // Begin with options answers this when set.
    QString beginReply;
    // End never answers while true.
    bool silentEnd = false;
    void release();
    int pending() const { return static_cast<int>(m_held.size()); }

    // What Requests.Glance and Control.Execute answer; a D-Bus error name when it starts with "org.".
    QString requestsReply = QStringLiteral(R"({"id":"","ok":true,"result":{"delivered":true}})");
    QString controlReply = QStringLiteral(R"({"id":"","ok":true,"result":{}})");
    QJsonObject snapshot;
    void announceStatus();

    QStringList requests;
    QStringList controls;
    // Every Begin and Guard that arrived, also a refused one: its reason, then its options if any.
    QStringList begins;
    QStringList ended;
    int interruptions = 0;
    // What List answers, unless `listReply` is set.
    QList<QJsonObject> active;
    QString listReply;
    // List fails with this D-Bus error name when set.
    QString listError;
    BridgeInterfaces interfaces;

private:
    friend class FakeInterruptions;
    friend class FakeRequests;
    friend class FakeStatus;
    friend class FakeControl;

    QDBusConnection m_bus;
    QString m_connectionName;
    QList<QDBusMessage> m_held;
    // Answers `message` with `reply`, or with a D-Bus error when `reply` is an error name.
    QString answer(const QDBusMessage &message, const QString &reply);
};

} // namespace testing
