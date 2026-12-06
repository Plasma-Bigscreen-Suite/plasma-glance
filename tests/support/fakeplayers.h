// A fake MPRIS player and a fake Plasma Ambient, each on its own connection to the test's private
// bus. Every call is recorded; `reply` decides the answer (a D-Bus error name when it starts with
// "org.", "org.silent" for no answer at all).
#pragma once

#include <QDBusAbstractAdaptor>
#include <QDBusConnection>
#include <QDBusMessage>
#include <QStringList>

namespace testing {

// Answers `message` with `reply` (see above); returns what the method itself returns.
inline QString answerFake(const QDBusConnection &bus, const QDBusMessage &message, const QString &reply) {
    if (!reply.startsWith(QLatin1String("org.")))
        return reply;
    message.setDelayedReply(true);
    if (reply != QLatin1String("org.silent"))
        bus.send(message.createErrorReply(reply, QStringLiteral("fake error")));
    return QString();
}

class FakeService : public QObject {
    Q_OBJECT

public:
    FakeService(const QString &name, const QString &path)
        : m_name(name), m_path(path),
          m_bus(QDBusConnection::connectToBus(QDBusConnection::SessionBus, name)) {}
    ~FakeService() override {
        stop();
        QDBusConnection::disconnectFromBus(m_name);
    }
    bool start() {
        return m_bus.registerObject(m_path, this, QDBusConnection::ExportAdaptors) &&
               m_bus.registerService(m_name);
    }
    void stop() {
        m_bus.unregisterService(m_name);
        m_bus.unregisterObject(m_path);
    }
    QString answer(const QDBusMessage &message) {
        calls.append(message.member() + QLatin1Char(' ') + message.arguments().value(0).toString());
        return answerFake(m_bus, message, reply);
    }

    QString reply;
    QStringList calls;

private:
    QString m_name;
    QString m_path;
    QDBusConnection m_bus;
};

class FakeMprisPlayer : public QDBusAbstractAdaptor {
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.mpris.MediaPlayer2.Player")
public:
    explicit FakeMprisPlayer(FakeService *service) : QDBusAbstractAdaptor(service), m_service(service) {}
public Q_SLOTS:
    void PlayPause(const QDBusMessage &message) { m_service->answer(message); }
    void Stop(const QDBusMessage &message) { m_service->answer(message); }
    void Seek(qlonglong offset, const QDBusMessage &message) {
        Q_UNUSED(offset);
        m_service->answer(message);
    }

private:
    FakeService *m_service;
};

// org.mpris.MediaPlayer2.<name>; `reply` empty answers every call.
struct FakeMpris : FakeService {
    explicit FakeMpris(const QString &name = QStringLiteral("test"))
        : FakeService(QStringLiteral("org.mpris.MediaPlayer2.") + name,
                      QStringLiteral("/org/mpris/MediaPlayer2")) {
        new FakeMprisPlayer(this);
    }
};

class FakeAmbientAdaptor : public QDBusAbstractAdaptor {
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.bigscreen.Ambient")
public:
    explicit FakeAmbientAdaptor(FakeService *service) : QDBusAbstractAdaptor(service), m_service(service) {}
public Q_SLOTS:
    QString Execute(const QString &request, const QDBusMessage &message) {
        Q_UNUSED(request);
        return m_service->answer(message);
    }

private:
    FakeService *m_service;
};

struct FakeAmbient : FakeService {
    FakeAmbient()
        : FakeService(QStringLiteral("org.bigscreen.Ambient"), QStringLiteral("/org/bigscreen/Ambient")) {
        reply = QStringLiteral("{\"id\":\"\",\"ok\":true,\"result\":{}}");
        new FakeAmbientAdaptor(this);
    }
};

} // namespace testing
