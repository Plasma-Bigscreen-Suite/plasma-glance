#include "bridgeclient.h"
#include "fakebridge.h"
#include "fakescreensaver.h"
#include "layershellsurface.h"
#include "lockmonitor.h"
#include "settingsstore.h"
#include "surface.h"
#include "unixsignals.h"

#include <QElapsedTimer>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>
#include <QWindow>

#include <LayerShellQt/Window>

#include <csignal>

using namespace testing;
using glance::BridgeClient;
using glance::ErrorCode;

namespace {

std::optional<glance::Error> forwardOnce(BridgeClient &client, const QJsonObject &request = {}) {
    std::optional<glance::Error> result;
    bool done = false;
    client.forward(request, [&](std::optional<glance::Error> error) {
        result = error;
        done = true;
    });
    if (!QTest::qWaitFor([&] { return done; }, 10000))
        qFatal("forward never answered");
    return result;
}

std::optional<glance::Error> controlOnce(BridgeClient &client, const QJsonObject &command) {
    std::optional<glance::Error> result;
    bool done = false;
    client.control(command, [&](std::optional<glance::Error> error) {
        result = error;
        done = true;
    });
    if (!QTest::qWaitFor([&] { return done; }, 10000))
        qFatal("control never answered");
    return result;
}

std::optional<QJsonObject> statusOnce(BridgeClient &client) {
    std::optional<QJsonObject> result;
    bool done = false;
    client.status([&](std::optional<QJsonObject> snapshot) {
        result = snapshot;
        done = true;
    });
    if (!QTest::qWaitFor([&] { return done; }, 10000))
        qFatal("status never answered");
    return result;
}

using Hold = glance::Hold;

std::optional<Hold> takeOnce(BridgeClient &client) {
    std::optional<Hold> result;
    bool done = false;
    client.take(QStringLiteral("test"), [&](std::optional<Hold> hold) {
        result = hold;
        done = true;
    });
    if (!QTest::qWaitFor([&] { return done; }, 10000))
        qFatal("take never answered");
    return result;
}

std::optional<Hold> guardOnce(BridgeClient &client) {
    std::optional<Hold> result;
    bool done = false;
    client.guard(QStringLiteral("test"), [&](std::optional<Hold> hold) {
        result = hold;
        done = true;
    });
    if (!QTest::qWaitFor([&] { return done; }, 10000))
        qFatal("guard never answered");
    return result;
}

const QString kAll = QStringLiteral(R"(test {"release_audio":true,"resume":true})");
const QString kReleaseOnly = QStringLiteral(R"(test {"release_audio":true})");

void write(const QString &path, const QByteArray &bytes) {
    QFile file(path);
    QVERIFY(file.open(QIODevice::WriteOnly | QIODevice::Truncate));
    file.write(bytes);
}

} // namespace

class AdaptersTest : public QObject {
    Q_OBJECT

private Q_SLOTS:
    void init() { clearCalls(); }

    // ---- BridgeClient ----

    void introspection() {
        const auto all = glance::featuresFromIntrospection(QStringLiteral(
            "<node><interface name=\"org.bigscreen.Bridge.Interruptions\"/>"
            "<interface name=\"org.bigscreen.Bridge.Requests\"/><interface "
            "name=\"org.bigscreen.Bridge.Control\"/>"
            "<interface name=\"org.bigscreen.Bridge.Status\"/><interface name=\"org.example.Other\"/>"
            "<node name=\"child\"/></node>"));
        QVERIFY(all.interruptions && all.requests && all.control && all.status);
        QCOMPARE(glance::featuresFromIntrospection(QStringLiteral("not xml")), glance::BridgeFeatures());
    }

    void absentBridge() {
        BridgeClient client(QDBusConnection::sessionBus(), 1500);
        QCOMPARE(client.timeoutMs(), 1500);
        QTest::qWait(50);
        QVERIFY(!client.present());
        QVERIFY(!client.isBridge(QString()));
        QVERIFY(!client.isBridge(QStringLiteral(":1.1")));
        QVERIFY(!takeOnce(client));
        QVERIFY(!guardOnce(client));
        QCOMPARE(forwardOnce(client)->code, ErrorCode::Unavailable);
        QCOMPARE(controlOnce(client, {})->code, ErrorCode::Unavailable);
        QVERIFY(!statusOnce(client));
        // Goes nowhere and does not fail.
        bool ended = false;
        client.end(QStringLiteral("x"), [&] { ended = true; });
        QTRY_VERIFY(ended);
    }

    void bridgeComesAndGoes() {
        BridgeClient client(QDBusConnection::sessionBus(), 1500);
        QSignalSpy present(&client, &BridgeClient::presentChanged);
        QSignalSpy features(&client, &BridgeClient::featuresChanged);
        BridgeInterfaces interfaces;
        interfaces.control = false;
        FakeBridge bridge(interfaces);
        QVERIFY(bridge.start());
        QTRY_VERIFY(client.present());
        QVERIFY(client.isBridge(bridge.uniqueName()));
        QTRY_COMPARE(features.size(), 1);
        QVERIFY(client.features().interruptions && client.features().requests && client.features().status);
        QVERIFY(!client.features().control);
        bridge.stop();
        QTRY_VERIFY(!client.present());
        QCOMPARE(present.size(), 2);
        QCOMPARE(features.size(), 2);
        QCOMPARE(client.features(), glance::BridgeFeatures());
    }

    void bridgeReplacedWithoutGap() {
        FakeBridge first;
        QVERIFY(first.start());
        BridgeClient client(QDBusConnection::sessionBus(), 1500);
        QTRY_VERIFY(client.features().control);
        QSignalSpy present(&client, &BridgeClient::presentChanged);
        QSignalSpy features(&client, &BridgeClient::featuresChanged);
        BridgeInterfaces older;
        older.control = false;
        FakeBridge second(older, QStringLiteral("second-bridge"));
        QVERIFY(second.startQueued());
        first.stop();
        QTRY_VERIFY(client.isBridge(second.uniqueName()));
        // Still present throughout; the new owner is introspected again.
        QTRY_VERIFY(!client.features().control);
        QCOMPARE(present.size(), 0);
        QCOMPARE(features.size(), 1);
        // A third owner with the same interfaces changes nothing.
        FakeBridge third(older, QStringLiteral("third-bridge"));
        QVERIFY(third.startQueued());
        second.stop();
        QTRY_VERIFY(client.isBridge(third.uniqueName()));
        QTest::qWait(100);
        QCOMPARE(features.size(), 1);
    }

    void bridgeAlreadyRunning() {
        FakeBridge bridge;
        QVERIFY(bridge.start());
        BridgeClient client(QDBusConnection::sessionBus(), 1500);
        QTRY_VERIFY(client.present());
        QTRY_VERIFY(client.features().control);
    }

    void interruptions() {
        FakeBridge bridge;
        QVERIFY(bridge.start());
        BridgeClient client(QDBusConnection::sessionBus(), 1500);
        QTRY_VERIFY(client.present());
        const auto taken = takeOnce(client);
        QVERIFY(taken);
        QCOMPARE(taken->id, QStringLiteral("i1"));
        QVERIFY(taken->options);
        const auto guarded = guardOnce(client);
        QVERIFY(guarded);
        QCOMPARE(guarded->id, QStringLiteral("i2"));
        QCOMPARE(bridge.begins, (QStringList{kAll, QStringLiteral("test")}));
        QCOMPARE(calls(), (QStringList{QStringLiteral("bridge.Begin"), QStringLiteral("bridge.Guard")}));
        bool ended = false;
        client.end(QStringLiteral("i1"), [&] { ended = true; });
        QTRY_VERIFY(ended);
        QCOMPARE(bridge.ended, QStringList{QStringLiteral("i1")});
        // Nobody has to wait for an End.
        client.end(QStringLiteral("i2"), {});
        QTRY_COMPARE(bridge.ended, (QStringList{QStringLiteral("i1"), QStringLiteral("i2")}));
    }

    void outputFromThePlayers_data() {
        QTest::addColumn<QJsonArray>("released");
        QTest::addColumn<int>("output");
        const QJsonValue null(QJsonValue::Null);
        QTest::newRow("nothing plays") << QJsonArray() << int(Hold::Free);
        QTest::newRow("closed") << QJsonArray{true, true} << int(Hold::Free);
        QTest::newRow("not confirmed") << QJsonArray{true, null, false} << int(Hold::Busy);
        QTest::newRow("cannot tell") << QJsonArray{true, null} << int(Hold::Unknown);
    }

    void outputFromThePlayers() {
        QFETCH(QJsonArray, released);
        QFETCH(int, output);
        FakeBridge bridge;
        bridge.released = released;
        QVERIFY(bridge.start());
        BridgeClient client(QDBusConnection::sessionBus(), 1500);
        const auto hold = takeOnce(client);
        QVERIFY(hold);
        QCOMPARE(int(hold->output), output);
    }

    void olderBridges() {
        FakeBridge bridge;
        QVERIFY(bridge.start());
        BridgeClient client(QDBusConnection::sessionBus(), 1500);
        QTRY_VERIFY(client.present());
        QSignalSpy unsettled(&client, &BridgeClient::reconcileNeeded);
        // Bridge 0.14: once more without `resume`.
        bridge.noResume = true;
        bridge.released = {true};
        auto hold = takeOnce(client);
        QVERIFY(hold && hold->options);
        QCOMPARE(int(hold->output), int(Hold::Free));
        QCOMPARE(bridge.begins, (QStringList{kAll, kReleaseOnly}));
        // Bridge 0.13: the plain Begin, which confirms nothing.
        bridge.begins.clear();
        bridge.noOptions = true;
        hold = takeOnce(client);
        QVERIFY(hold && !hold->options);
        QCOMPARE(hold->id, QStringLiteral("i2"));
        QCOMPARE(int(hold->output), int(Hold::Unknown));
        QCOMPARE(bridge.begins, (QStringList{kAll, QStringLiteral("test")}));
        QCOMPARE(unsettled.size(), 0);
        // InvalidArgs is answered with one more try, not with a third.
        bridge.begins.clear();
        bridge.beginError = QStringLiteral("org.freedesktop.DBus.Error.InvalidArgs");
        QVERIFY(!takeOnce(client));
        QCOMPARE(bridge.begins, (QStringList{kAll, kReleaseOnly}));
        // Nothing else is tried again.
        bridge.begins.clear();
        bridge.beginError = QStringLiteral("org.bigscreen.Bridge.Error.UnknownOwner");
        QVERIFY(!takeOnce(client));
        QCOMPARE(bridge.begins, QStringList{kAll});
        QCOMPARE(unsettled.size(), 0);
    }

    void beginTimesOut() {
        FakeBridge bridge;
        bridge.silentBegin = true;
        QVERIFY(bridge.start());
        // Each has its own time: with the other's, neither would answer before the test gives up.
        BridgeClient guards(QDBusConnection::sessionBus(), 200, 60000);
        BridgeClient takes(QDBusConnection::sessionBus(), 60000, 1200);
        QTRY_VERIFY(guards.present() && takes.present());
        QElapsedTimer timer;
        timer.start();
        QVERIFY(!guardOnce(guards));
        QVERIFY(timer.elapsed() >= 190);
        timer.restart();
        QVERIFY(!takeOnce(takes));
        QVERIFY(timer.elapsed() >= 1150);
    }

    // A bridge that has no room for one more began nothing: there is nothing to look up, and nothing
    // is asked a second time.
    void busyBridgeIsLeftAlone() {
        FakeBridge bridge;
        bridge.beginError = QStringLiteral("org.bigscreen.Bridge.Error.Busy");
        QVERIFY(bridge.start());
        BridgeClient client(QDBusConnection::sessionBus(), 1500);
        QTRY_VERIFY(client.present());
        QSignalSpy unsettled(&client, &BridgeClient::reconcileNeeded);
        QVERIFY(!takeOnce(client));
        QVERIFY(!guardOnce(client));
        QCOMPARE(bridge.begins, (QStringList{kAll, QStringLiteral("test")}));
        QTest::qWait(50);
        QCOMPARE(unsettled.size(), 0);
    }

    // What the bridge holds is looked up when it is first seen, but not before the calls on their way
    // are answered; another bridge that takes over holds nothing for Glance.
    void reconcileWhenTheBridgeIsFirstSeen() {
        BridgeClient client(QDBusConnection::sessionBus(), 1500);
        QSignalSpy unsettled(&client, &BridgeClient::reconcileNeeded);
        QTest::qWait(50);
        QCOMPARE(unsettled.size(), 0);
        FakeBridge bridge;
        QVERIFY(bridge.start());
        QTRY_VERIFY(client.present());
        QCOMPARE(unsettled.size(), 1);
        bridge.stop();
        QTRY_VERIFY(!client.present());
        QVERIFY(bridge.start());
        QTRY_VERIFY(client.present());
        QCOMPARE(unsettled.size(), 1);
    }

    // Something may have begun after an answer without a usable id or an error that does not say, as
    // after none at all: it is looked up once the call is forgotten. Refusals began nothing.
    void unclearAnswers_data() {
        QTest::addColumn<QString>("reply");
        QTest::addColumn<QString>("error");
        QTest::addColumn<bool>("unclear");
        const QString none;
        QTest::newRow("not json") << QStringLiteral("not json") << none << true;
        QTest::newRow("no id") << QStringLiteral("{}") << none << true;
        for (const char *error :
             {"org.freedesktop.DBus.Error.NoReply", "org.freedesktop.DBus.Error.Disconnected",
              "org.bigscreen.Bridge.Error.UnknownOwner", "org.example.Other"})
            QTest::newRow(error) << none << QString::fromLatin1(error) << true;
        for (const char *error :
             {"org.freedesktop.DBus.Error.UnknownMethod", "org.freedesktop.DBus.Error.InvalidArgs",
              "org.bigscreen.Bridge.Error.Busy"})
            QTest::newRow(error) << none << QString::fromLatin1(error) << false;
    }

    void unclearAnswers() {
        QFETCH(QString, reply);
        QFETCH(QString, error);
        QFETCH(bool, unclear);
        FakeBridge bridge;
        bridge.beginReply = reply;
        bridge.beginError = error;
        QVERIFY(bridge.start());
        BridgeClient client(QDBusConnection::sessionBus(), 1500);
        QTRY_VERIFY(client.present());
        QSignalSpy unsettled(&client, &BridgeClient::reconcileNeeded);
        bool done = false;
        const quint64 call = client.take(QStringLiteral("test"), [&](std::optional<Hold> hold) {
            QVERIFY(!hold);
            done = true;
        });
        QTRY_VERIFY(done);
        QCOMPARE(client.awaits(call), unclear);
        QCOMPARE(unsettled.size(), 0);
        client.forget(call);
        QCOMPARE(unsettled.size(), unclear ? 1 : 0);
    }

    void reconcileEndsOnlyOurOwnUnknownOnes() {
        FakeBridge bridge;
        const auto entry = [](const QString &id, const QString &owner) {
            return QJsonObject{{QStringLiteral("id"), id}, {QStringLiteral("owner"), owner}};
        };
        bridge.active = {entry(QStringLiteral("held"), QStringLiteral("glance")),
                         entry(QStringLiteral("lost"), QStringLiteral("glance")),
                         entry(QStringLiteral("cast"), QStringLiteral("cast"))};
        QVERIFY(bridge.start());
        BridgeClient client(QDBusConnection::sessionBus(), 1500);
        QTRY_VERIFY(client.present());
        client.reconcile({QStringLiteral("held")});
        QTRY_COMPARE(bridge.ended, QStringList{QStringLiteral("lost")});
        // One that is being ended already is not ended again.
        bridge.silentEnd = true;
        client.end(QStringLiteral("going"), {});
        bridge.listReply = QStringLiteral(
            R"([{"id":"going","owner":"glance"},{"id":"cast","owner":"cast"},{"owner":"glance"},7])");
        client.reconcile({QStringLiteral("held")});
        QTRY_COMPARE(calls().count(QStringLiteral("bridge.List")), 2);
        QTest::qWait(100);
        QCOMPARE(bridge.ended, (QStringList{QStringLiteral("lost"), QStringLiteral("going")}));
    }

    // An interruption that begins while List is on its way is not taken for a lost one.
    void reconcileStartsOverWhenSomethingBegan() {
        FakeBridge bridge;
        bridge.active = {QJsonObject{{QStringLiteral("id"), QStringLiteral("lost")},
                                     {QStringLiteral("owner"), QStringLiteral("glance")}}};
        QVERIFY(bridge.start());
        BridgeClient client(QDBusConnection::sessionBus(), 1500);
        QTRY_VERIFY(client.present());
        QSignalSpy unsettled(&client, &BridgeClient::reconcileNeeded);
        client.reconcile({});
        const auto hold = guardOnce(client);
        QVERIFY(hold);
        QTRY_COMPARE(unsettled.size(), 1);
        QVERIFY(bridge.ended.isEmpty());
        client.reconcile({hold->id});
        QTRY_COMPARE(bridge.ended, QStringList{QStringLiteral("lost")});
    }

    // An id is ended once, also when the End failed or was not answered and List still shows it. A
    // bridge that takes over counts anew.
    void neverEndedTwice() {
        const QString list = QStringLiteral(R"([{"id":"a","owner":"glance"}])");
        FakeBridge first;
        first.silentEnd = true;
        first.listReply = list;
        QVERIFY(first.start());
        BridgeClient client(QDBusConnection::sessionBus(), 1500);
        QTRY_VERIFY(client.present());
        bool done = false;
        client.end(QStringLiteral("a"), [&] { done = true; });
        // Not answered.
        QTRY_VERIFY_WITH_TIMEOUT(done, 10000);
        client.reconcile({});
        QTRY_VERIFY(has(QStringLiteral("bridge.List")));
        done = false;
        client.end(QStringLiteral("a"), [&] { done = true; });
        QVERIFY(done);
        client.end(QStringLiteral("a"), {});
        QTest::qWait(100);
        QCOMPARE(first.ended, QStringList{QStringLiteral("a")});
        FakeBridge second({}, QStringLiteral("second-bridge"));
        second.listReply = list;
        QVERIFY(second.startQueued());
        first.stop();
        QTRY_VERIFY(client.isBridge(second.uniqueName()));
        client.reconcile({});
        QTRY_COMPARE(second.ended, QStringList{QStringLiteral("a")});
    }

    // Only a call that ran out of time is waited for, and looked up once it is forgotten.
    void onlyAnUnansweredCallIsLookedUp() {
        FakeBridge bridge;
        QVERIFY(bridge.start());
        BridgeClient client(QDBusConnection::sessionBus(), 200);
        QTRY_VERIFY(client.present());
        QSignalSpy unsettled(&client, &BridgeClient::reconcileNeeded);
        int answers = 0;
        const auto count = [&answers](std::optional<Hold>) { ++answers; };
        const quint64 answered = client.guard(QStringLiteral("test"), count);
        QTRY_COMPARE(answers, 1);
        QVERIFY(!client.awaits(answered));
        client.forget(answered);
        QCOMPARE(unsettled.size(), 0);
        bridge.silentBegin = true;
        const quint64 unanswered = client.guard(QStringLiteral("test"), count);
        QTRY_COMPARE(answers, 2);
        QVERIFY(client.awaits(unanswered));
        QCOMPARE(unsettled.size(), 0);
        client.forget(unanswered);
        QVERIFY(!client.awaits(unanswered));
        QCOMPARE(unsettled.size(), 1);
    }

    // List failed: not asked again when something begins, which its answer could end; also not when an
    // End completes while something is about to begin.
    void failedListIsNotRepeatedByABegin() {
        FakeBridge bridge;
        bridge.listError = QStringLiteral("org.freedesktop.DBus.Error.Failed");
        QVERIFY(bridge.start());
        BridgeClient client(QDBusConnection::sessionBus(), 1500);
        QTRY_VERIFY(client.present());
        QSignalSpy unsettled(&client, &BridgeClient::reconcileNeeded);
        client.reconcile({});
        QTest::qWait(100);
        QVERIFY(guardOnce(client));
        QVERIFY(takeOnce(client));
        bridge.beginError = QStringLiteral("org.bigscreen.Bridge.Error.Busy");
        QVERIFY(!takeOnce(client));
        bridge.beginError.clear();
        QCOMPARE(unsettled.size(), 0);
        bridge.holdBegin = true;
        bool begun = false;
        bool ended = false;
        client.guard(QStringLiteral("test"), [&](std::optional<Hold>) { begun = true; });
        QTRY_COMPARE(bridge.pending(), 1);
        client.end(QStringLiteral("x"), [&] { ended = true; });
        QTRY_VERIFY(ended);
        bridge.release();
        QTRY_VERIFY(begun);
        QTest::qWait(50);
        QCOMPARE(unsettled.size(), 0);
        client.end(QStringLiteral("y"), {});
        QTRY_COMPARE(unsettled.size(), 1);
    }

    void reconcileAgainWhenAnEndCompletes() {
        FakeBridge bridge;
        bridge.listError = QStringLiteral("org.freedesktop.DBus.Error.Failed");
        QVERIFY(bridge.start());
        BridgeClient client(QDBusConnection::sessionBus(), 1500);
        QTRY_VERIFY(client.present());
        QSignalSpy unsettled(&client, &BridgeClient::reconcileNeeded);
        // Nothing to look up again: an End asks for nothing.
        bool ended = false;
        client.end(QStringLiteral("x"), [&] { ended = true; });
        QTRY_VERIFY(ended);
        QCOMPARE(unsettled.size(), 0);
        client.reconcile({});
        QTRY_VERIFY(has(QStringLiteral("bridge.List")));
        // Answered after List, as the bridge answers in order.
        client.end(QStringLiteral("y"), {});
        QTRY_COMPARE(unsettled.size(), 1);
    }

    void forwardEnvelopes() {
        FakeBridge bridge;
        QVERIFY(bridge.start());
        BridgeClient client(QDBusConnection::sessionBus(), 300);
        QTRY_VERIFY(client.present());
        QVERIFY(!forwardOnce(client, {{QStringLiteral("request_id"), QStringLiteral("r")}}));
        QCOMPARE(bridge.requests, QStringList{QStringLiteral("{\"request_id\":\"r\"}")});

        bridge.requestsReply = QStringLiteral(
            "{\"id\":\"\",\"ok\":false,\"error\":{\"code\":\"unavailable\",\"message\":\"no\"}}");
        auto error = forwardOnce(client);
        QCOMPARE(error->code, ErrorCode::Unavailable);
        QCOMPARE(error->message, QStringLiteral("no"));

        bridge.requestsReply = QStringLiteral("{\"ok\":false,\"error\":{\"code\":\"made_up\"}}");
        QCOMPARE(forwardOnce(client)->code, ErrorCode::Unavailable);
        bridge.requestsReply = QStringLiteral("not json");
        QCOMPARE(forwardOnce(client)->code, ErrorCode::Unavailable);

        bridge.requestsReply = QStringLiteral("org.freedesktop.DBus.Error.UnknownMethod");
        QCOMPARE(forwardOnce(client)->code, ErrorCode::Unsupported);
        bridge.requestsReply = QStringLiteral("org.freedesktop.DBus.Error.UnknownInterface");
        QCOMPARE(forwardOnce(client)->code, ErrorCode::Unsupported);
        bridge.requestsReply = QStringLiteral("org.freedesktop.DBus.Error.UnknownObject");
        QCOMPARE(forwardOnce(client)->code, ErrorCode::Unsupported);
        bridge.requestsReply = QStringLiteral("org.freedesktop.DBus.Error.Timeout");
        QCOMPARE(forwardOnce(client)->code, ErrorCode::Timeout);
        bridge.requestsReply = QStringLiteral("org.silent");
        QCOMPARE(forwardOnce(client)->code, ErrorCode::Timeout);
        bridge.requestsReply = QStringLiteral("org.bigscreen.Bridge.Error.Failed");
        QCOMPARE(forwardOnce(client)->code, ErrorCode::Unavailable);
    }

    void bridgeWithoutRequestsIsUnsupported() {
        BridgeInterfaces interfaces;
        interfaces.requests = false;
        interfaces.control = false;
        FakeBridge bridge(interfaces);
        QVERIFY(bridge.start());
        BridgeClient client(QDBusConnection::sessionBus(), 1500);
        QTRY_VERIFY(client.present());
        QCOMPARE(forwardOnce(client)->code, ErrorCode::Unsupported);
        QCOMPARE(controlOnce(client, {})->code, ErrorCode::Unsupported);
    }

    void controlAddsAnId() {
        FakeBridge bridge;
        QVERIFY(bridge.start());
        BridgeClient client(QDBusConnection::sessionBus(), 1500);
        QTRY_VERIFY(client.present());
        QVERIFY(!controlOnce(client, {{QStringLiteral("command"), QStringLiteral("pause")}}));
        const QJsonObject sent = QJsonDocument::fromJson(bridge.controls.first().toUtf8()).object();
        QCOMPARE(sent.value(QStringLiteral("command")).toString(), QStringLiteral("pause"));
        QCOMPARE(sent.value(QStringLiteral("id")).toString().size(), 36);
        bridge.controlReply =
            QStringLiteral("{\"id\":\"\",\"ok\":false,\"error\":{\"code\":\"not_found\",\"message\":\"x\"}}");
        QCOMPARE(controlOnce(client, {})->code, ErrorCode::NotFound);
    }

    void statusSnapshot() {
        FakeBridge bridge;
        bridge.snapshot = {{QStringLiteral("volume"), 30}};
        QVERIFY(bridge.start());
        BridgeClient client(QDBusConnection::sessionBus(), 1500);
        QTRY_VERIFY(client.present());
        QCOMPARE(statusOnce(client)->value(QStringLiteral("volume")).toInt(), 30);
        QSignalSpy changed(&client, &BridgeClient::statusChanged);
        bridge.announceStatus();
        QVERIFY(changed.wait(5000));
    }

    // ---- LockMonitor ----

    void lockWithoutScreenSaver() {
        glance::LockMonitor monitor(QDBusConnection::sessionBus());
        QTest::qWait(100);
        QVERIFY(!monitor.locked());
    }

    void lockFollowsScreenSaver() {
        glance::LockMonitor monitor(QDBusConnection::sessionBus());
        QSignalSpy changed(&monitor, &glance::LockMonitor::lockedChanged);
        // The screen saver starts after Glance, already locked.
        FakeScreenSaver saver(true);
        QVERIFY(saver.start());
        QTRY_VERIFY(monitor.locked());
        saver.setActive(false);
        QTRY_VERIFY(!monitor.locked());
        saver.setActive(false);
        QTest::qWait(50);
        QCOMPARE(changed.size(), 2);
    }

    // ---- SettingsStore ----

    void settingsDefaultsWithoutFile() {
        QTemporaryDir dir;
        glance::SettingsStore store(dir.path() + QStringLiteral("/missing"));
        QVERIFY(QFileInfo::exists(dir.path() + QStringLiteral("/missing")));
        QCOMPARE(store.path(), dir.path() + QStringLiteral("/missing/settings.json"));
        QVERIFY(store.settings().trustedOrigins.isEmpty());
        QVERIFY(store.settings().warnings.isEmpty());
    }

    void settingsReloadWhenCreatedAndChanged() {
        QTemporaryDir dir;
        glance::SettingsStore store(dir.path());
        QSignalSpy changed(&store, &glance::SettingsStore::changed);
        write(store.path(), "{\"trusted_origins\": [\"https://a.lan\"]}");
        QTRY_COMPARE(store.settings().trustedOrigins.size(), 1);
        // Editors replace the file: write a new one and rename it over the old.
        write(dir.path() + QStringLiteral("/new.json"),
              "{\"trusted_origins\": [\"https://a.lan\", \"https://b.lan\"]}");
        QFile::remove(store.path());
        QFile::rename(dir.path() + QStringLiteral("/new.json"), store.path());
        QTRY_COMPARE(store.settings().trustedOrigins.size(), 2);
        // A change of the file in place.
        write(store.path(), "{\"trusted_origins\": []}");
        QTRY_COMPARE(store.settings().trustedOrigins.size(), 0);
        QVERIFY(changed.size() >= 3);
    }

    void settingsTooLarge() {
        QTemporaryDir dir;
        write(dir.path() + QStringLiteral("/settings.json"),
              "{\"trusted_origins\": [\"https://a.lan\"], \"x\": \"" + QByteArray(70 * 1024, 'x') + "\"}");
        glance::SettingsStore store(dir.path());
        QVERIFY(store.settings().trustedOrigins.isEmpty());
        QCOMPARE(store.settings().warnings.size(), 1);
        QVERIFY(store.settings().warnings.first().contains(QStringLiteral("64 KiB")));
    }

    void settingsSaveAppliesAndKeepsUnknownKeys() {
        QTemporaryDir dir;
        write(dir.path() + QStringLiteral("/settings.json"), R"({"motion": "none", "future_key": [1, 2]})");
        glance::SettingsStore store(dir.path());
        QSignalSpy changed(&store, &glance::SettingsStore::changed);
        glance::Settings next = store.settings();
        next.motion = QStringLiteral("full");
        next.defaultDuration = 12;
        next.trustedOrigins = {QStringLiteral("https://ha.lan:443")};
        QVERIFY(store.save(next));
        // Applied at once, without waiting for the file watcher.
        QCOMPARE(store.settings().defaultDuration, 12);
        QVERIFY(!changed.isEmpty());
        QFile file(store.path());
        QVERIFY(file.open(QIODevice::ReadOnly));
        // Defaults are left out; what this version does not know stays.
        QCOMPARE(QJsonDocument::fromJson(file.readAll()).object(),
                 (QJsonObject{
                     {QStringLiteral("future_key"), QJsonArray{1, 2}},
                     {QStringLiteral("default_duration"), 12},
                     {QStringLiteral("trusted_origins"), QJsonArray{QStringLiteral("https://ha.lan:443")}}}));
    }

    // The release before this one reads a file without `default_pause_media` as Off, so the key is never
    // taken out of the file, and a choice a person made is always written.
    void settingsSaveKeepsTheMediaChoice_data() {
        QTest::addColumn<QByteArray>("file");
        QTest::addColumn<QList<bool>>("choices"); // of the person, one save each
        QTest::addColumn<QJsonValue>("stored");
        const QJsonValue none(QJsonValue::Undefined);
        QTest::newRow("on, another setting saved")
            << QByteArray(R"({"default_pause_media": true})") << QList<bool>() << QJsonValue(true);
        QTest::newRow("off, another setting saved")
            << QByteArray(R"({"default_pause_media": false})") << QList<bool>() << QJsonValue(false);
        QTest::newRow("absent, another setting saved") << QByteArray("{}") << QList<bool>() << none;
        QTest::newRow("absent, turned off") << QByteArray("{}") << QList<bool>{false} << QJsonValue(false);
        QTest::newRow("absent, turned off, then on")
            << QByteArray("{}") << QList<bool>{false, true} << QJsonValue(true);
        QTest::newRow("off, turned on")
            << QByteArray(R"({"default_pause_media": false})") << QList<bool>{true} << QJsonValue(true);
        // Not a boolean: it meant Off, and is stored as what it means.
        QTest::newRow("malformed, another setting saved")
            << QByteArray(R"({"default_pause_media": "yes"})") << QList<bool>() << QJsonValue(false);
        QTest::newRow("malformed, turned on")
            << QByteArray(R"({"default_pause_media": "yes"})") << QList<bool>{true} << QJsonValue(true);
    }

    void settingsSaveKeepsTheMediaChoice() {
        QFETCH(QByteArray, file);
        QFETCH(QList<bool>, choices);
        QFETCH(QJsonValue, stored);
        QTemporaryDir dir;
        write(dir.path() + QStringLiteral("/settings.json"), file);
        glance::SettingsStore store(dir.path());
        for (const bool choice : std::as_const(choices)) {
            glance::Settings next = store.settings();
            next.defaultPauseMedia = choice;
            QVERIFY(store.save(next));
        }
        glance::Settings next = store.settings();
        next.motion = QStringLiteral("none");
        QVERIFY(store.save(next));
        QFile saved(store.path());
        QVERIFY(saved.open(QIODevice::ReadOnly));
        const QJsonObject object = QJsonDocument::fromJson(saved.readAll()).object();
        QCOMPARE(object.value(QStringLiteral("default_pause_media")), stored);
        QCOMPARE(object.value(QStringLiteral("motion")).toString(), QStringLiteral("none"));
    }

    void settingsSaveWithoutFolder() {
        QTemporaryDir dir;
        write(dir.path() + QStringLiteral("/file"), "x");
        glance::SettingsStore store(dir.path() + QStringLiteral("/file/plasma-glance"));
        glance::Settings next;
        next.motion = QStringLiteral("none");
        QVERIFY(!store.save(next));
        QCOMPARE(store.settings().motion, QStringLiteral("full"));
    }

    void settingsDefaultDirectory() {
        const QByteArray old = qgetenv("XDG_CONFIG_HOME");
        qputenv("XDG_CONFIG_HOME", "/nowhere/config");
        QCOMPARE(glance::SettingsStore::defaultDirectory(), QStringLiteral("/nowhere/config/plasma-glance"));
        qputenv("XDG_CONFIG_HOME", old);
    }

    // ---- Surfaces ----

    void backendByPlatform() {
        QCOMPARE(glance::makeSurfaceBackend(QStringLiteral("offscreen"))->name(), QStringLiteral("plain"));
        QCOMPARE(glance::makeSurfaceBackend(QStringLiteral("wayland"))->name(),
                 QStringLiteral("layer-shell"));
    }

    void plainSurface() {
        QWindow window;
        glance::PlainSurface surface;
        surface.attach(&window);
        QVERIFY(window.flags().testFlag(Qt::FramelessWindowHint));
        glance::Placement placement;
        placement.anchors = Qt::TopEdge | Qt::RightEdge;
        placement.margins = QMargins(0, 10, 20, 0);
        placement.size = QSize(300, 200);
        surface.configure(&window, placement, false);
        QVERIFY(window.flags().testFlag(Qt::WindowTransparentForInput));
        QVERIFY(window.flags().testFlag(Qt::WindowDoesNotAcceptFocus));
        QCOMPARE(window.size(), QSize(300, 200));
        surface.configure(&window, placement, true);
        QVERIFY(!window.flags().testFlag(Qt::WindowTransparentForInput));
        QVERIFY(!window.flags().testFlag(Qt::WindowDoesNotAcceptFocus));
    }

    // Only the requested layer-shell state is checked here; what KWin does with it is measured on
    // the television (see the manual test script).
    void layerShellState() {
        QWindow window;
        glance::LayerShellSurface surface;
        surface.attach(&window);
        LayerShellQt::Window *layer = LayerShellQt::Window::get(&window);
        QCOMPARE(layer->layer(), LayerShellQt::Window::LayerOverlay);
        QCOMPARE(layer->scope(), QStringLiteral("plasma-glance"));
        QCOMPARE(layer->exclusionZone(), -1);
        QVERIFY(!layer->closeOnDismissed());
        glance::Placement placement;
        placement.anchors = Qt::TopEdge | Qt::RightEdge;
        placement.margins = QMargins(0, 10, 20, 0);
        placement.size = QSize(300, 200);
        surface.configure(&window, placement, false);
        QCOMPARE(layer->anchors(), LayerShellQt::Window::Anchors(LayerShellQt::Window::AnchorTop |
                                                                 LayerShellQt::Window::AnchorRight));
        QCOMPARE(layer->margins(), placement.margins);
        QCOMPARE(layer->desiredSize(), QSize(300, 200));
        QCOMPARE(layer->keyboardInteractivity(), LayerShellQt::Window::KeyboardInteractivityNone);
        QVERIFY(!layer->activateOnShow());
        QVERIFY(window.flags().testFlag(Qt::WindowTransparentForInput));
        placement.anchors = Qt::TopEdge | Qt::BottomEdge | Qt::LeftEdge | Qt::RightEdge;
        surface.configure(&window, placement, true);
        QCOMPARE(layer->keyboardInteractivity(), LayerShellQt::Window::KeyboardInteractivityExclusive);
        QVERIFY(layer->activateOnShow());
        QVERIFY(!window.flags().testFlag(Qt::WindowTransparentForInput));
        QVERIFY(layer->anchors().testFlag(LayerShellQt::Window::AnchorBottom));
        QVERIFY(layer->anchors().testFlag(LayerShellQt::Window::AnchorLeft));
    }

    // ---- UnixSignals ----

    void signalsQuit() {
        glance::UnixSignals handler;
        QSignalSpy quit(&handler, &glance::UnixSignals::quitRequested);
        ::raise(SIGTERM);
        QVERIFY(quit.wait(5000));
        ::raise(SIGINT);
        QVERIFY(quit.wait(5000));
    }
};

QTEST_MAIN(AdaptersTest)
#include "tst_adapters.moc"
