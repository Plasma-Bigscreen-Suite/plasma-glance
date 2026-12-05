// ControlsBackend against a fake bridge, a fake MPRIS player and a fake Ambient on a private bus.
#include "bridgeclient.h"
#include "controlsbackend.h"
#include "fakebridge.h"
#include "fakeplayers.h"
#include "settingsstore.h"

#include <QFile>
#include <QJsonDocument>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>

using namespace testing;
using namespace glance;

namespace {

std::optional<Error> runOnce(ControlsBackend &backend, const ControlAction &action) {
    std::optional<Error> result;
    bool done = false;
    backend.run(action, [&](std::optional<Error> error) {
        result = error;
        done = true;
    });
    if (!QTest::qWaitFor([&] { return done; }, 10000))
        qFatal("the action never finished");
    return result;
}

ControlAction mpris(const QString &method, qint64 offset = 0) {
    ControlAction action;
    action.kind = ControlAction::Mpris;
    action.busName = QStringLiteral("org.mpris.MediaPlayer2.test");
    action.method = method;
    action.seekOffsetUs = offset;
    return action;
}

ControlAction bridgeCommand(const QJsonObject &command) {
    ControlAction action;
    action.kind = ControlAction::BridgeControl;
    action.command = command;
    return action;
}

ControlAction ofKind(ControlAction::Kind kind) {
    ControlAction action;
    action.kind = kind;
    return action;
}

QJsonObject snapshot(const QString &title) {
    return {{QStringLiteral("now_playing"), QJsonObject{{QStringLiteral("title"), title}}}};
}

struct Setup {
    explicit Setup(int timeoutMs = 1500, int refreshMs = 10000)
        : settings(dir.path()), bridge(QDBusConnection::sessionBus(), timeoutMs),
          backend(QDBusConnection::sessionBus(), &bridge, &settings, timeoutMs, refreshMs) {}

    QTemporaryDir dir;
    SettingsStore settings;
    BridgeClient bridge;
    ControlsBackend backend;
};

} // namespace

class ControlsBackendTest : public QObject {
    Q_OBJECT

private Q_SLOTS:
    void readsStatusAndFollowsSignal() {
        FakeBridge fake;
        fake.snapshot = snapshot(QStringLiteral("One"));
        QVERIFY(fake.start());
        Setup s;
        QTRY_VERIFY(s.backend.input().bridgePresent);
        QTRY_VERIFY(s.backend.input().bridgeControl);
        QVERIFY(s.backend.input().bridgeRequests);
        // Nothing is read while no panel is open.
        QTest::qWait(100);
        QCOMPARE(s.backend.input().snapshot, QJsonObject());
        s.backend.setActive(true);
        s.backend.setActive(true);
        QVERIFY(s.backend.active());
        QTRY_COMPARE(s.backend.input().snapshot, snapshot(QStringLiteral("One")));
        fake.snapshot = snapshot(QStringLiteral("Two"));
        fake.announceStatus();
        QTRY_COMPARE(s.backend.input().snapshot, snapshot(QStringLiteral("Two")));
        // Closed: the snapshot is forgotten and StatusChanged is not followed.
        s.backend.setActive(false);
        s.backend.setActive(false);
        QCOMPARE(s.backend.input().snapshot, QJsonObject());
        fake.announceStatus();
        QTest::qWait(100);
        QCOMPARE(s.backend.input().snapshot, QJsonObject());
        // The bridge goes away while the panel is open: what it said is gone.
        s.backend.setActive(true);
        QTRY_COMPARE(s.backend.input().snapshot, snapshot(QStringLiteral("Two")));
        fake.stop();
        QTRY_VERIFY(!s.backend.input().bridgePresent);
        QCOMPARE(s.backend.input().snapshot, QJsonObject());
    }

    void pollsWhileActive() {
        FakeBridge fake;
        fake.snapshot = snapshot(QStringLiteral("One"));
        QVERIFY(fake.start());
        Setup s(1500, 50);
        QTRY_VERIFY(s.backend.input().bridgePresent);
        s.backend.setActive(true);
        QTRY_COMPARE(s.backend.input().snapshot, snapshot(QStringLiteral("One")));
        // No StatusChanged: the periodic read finds it.
        fake.snapshot = snapshot(QStringLiteral("Two"));
        QTRY_COMPARE(s.backend.input().snapshot, snapshot(QStringLiteral("Two")));
    }

    void statusMissingIsEmpty() {
        BridgeInterfaces interfaces;
        interfaces.status = false;
        FakeBridge fake(interfaces);
        fake.snapshot = snapshot(QStringLiteral("One"));
        QVERIFY(fake.start());
        Setup s;
        QTRY_VERIFY(s.backend.input().bridgeControl);
        QSignalSpy changed(&s.backend, &ControlsBackend::changed);
        s.backend.setActive(true);
        QTest::qWait(200);
        QCOMPARE(s.backend.input().snapshot, QJsonObject());
        QCOMPARE(changed.size(), 0);
    }

    void camerasFromSettings() {
        Setup s;
        QCOMPARE(s.backend.input().cameras, QStringList());
        QSignalSpy changed(&s.backend, &ControlsBackend::changed);
        QFile file(s.dir.path() + QStringLiteral("/settings.json"));
        QVERIFY(file.open(QIODevice::WriteOnly));
        file.write("{\"cameras\": [\"camera.front_door\"]}");
        file.close();
        QVERIFY(changed.wait(5000));
        QCOMPARE(s.backend.input().cameras, QStringList{QStringLiteral("camera.front_door")});
    }

    void ambientPresence() {
        FakeAmbient ambient;
        QVERIFY(ambient.start());
        Setup s;
        QVERIFY(s.backend.input().ambientPresent);
        ambient.stop();
        QTRY_VERIFY(!s.backend.input().ambientPresent);
        QVERIFY(ambient.start());
        QTRY_VERIFY(s.backend.input().ambientPresent);
    }

    void mprisPlayPauseStopSeek() {
        FakeMpris player;
        QVERIFY(player.start());
        Setup s;
        QVERIFY(!runOnce(s.backend, mpris(QStringLiteral("PlayPause"))));
        QVERIFY(!runOnce(s.backend, mpris(QStringLiteral("Stop"))));
        QVERIFY(!runOnce(s.backend, mpris(QStringLiteral("Seek"), -30000000)));
        QCOMPARE(player.calls, (QStringList{QStringLiteral("PlayPause "), QStringLiteral("Stop "),
                                            QStringLiteral("Seek -30000000")}));
    }

    void controlExecuteCommands() {
        FakeBridge fake;
        fake.snapshot = snapshot(QStringLiteral("One"));
        QVERIFY(fake.start());
        Setup s;
        QTRY_VERIFY(s.backend.input().bridgeControl);
        s.backend.setActive(true);
        QTRY_COMPARE(s.backend.input().snapshot, snapshot(QStringLiteral("One")));
        fake.snapshot = snapshot(QStringLiteral("Muted"));
        QVERIFY(!runOnce(s.backend, bridgeCommand({{QStringLiteral("command"), QStringLiteral("mute")}})));
        const QJsonObject sent = QJsonDocument::fromJson(fake.controls.value(0).toUtf8()).object();
        QCOMPARE(sent.value(QStringLiteral("command")).toString(), QStringLiteral("mute"));
        QVERIFY(!sent.value(QStringLiteral("id")).toString().isEmpty());
        // The change shows at once.
        QTRY_COMPARE(s.backend.input().snapshot, snapshot(QStringLiteral("Muted")));
    }

    void ambientStart() {
        FakeAmbient ambient;
        QVERIFY(ambient.start());
        Setup s;
        QVERIFY(!runOnce(s.backend, ofKind(ControlAction::AmbientStart)));
        QCOMPARE(ambient.calls.size(), 1);
        QVERIFY(ambient.calls.first().startsWith(QStringLiteral("Execute ")));
        const QJsonObject sent = QJsonDocument::fromJson(ambient.calls.first().mid(8).toUtf8()).object();
        QCOMPARE(sent.value(QStringLiteral("command")).toString(), QStringLiteral("start"));
        QCOMPARE(sent.value(QStringLiteral("reason")).toString(), QStringLiteral("tv_controls"));
        QVERIFY(!sent.value(QStringLiteral("id")).toString().isEmpty());
    }

    void otherKindsDoNothing() {
        Setup s;
        QVERIFY(!runOnce(s.backend, ofKind(ControlAction::None)));
        QVERIFY(!runOnce(s.backend, ofKind(ControlAction::OpenCamera)));
    }

    void errorsBecomeMessages() {
        FakeMpris player;
        player.reply = QStringLiteral("org.freedesktop.DBus.Error.Failed");
        QVERIFY(player.start());
        FakeAmbient ambient;
        ambient.reply = QStringLiteral("{\"id\":\"\",\"ok\":false,\"error\":{\"code\":\"locked\",\"message\":"
                                       "\"the session is locked\"}}");
        QVERIFY(ambient.start());
        FakeBridge fake;
        fake.controlReply = QStringLiteral("org.freedesktop.DBus.Error.UnknownMethod");
        QVERIFY(fake.start());
        Setup s;
        QTRY_VERIFY(s.backend.input().bridgePresent);
        auto error = runOnce(s.backend, mpris(QStringLiteral("Stop")));
        QCOMPARE(error->code, ErrorCode::Unavailable);
        QCOMPARE(error->message, QStringLiteral("The player could not do that"));
        error = runOnce(s.backend, ofKind(ControlAction::AmbientStart));
        QCOMPARE(error->code, ErrorCode::Locked);
        QCOMPARE(error->message, QStringLiteral("the session is locked"));
        ambient.reply = QStringLiteral("nonsense");
        error = runOnce(s.backend, ofKind(ControlAction::AmbientStart));
        QCOMPARE(error->message, QStringLiteral("Plasma Ambient gave an answer that is not understood"));
        error = runOnce(s.backend, bridgeCommand({{QStringLiteral("command"), QStringLiteral("mute")}}));
        QCOMPARE(error->code, ErrorCode::Unsupported);
        // Nobody there.
        player.stop();
        ambient.stop();
        error = runOnce(s.backend, mpris(QStringLiteral("Stop")));
        QCOMPARE(error->message, QStringLiteral("The player could not do that"));
        error = runOnce(s.backend, ofKind(ControlAction::AmbientStart));
        QCOMPARE(error->code, ErrorCode::Unavailable);
        QCOMPARE(error->message, QStringLiteral("Plasma Ambient is not running"));
    }

    void timeouts() {
        FakeMpris player;
        player.reply = QStringLiteral("org.silent");
        QVERIFY(player.start());
        FakeAmbient ambient;
        ambient.reply = QStringLiteral("org.silent");
        QVERIFY(ambient.start());
        Setup s(200);
        auto error = runOnce(s.backend, mpris(QStringLiteral("PlayPause")));
        QCOMPARE(error->code, ErrorCode::Timeout);
        QCOMPARE(error->message, QStringLiteral("The player did not answer in time"));
        error = runOnce(s.backend, ofKind(ControlAction::AmbientStart));
        QCOMPARE(error->code, ErrorCode::Timeout);
        QCOMPARE(error->message, QStringLiteral("Plasma Ambient did not answer in time"));
    }

    void goneBeforeTheAnswer() {
        FakeBridge fake;
        fake.snapshot = snapshot(QStringLiteral("One"));
        fake.controlReply = QStringLiteral("org.silent");
        QVERIFY(fake.start());
        QTemporaryDir dir;
        SettingsStore settings(dir.path());
        BridgeClient bridge(QDBusConnection::sessionBus(), 300);
        QTRY_VERIFY(bridge.present());
        std::optional<Error> result;
        bool done = false;
        auto backend =
            std::make_unique<ControlsBackend>(QDBusConnection::sessionBus(), &bridge, &settings, 300);
        backend->setActive(true);
        backend->run(bridgeCommand({{QStringLiteral("command"), QStringLiteral("mute")}}),
                     [&](std::optional<Error> error) {
                         result = error;
                         done = true;
                     });
        // The status read and the command are still under way when the backend goes.
        backend.reset();
        QTRY_VERIFY(done);
        QCOMPARE(result->code, ErrorCode::Timeout);
    }
};

QTEST_MAIN(ControlsBackendTest)
#include "tst_controlsbackend.moc"
