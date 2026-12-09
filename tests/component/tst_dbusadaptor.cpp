#include "dbusadaptor.h"
#include "harness.h"

#include <QDBusConnectionInterface>
#include <QDBusPendingCall>
#include <QDBusVariant>

using namespace testing;

namespace {

// Collects the signals a client sees.
class Listener : public QObject {
    Q_OBJECT

public:
    QStringList changedStates;
    int stateChanged = 0;
    // OverlayEvent payloads and, in one list with StateChanged, the order they came in.
    QList<QJsonObject> events;
    QStringList order;

public Q_SLOTS:
    void onStateChanged() {
        ++stateChanged;
        order.append(QStringLiteral("StateChanged"));
    }
    void onOverlayEvent(const QString &event) {
        events.append(QJsonDocument::fromJson(event.toUtf8()).object());
        order.append(QStringLiteral("OverlayEvent ") +
                     events.last().value(QStringLiteral("event")).toString());
    }
    void onProperties(const QString &interface, const QVariantMap &changed, const QStringList &) {
        if (interface == QLatin1String(glance::kGlanceService))
            changedStates.append(changed.value(QStringLiteral("State")).toString());
    }
};

// The service answers on this thread's event loop, so a blocking call would never get its answer.
QDBusMessage callAsync(const QDBusConnection &bus, const QDBusMessage &message) {
    QDBusPendingCall call = bus.asyncCall(message, 5000);
    if (!QTest::qWaitFor([&] { return call.isFinished(); }, 10000))
        return QDBusMessage();
    return call.reply();
}

QVariant busProperty(const QDBusConnection &bus, const QString &name) {
    QDBusMessage get = QDBusMessage::createMethodCall(
        QLatin1String(glance::kGlanceService), QLatin1String(glance::kGlancePath),
        QStringLiteral("org.freedesktop.DBus.Properties"), QStringLiteral("Get"));
    get << QLatin1String(glance::kGlanceService) << name;
    return callAsync(bus, get).arguments().value(0).value<QDBusVariant>().variant();
}

QJsonObject execute(const QDBusConnection &bus, const QByteArray &request) {
    QDBusMessage message = QDBusMessage::createMethodCall(
        QLatin1String(glance::kGlanceService), QLatin1String(glance::kGlancePath),
        QLatin1String(glance::kGlanceService), QStringLiteral("Execute"));
    message << QString::fromUtf8(request);
    const QDBusMessage reply = callAsync(bus, message);
    return QJsonDocument::fromJson(reply.arguments().value(0).toString().toUtf8()).object();
}

} // namespace

class DBusAdaptorTest : public QObject {
    Q_OBJECT

private Q_SLOTS:
    void init() {
        h = std::make_unique<Harness>();
        new glance::DBusAdaptor(h->service.get(), QDBusConnection::sessionBus(), QStringLiteral("1.2.3"));
        QDBusConnection bus = QDBusConnection::sessionBus();
        QCOMPARE(glance::registerOnBus(bus, h->service.get()), glance::Registration::Registered);
        client = QDBusConnection::connectToBus(QDBusConnection::SessionBus, QStringLiteral("client"));
        QVERIFY(client.isConnected());
    }

    void cleanup() {
        QDBusConnection::sessionBus().unregisterService(QLatin1String(glance::kGlanceService));
        QDBusConnection::sessionBus().unregisterObject(QLatin1String(glance::kGlancePath));
        client = QDBusConnection(QString());
        QDBusConnection::disconnectFromBus(QStringLiteral("client"));
        h.reset();
    }

    void openSettingsOnTheLocalInterface() {
        bool open = true;
        int calls = 0;
        int closes = 0;
        new glance::LocalAdaptor(
            h->service.get(), QDBusConnection::sessionBus(),
            [&] {
                ++calls;
                return open;
            },
            [&] { ++closes; });
        const auto call = [this](const QString &interface,
                                 const QString &method = QStringLiteral("OpenSettings")) {
            return callAsync(client, QDBusMessage::createMethodCall(QLatin1String(glance::kGlanceService),
                                                                    QLatin1String(glance::kGlancePath),
                                                                    interface, method));
        };
        QCOMPARE(call(QStringLiteral("org.bigscreen.Glance.Local"), QStringLiteral("CloseSettings")).type(),
                 QDBusMessage::ReplyMessage);
        QCOMPARE(closes, 1);
        QCOMPARE(call(QStringLiteral("org.bigscreen.Glance.Local")).type(), QDBusMessage::ReplyMessage);
        QCOMPARE(calls, 1);
        open = false;
        const QDBusMessage locked = call(QStringLiteral("org.bigscreen.Glance.Local"));
        QCOMPARE(locked.errorName(), QStringLiteral("org.bigscreen.Glance.Error.Locked"));
        QCOMPARE(locked.errorMessage(), QStringLiteral("the session is locked"));
        // Not on the interface the bridge forwards to.
        QCOMPARE(call(QLatin1String(glance::kGlanceService)).type(), QDBusMessage::ErrorMessage);
        QCOMPARE(calls, 2);
    }

    void properties() {
        QCOMPARE(busProperty(client, QStringLiteral("Protocol")).toUInt(), 1u);
        QCOMPARE(busProperty(client, QStringLiteral("Version")).toString(), QStringLiteral("1.2.3"));
        QCOMPARE(busProperty(client, QStringLiteral("State")).toString(), QStringLiteral("idle"));
    }

    void executeRepliesAndSignals() {
        Listener listener;
        QVERIFY(client.connect(QLatin1String(glance::kGlanceService), QLatin1String(glance::kGlancePath),
                               QLatin1String(glance::kGlanceService), QStringLiteral("StateChanged"),
                               &listener, SLOT(onStateChanged())));
        QVERIFY(client.connect(QLatin1String(glance::kGlanceService), QLatin1String(glance::kGlancePath),
                               QStringLiteral("org.freedesktop.DBus.Properties"),
                               QStringLiteral("PropertiesChanged"), &listener,
                               SLOT(onProperties(QString, QVariantMap, QStringList))));
        const QJsonObject answer = execute(client, QJsonDocument(notify(QStringLiteral("a"))).toJson());
        QCOMPARE(answer.value(QStringLiteral("id")).toString(), QStringLiteral("a"));
        QCOMPARE(answer.value(QStringLiteral("ok")).toBool(), true);
        QTRY_COMPARE(listener.stateChanged, 1);
        QTRY_COMPARE(listener.changedStates, QStringList{QStringLiteral("passive")});
        QCOMPARE(busProperty(client, QStringLiteral("State")).toString(), QStringLiteral("passive"));
        // A person on the client connection sent it.
        QCOMPARE(h->service->engine().active()->person, true);
    }

    // Home Assistant follows the doorbell overlay: shown, expanded, dismissed by its key, each event
    // before the StateChanged of the same change.
    void overlayEventsOnTheBus() {
        Listener listener;
        QVERIFY(client.connect(QLatin1String(glance::kGlanceService), QLatin1String(glance::kGlancePath),
                               QLatin1String(glance::kGlanceService), QStringLiteral("StateChanged"),
                               &listener, SLOT(onStateChanged())));
        QVERIFY(client.connect(QLatin1String(glance::kGlanceService), QLatin1String(glance::kGlancePath),
                               QLatin1String(glance::kGlanceService), QStringLiteral("OverlayEvent"),
                               &listener, SLOT(onOverlayEvent(QString))));
        execute(client, QJsonDocument(
                            notify(QStringLiteral("a"), {{QStringLiteral("key"), QStringLiteral("doorbell")},
                                                         {QStringLiteral("duration"), 0}}))
                            .toJson());
        execute(client, QJsonDocument(command(QStringLiteral("b"), QStringLiteral("expand"),
                                              {{QStringLiteral("key"), QStringLiteral("doorbell")}}))
                            .toJson());
        execute(client, QJsonDocument(command(QStringLiteral("c"), QStringLiteral("dismiss"),
                                              {{QStringLiteral("key"), QStringLiteral("doorbell")}}))
                            .toJson());
        QTRY_COMPARE(listener.order,
                     (QStringList{QStringLiteral("OverlayEvent shown"), QStringLiteral("StateChanged"),
                                  QStringLiteral("OverlayEvent expanded"), QStringLiteral("StateChanged"),
                                  QStringLiteral("OverlayEvent dismissed"), QStringLiteral("StateChanged")}));
        const QJsonObject dismissed = listener.events.last();
        QCOMPARE(dismissed.value(QStringLiteral("overlay_id")).toString(), QStringLiteral("t-1"));
        QCOMPARE(dismissed.value(QStringLiteral("key")).toString(), QStringLiteral("doorbell"));
        QCOMPARE(dismissed.value(QStringLiteral("presentation")).toString(), QStringLiteral("fullscreen"));
        // The client is not the bridge: a person's command.
        QCOMPARE(dismissed.value(QStringLiteral("reason")).toString(), QStringLiteral("user"));
    }

    void oversizedRequestHasEmptyId() {
        QJsonObject request = notify(QStringLiteral("big"));
        request.insert(QStringLiteral("padding"), QString(17 * 1024, QLatin1Char('x')));
        const QJsonObject answer = execute(client, QJsonDocument(request).toJson());
        QCOMPARE(answer.value(QStringLiteral("id")).toString(), QString());
        QCOMPARE(codeOf(answer), QStringLiteral("invalid_request"));
    }

    void secondInstanceFindsTheNameTaken() {
        QDBusConnection other =
            QDBusConnection::connectToBus(QDBusConnection::SessionBus, QStringLiteral("other"));
        QObject service;
        QCOMPARE(glance::registerOnBus(other, &service), glance::Registration::NameTaken);
        // The object was taken back, so the path can be registered again.
        QVERIFY(other.registerObject(QLatin1String(glance::kGlancePath), &service));
        // Registering an object twice on one connection fails.
        QCOMPARE(glance::registerOnBus(other, &service), glance::Registration::Failed);
        other.unregisterObject(QLatin1String(glance::kGlancePath));
        QDBusConnection::disconnectFromBus(QStringLiteral("other"));
    }

    void registrationReport() {
        FILE *out = std::tmpfile();
        FILE *err = std::tmpfile();
        QCOMPARE(glance::reportRegistration(glance::Registration::NameTaken, out, err), 0);
        QCOMPARE(glance::reportRegistration(glance::Registration::Failed, out, err), 3);
        std::rewind(out);
        std::rewind(err);
        char line[128] = {};
        QVERIFY(std::fgets(line, sizeof line, out));
        QCOMPARE(QByteArray(line), QByteArray("plasma-glance is already running\n"));
        QVERIFY(std::fgets(line, sizeof line, err));
        QCOMPARE(QByteArray(line), QByteArray("plasma-glance-service: cannot register on the session bus\n"));
        std::fclose(out);
        std::fclose(err);
    }

private:
    std::unique_ptr<Harness> h;
    QDBusConnection client{QString()};
};

QTEST_MAIN(DBusAdaptorTest)
#include "tst_dbusadaptor.moc"
