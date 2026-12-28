// The real service and the real command line, on the test's private bus, with the fake bridge
// and the fake screen saver in this process.
#include "cardspecs.h"
#include "fakebridge.h"
#include "fakehttpserver.h"
#include "fakeplayers.h"
#include "fakescreensaver.h"
#include "fakesystemd.h"
#include "serviceprocess.h"
#include "stubhome.h"

#include <QBuffer>
#include <QDBusConnectionInterface>
#include <QDir>
#include <QFile>
#include <QImage>
#include <QJsonArray>

#include <memory>

#include <signal.h>

using namespace testing;

namespace {

QJsonObject resultOf(const QJsonObject &reply) {
    return reply.value(QStringLiteral("result")).toObject();
}

QString codeOf(const QJsonObject &reply) {
    return reply.value(QStringLiteral("error")).toObject().value(QStringLiteral("code")).toString();
}

QString activeTitle() {
    return state().value(QStringLiteral("active")).toObject().value(QStringLiteral("title")).toString();
}

QJsonObject show(const QString &id, const QString &title, int priority, const QJsonObject &extra = {}) {
    QJsonObject request{
        {QStringLiteral("id"), id},
        {QStringLiteral("command"), QStringLiteral("show")},
        {QStringLiteral("priority"), priority},
        {QStringLiteral("content"), QJsonObject{{QStringLiteral("type"), QStringLiteral("notification")},
                                                {QStringLiteral("title"), title}}}};
    for (auto it = extra.begin(); it != extra.end(); ++it)
        request.insert(it.key(), it.value());
    return request;
}

QProcessEnvironment withoutBus() {
    // An address that cannot work; never unset it, so nothing falls back to a real session bus.
    QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
    env.insert(QStringLiteral("DBUS_SESSION_BUS_ADDRESS"),
               QStringLiteral("unix:path=/nonexistent/glance-test-bus"));
    return env;
}

QByteArray fixture(const QString &name) {
    QFile file(qEnvironmentVariable("GLANCE_SOURCE_DIR") + QStringLiteral("/tests/fixtures/") + name);
    return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray();
}

// The service reads settings.json from its config folder (the test's own XDG_CONFIG_HOME).
void trust(const QString &origin) {
    const QString dir = qEnvironmentVariable("XDG_CONFIG_HOME") + QStringLiteral("/plasma-glance");
    QDir().mkpath(dir);
    QFile file(dir + QStringLiteral("/settings.json"));
    if (file.open(QIODevice::WriteOnly | QIODevice::Truncate))
        file.write("{\"trusted_origins\": [\"" + origin.toUtf8() + "\"]}");
}

QJsonObject open(const QString &id, const QString &experience, const QJsonObject &params) {
    return {{QStringLiteral("id"), id},
            {QStringLiteral("command"), QStringLiteral("open")},
            {QStringLiteral("experience"), experience},
            {QStringLiteral("params"), params}};
}

// A generated square picture (no camera image), as JPEG.
QByteArray squareJpeg() {
    QImage image(720, 720, QImage::Format_RGB32);
    image.fill(QColor(0x30, 0x60, 0x90));
    QByteArray bytes;
    QBuffer buffer(&bytes);
    buffer.open(QIODevice::WriteOnly);
    image.save(&buffer, "JPEG");
    return bytes;
}

// The OverlayEvent signals a client on the bus sees.
class EventListener : public QObject {
    Q_OBJECT

public:
    QStringList events;

public Q_SLOTS:
    void onEvent(const QString &event) {
        const QJsonObject object = QJsonDocument::fromJson(event.toUtf8()).object();
        const QString reason = object.value(QStringLiteral("reason")).toString();
        events.append(object.value(QStringLiteral("event")).toString() +
                      (reason.isEmpty() ? QString() : QLatin1Char(':') + reason) + QLatin1Char(' ') +
                      object.value(QStringLiteral("key")).toString() + QLatin1Char(' ') +
                      object.value(QStringLiteral("camera")).toString());
    }
};

} // namespace

class FlowTest : public QObject {
    Q_OBJECT

private Q_SLOTS:
    void init() { clearCalls(); }

    void showStateDismiss() {
        ServiceProcess service;
        QVERIFY(service.startReady());
        CliResult shown =
            runCli({QStringLiteral("show"), QStringLiteral("--notify"), QStringLiteral("Doorbell")});
        QCOMPARE(shown.exitCode, 0);
        QVERIFY(resultOf(shown.reply()).value(QStringLiteral("overlay_id")).isString());
        CliResult state = runCli({QStringLiteral("state")});
        QCOMPARE(state.exitCode, 0);
        QCOMPARE(resultOf(state.reply()).value(QStringLiteral("state")).toString(),
                 QStringLiteral("passive"));
        QCOMPARE(
            resultOf(state.reply()).value(QStringLiteral("active")).toObject().value(QStringLiteral("title")),
            QJsonValue(QStringLiteral("Doorbell")));
        QVERIFY(service.waitForLine(QStringLiteral("surface passive")));
        QCOMPARE(runCli({QStringLiteral("dismiss")}).exitCode, 0);
        QCOMPARE(resultOf(runCli({QStringLiteral("state")}).reply()).value(QStringLiteral("state")),
                 QJsonValue(QStringLiteral("idle")));
        QVERIFY(service.waitForLine(QStringLiteral("surface unmapped")));
        // Refused: nothing to expand.
        CliResult refused = runCli({QStringLiteral("expand")});
        QCOMPARE(refused.exitCode, 1);
        QVERIFY(refused.err.contains(QStringLiteral("not_found")));
        QCOMPARE(service.stop(), 0);
    }

    void expandBeginsBeforeKeyboard() {
        FakeBridge bridge;
        QVERIFY(bridge.start());
        ServiceProcess service;
        QVERIFY(service.startReady());
        QVERIFY(execute(show(QStringLiteral("a"), QStringLiteral("Film"), 50,
                             {{QStringLiteral("pause_media"), true}}))
                    .value(QStringLiteral("ok"))
                    .toBool());
        QVERIFY(service.waitForLine(QStringLiteral("surface passive")));
        bridge.holdBegin = true;
        QCOMPARE(codeOf(execute({{QStringLiteral("id"), QStringLiteral("b")},
                                 {QStringLiteral("command"), QStringLiteral("expand")}})),
                 QString());
        QTRY_COMPARE(bridge.pending(), 1);
        QTest::qWait(300);
        QCOMPARE(service.indexOf(QStringLiteral("surface exclusive")), -1);
        // State already says fullscreen while the keyboard is not taken yet.
        QCOMPARE(state().value(QStringLiteral("state")).toString(), QStringLiteral("fullscreen"));
        bridge.release();
        QVERIFY(service.waitForLine(QStringLiteral("surface exclusive")));
        QTRY_VERIFY(state().value(QStringLiteral("interruption")).toBool());
        QVERIFY(has(QStringLiteral("bridge.Begin")));
    }

    void dismissEndsAfterUnmap() {
        FakeBridge bridge;
        QVERIFY(bridge.start());
        ServiceProcess service;
        QVERIFY(service.startReady());
        execute(show(QStringLiteral("a"), QStringLiteral("Film"), 50,
                     {{QStringLiteral("presentation"), QStringLiteral("fullscreen")},
                      {QStringLiteral("pause_media"), true}}));
        QVERIFY(service.waitForLine(QStringLiteral("surface exclusive")));
        QTRY_VERIFY(state().value(QStringLiteral("interruption")).toBool());
        execute({{QStringLiteral("id"), QStringLiteral("d")},
                 {QStringLiteral("command"), QStringLiteral("dismiss")}});
        QTRY_COMPARE(bridge.ended, QStringList{QStringLiteral("i1")});
        // The End was sent after the surface was unmapped (the service logs before it sends).
        QVERIFY(service.indexOf(QStringLiteral("surface unmapped")) <
                service.indexOf(QStringLiteral("media interruption ended")));
    }

    // Contracts, section 5: End follows as soon as no surface has the keyboard, not when the
    // overlay is finally dismissed; a later expand takes a fresh interruption.
    void minimizeEndsBeforeTheNextBegin() {
        FakeBridge bridge;
        QVERIFY(bridge.start());
        ServiceProcess service;
        QVERIFY(service.startReady());
        execute(show(QStringLiteral("a"), QStringLiteral("Film"), 50,
                     {{QStringLiteral("duration"), 0}, {QStringLiteral("pause_media"), false}}));
        QVERIFY(service.waitForLine(QStringLiteral("surface passive")));
        execute({{QStringLiteral("id"), QStringLiteral("e1")},
                 {QStringLiteral("command"), QStringLiteral("expand")}});
        QTRY_VERIFY(state().value(QStringLiteral("interruption")).toBool());
        execute({{QStringLiteral("id"), QStringLiteral("m1")},
                 {QStringLiteral("command"), QStringLiteral("minimize")}});
        QCOMPARE(state().value(QStringLiteral("state")).toString(), QStringLiteral("passive"));
        QVERIFY(!state().value(QStringLiteral("interruption")).toBool());
        // Expanded again at once: the first interruption has ended before the next one begins.
        execute({{QStringLiteral("id"), QStringLiteral("e2")},
                 {QStringLiteral("command"), QStringLiteral("expand")}});
        QTRY_COMPARE(bridge.interruptions, 2);
        QTRY_VERIFY(state().value(QStringLiteral("interruption")).toBool());
        QTRY_VERIFY(indexOf(QStringLiteral("bridge.End i1")) >= 0);
        QVERIFY(indexOf(QStringLiteral("bridge.End i1")) <
                calls().lastIndexOf(QStringLiteral("bridge.Guard")));
        QCOMPARE(bridge.ended, QStringList{QStringLiteral("i1")});
    }

    void toggleBackToPassiveEnds() {
        FakeBridge bridge;
        QVERIFY(bridge.start());
        ServiceProcess service;
        QVERIFY(service.startReady());
        execute(show(QStringLiteral("a"), QStringLiteral("Film"), 50,
                     {{QStringLiteral("duration"), 0}, {QStringLiteral("pause_media"), false}}));
        QVERIFY(service.waitForLine(QStringLiteral("surface passive")));
        execute({{QStringLiteral("id"), QStringLiteral("t1")},
                 {QStringLiteral("command"), QStringLiteral("toggle")}});
        QCOMPARE(state().value(QStringLiteral("state")).toString(), QStringLiteral("fullscreen"));
        QTRY_VERIFY(state().value(QStringLiteral("interruption")).toBool());
        execute({{QStringLiteral("id"), QStringLiteral("t2")},
                 {QStringLiteral("command"), QStringLiteral("toggle")}});
        QCOMPARE(state().value(QStringLiteral("state")).toString(), QStringLiteral("passive"));
        QVERIFY(!state().value(QStringLiteral("interruption")).toBool());
        // The End went out with the passive surface, not later: stopping now loses nothing.
        QCOMPARE(service.stop(), 0);
        QTRY_COMPARE(bridge.ended, QStringList{QStringLiteral("i1")});
    }

    // A card in the corner touches nothing; expanded it takes the sound before it takes the keyboard;
    // Back gives it back once. The film a person had paused stays paused.
    void cornerCardThenExpandThenBack() {
        FakeBridge bridge;
        bridge.released = {QJsonValue(QJsonValue::Null)};
        QVERIFY(bridge.start());
        FakeMpris player;
        QVERIFY(player.start());
        ServiceProcess service;
        QVERIFY(service.startReady());
        execute(show(QStringLiteral("a"), QStringLiteral("Doorbell"), 50, {{QStringLiteral("duration"), 0}}));
        QVERIFY(service.waitForLine(QStringLiteral("surface passive")));
        QTest::qWait(300);
        // Only the lookup at start-up; the card itself asks for nothing.
        QCOMPARE(calls(), QStringList{QStringLiteral("bridge.List")});
        bridge.holdBegin = true;
        execute({{QStringLiteral("id"), QStringLiteral("e")},
                 {QStringLiteral("command"), QStringLiteral("expand")}});
        QTRY_COMPARE(bridge.pending(), 1);
        QCOMPARE(bridge.begins,
                 QStringList{QStringLiteral(R"(glance_fullscreen {"release_audio":true,"resume":true})")});
        QTest::qWait(300);
        QCOMPARE(service.indexOf(QStringLiteral("surface exclusive")), -1);
        bridge.release();
        QVERIFY(service.waitForLine(QStringLiteral("surface exclusive")));
        QTRY_COMPARE(state().value(QStringLiteral("sound")).toString(), QStringLiteral("unknown"));
        // Back reaches the service as a key; minimize is the same step.
        execute({{QStringLiteral("id"), QStringLiteral("m")},
                 {QStringLiteral("command"), QStringLiteral("minimize")}});
        QTRY_COMPARE(bridge.ended, QStringList{QStringLiteral("i1")});
        QCOMPARE(state().value(QStringLiteral("state")).toString(), QStringLiteral("passive"));
        QCOMPARE(service.stop(), 0);
        QTest::qWait(100);
        QCOMPARE(bridge.ended, QStringList{QStringLiteral("i1")});
        QCOMPARE(bridge.begins.size(), 1);
        QVERIFY(player.calls.isEmpty() && bridge.controls.isEmpty());
    }

    // Cards in the real service: accepted, drawn without a complaint, named in the state, and silent.
    void cardsAreShown() {
        FakeBridge bridge;
        QVERIFY(bridge.start());
        ServiceProcess service;
        QVERIFY(service.startReady());
        const auto showCard = [](const QString &id, const QJsonObject &content) {
            return execute(show(id, QString(), 50,
                                {{QStringLiteral("content"), content},
                                 {QStringLiteral("key"), QStringLiteral("card")}}))
                .value(QStringLiteral("ok"))
                .toBool();
        };
        QVERIFY(showCard(QStringLiteral("a"),
                         cardJson(QStringLiteral("text"), textItems({QStringLiteral("Rain at five.")}))));
        QVERIFY(service.waitForLine(QStringLiteral("surface passive")));
        const QJsonObject active = state().value(QStringLiteral("active")).toObject();
        QCOMPARE(active.value(QStringLiteral("content_type")).toString(), QStringLiteral("card"));
        QCOMPARE(active.value(QStringLiteral("title")).toString(), QStringLiteral("Tonight"));
        QVERIFY(showCard(QStringLiteral("b"), cardJson(QStringLiteral("key_value"), readings(3))));
        QVERIFY(showCard(QStringLiteral("c"), cardJson(QStringLiteral("key_value"), readings(9))));
        QCOMPARE(state().value(QStringLiteral("active")).toObject().value(QStringLiteral("overlay_id")),
                 active.value(QStringLiteral("overlay_id")));
        QTest::qWait(300);
        QCOMPARE(service.stop(), 0);
        QCOMPARE(service.indexOf(QStringLiteral(".qml")), -1);
        QCOMPARE(calls(), QStringList{QStringLiteral("bridge.List")});
    }

    // A card in the corner asks nothing of the bridge. Expanded it takes the sound as any overlay does,
    // and gives it back with Back.
    void cardExpandThenBack() {
        FakeBridge bridge;
        QVERIFY(bridge.start());
        ServiceProcess service;
        QVERIFY(service.startReady());
        const QJsonObject card =
            cardJson(QStringLiteral("list"), films(8), {{QStringLiteral("expires"), 60}});
        QVERIFY(execute(show(QStringLiteral("a"), QString(), 50,
                             {{QStringLiteral("content"), card}, {QStringLiteral("duration"), 0}}))
                    .value(QStringLiteral("ok"))
                    .toBool());
        QVERIFY(service.waitForLine(QStringLiteral("surface passive")));
        QTest::qWait(300);
        QCOMPARE(calls(), QStringList{QStringLiteral("bridge.List")});
        execute({{QStringLiteral("id"), QStringLiteral("e")},
                 {QStringLiteral("command"), QStringLiteral("expand")}});
        QVERIFY(service.waitForLine(QStringLiteral("surface exclusive")));
        QTRY_COMPARE(bridge.begins.size(), 1);
        QCOMPARE(state().value(QStringLiteral("state")).toString(), QStringLiteral("fullscreen"));
        // Back reaches the service as a key; minimize is the same step.
        execute({{QStringLiteral("id"), QStringLiteral("m")},
                 {QStringLiteral("command"), QStringLiteral("minimize")}});
        QTRY_COMPARE(bridge.ended, QStringList{QStringLiteral("i1")});
        QCOMPARE(state().value(QStringLiteral("state")).toString(), QStringLiteral("passive"));
        QCOMPARE(service.stop(), 0);
        QCOMPARE(service.indexOf(QStringLiteral(".qml")), -1);
        // Its references are for the bridge only.
        QCOMPARE(service.indexOf(QString(22, QLatin1Char('B'))), -1);
        QCOMPARE(bridge.begins.size(), 1);
    }

    // An expanded card goes when its references do, and the sound goes back.
    void expandedCardExpires() {
        FakeBridge bridge;
        QVERIFY(bridge.start());
        ServiceProcess service;
        QVERIFY(service.startReady());
        const QJsonObject card = cardJson(QStringLiteral("list"), films(2), {{QStringLiteral("expires"), 5}});
        execute(show(QStringLiteral("a"), QString(), 50,
                     {{QStringLiteral("content"), card}, {QStringLiteral("duration"), 0}}));
        execute({{QStringLiteral("id"), QStringLiteral("e")},
                 {QStringLiteral("command"), QStringLiteral("expand")}});
        QVERIFY(service.waitForLine(QStringLiteral("surface exclusive")));
        QTRY_COMPARE_WITH_TIMEOUT(bridge.ended, QStringList{QStringLiteral("i1")}, 10000);
        const QJsonObject now = state();
        QCOMPARE(now.value(QStringLiteral("state")).toString(), QStringLiteral("idle"));
        QCOMPARE(now.value(QStringLiteral("last_dismissed")).toObject().value(QStringLiteral("reason")),
                 QJsonValue(QStringLiteral("timeout")));
    }

    // Whatever takes the overlay away while the bridge has not answered is carried out at once: the
    // surface is never mapped, and the interruption ends once it is known.
    void dismissDuringBeginIsCarriedOut_data() {
        QTest::addColumn<QString>("how");
        for (const char *how : {"dismiss", "minimize", "lock"})
            QTest::newRow(how) << QString::fromLatin1(how);
    }

    void dismissDuringBeginIsCarriedOut() {
        QFETCH(QString, how);
        FakeScreenSaver saver;
        QVERIFY(saver.start());
        FakeBridge bridge;
        bridge.holdBegin = true;
        QVERIFY(bridge.start());
        ServiceProcess service;
        QVERIFY(service.startReady());
        execute(show(QStringLiteral("a"), QStringLiteral("Film"), 50,
                     {{QStringLiteral("presentation"), QStringLiteral("fullscreen")},
                      {QStringLiteral("duration"), 0}}));
        QTRY_COMPARE(bridge.pending(), 1);
        if (how == QLatin1String("lock"))
            saver.setActive(true);
        else
            QVERIFY(execute({{QStringLiteral("id"), QStringLiteral("x")}, {QStringLiteral("command"), how}})
                        .value(QStringLiteral("ok"))
                        .toBool());
        QTRY_COMPARE(state().value(QStringLiteral("state")).toString(), QStringLiteral("idle"));
        QVERIFY(bridge.ended.isEmpty());
        bridge.release();
        QTRY_COMPARE(bridge.ended, QStringList{QStringLiteral("i1")});
        QCOMPARE(state().value(QStringLiteral("state")).toString(), QStringLiteral("idle"));
        QVERIFY(!state().value(QStringLiteral("interruption")).toBool());
        QCOMPARE(service.stop(), 0);
        QCOMPARE(service.indexOf(QStringLiteral("surface exclusive")), -1);
        QCOMPARE(bridge.ended, QStringList{QStringLiteral("i1")});
        QCOMPARE(bridge.begins.size(), 1);
    }

    // A short overlay is not over before it was seen: its time starts on screen.
    void durationStartsWhenTheBridgeAnswered() {
        FakeBridge bridge;
        bridge.holdBegin = true;
        QVERIFY(bridge.start());
        ServiceProcess service;
        QVERIFY(service.startReady());
        execute(show(QStringLiteral("a"), QStringLiteral("Film"), 50,
                     {{QStringLiteral("presentation"), QStringLiteral("fullscreen")},
                      {QStringLiteral("duration"), 1}}));
        QTRY_COMPARE(bridge.pending(), 1);
        QTest::qWait(1500);
        QCOMPARE(state().value(QStringLiteral("state")).toString(), QStringLiteral("fullscreen"));
        QCOMPARE(service.indexOf(QStringLiteral("surface exclusive")), -1);
        bridge.release();
        QVERIFY(service.waitForLine(QStringLiteral("surface exclusive")));
        QTRY_COMPARE(state().value(QStringLiteral("state")).toString(), QStringLiteral("idle"));
        QTRY_COMPARE(bridge.ended, QStringList{QStringLiteral("i1")});
    }

    // The doorbell interrupts a fullscreen card a person opened; Back returns to it, Back again closes
    // it. The sound is taken once and given back once, after the last of them.
    void profileThenDoorbellThenBackBack() {
        FakeBridge bridge;
        QVERIFY(bridge.start());
        ServiceProcess service;
        QVERIFY(service.startReady());
        const QJsonObject fullscreen{{QStringLiteral("presentation"), QStringLiteral("fullscreen")},
                                     {QStringLiteral("duration"), 0}};
        execute(show(QStringLiteral("a"), QStringLiteral("Profile"), 50, fullscreen));
        QVERIFY(service.waitForLine(QStringLiteral("surface exclusive")));
        EventListener listener;
        QVERIFY(QDBusConnection::sessionBus().connect(
            QStringLiteral("org.bigscreen.Glance"), QStringLiteral("/org/bigscreen/Glance"),
            QStringLiteral("org.bigscreen.Glance"), QStringLiteral("OverlayEvent"), &listener,
            SLOT(onEvent(QString))));
        QJsonObject doorbell = fullscreen;
        doorbell.insert(QStringLiteral("key"), QStringLiteral("doorbell"));
        execute(show(QStringLiteral("b"), QStringLiteral("Doorbell"), 80, doorbell));
        QCOMPARE(activeTitle(), QStringLiteral("Doorbell"));
        QCOMPARE(state().value(QStringLiteral("queued")).toInt(), 1);
        execute({{QStringLiteral("id"), QStringLiteral("m1")},
                 {QStringLiteral("command"), QStringLiteral("minimize")}});
        QCOMPARE(activeTitle(), QStringLiteral("Profile"));
        QCOMPARE(state().value(QStringLiteral("state")).toString(), QStringLiteral("fullscreen"));
        QTRY_COMPARE(listener.events,
                     (QStringList{QStringLiteral("hidden:preempted  "), QStringLiteral("shown doorbell "),
                                  QStringLiteral("dismissed:user doorbell "), QStringLiteral("shown  ")}));
        QTest::qWait(200);
        QVERIFY(bridge.ended.isEmpty());
        QVERIFY(state().value(QStringLiteral("interruption")).toBool());
        execute({{QStringLiteral("id"), QStringLiteral("m2")},
                 {QStringLiteral("command"), QStringLiteral("minimize")}});
        QCOMPARE(state().value(QStringLiteral("state")).toString(), QStringLiteral("idle"));
        QTRY_COMPARE(bridge.ended, QStringList{QStringLiteral("i1")});
        QCOMPARE(service.stop(), 0);
        QCOMPARE(bridge.begins.size(), 1);
        QCOMPARE(bridge.ended.size(), 1);
    }

    void sigtermEndsWhatIsHeld() {
        FakeBridge bridge;
        QVERIFY(bridge.start());
        ServiceProcess service;
        QVERIFY(service.startReady());
        execute(show(QStringLiteral("a"), QStringLiteral("Film"), 50,
                     {{QStringLiteral("presentation"), QStringLiteral("fullscreen")}}));
        QTRY_VERIFY(state().value(QStringLiteral("interruption")).toBool());
        QCOMPARE(service.stop(), 0);
        QCOMPARE(bridge.ended, QStringList{QStringLiteral("i1")});
        QVERIFY(service.indexOf(QStringLiteral("surface unmapped")) >= 0);
    }

    void queueAndPriority() {
        ServiceProcess service;
        QVERIFY(service.startReady());
        execute(show(QStringLiteral("1"), QStringLiteral("low"), 10));
        execute(show(QStringLiteral("2"), QStringLiteral("mid"), 50));
        execute(show(QStringLiteral("3"), QStringLiteral("high"), 90));
        QCOMPARE(activeTitle(), QStringLiteral("high"));
        QCOMPARE(state().value(QStringLiteral("queued")).toInt(), 2);
        execute({{QStringLiteral("id"), QStringLiteral("d1")},
                 {QStringLiteral("command"), QStringLiteral("dismiss")}});
        QCOMPARE(activeTitle(), QStringLiteral("mid"));
        execute({{QStringLiteral("id"), QStringLiteral("d2")},
                 {QStringLiteral("command"), QStringLiteral("dismiss")}});
        QCOMPARE(activeTitle(), QStringLiteral("low"));
    }

    void tvControlsOpensAndCloses() {
        FakeBridge bridge;
        bridge.snapshot = {
            {QStringLiteral("now_playing"), QJsonObject{{QStringLiteral("title"), QStringLiteral("Film")}}}};
        QVERIFY(bridge.start());
        ServiceProcess service;
        QVERIFY(service.startReady());
        CliResult opened =
            runCli({QStringLiteral("open"), QStringLiteral("--experience"), QStringLiteral("tv-controls")});
        QCOMPARE(opened.exitCode, 0);
        QCOMPARE(state().value(QStringLiteral("experience")).toString(), QStringLiteral("tv-controls"));
        // Guard, not Begin: nothing is paused, the keyboard is taken after the answer.
        QVERIFY(service.waitForLine(QStringLiteral("surface exclusive")));
        QTRY_VERIFY(has(QStringLiteral("bridge.Guard")));
        QVERIFY(!has(QStringLiteral("bridge.Begin")));
        // The panel reads the bridge's status while it is open.
        QTRY_VERIFY(has(QStringLiteral("bridge.Status")));
        // Back closes it (Back reaches the service as a key; here the same step through dismiss).
        QCOMPARE(runCli({QStringLiteral("dismiss")}).exitCode, 0);
        QVERIFY(service.waitForLine(QStringLiteral("surface unmapped")));
        QTRY_COMPARE(bridge.ended.size(), 1);
        QCOMPARE(state().value(QStringLiteral("state")).toString(), QStringLiteral("idle"));
    }

    void tvControlsRefusedWhenLocked() {
        FakeScreenSaver saver(true);
        QVERIFY(saver.start());
        ServiceProcess service;
        QVERIFY(service.startReady());
        QVERIFY(service.waitForLine(QStringLiteral("session locked")));
        CliResult refused =
            runCli({QStringLiteral("open"), QStringLiteral("--experience"), QStringLiteral("tv-controls")});
        QCOMPARE(refused.exitCode, 1);
        QCOMPARE(codeOf(refused.reply()), QStringLiteral("locked"));
        QCOMPARE(state().value(QStringLiteral("state")).toString(), QStringLiteral("idle"));
    }

    // The default build has no web engine: a dashboard is refused, and nothing is shown.
    void dashboardUnsupported() {
        trust(QStringLiteral("https://ha.example:8123"));
        ServiceProcess service;
        QVERIFY(service.startReady());
        const QJsonObject reply =
            execute(open(QStringLiteral("d1"), QStringLiteral("dashboard"),
                         {{QStringLiteral("url"), QStringLiteral("https://ha.example:8123/lovelace/0")}}));
        QCOMPARE(reply.value(QStringLiteral("ok")).toBool(true), false);
        QCOMPARE(codeOf(reply), QStringLiteral("unsupported"));
        QCOMPARE(state().value(QStringLiteral("state")).toString(), QStringLiteral("idle"));
        const QJsonArray experiences = state().value(QStringLiteral("experiences")).toArray();
        for (const QJsonValue &entry : experiences)
            QVERIFY(entry.toObject().value(QStringLiteral("id")).toString() != QLatin1String("dashboard"));
    }

    void lockRefusal() {
        FakeScreenSaver saver;
        QVERIFY(saver.start());
        ServiceProcess service;
        QVERIFY(service.startReady());
        execute(show(QStringLiteral("a"), QStringLiteral("Hello"), 50));
        QCOMPARE(state().value(QStringLiteral("state")).toString(), QStringLiteral("passive"));
        saver.setActive(true);
        QVERIFY(service.waitForLine(QStringLiteral("session locked")));
        QCOMPARE(state().value(QStringLiteral("state")).toString(), QStringLiteral("idle"));
        CliResult refused =
            runCli({QStringLiteral("show"), QStringLiteral("--notify"), QStringLiteral("Hi")});
        QCOMPARE(refused.exitCode, 1);
        QCOMPARE(codeOf(refused.reply()), QStringLiteral("locked"));
    }

    void settingsWindow() {
        FakeScreenSaver saver;
        QVERIFY(saver.start());
        ServiceProcess service;
        QVERIFY(service.startReady());
        QCOMPARE(runCli({QStringLiteral("settings")}).exitCode, 0);
        QVERIFY(service.waitForLine(QStringLiteral("settings shown")));
        // Closed from outside, and opened again.
        QCOMPARE(runCli({QStringLiteral("settings"), QStringLiteral("--close")}).exitCode, 0);
        QVERIFY(service.waitForLine(QStringLiteral("settings closed")));
        QCOMPARE(runCli({QStringLiteral("settings"), QStringLiteral("--close")}).exitCode, 0);
        QCOMPARE(runCli({QStringLiteral("settings")}).exitCode, 0);
        QTRY_COMPARE(service.lines.filter(QStringLiteral("settings shown")).size(), 2);
        // Opening again raises the same window.
        QCOMPARE(runCli({QStringLiteral("settings")}).exitCode, 0);
        QTest::qWait(200);
        int shown = 0;
        for (const QString &line : std::as_const(service.lines))
            shown += line.contains(QStringLiteral("settings shown")) ? 1 : 0;
        QCOMPARE(shown, 2);
        // The lock closes it and refuses it.
        saver.setActive(true);
        QVERIFY(service.waitForLine(QStringLiteral("settings closed")));
        const CliResult refused = runCli({QStringLiteral("settings")});
        QCOMPARE(refused.exitCode, 1);
        QVERIFY(refused.err.contains(QStringLiteral("locked: the session is locked")));
        QCOMPARE(runCli({QStringLiteral("settings")}, withoutBus()).exitCode, 3);
        const CliResult unreachable =
            runCli({QStringLiteral("settings"), QStringLiteral("--close")}, withoutBus());
        QCOMPARE(unreachable.exitCode, 3);
        QVERIFY(unreachable.err.contains(QStringLiteral("not running")));
        QCOMPARE(service.stop(), 0);
    }

    void updateTriggers() {
        FakeSystemd systemd;
        QVERIFY(systemd.start());
        FakeLogind logind;
        QVERIFY(logind.start());
        // A release the updater staged last night and could not switch to.
        const QString record =
            qEnvironmentVariable("XDG_DATA_HOME") + QStringLiteral("/plasma-glance/update-state.json");
        QVERIFY(
            writeFile(record, "{\"staged\": \"v99.0.0\", \"reason\": \"waiting until nothing is showing\"}"));
        // The private bus stands in for the system bus, where logind is.
        QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
        env.insert(QStringLiteral("DBUS_SYSTEM_BUS_ADDRESS"),
                   env.value(QStringLiteral("DBUS_SESSION_BUS_ADDRESS")));
        ServiceProcess service(env);
        QVERIFY(service.startReady());
        const QString start = QStringLiteral("StartUnit plasma-glance-update.service replace");
        // Wake from suspend.
        logind.prepareForSleep(false);
        QTRY_VERIFY(systemd.calls.contains(start));
        QVERIFY(service.waitForLine(QStringLiteral("starting the update: woke from suspend")));
        // Busy, then idle again.
        systemd.calls.clear();
        QCOMPARE(
            runCli({QStringLiteral("show"), QStringLiteral("--notify"), QStringLiteral("Doorbell")}).exitCode,
            0);
        QCOMPARE(runCli({QStringLiteral("dismiss")}).exitCode, 0);
        QTRY_VERIFY(systemd.calls.contains(start));
        QVERIFY(service.waitForLine(QStringLiteral("starting the update: idle again")));
        // The timer off: nothing starts.
        systemd.timerState = QStringLiteral("disabled");
        systemd.calls.clear();
        logind.prepareForSleep(false);
        QTRY_VERIFY(systemd.calls.contains(QStringLiteral("GetUnitFileState plasma-glance-update.timer")));
        QTest::qWait(300);
        QVERIFY(!systemd.calls.contains(start));
        QCOMPARE(service.stop(), 0);
        QVERIFY(QFile::remove(record));
    }

    void idempotentRetry() {
        ServiceProcess service;
        QVERIFY(service.startReady());
        const QJsonObject request = show(QStringLiteral("same"), QStringLiteral("once"), 50);
        const QJsonObject first = execute(request);
        QCOMPARE(execute(request), first);
        QCOMPARE(state().value(QStringLiteral("queued")).toInt(), 0);
    }

    void malformedInputs_data() {
        QTest::addColumn<QByteArray>("request");
        QTest::addColumn<QString>("code");
        QTest::addColumn<QString>("id");
        QTest::newRow("not json") << QByteArray("{nope") << "invalid_request" << "";
        QTest::newRow("array") << QByteArray("[1,2]") << "invalid_request" << "";
        QTest::newRow("17 KiB") << QByteArray("{\"id\":\"big\",\"command\":\"get_state\",\"x\":\"") +
                                       QByteArray(17 * 1024, 'x') + QByteArray("\"}")
                                << "invalid_request" << "";
        QTest::newRow("unknown command")
            << QByteArray("{\"id\":\"u\",\"command\":\"explode\"}") << "unsupported"
            << "u";
        QTest::newRow("unknown field")
            << QByteArray("{\"id\":\"f\",\"command\":\"toggle\",\"x\":1}") << "invalid_request" << "f";
        QTest::newRow("wrong type") << QByteArray("{\"id\":\"t\",\"command\":\"show\",\"priority\":\"high\","
                                                  "\"content\":{\"type\":\"notification\",\"title\":\"a\"}}")
                                    << "invalid_request" << "t";
        QTest::newRow("long id") << QByteArray("{\"id\":\"") + QByteArray(129, 'a') +
                                        QByteArray("\",\"command\":\"get_state\"}")
                                 << "invalid_request" << "";
        QTest::newRow("deep") << QByteArray(2000, '[') + QByteArray(2000, ']') << "invalid_request" << "";
        QTest::newRow("bad utf-8") << QByteArray(
                                          "{\"id\":\"b\",\"command\":\"get_state\",\"x\":\"\xff\xfe\"}")
                                   << "invalid_request" << "";
        QTest::newRow("nul")
            << QByteArray("{\"id\":\"n\",\"command\":\"show\",\"content\":{\"type\":\"notification\","
                          "\"title\":\"a\\u0000b\"}}")
            << "invalid_request" << "n";
    }

    void malformedInputs() {
        QFETCH(QByteArray, request);
        QFETCH(QString, code);
        QFETCH(QString, id);
        // One service for every row.
        if (!m_shared) {
            m_shared = std::make_unique<ServiceProcess>();
            QVERIFY(m_shared->startReady());
        }
        const QJsonObject reply = QJsonDocument::fromJson(executeRaw(request).toUtf8()).object();
        QCOMPARE(reply.value(QStringLiteral("ok")).toBool(true), false);
        QCOMPARE(codeOf(reply), code);
        if (!id.isEmpty())
            QCOMPARE(reply.value(QStringLiteral("id")).toString(), id);
        QVERIFY(reply.contains(QStringLiteral("id")));
        // Still answering.
        QCOMPARE(state().value(QStringLiteral("ready")).toBool(), true);
    }

    void malformedInputsDone() { m_shared.reset(); }

    void entityOnlyForwarded() {
        FakeBridge bridge;
        QVERIFY(bridge.start());
        ServiceProcess service;
        QVERIFY(service.startReady());
        QTRY_VERIFY(service.indexOf(QStringLiteral("bridge interfaces")) >= 0);
        CliResult forwarded =
            runCli({QStringLiteral("show"), QStringLiteral("--camera"), QStringLiteral("camera.door")});
        QCOMPARE(forwarded.exitCode, 0);
        QCOMPARE(resultOf(forwarded.reply()).value(QStringLiteral("forwarded")).toBool(), true);
        QVERIFY(resultOf(forwarded.reply()).value(QStringLiteral("overlay_id")).isNull());
        QCOMPARE(bridge.requests.size(), 1);
        const QJsonObject payload = QJsonDocument::fromJson(bridge.requests.first().toUtf8()).object();
        QCOMPARE(payload.value(QStringLiteral("command")).toString(), QStringLiteral("show"));
        QCOMPARE(payload.value(QStringLiteral("arguments"))
                     .toObject()
                     .value(QStringLiteral("content"))
                     .toObject()
                     .value(QStringLiteral("entity"))
                     .toString(),
                 QStringLiteral("camera.door"));
    }

    void entityOnlyWithoutBridge() {
        ServiceProcess service;
        QVERIFY(service.startReady());
        CliResult refused =
            runCli({QStringLiteral("show"), QStringLiteral("--camera"), QStringLiteral("camera.door")});
        QCOMPARE(refused.exitCode, 1);
        QCOMPARE(codeOf(refused.reply()), QStringLiteral("unavailable"));
    }

    void linkIsThin() {
        ServiceProcess service;
        QVERIFY(service.startReady());
        CliResult shown = runCli({QStringLiteral("plasma-glance://show?notify=Hi&message=There")});
        QCOMPARE(shown.exitCode, 0);
        QCOMPARE(activeTitle(), QStringLiteral("Hi"));
        for (const QString &link :
             {QStringLiteral("plasma-glance://update"), QStringLiteral("plasma-glance:///etc/passwd"),
              QStringLiteral("plasma-glance://show?notify=a&notify=b")}) {
            const CliResult refused = runCli({link});
            QCOMPARE(refused.exitCode, 2);
            QVERIFY(refused.out.isEmpty());
        }
        QCOMPARE(activeTitle(), QStringLiteral("Hi"));
    }

    void cliExitCodes() {
        const CliResult help = runCli({QStringLiteral("help")});
        QCOMPARE(help.exitCode, 0);
        QVERIFY(help.out.startsWith(QStringLiteral("Usage: plasma-glance")));
        const CliResult version = runCli({QStringLiteral("version")});
        QCOMPARE(version.exitCode, 0);
        QVERIFY(version.out.startsWith(QStringLiteral("plasma-glance ")));
        const CliResult usage = runCli({QStringLiteral("show"), QStringLiteral("--bogus")});
        QCOMPARE(usage.exitCode, 2);
        QVERIFY(usage.err.contains(QStringLiteral("Usage:")));
        QCOMPARE(runCli({QStringLiteral("update")}).exitCode, 1);
        // No service on the bus and nothing to activate it.
        const CliResult absent = runCli({QStringLiteral("state")});
        QCOMPARE(absent.exitCode, 3);
        QVERIFY(absent.out.isEmpty());
        QVERIFY(absent.err.contains(QStringLiteral("not running")));
        QCOMPARE(runCli({QStringLiteral("state")}, withoutBus()).exitCode, 3);
    }

    void serviceArguments() {
        ServiceProcess version;
        version.start({QStringLiteral("--version")});
        QCOMPARE(version.finish(), 0);
        QVERIFY(version.output().startsWith(QStringLiteral("plasma-glance-service ")));
        ServiceProcess check;
        check.start({QStringLiteral("--self-check")});
        QCOMPARE(check.finish(), 0);
        QVERIFY(check.output().startsWith(QStringLiteral("ok ")));
        ServiceProcess bad;
        bad.start({QStringLiteral("--bogus")});
        QCOMPARE(bad.finish(), 2);
    }

    void secondServiceExits() {
        ServiceProcess first;
        QVERIFY(first.startReady());
        ServiceProcess second;
        second.start();
        QCOMPARE(second.finish(), 0);
        QVERIFY(second.output().contains(QStringLiteral("already running")));
        QCOMPARE(first.process.state(), QProcess::Running);
    }

    void noBusExits3() {
        ServiceProcess service(withoutBus());
        service.start();
        QCOMPARE(service.finish(), 3);
    }

    void openExperiences() {
        FakeHttpServer server;
        server.route(QStringLiteral("/frame.jpg"), body(fixture(QStringLiteral("frame.jpg")), "image/jpeg"));
        server.route(QStringLiteral("/index.m3u8"),
                     body(fixture(QStringLiteral("hls/index.m3u8")), "application/vnd.apple.mpegurl"));
        server.route(QStringLiteral("/index0.ts"),
                     body(fixture(QStringLiteral("hls/index0.ts")), "video/mp2t"));
        trust(server.origin());
        ServiceProcess service;
        QVERIFY(service.startReady());

        // A picture, opened directly: Back (minimize) closes it.
        QVERIFY(execute(open(QStringLiteral("i"), QStringLiteral("image"),
                             {{QStringLiteral("url"), server.url(QStringLiteral("/frame.jpg")).toString()}}))
                    .value(QStringLiteral("ok"))
                    .toBool());
        QJsonObject now = state();
        QCOMPARE(now.value(QStringLiteral("state")).toString(), QStringLiteral("fullscreen"));
        QCOMPARE(now.value(QStringLiteral("experience")).toString(), QStringLiteral("image"));
        QTRY_VERIFY(server.requested.contains(QStringLiteral("/frame.jpg")));
        execute({{QStringLiteral("id"), QStringLiteral("m")},
                 {QStringLiteral("command"), QStringLiteral("minimize")}});
        QCOMPARE(state().value(QStringLiteral("state")).toString(), QStringLiteral("idle"));

        // A grid of two snapshot cameras.
        const QJsonObject snapshot{
            {QStringLiteral("kind"), QStringLiteral("snapshot")},
            {QStringLiteral("url"), server.url(QStringLiteral("/frame.jpg")).toString()}};
        const QJsonArray cameras{QJsonObject{{QStringLiteral("entity"), QStringLiteral("camera.a")},
                                             {QStringLiteral("sources"), QJsonArray{snapshot}}},
                                 QJsonObject{{QStringLiteral("entity"), QStringLiteral("camera.b")},
                                             {QStringLiteral("sources"), QJsonArray{snapshot}}}};
        QVERIFY(execute(open(QStringLiteral("c"), QStringLiteral("cameras"),
                             {{QStringLiteral("cameras"), cameras}}))
                    .value(QStringLiteral("ok"))
                    .toBool());
        QCOMPARE(state().value(QStringLiteral("experience")).toString(), QStringLiteral("cameras"));
        execute({{QStringLiteral("id"), QStringLiteral("d")},
                 {QStringLiteral("command"), QStringLiteral("dismiss")}});

        // A video plays to its end and closes itself.
        QVERIFY(execute(open(QStringLiteral("v"), QStringLiteral("video"),
                             {{QStringLiteral("url"), server.url(QStringLiteral("/index.m3u8")).toString()}}))
                    .value(QStringLiteral("ok"))
                    .toBool());
        // The clip is short: it may already have ended by the time get_state is asked. The player
        // can take more than the default five seconds to start in an instrumented build.
        const bool fetched =
            QTest::qWaitFor([&] { return server.requested.contains(QStringLiteral("/index.m3u8")); }, 30000);
        QVERIFY2(fetched, qPrintable(service.lines.join(QLatin1Char('\n'))));
        QTRY_COMPARE_WITH_TIMEOUT(state().value(QStringLiteral("state")).toString(), QStringLiteral("idle"),
                                  30000);

        // A shown overlay expanded and minimized is passive again.
        execute(show(QStringLiteral("s"), QStringLiteral("Note"), 50));
        execute({{QStringLiteral("id"), QStringLiteral("e")},
                 {QStringLiteral("command"), QStringLiteral("expand")}});
        QCOMPARE(state().value(QStringLiteral("state")).toString(), QStringLiteral("fullscreen"));
        execute({{QStringLiteral("id"), QStringLiteral("n")},
                 {QStringLiteral("command"), QStringLiteral("minimize")}});
        QCOMPARE(state().value(QStringLiteral("state")).toString(), QStringLiteral("passive"));
        QFile::remove(qEnvironmentVariable("XDG_CONFIG_HOME") +
                      QStringLiteral("/plasma-glance/settings.json"));
    }

    // Glance is idle and not even running: the bus starts it for the quick menu, and a second press
    // of the remote button (a new request id) does not stack a second menu.
    void quickMenuActivatesTheServiceOnce() {
        const QString services = qEnvironmentVariable("XDG_DATA_HOME") + QStringLiteral("/dbus-1/services");
        QVERIFY(QDir().mkpath(services));
        QFile file(services + QStringLiteral("/org.bigscreen.Glance.service"));
        QVERIFY(file.open(QIODevice::WriteOnly | QIODevice::Truncate));
        file.write("[D-BUS Service]\nName=org.bigscreen.Glance\nExec=" +
                   binary(QStringLiteral("plasma-glance-service")).toUtf8() + "\n");
        file.close();
        QDBusConnectionInterface *bus = QDBusConnection::sessionBus().interface();
        QVERIFY(!bus->isServiceRegistered(QStringLiteral("org.bigscreen.Glance")).value());

        const CliResult opened = runCli({QStringLiteral("open"), QStringLiteral("tv-controls")});
        file.remove();
        QCOMPARE(opened.exitCode, 0);
        const QString overlay = resultOf(opened.reply()).value(QStringLiteral("overlay_id")).toString();
        QVERIFY(!overlay.isEmpty());
        QJsonObject now = state();
        QCOMPARE(now.value(QStringLiteral("state")).toString(), QStringLiteral("fullscreen"));
        QCOMPARE(now.value(QStringLiteral("experience")).toString(), QStringLiteral("tv-controls"));
        QCOMPARE(now.value(QStringLiteral("queued")).toInt(), 0);

        const QJsonObject again = execute({{QStringLiteral("id"), QStringLiteral("press-2")},
                                           {QStringLiteral("command"), QStringLiteral("open")},
                                           {QStringLiteral("experience"), QStringLiteral("tv-controls")}});
        QCOMPARE(resultOf(again).value(QStringLiteral("overlay_id")).toString(), overlay);
        now = state();
        QCOMPARE(
            now.value(QStringLiteral("active")).toObject().value(QStringLiteral("overlay_id")).toString(),
            overlay);
        QCOMPARE(now.value(QStringLiteral("queued")).toInt(), 0);

        // The activated service quits on SIGTERM, as from systemd.
        const uint pid = bus->servicePid(QStringLiteral("org.bigscreen.Glance")).value();
        QVERIFY(pid > 0);
        QCOMPARE(::kill(static_cast<pid_t>(pid), SIGTERM), 0);
        QTRY_VERIFY_WITH_TIMEOUT(!bus->isServiceRegistered(QStringLiteral("org.bigscreen.Glance")).value(),
                                 20000);
    }

    void sigtermQuitsCleanly() {
        ServiceProcess service;
        QVERIFY(service.startReady());
        QCOMPARE(service.stop(), 0);
        QCOMPARE(service.process.exitStatus(), QProcess::NormalExit);
    }

    // A square doorbell camera from Home Assistant: the card takes the picture's shape, stays
    // until it is dismissed by its key, and a client on the bus is told each step.
    void squareDoorbellUntilDismissed() {
        FakeHttpServer server;
        server.route(QStringLiteral("/square.jpg"), body(squareJpeg(), "image/jpeg"));
        trust(server.origin());
        ServiceProcess service;
        QVERIFY(service.startReady());
        EventListener listener;
        QVERIFY(QDBusConnection::sessionBus().connect(
            QStringLiteral("org.bigscreen.Glance"), QStringLiteral("/org/bigscreen/Glance"),
            QStringLiteral("org.bigscreen.Glance"), QStringLiteral("OverlayEvent"), &listener,
            SLOT(onEvent(QString))));
        const QJsonObject camera{
            {QStringLiteral("type"), QStringLiteral("camera")},
            {QStringLiteral("entity"), QStringLiteral("camera.front_door")},
            {QStringLiteral("title"), QStringLiteral("Front door")},
            {QStringLiteral("sources"),
             QJsonArray{QJsonObject{
                 {QStringLiteral("kind"), QStringLiteral("snapshot")},
                 {QStringLiteral("url"), server.url(QStringLiteral("/square.jpg")).toString()}}}}};
        QVERIFY(execute({{QStringLiteral("id"), QStringLiteral("a")},
                         {QStringLiteral("command"), QStringLiteral("show")},
                         {QStringLiteral("content"), camera},
                         {QStringLiteral("key"), QStringLiteral("doorbell")},
                         {QStringLiteral("duration"), 0}})
                    .value(QStringLiteral("ok"))
                    .toBool());
        QVERIFY(service.waitForLine(QStringLiteral("surface takes the shape of the picture")));
        const QJsonObject active = state().value(QStringLiteral("active")).toObject();
        QCOMPARE(active.value(QStringLiteral("key")).toString(), QStringLiteral("doorbell"));
        QVERIFY(active.value(QStringLiteral("expires_at")).isNull());
        QCOMPARE(
            runCli({QStringLiteral("expand"), QStringLiteral("--key"), QStringLiteral("doorbell")}).exitCode,
            0);
        QCOMPARE(
            runCli({QStringLiteral("dismiss"), QStringLiteral("--key"), QStringLiteral("doorbell")}).exitCode,
            0);
        QTRY_COMPARE(listener.events,
                     (QStringList{QStringLiteral("shown doorbell camera.front_door"),
                                  QStringLiteral("expanded doorbell camera.front_door"),
                                  QStringLiteral("dismissed:user doorbell camera.front_door")}));
        QCOMPARE(state()
                     .value(QStringLiteral("last_dismissed"))
                     .toObject()
                     .value(QStringLiteral("reason"))
                     .toString(),
                 QStringLiteral("user"));
        CliResult missing =
            runCli({QStringLiteral("dismiss"), QStringLiteral("--key"), QStringLiteral("doorbell")});
        QCOMPARE(missing.exitCode, 1);
        QVERIFY(missing.err.contains(QStringLiteral("not_found")));
        QCOMPARE(service.stop(), 0);
    }

private:
    std::unique_ptr<ServiceProcess> m_shared;
};

QTEST_MAIN(FlowTest)
#include "tst_flow.moc"
