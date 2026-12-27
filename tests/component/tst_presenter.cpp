#include "fakebridge.h"
#include "fakescreensaver.h"
#include "harness.h"

#include <QElapsedTimer>
#include <QGuiApplication>
#include <QJsonArray>

using namespace testing;

namespace {

// Records State changes in the same sequence as the fakes' calls.
void recordStates(Harness &h) {
    QObject::connect(h.service.get(), &glance::GlanceService::stateNameChanged,
                     [](const QString &state) { record(QStringLiteral("state ") + state); });
}

QJsonObject shownAs(const QString &id, const QString &presentation, QJsonObject extra = {}) {
    extra.insert(QStringLiteral("presentation"), presentation);
    return notify(id, extra);
}

QJsonObject fullscreen(const QString &id, bool pauseMedia) {
    return shownAs(id, QStringLiteral("fullscreen"), {{QStringLiteral("pause_media"), pauseMedia}});
}

QJsonObject fullscreen(const QString &id, const QJsonObject &extra = {}) {
    return shownAs(id, QStringLiteral("fullscreen"), extra);
}

QJsonObject interactive(const QString &id) {
    return shownAs(id, QStringLiteral("interactive"));
}

// An overlay that opted out of taking the sound.
QJsonObject quiet(const QString &id, const QString &presentation = QStringLiteral("passive")) {
    return shownAs(id, presentation, {{QStringLiteral("pause_media"), false}});
}

QJsonValue sound(const Harness &h) {
    return h.service->stateJson().value(QStringLiteral("sound"));
}

const QString kTake = QStringLiteral(R"(glance_fullscreen {"release_audio":true,"resume":true})");
const QByteArray kTrusted = R"({"trusted_origins": ["http://127.0.0.1:1"]})";

// A camera whose picture size the test sets; it records when it stops.
class FakeCamera : public glance::ContentProvider {
public:
    using ContentProvider::ContentProvider;
    QUrl view() const override { return {}; }
    void start() override {}
    void stop() override { record(QStringLiteral("provider.stop")); }
    QSize pictureSize() const override { return picture; }
    void setPicture(const QSize &size) {
        picture = size;
        Q_EMIT pictureSizeChanged();
    }

    QSize picture;
};

QJsonObject camera(const QString &id, const QString &entity, const QJsonObject &extra = {}) {
    const QJsonObject source{{QStringLiteral("kind"), QStringLiteral("snapshot")},
                             {QStringLiteral("url"), QStringLiteral("http://127.0.0.1:1/snapshot")}};
    QJsonObject request{
        {QStringLiteral("id"), id},
        {QStringLiteral("command"), QStringLiteral("show")},
        {QStringLiteral("content"), QJsonObject{{QStringLiteral("type"), QStringLiteral("camera")},
                                                {QStringLiteral("entity"), entity},
                                                {QStringLiteral("sources"), QJsonArray{source}}}}};
    for (auto it = extra.begin(); it != extra.end(); ++it)
        request.insert(it.key(), it.value());
    return request;
}

void fakeCameras(Harness &h) {
    h.providers.add(QStringLiteral("camera"), [](const glance::ShowSpec &, const glance::ProviderContext &,
                                                 QObject *parent) { return new FakeCamera(parent); });
}

bool before(const QString &first, const QString &second) {
    const qsizetype a = indexOf(first);
    const qsizetype b = indexOf(second);
    if (a < 0 || b < 0 || a >= b) {
        qWarning() << "calls:" << calls();
        return false;
    }
    return true;
}

} // namespace

class PresenterTest : public QObject {
    Q_OBJECT

private Q_SLOTS:
    void init() { clearCalls(); }

    // Contracts, sections 5 and 9: State, then the interruption's reply, then the surface that
    // takes the keyboard.
    void stateAndGuardBeforeExclusiveMap() {
        FakeBridge bridge;
        QVERIFY(bridge.start());
        Harness h;
        recordStates(h);
        QVERIFY(h.meetBridge());
        h.run(quiet(QStringLiteral("a")));
        clearCalls();
        bridge.holdBegin = true;
        h.run(command(QStringLiteral("b"), QStringLiteral("expand")));
        QTRY_COMPARE(bridge.pending(), 1);
        // Nothing takes the keyboard while the bridge has not answered.
        QVERIFY(!has(QStringLiteral("surface.configure exclusive")));
        QVERIFY(!has(QStringLiteral("window.hide")));
        QCOMPARE(h.service->state(), QStringLiteral("fullscreen"));
        bridge.release();
        QTRY_VERIFY(has(QStringLiteral("window.show")));
        QVERIFY(before(QStringLiteral("state fullscreen"), QStringLiteral("bridge.Guard")));
        QVERIFY(before(QStringLiteral("bridge.Guard"), QStringLiteral("window.hide")));
        QVERIFY(before(QStringLiteral("window.hide"), QStringLiteral("surface.configure exclusive")));
        QVERIFY(before(QStringLiteral("surface.configure exclusive"), QStringLiteral("window.show")));
        QVERIFY(h.presenter->holdsInterruption());
        QCOMPARE(resultOf(h.run(command(QStringLiteral("s"), QStringLiteral("get_state"))))
                     .value(QStringLiteral("interruption"))
                     .toBool(),
                 true);
        QCOMPARE(h.presenter->applied().presentation, glance::Presentation::Fullscreen);
    }

    void pauseMediaBegins() {
        FakeBridge bridge;
        QVERIFY(bridge.start());
        Harness h;
        QVERIFY(h.meetBridge());
        h.run(fullscreen(QStringLiteral("a"), true));
        QTRY_VERIFY(has(QStringLiteral("window.show")));
        QVERIFY(before(QStringLiteral("bridge.Begin"), QStringLiteral("surface.configure exclusive")));
        QVERIFY(!has(QStringLiteral("bridge.Guard")));
    }

    void endAfterKeyboardGivenBack() {
        FakeBridge bridge;
        QVERIFY(bridge.start());
        Harness h;
        QVERIFY(h.meetBridge());
        h.run(fullscreen(QStringLiteral("a"), true));
        QTRY_VERIFY(h.presenter->holdsInterruption());
        h.run(command(QStringLiteral("d"), QStringLiteral("dismiss")));
        QTRY_COMPARE(bridge.ended, QStringList{QStringLiteral("i1")});
        QVERIFY(before(QStringLiteral("window.hide"), QStringLiteral("bridge.End i1")));
        QVERIFY(!h.presenter->holdsInterruption());
    }

    void minimizeEndsAfterPassiveMap() {
        FakeBridge bridge;
        QVERIFY(bridge.start());
        Harness h;
        QVERIFY(h.meetBridge());
        h.run(notify(QStringLiteral("a")));
        h.run(command(QStringLiteral("b"), QStringLiteral("expand")));
        QTRY_VERIFY(h.presenter->holdsInterruption());
        clearCalls();
        h.run(command(QStringLiteral("c"), QStringLiteral("minimize")));
        QTRY_VERIFY(has(QStringLiteral("bridge.End")));
        QVERIFY(before(QStringLiteral("surface.configure passive"), QStringLiteral("bridge.End")));
        QVERIFY(before(QStringLiteral("window.show"), QStringLiteral("bridge.End")));
    }

    void minimizeThenExpandTakesANewGuard() {
        FakeBridge bridge;
        QVERIFY(bridge.start());
        Harness h;
        QVERIFY(h.meetBridge());
        h.run(quiet(QStringLiteral("a")));
        h.run(command(QStringLiteral("b"), QStringLiteral("expand")));
        QTRY_VERIFY(h.presenter->holdsInterruption());
        h.run(command(QStringLiteral("c"), QStringLiteral("minimize")));
        QTRY_COMPARE(bridge.ended, QStringList{QStringLiteral("i1")});
        QVERIFY(!h.presenter->holdsInterruption());
        h.run(command(QStringLiteral("d"), QStringLiteral("expand")));
        QTRY_VERIFY(h.presenter->holdsInterruption());
        QCOMPARE(bridge.interruptions, 2);
        QVERIFY(indexOf(QStringLiteral("bridge.End i1")) <
                calls().lastIndexOf(QStringLiteral("bridge.Guard")));
        QCOMPARE(bridge.ended, QStringList{QStringLiteral("i1")});
    }

    void toggleFromFullscreenEnds() {
        FakeBridge bridge;
        QVERIFY(bridge.start());
        Harness h;
        QVERIFY(h.meetBridge());
        h.run(notify(QStringLiteral("a")));
        h.run(command(QStringLiteral("b"), QStringLiteral("toggle")));
        QTRY_VERIFY(h.presenter->holdsInterruption());
        h.run(command(QStringLiteral("c"), QStringLiteral("toggle")));
        QCOMPARE(h.service->state(), QStringLiteral("passive"));
        QTRY_COMPARE(bridge.ended, QStringList{QStringLiteral("i1")});
        QVERIFY(!h.presenter->holdsInterruption());
    }

    // The kit's g2 checks toggle back before the bridge has answered the Guard.
    void toggleBackBeforeTheGuardAnswersEnds() {
        FakeBridge bridge;
        QVERIFY(bridge.start());
        Harness h;
        QVERIFY(h.meetBridge());
        h.run(quiet(QStringLiteral("a")));
        bridge.holdBegin = true;
        h.run(command(QStringLiteral("b"), QStringLiteral("toggle")));
        QTRY_COMPARE(bridge.pending(), 1);
        h.run(command(QStringLiteral("c"), QStringLiteral("toggle")));
        QCOMPARE(h.service->state(), QStringLiteral("passive"));
        bridge.holdBegin = false;
        bridge.release();
        QTRY_COMPARE(bridge.ended, QStringList{QStringLiteral("i1")});
        QVERIFY(!h.presenter->holdsInterruption());
        h.run(command(QStringLiteral("d"), QStringLiteral("toggle")));
        QTRY_VERIFY(h.presenter->holdsInterruption());
        QCOMPARE(bridge.interruptions, 2);
        h.run(command(QStringLiteral("e"), QStringLiteral("minimize")));
        QTRY_COMPARE(bridge.ended, (QStringList{QStringLiteral("i1"), QStringLiteral("i2")}));
    }

    void guardBecomesTakeover() {
        FakeBridge bridge;
        QVERIFY(bridge.start());
        Harness h;
        QVERIFY(h.meetBridge());
        h.run(notify(QStringLiteral("a"), {{QStringLiteral("presentation"), QStringLiteral("interactive")},
                                           {QStringLiteral("key"), QStringLiteral("k")}}));
        QTRY_VERIFY(h.presenter->holdsInterruption());
        // The same key, now fullscreen with media paused: a new revision, a takeover, the guard ended.
        QJsonObject paused = fullscreen(QStringLiteral("b"), true);
        paused.insert(QStringLiteral("key"), QStringLiteral("k"));
        h.run(paused);
        QTRY_COMPARE(bridge.ended, QStringList{QStringLiteral("i1")});
        QVERIFY(before(QStringLiteral("bridge.Guard"), QStringLiteral("bridge.Begin")));
        QVERIFY(before(QStringLiteral("bridge.Begin"), QStringLiteral("bridge.End i1")));
        QVERIFY(h.presenter->holdsInterruption());
        QCOMPARE(h.presenter->applied().interruption, glance::Interruption::Takeover);
    }

    void surfaceMapsOnlyAfterTheReply() {
        FakeBridge bridge;
        bridge.released = {true};
        bridge.holdBegin = true;
        QVERIFY(bridge.start());
        Harness h;
        QVERIFY(h.meetBridge());
        h.run(fullscreen(QStringLiteral("a")));
        QTRY_COMPARE(bridge.pending(), 1);
        QCOMPARE(bridge.begins, QStringList{kTake});
        // Longer than a plain Begin may take: the players are still closing the sound output.
        QTest::qWait(1800);
        QVERIFY(!has(QStringLiteral("surface.configure")) && !has(QStringLiteral("window.show")));
        QCOMPARE(h.service->state(), QStringLiteral("fullscreen"));
        QVERIFY(sound(h).isNull());
        bridge.release();
        QTRY_VERIFY(h.window.shown);
        QVERIFY(before(QStringLiteral("bridge.Begin"), QStringLiteral("surface.configure exclusive")));
        QVERIFY(h.presenter->holdsInterruption());
        QCOMPARE(sound(h).toString(), QStringLiteral("free"));

        // A bridge that never answers: not before 4.5 s, and not much later.
        h.run(command(QStringLiteral("d"), QStringLiteral("dismiss")));
        bridge.holdBegin = false;
        bridge.silentBegin = true;
        QElapsedTimer timer;
        timer.start();
        h.run(fullscreen(QStringLiteral("b")));
        QTRY_VERIFY_WITH_TIMEOUT(h.window.shown, 10000);
        QVERIFY(timer.elapsed() >= 4400 && timer.elapsed() < 7000);
    }

    void unknownMethodFallsBack() {
        FakeBridge bridge;
        bridge.noOptions = true;
        QVERIFY(bridge.start());
        Harness h;
        QVERIFY(h.meetBridge());
        h.run(fullscreen(QStringLiteral("a")));
        QTRY_VERIFY(h.window.shown);
        QCOMPARE(bridge.begins, (QStringList{kTake, QStringLiteral("glance_fullscreen")}));
        QVERIFY(h.presenter->holdsInterruption());
        QCOMPARE(sound(h).toString(), QStringLiteral("unknown"));
        h.run(command(QStringLiteral("d"), QStringLiteral("dismiss")));
        QTRY_COMPARE(bridge.ended, QStringList{QStringLiteral("i1")});
        QVERIFY(sound(h).isNull());
    }

    void invalidArgsRetriesOnce() {
        FakeBridge bridge;
        bridge.noResume = true;
        bridge.released = {false, true};
        QVERIFY(bridge.start());
        Harness h;
        QVERIFY(h.meetBridge());
        h.run(fullscreen(QStringLiteral("a")));
        QTRY_VERIFY(h.window.shown);
        QCOMPARE(bridge.begins,
                 (QStringList{kTake, QStringLiteral(R"(glance_fullscreen {"release_audio":true})")}));
        QVERIFY(h.presenter->holdsInterruption());
        QCOMPARE(sound(h).toString(), QStringLiteral("busy"));
        h.run(command(QStringLiteral("d"), QStringLiteral("dismiss")));
        QTRY_COMPARE(bridge.ended, QStringList{QStringLiteral("i1")});
    }

    void timeoutMapsSilentlyAndSendsNoSecondBegin() {
        FakeBridge bridge;
        bridge.silentBegin = true;
        QVERIFY(bridge.start());
        Harness h(1500, QByteArray(), glance::kForwardGiveUpMs, 300);
        QVERIFY(h.meetBridge());
        const QJsonObject key{{QStringLiteral("key"), QStringLiteral("k")}};
        h.run(fullscreen(QStringLiteral("a"), key));
        QTRY_VERIFY(h.window.shown);
        QVERIFY(!h.presenter->holdsInterruption());
        QVERIFY(sound(h).isNull());
        // New content for the same card does not ask again either.
        h.run(fullscreen(QStringLiteral("b"), key));
        QTest::qWait(500);
        QCOMPARE(bridge.begins, QStringList{kTake});
        QVERIFY(bridge.ended.isEmpty() && !has(QStringLiteral("bridge.List")));
        // The bridge had begun one all the same.
        h.run(command(QStringLiteral("d"), QStringLiteral("dismiss")));
        QTRY_COMPARE(bridge.ended, QStringList{QStringLiteral("i1")});
    }

    // An answer that comes too late, while the overlay that asked is still shown, is its hold all the
    // same: ending it then would let the film go on under what is on screen.
    void lateReplyIsAdopted_data() {
        QTest::addColumn<QString>("presentation");
        QTest::newRow("takeover") << QStringLiteral("fullscreen");
        QTest::newRow("guard") << QStringLiteral("interactive");
    }

    void lateReplyIsAdopted() {
        QFETCH(QString, presentation);
        const bool takeover = presentation == QLatin1String("fullscreen");
        FakeBridge bridge;
        bridge.holdBegin = true;
        QVERIFY(bridge.start());
        Harness h(1500, QByteArray(), glance::kForwardGiveUpMs, 300);
        QVERIFY(h.meetBridge());
        h.run(shownAs(QStringLiteral("a"), presentation));
        QTRY_VERIFY(h.window.shown);
        QVERIFY(!h.presenter->holdsInterruption());
        QVERIFY(sound(h).isNull());
        QTest::qWait(100);
        QVERIFY(!has(QStringLiteral("bridge.List")));
        bridge.release();
        QTRY_VERIFY(h.presenter->holdsInterruption());
        QCOMPARE(sound(h).toString(), takeover ? QStringLiteral("free") : QString());
        QTest::qWait(100);
        QVERIFY(bridge.ended.isEmpty() && !has(QStringLiteral("bridge.List")));
        QCOMPARE(bridge.begins.size(), 1);
        h.run(command(QStringLiteral("d"), QStringLiteral("dismiss")));
        QTRY_COMPARE(bridge.ended, QStringList{QStringLiteral("i1")});
        QVERIFY(before(QStringLiteral("window.hide"), QStringLiteral("bridge.End i1")));
        QTest::qWait(100);
        QCOMPARE(bridge.ended, QStringList{QStringLiteral("i1")});
    }

    // The takeover that comes late replaces the guard that was kept in its place.
    void lateTakeoverReplacesTheGuard() {
        FakeBridge bridge;
        QVERIFY(bridge.start());
        Harness h(1500, QByteArray(), glance::kForwardGiveUpMs, 300);
        QVERIFY(h.meetBridge());
        h.run(interactive(QStringLiteral("a")));
        QTRY_VERIFY(h.presenter->holdsInterruption());
        bridge.holdBegin = true;
        h.run(command(QStringLiteral("e"), QStringLiteral("expand")));
        QTRY_COMPARE(h.window.presentation, glance::Presentation::Fullscreen);
        QVERIFY(sound(h).isNull());
        QVERIFY(bridge.ended.isEmpty());
        bridge.release();
        QTRY_COMPARE(bridge.ended, QStringList{QStringLiteral("i1")});
        QCOMPARE(sound(h).toString(), QStringLiteral("free"));
        QVERIFY(h.presenter->holdsInterruption());
        h.run(command(QStringLiteral("d"), QStringLiteral("dismiss")));
        QTRY_COMPARE(bridge.ended, (QStringList{QStringLiteral("i1"), QStringLiteral("i2")}));
    }

    // And the guard that comes late ends the takeover it was to replace.
    void lateGuardEndsTheTakeover() {
        FakeBridge bridge;
        QVERIFY(bridge.start());
        Harness h(300);
        QVERIFY(h.meetBridge());
        h.run(fullscreen(QStringLiteral("m"), false));
        QTRY_VERIFY(h.presenter->holdsInterruption());
        h.run(fullscreen(QStringLiteral("a"), {{QStringLiteral("priority"), 90}}));
        QTRY_COMPARE(bridge.ended, QStringList{QStringLiteral("i1")});
        bridge.holdBegin = true;
        h.window.pressBack();
        QTRY_VERIFY(h.window.shown);
        QCOMPARE(sound(h).toString(), QStringLiteral("free"));
        QCOMPARE(bridge.ended, QStringList{QStringLiteral("i1")});
        bridge.release();
        QTRY_COMPARE(bridge.ended, (QStringList{QStringLiteral("i1"), QStringLiteral("i2")}));
        QVERIFY(h.presenter->holdsInterruption());
        QVERIFY(sound(h).isNull());
        h.window.pressBack();
        QTRY_COMPARE(bridge.ended,
                     (QStringList{QStringLiteral("i1"), QStringLiteral("i2"), QStringLiteral("i3")}));
    }

    // Closed without an answer: what the bridge began is looked up at once, and ended once whichever
    // way its id is learned.
    void closedBeforeTheLateReply_data() {
        QTest::addColumn<bool>("closedFirst"); // before the time ran out, too
        QTest::addColumn<bool>("listed");
        QTest::newRow("shown, then closed") << false << true;
        QTest::newRow("shown, then closed, not listed yet") << false << false;
        QTest::newRow("closed while waiting") << true << true;
        QTest::newRow("closed while waiting, not listed yet") << true << false;
    }

    void closedBeforeTheLateReply() {
        QFETCH(bool, closedFirst);
        QFETCH(bool, listed);
        FakeBridge bridge;
        bridge.holdBegin = true;
        if (!listed)
            bridge.listReply = QStringLiteral("[]");
        QVERIFY(bridge.start());
        Harness h(1500, QByteArray(), glance::kForwardGiveUpMs, 300);
        QVERIFY(h.meetBridge());
        h.run(fullscreen(QStringLiteral("a")));
        QTRY_COMPARE(bridge.pending(), 1);
        if (!closedFirst)
            QTRY_VERIFY(h.window.shown);
        QVERIFY(!has(QStringLiteral("bridge.List")));
        h.run(command(QStringLiteral("d"), QStringLiteral("dismiss")));
        QVERIFY(!h.window.shown);
        QTRY_VERIFY(has(QStringLiteral("bridge.List")));
        QVERIFY(closedFirst || before(QStringLiteral("window.hide"), QStringLiteral("bridge.List")));
        QCOMPARE(bridge.pending(), 1);
        QVERIFY(sound(h).isNull());
        if (listed)
            QTRY_COMPARE(bridge.ended, QStringList{QStringLiteral("i1")});
        else
            QVERIFY(bridge.ended.isEmpty());
        bridge.release();
        QTRY_COMPARE(bridge.ended, QStringList{QStringLiteral("i1")});
        QTest::qWait(100);
        QCOMPARE(bridge.ended, QStringList{QStringLiteral("i1")});
        QVERIFY(!h.presenter->holdsInterruption());
        QCOMPARE(bridge.begins, QStringList{kTake});
    }

    // An error does not say what the bridge began: that is looked up, but only once the overlay is
    // gone. The same for an answer that is not understood.
    void unclearAnswerIsLookedUpAfterClosing_data() {
        QTest::addColumn<QString>("error"); // empty: an answer without an id
        QTest::addColumn<bool>("late");
        const QString failed = QStringLiteral("org.freedesktop.DBus.Error.Failed");
        QTest::newRow("error") << failed << false;
        QTest::newRow("late error") << failed << true;
        QTest::newRow("disconnected") << QStringLiteral("org.freedesktop.DBus.Error.Disconnected") << false;
        QTest::newRow("no id") << QString() << false;
    }

    void unclearAnswerIsLookedUpAfterClosing() {
        QFETCH(QString, error);
        QFETCH(bool, late);
        FakeBridge bridge;
        bridge.beginError = error;
        bridge.beginReply = QStringLiteral("{}");
        bridge.holdErrors = late;
        QVERIFY(bridge.start());
        Harness h(1500, QByteArray(), glance::kForwardGiveUpMs, 300);
        QVERIFY(h.meetBridge());
        bridge.listReply = QStringLiteral(R"([{"id":"begun","owner":"glance"}])");
        h.run(fullscreen(QStringLiteral("a")));
        QTRY_VERIFY(h.window.shown);
        bridge.release();
        QTest::qWait(150);
        QVERIFY(sound(h).isNull());
        QVERIFY(!has(QStringLiteral("bridge.List")) && bridge.ended.isEmpty());
        h.run(command(QStringLiteral("d"), QStringLiteral("dismiss")));
        QTRY_COMPARE(bridge.ended, QStringList{QStringLiteral("begun")});
        QCOMPARE(bridge.begins, QStringList{kTake});
    }

    // Another overlay takes the sound for itself; what the first one's unanswered call began ends, and
    // the hold of the one on screen does not.
    void nextOverlayAfterATimeout() {
        FakeBridge bridge;
        bridge.holdBegin = true;
        QVERIFY(bridge.start());
        Harness h(1500, QByteArray(), glance::kForwardGiveUpMs, 300);
        QVERIFY(h.meetBridge());
        h.run(fullscreen(QStringLiteral("a")));
        QTRY_VERIFY(h.window.shown);
        bridge.holdBegin = false;
        h.run(fullscreen(QStringLiteral("b"), {{QStringLiteral("priority"), 80}}));
        QTRY_COMPARE(bridge.ended, QStringList{QStringLiteral("i1")});
        QVERIFY(h.presenter->holdsInterruption());
        bridge.release();
        QTest::qWait(100);
        QCOMPARE(bridge.ended, QStringList{QStringLiteral("i1")});
        h.run(command(QStringLiteral("d"), QStringLiteral("dismiss"), {{QStringLiteral("all"), true}}));
        QTRY_COMPARE(bridge.ended, (QStringList{QStringLiteral("i1"), QStringLiteral("i2")}));
    }

    // A bridge that restarts forgot the unanswered call as well.
    void bridgeRestartForgetsTheUnansweredCall() {
        FakeBridge bridge;
        bridge.silentBegin = true;
        QVERIFY(bridge.start());
        Harness h(1500, QByteArray(), glance::kForwardGiveUpMs, 300);
        QVERIFY(h.meetBridge());
        h.run(fullscreen(QStringLiteral("a")));
        QTRY_VERIFY(h.window.shown);
        bridge.stop();
        QTRY_VERIFY(!h.bridge->present());
        h.run(command(QStringLiteral("d"), QStringLiteral("dismiss")));
        QTest::qWait(100);
        QVERIFY(bridge.ended.isEmpty() && !has(QStringLiteral("bridge.List")));
    }

    // An older bridge refuses the options after the overlay was closed: it is not asked once more.
    void noFallbackForAClosedOverlay_data() {
        QTest::addColumn<bool>("knowsOptions");
        QTest::addColumn<bool>("quit");
        QTest::newRow("no options") << false << false;
        QTest::newRow("no resume") << true << false;
        QTest::newRow("quitting") << false << true;
    }

    void noFallbackForAClosedOverlay() {
        QFETCH(bool, knowsOptions);
        QFETCH(bool, quit);
        FakeBridge bridge;
        bridge.noOptions = !knowsOptions;
        bridge.noResume = knowsOptions;
        bridge.holdErrors = true;
        QVERIFY(bridge.start());
        Harness h;
        QVERIFY(h.meetBridge());
        h.run(fullscreen(QStringLiteral("a")));
        QTRY_COMPARE(bridge.pending(), 1);
        if (quit)
            h.presenter->shutdown([] {});
        else
            h.run(command(QStringLiteral("d"), QStringLiteral("dismiss")));
        bridge.release();
        QTest::qWait(150);
        QCOMPARE(bridge.begins, QStringList{kTake});
        QVERIFY(bridge.ended.isEmpty());
        QVERIFY(!h.window.shown && !h.presenter->holdsInterruption());
    }

    void rapidBackDuringBegin_data() {
        QTest::addColumn<bool>("card");
        QTest::newRow("opened fullscreen") << false;
        QTest::newRow("a card expanded") << true;
    }

    void rapidBackDuringBegin() {
        QFETCH(bool, card);
        FakeBridge bridge;
        bridge.holdBegin = true;
        QVERIFY(bridge.start());
        Harness h;
        QVERIFY(h.meetBridge());
        if (card) {
            h.run(notify(QStringLiteral("a")));
            h.run(command(QStringLiteral("e"), QStringLiteral("expand")));
        } else {
            h.run(fullscreen(QStringLiteral("a")));
        }
        QTRY_COMPARE(bridge.pending(), 1);
        clearCalls();
        h.window.pressBack();
        h.window.pressBack();
        bridge.release();
        QTRY_COMPARE(bridge.ended, QStringList{QStringLiteral("i1")});
        QTest::qWait(100);
        QCOMPARE(calls(), QStringList{QStringLiteral("bridge.End i1")});
        QVERIFY(!h.presenter->holdsInterruption());
        QCOMPARE(h.service->state(), card ? QStringLiteral("passive") : QStringLiteral("idle"));
        QCOMPARE(h.window.shown, card);
    }

    // The bridge restarts, also so fast that its name never leaves the bus: the ids it forgot are
    // not ended at the new one, and nothing is taken again.
    void bridgeRestartHoldsNothing_data() {
        QTest::addColumn<bool>("gap");
        QTest::newRow("with a gap") << true;
        QTest::newRow("without a gap") << false;
    }

    void bridgeRestartHoldsNothing() {
        QFETCH(bool, gap);
        FakeBridge first;
        QVERIFY(first.start());
        Harness h;
        QVERIFY(h.meetBridge());
        h.run(fullscreen(QStringLiteral("a")));
        QTRY_VERIFY(h.presenter->holdsInterruption());
        FakeBridge second({}, QStringLiteral("second-bridge"));
        if (!gap)
            QVERIFY(second.startQueued());
        first.stop();
        QTRY_VERIFY(!h.presenter->holdsInterruption());
        QVERIFY(sound(h).isNull());
        if (gap)
            QVERIFY(second.start());
        QTRY_VERIFY(h.bridge->isBridge(second.uniqueName()));
        QVERIFY(h.window.shown);
        h.run(command(QStringLiteral("d"), QStringLiteral("dismiss")));
        QTest::qWait(100);
        QVERIFY(!h.window.shown);
        QVERIFY(first.ended.isEmpty() && second.ended.isEmpty() && second.begins.isEmpty());
    }

    // The bridge restarted while a guard is about to be replaced by a takeover.
    void guardForgottenByTheBridgeIsNotEnded() {
        FakeBridge first;
        QVERIFY(first.start());
        Harness h;
        QVERIFY(h.meetBridge());
        h.run(interactive(QStringLiteral("a")));
        QTRY_VERIFY(h.presenter->holdsInterruption());
        FakeBridge second({}, QStringLiteral("second-bridge"));
        second.interruptions = 10;
        second.holdBegin = true;
        QVERIFY(second.startQueued());
        first.stop();
        // Sent before the change of owner was seen, so the guard still counts as held.
        QVERIFY(h.presenter->holdsInterruption());
        h.run(command(QStringLiteral("e"), QStringLiteral("expand")));
        QTRY_COMPARE(second.pending(), 1);
        QTRY_VERIFY(!h.presenter->holdsInterruption());
        second.release();
        QTRY_VERIFY(h.presenter->holdsInterruption());
        QCOMPARE(h.window.presentation, glance::Presentation::Fullscreen);
        QTest::qWait(100);
        QVERIFY(second.ended.isEmpty());
        h.run(command(QStringLiteral("d"), QStringLiteral("dismiss")));
        QTRY_COMPARE(second.ended, QStringList{QStringLiteral("i11")});
    }

    void quitEndsWhatIsHeld() {
        FakeBridge bridge;
        QVERIFY(bridge.start());
        Harness h(1500, kTrusted);
        fakeCameras(h);
        QVERIFY(h.meetBridge());
        h.run(camera(QStringLiteral("a"), QStringLiteral("camera.door"),
                     {{QStringLiteral("presentation"), QStringLiteral("fullscreen")}}));
        QTRY_VERIFY(h.presenter->holdsInterruption());
        clearCalls();
        bool quit = false;
        h.presenter->shutdown([&] { quit = true; });
        QVERIFY(!quit);
        QTRY_VERIFY(quit);
        QCOMPARE(calls(), (QStringList{QStringLiteral("window.hide"), QStringLiteral("window.clear"),
                                       QStringLiteral("provider.stop"), QStringLiteral("bridge.End i1")}));
        QVERIFY(!h.presenter->holdsInterruption());
        // Nothing is shown any more.
        h.run(fullscreen(QStringLiteral("b")));
        QTest::qWait(50);
        QCOMPARE(bridge.begins.size(), 1);
        QVERIFY(!h.window.shown);
    }

    // A Begin on its way is not waited for: the bridge ends what a component that left the bus began.
    void quitDuringBegin() {
        FakeBridge bridge;
        bridge.holdBegin = true;
        QVERIFY(bridge.start());
        Harness h;
        QVERIFY(h.meetBridge());
        h.run(fullscreen(QStringLiteral("a")));
        QTRY_COMPARE(bridge.pending(), 1);
        bool quit = false;
        h.presenter->shutdown([&] { quit = true; });
        QVERIFY(quit);
        // The answer that still arrives maps nothing, and what it names is ended.
        bridge.release();
        QTRY_COMPARE(bridge.ended, QStringList{QStringLiteral("i1")});
        QVERIFY(!h.window.shown);
        QVERIFY(!h.presenter->holdsInterruption());
    }

    // A bridge that does not answer the End is waited for, but not for long.
    void quitWithASilentBridge() {
        FakeBridge bridge;
        bridge.silentEnd = true;
        QVERIFY(bridge.start());
        Harness h;
        QVERIFY(h.meetBridge());
        h.run(fullscreen(QStringLiteral("a")));
        QTRY_VERIFY(h.presenter->holdsInterruption());
        QElapsedTimer timer;
        timer.start();
        bool quit = false;
        h.presenter->shutdown([&] { quit = true; });
        QTRY_VERIFY_WITH_TIMEOUT(quit, 10000);
        // The bus counts the 5 s with a coarse timer, which may be 5 % early.
        QVERIFY(timer.elapsed() >= 4500 && timer.elapsed() < 8000);
    }

    void expandTakesBeforeTheGuardEnds() {
        FakeBridge bridge;
        QVERIFY(bridge.start());
        Harness h;
        QVERIFY(h.meetBridge());
        h.run(interactive(QStringLiteral("a")));
        QTRY_VERIFY(h.presenter->holdsInterruption());
        QVERIFY(sound(h).isNull());
        h.run(command(QStringLiteral("e"), QStringLiteral("expand")));
        QTRY_COMPARE(bridge.ended, QStringList{QStringLiteral("i1")});
        QCOMPARE(bridge.begins, (QStringList{QStringLiteral("glance_interactive"), kTake}));
        QVERIFY(before(QStringLiteral("bridge.Begin"), QStringLiteral("bridge.End i1")));
        QCOMPARE(sound(h).toString(), QStringLiteral("free"));
        h.run(command(QStringLiteral("d"), QStringLiteral("dismiss")));
        QTRY_COMPARE(bridge.ended, (QStringList{QStringLiteral("i1"), QStringLiteral("i2")}));
    }

    // No takeover, whatever the reason: the guard is what is left, until the overlay closes.
    void expandKeepsTheGuardWhenTheTakeFails_data() {
        QTest::addColumn<QString>("error"); // empty: no answer
        QTest::newRow("timeout") << QString();
        QTest::newRow("refused") << QStringLiteral("org.bigscreen.Bridge.Error.UnknownOwner");
        QTest::newRow("bridge error") << QStringLiteral("org.freedesktop.DBus.Error.Failed");
    }

    void expandKeepsTheGuardWhenTheTakeFails() {
        QFETCH(QString, error);
        FakeBridge bridge;
        QVERIFY(bridge.start());
        Harness h(1500, QByteArray(), glance::kForwardGiveUpMs, 300);
        QVERIFY(h.meetBridge());
        h.run(interactive(QStringLiteral("a")));
        QTRY_VERIFY(h.presenter->holdsInterruption());
        bridge.beginError = error;
        bridge.silentBegin = error.isEmpty();
        h.run(command(QStringLiteral("e"), QStringLiteral("expand")));
        QTRY_COMPARE(h.window.presentation, glance::Presentation::Fullscreen);
        QTest::qWait(100);
        QCOMPARE(bridge.begins, (QStringList{QStringLiteral("glance_interactive"), kTake}));
        QVERIFY(bridge.ended.isEmpty());
        QVERIFY(h.presenter->holdsInterruption());
        QVERIFY(sound(h).isNull());
        QVERIFY(!has(QStringLiteral("bridge.List")));
        h.run(command(QStringLiteral("d"), QStringLiteral("dismiss")));
        QTRY_VERIFY(has(QStringLiteral("bridge.List")));
        // After a timeout also what the takeover may have begun.
        QStringList ended{QStringLiteral("i1")};
        if (error.isEmpty())
            ended.append(QStringLiteral("i2"));
        QTRY_COMPARE(bridge.ended, ended);
        QVERIFY(before(QStringLiteral("window.hide"), QStringLiteral("bridge.End i1")));
        QVERIFY(!h.presenter->holdsInterruption());
    }

    // Minimized again while the takeover is on its way: the guard is all the card needs, so the
    // takeover ends as soon as its id is known.
    void minimizeDuringTheTakeoverOfAGuard() {
        FakeBridge bridge;
        QVERIFY(bridge.start());
        Harness h;
        QVERIFY(h.meetBridge());
        h.run(interactive(QStringLiteral("a")));
        QTRY_VERIFY(h.presenter->holdsInterruption());
        bridge.holdBegin = true;
        h.run(command(QStringLiteral("e"), QStringLiteral("expand")));
        QTRY_COMPARE(bridge.pending(), 1);
        h.run(command(QStringLiteral("m"), QStringLiteral("minimize")));
        bridge.release();
        QTRY_COMPARE(bridge.ended, QStringList{QStringLiteral("i2")});
        QVERIFY(h.presenter->holdsInterruption());
        QCOMPARE(h.presenter->applied().interruption, glance::Interruption::Guard);
        QVERIFY(sound(h).isNull());
        QVERIFY(h.window.shown);
        // Expanded once more, it takes the sound again, and the guard goes as usual.
        bridge.holdBegin = false;
        h.run(command(QStringLiteral("x"), QStringLiteral("expand")));
        QTRY_COMPARE(bridge.ended, (QStringList{QStringLiteral("i2"), QStringLiteral("i1")}));
        QCOMPARE(sound(h).toString(), QStringLiteral("free"));
        h.window.pressBack();
        h.window.pressBack();
        QTRY_COMPARE(bridge.ended,
                     (QStringList{QStringLiteral("i2"), QStringLiteral("i1"), QStringLiteral("i3")}));
        QCOMPARE(bridge.interruptions, 3);
        QVERIFY(!h.window.shown);
    }

    void replaceKeepsOneHold() {
        FakeBridge bridge;
        bridge.holdBegin = true;
        QVERIFY(bridge.start());
        Harness h;
        QVERIFY(h.meetBridge());
        const QJsonObject key{{QStringLiteral("key"), QStringLiteral("k")}};
        // Replaced while the takeover is on its way, and again once it is on screen.
        h.run(fullscreen(QStringLiteral("a"), key));
        QTRY_COMPARE(bridge.pending(), 1);
        h.run(fullscreen(QStringLiteral("b"), key));
        bridge.release();
        QTRY_VERIFY(h.window.shown);
        QCOMPARE(h.presenter->applied().revision, 1);
        h.run(fullscreen(QStringLiteral("c"), key));
        // Also by one that would only guard, and back.
        QJsonObject optedOut = fullscreen(QStringLiteral("d"), key);
        optedOut.insert(QStringLiteral("pause_media"), false);
        h.run(optedOut);
        h.run(fullscreen(QStringLiteral("e"), key));
        QCOMPARE(h.presenter->applied().revision, 4);
        QTest::qWait(100);
        QCOMPARE(bridge.begins, QStringList{kTake});
        QVERIFY(bridge.ended.isEmpty());
        h.run(command(QStringLiteral("x"), QStringLiteral("dismiss")));
        QTRY_COMPARE(bridge.ended, QStringList{QStringLiteral("i1")});
    }

    // The hold spans the whole stack of fullscreen overlays, also one that arrives while the first
    // takeover has not been answered.
    void closingTheLastTakeoverEndsOnce() {
        FakeBridge bridge;
        bridge.holdBegin = true;
        QVERIFY(bridge.start());
        Harness h;
        QVERIFY(h.meetBridge());
        h.run(fullscreen(QStringLiteral("a"), {{QStringLiteral("priority"), 50}}));
        QTRY_COMPARE(bridge.pending(), 1);
        h.run(fullscreen(QStringLiteral("b"), {{QStringLiteral("priority"), 80}}));
        bridge.release();
        QTRY_VERIFY(h.window.shown);
        QCOMPARE(h.window.spec.priority, 80);
        h.run(fullscreen(QStringLiteral("c"), {{QStringLiteral("priority"), 90}}));
        QCOMPARE(h.window.spec.priority, 90);
        h.window.pressBack();
        QCOMPARE(h.window.spec.priority, 80);
        h.window.pressBack();
        QCOMPARE(h.window.spec.priority, 50);
        QVERIFY(h.window.shown);
        QTest::qWait(100);
        QVERIFY(bridge.ended.isEmpty());
        h.window.pressBack();
        QTRY_COMPARE(bridge.ended, QStringList{QStringLiteral("i1")});
        QVERIFY(!h.window.shown);
        QCOMPARE(bridge.begins, QStringList{kTake});
    }

    void endComesAfterUnmapAndProviderStop() {
        FakeBridge bridge;
        QVERIFY(bridge.start());
        Harness h(1500, kTrusted);
        fakeCameras(h);
        QVERIFY(h.meetBridge());
        h.run(camera(QStringLiteral("a"), QStringLiteral("camera.door"),
                     {{QStringLiteral("presentation"), QStringLiteral("fullscreen")}}));
        QTRY_VERIFY(h.window.shown);
        clearCalls();
        h.window.pressBack();
        QTRY_COMPARE(bridge.ended, QStringList{QStringLiteral("i1")});
        QCOMPARE(calls(), (QStringList{QStringLiteral("window.hide"), QStringLiteral("window.clear"),
                                       QStringLiteral("provider.stop"), QStringLiteral("bridge.End i1")}));
    }

    void storedOptOutGuards() {
        FakeBridge bridge;
        QVERIFY(bridge.start());
        Harness h(1500, R"({"default_pause_media": false})");
        QVERIFY(h.meetBridge());
        h.run(fullscreen(QStringLiteral("a")));
        QTRY_VERIFY(h.window.shown);
        QCOMPARE(calls().first(), QStringLiteral("bridge.Guard"));
        QCOMPARE(bridge.begins, QStringList{QStringLiteral("glance_fullscreen")});
        QVERIFY(h.presenter->holdsInterruption());
        QVERIFY(sound(h).isNull());
    }

    // The output goes away while the bridge has not answered, and is back before it does.
    void lostDuringBegin() {
        FakeBridge bridge;
        QVERIFY(bridge.start());
        Harness h;
        QVERIFY(h.meetBridge());
        h.run(notify(QStringLiteral("a")));
        bridge.holdBegin = true;
        h.run(command(QStringLiteral("e"), QStringLiteral("expand")));
        QTRY_COMPARE(bridge.pending(), 1);
        h.window.lose();
        // The output is back.
        Q_EMIT qGuiApp->screenAdded(nullptr);
        QVERIFY(!h.window.shown);
        bridge.release();
        QTRY_VERIFY(h.window.shown);
        QCOMPARE(h.window.presentation, glance::Presentation::Fullscreen);
        QCOMPARE(bridge.interruptions, 1);
        h.run(command(QStringLiteral("d"), QStringLiteral("dismiss")));
        QTRY_COMPARE(bridge.ended, QStringList{QStringLiteral("i1")});
    }

    // A stop is not queued behind the bridge's answer: what is on screen goes at once, and what the
    // bridge began meanwhile ends when its id is known.
    void stoppedDuringBeginLeavesTheScreenAtOnce_data() {
        QTest::addColumn<QString>("card");
        QTest::addColumn<QString>("stop");
        const QString passive = QStringLiteral("passive");
        const QString focused = QStringLiteral("interactive");
        QTest::newRow("passive, dismiss") << passive << QStringLiteral("dismiss");
        QTest::newRow("passive, lock") << passive << QStringLiteral("lock");
        QTest::newRow("interactive, dismiss") << focused << QStringLiteral("dismiss");
        QTest::newRow("interactive, lock") << focused << QStringLiteral("lock");
        QTest::newRow("interactive, back twice") << focused << QStringLiteral("back");
    }

    void stoppedDuringBeginLeavesTheScreenAtOnce() {
        QFETCH(QString, card);
        QFETCH(QString, stop);
        FakeBridge bridge;
        QVERIFY(bridge.start());
        FakeScreenSaver saver(false);
        QVERIFY(saver.start());
        Harness h;
        QVERIFY(h.meetBridge());
        const bool guarded = card == QLatin1String("interactive");
        h.run(shownAs(QStringLiteral("a"), card));
        QTRY_VERIFY(h.window.shown);
        QCOMPARE(h.presenter->holdsInterruption(), guarded);
        bridge.holdBegin = true;
        h.run(command(QStringLiteral("e"), QStringLiteral("expand")));
        QTRY_COMPARE(bridge.pending(), 1);
        clearCalls();
        if (stop == QLatin1String("lock")) {
            saver.setActive(true);
            QTRY_COMPARE(h.service->state(), QStringLiteral("idle"));
        } else if (stop == QLatin1String("back")) {
            h.window.pressBack();
            QVERIFY(h.window.shown);
            h.window.pressBack();
        } else {
            h.run(command(QStringLiteral("d"), stop));
        }
        // The bridge has not answered yet.
        QCOMPARE(bridge.pending(), 1);
        QVERIFY(!h.window.shown);
        QVERIFY(before(QStringLiteral("window.hide"), QStringLiteral("window.clear")));
        QVERIFY(!h.presenter->applied().shown());
        QVERIFY(!h.presenter->holdsInterruption());
        const QStringList guard = guarded ? QStringList{QStringLiteral("i1")} : QStringList();
        QTRY_COMPARE(bridge.ended, guard);
        const QString late = guarded ? QStringLiteral("i2") : QStringLiteral("i1");
        bridge.release();
        QTRY_COMPARE(bridge.ended, guard + QStringList{late});
        QTest::qWait(100);
        QCOMPARE(bridge.ended, guard + QStringList{late});
        QVERIFY(!has(QStringLiteral("window.show")));
        QVERIFY(!h.presenter->holdsInterruption());
    }

    // Closed while the next one has to wait for the bridge: the closed one does not stay for that.
    void closedCardDoesNotWaitForTheNextOne() {
        FakeBridge bridge;
        QVERIFY(bridge.start());
        Harness h;
        QVERIFY(h.meetBridge());
        h.run(notify(QStringLiteral("a")));
        h.run(fullscreen(QStringLiteral("b")));
        QVERIFY(h.window.shown);
        bridge.holdBegin = true;
        h.run(command(QStringLiteral("d"), QStringLiteral("dismiss")));
        QVERIFY(!h.window.shown);
        QTRY_COMPARE(bridge.pending(), 1);
        // A passive one that comes instead is shown once the bridge answered.
        h.run(notify(QStringLiteral("c")));
        h.run(command(QStringLiteral("e"), QStringLiteral("dismiss")));
        QCOMPARE(h.service->state(), QStringLiteral("passive"));
        bridge.release();
        QTRY_COMPARE(bridge.ended, QStringList{QStringLiteral("i1")});
        QVERIFY(h.window.shown);
        QCOMPARE(h.window.presentation, glance::Presentation::Passive);
        QVERIFY(!h.presenter->holdsInterruption());
    }

    // A take that failed is not a hold: the next expand asks again.
    void failedTakeIsAskedAgainByTheNextExpand_data() {
        QTest::addColumn<QString>("card");
        QTest::newRow("passive") << QStringLiteral("passive");
        QTest::newRow("interactive") << QStringLiteral("interactive");
    }

    void failedTakeIsAskedAgainByTheNextExpand() {
        QFETCH(QString, card);
        FakeBridge bridge;
        QVERIFY(bridge.start());
        Harness h;
        QVERIFY(h.meetBridge());
        h.run(shownAs(QStringLiteral("a"), card));
        QTRY_VERIFY(h.window.shown);
        bridge.begins.clear();
        bridge.beginError = QStringLiteral("org.freedesktop.DBus.Error.Failed");
        h.run(command(QStringLiteral("e"), QStringLiteral("expand")));
        QTRY_COMPARE(h.window.presentation, glance::Presentation::Fullscreen);
        QVERIFY(sound(h).isNull());
        h.run(command(QStringLiteral("m"), QStringLiteral("minimize")));
        QVERIFY(h.window.presentation != glance::Presentation::Fullscreen);
        QCOMPARE(bridge.begins, QStringList{kTake});
        bridge.beginError.clear();
        h.run(command(QStringLiteral("x"), QStringLiteral("expand")));
        QTRY_COMPARE(sound(h).toString(), QStringLiteral("free"));
        QCOMPARE(bridge.begins, (QStringList{kTake, kTake}));
        h.run(command(QStringLiteral("d"), QStringLiteral("dismiss")));
        QTRY_VERIFY(bridge.active.isEmpty());
        QCOMPARE(bridge.ended.size(), bridge.interruptions);
    }

    // Nor does it cover the overlay that comes next.
    void failedTakeDoesNotCoverTheNextOverlay() {
        FakeBridge bridge;
        bridge.beginError = QStringLiteral("org.freedesktop.DBus.Error.Failed");
        QVERIFY(bridge.start());
        Harness h;
        QVERIFY(h.meetBridge());
        h.run(fullscreen(QStringLiteral("a")));
        QTRY_VERIFY(h.window.shown);
        bridge.beginError.clear();
        h.run(fullscreen(QStringLiteral("b"), {{QStringLiteral("priority"), 80}}));
        QTRY_VERIFY(h.presenter->holdsInterruption());
        QCOMPARE(bridge.begins, (QStringList{kTake, kTake}));
        // The one below comes back under the same hold.
        h.window.pressBack();
        QVERIFY(h.window.shown && h.presenter->holdsInterruption());
        h.window.pressBack();
        QTRY_COMPARE(bridge.ended, QStringList{QStringLiteral("i1")});
    }

    // The time an overlay is shown for starts when it is on screen, not while the bridge is waited for.
    void durationStartsOnScreen() {
        FakeBridge bridge;
        bridge.holdBegin = true;
        QVERIFY(bridge.start());
        Harness h;
        QVERIFY(h.meetBridge());
        const auto expiresAt = [&h] {
            return h.service->stateJson()
                .value(QStringLiteral("active"))
                .toObject()
                .value(QStringLiteral("expires_at"));
        };
        h.run(fullscreen(QStringLiteral("a"), {{QStringLiteral("duration"), 1}}));
        QTRY_COMPARE(bridge.pending(), 1);
        QVERIFY(expiresAt().isNull());
        h.now += 3000;
        // Longer than its duration.
        QTest::qWait(1300);
        QCOMPARE(h.service->state(), QStringLiteral("fullscreen"));
        QSignalSpy changed(h.service.get(), &glance::GlanceService::stateChanged);
        bridge.release();
        QTRY_VERIFY(h.window.shown);
        QCOMPARE(expiresAt().toInteger(), h.now / 1000 + 1);
        QVERIFY(!changed.isEmpty());
        h.now += 1000;
        QTRY_COMPARE(h.service->state(), QStringLiteral("idle"));
        QVERIFY(!h.window.shown);
        QTRY_COMPARE(bridge.ended, QStringList{QStringLiteral("i1")});
    }

    // Shrunk to an interactive card, it keeps the takeover it has: there is no End, and no guard.
    void minimizeToInteractiveKeepsTheTakeover() {
        FakeBridge bridge;
        bridge.released = {false};
        QVERIFY(bridge.start());
        Harness h;
        QVERIFY(h.meetBridge());
        h.run(interactive(QStringLiteral("a")));
        QTRY_VERIFY(h.presenter->holdsInterruption());
        h.run(command(QStringLiteral("e"), QStringLiteral("expand")));
        QTRY_COMPARE(bridge.ended, QStringList{QStringLiteral("i1")});
        QCOMPARE(sound(h).toString(), QStringLiteral("busy"));
        h.run(command(QStringLiteral("m"), QStringLiteral("minimize")));
        QCOMPARE(h.window.presentation, glance::Presentation::Interactive);
        QTest::qWait(100);
        QCOMPARE(bridge.ended, QStringList{QStringLiteral("i1")});
        QVERIFY(h.presenter->holdsInterruption());
        QCOMPARE(sound(h).toString(), QStringLiteral("busy"));
        h.run(command(QStringLiteral("x"), QStringLiteral("expand")));
        QCOMPARE(h.window.presentation, glance::Presentation::Fullscreen);
        h.run(command(QStringLiteral("d"), QStringLiteral("dismiss")));
        QTRY_COMPARE(bridge.ended, (QStringList{QStringLiteral("i1"), QStringLiteral("i2")}));
        QCOMPARE(bridge.interruptions, 2);
    }

    // However a takeover's overlay goes: one End, after it left the screen.
    void takeoverEndsOnceHoweverItCloses_data() {
        QTest::addColumn<QString>("how");
        for (const char *how : {"expired", "locked", "gave up", "lost"})
            QTest::newRow(how) << QString::fromLatin1(how);
    }

    void takeoverEndsOnceHoweverItCloses() {
        QFETCH(QString, how);
        FakeBridge bridge;
        QVERIFY(bridge.start());
        FakeScreenSaver saver(false);
        QVERIFY(saver.start());
        Harness h(1500, kTrusted);
        fakeCameras(h);
        QVERIFY(h.meetBridge());
        h.run(camera(QStringLiteral("a"), QStringLiteral("camera.door"),
                     {{QStringLiteral("presentation"), QStringLiteral("fullscreen")},
                      {QStringLiteral("duration"), 1}}));
        QTRY_COMPARE(sound(h).toString(), QStringLiteral("free"));
        QVERIFY(h.window.shown);
        clearCalls();
        if (how == QLatin1String("expired")) {
            h.now += 1000;
        } else if (how == QLatin1String("locked")) {
            saver.setActive(true);
        } else if (how == QLatin1String("gave up")) {
            Q_EMIT h.window.provider->gaveUp();
        } else {
            h.window.lose();
            // Not wanted any more when an output is back.
            h.run(command(QStringLiteral("d"), QStringLiteral("dismiss")));
        }
        QTRY_COMPARE(bridge.ended, QStringList{QStringLiteral("i1")});
        QTest::qWait(150);
        QStringList expected{QStringLiteral("window.hide"), QStringLiteral("window.clear"),
                             QStringLiteral("provider.stop"), QStringLiteral("bridge.End i1")};
        if (how == QLatin1String("lost"))
            expected.removeFirst(); // the window went by itself
        QCOMPARE(calls(), expected);
        QVERIFY(!h.window.shown);
        QVERIFY(!h.presenter->holdsInterruption());
        QVERIFY(sound(h).isNull());
    }

    // What comes back under a closed takeover and needs only a guard gets one, and then the takeover
    // ends: what was playing goes on under the quick menu.
    void closingTheTakeoverOverAGuardedOverlayHandsOver_data() {
        QTest::addColumn<bool>("menu");
        QTest::newRow("quick menu") << true;
        QTest::newRow("opted out") << false;
    }

    void closingTheTakeoverOverAGuardedOverlayHandsOver() {
        QFETCH(bool, menu);
        FakeBridge bridge;
        QVERIFY(bridge.start());
        Harness h(1500, kTrusted);
        fakeCameras(h);
        QVERIFY(h.meetBridge());
        h.run(menu ? command(QStringLiteral("m"), QStringLiteral("open"),
                             {{QStringLiteral("experience"), QStringLiteral("tv-controls")}})
                   : fullscreen(QStringLiteral("m"), false));
        QTRY_VERIFY(h.presenter->holdsInterruption());
        const QString below = h.presenter->applied().overlayId;
        h.run(camera(QStringLiteral("a"), QStringLiteral("camera.door"),
                     {{QStringLiteral("presentation"), QStringLiteral("fullscreen")},
                      {QStringLiteral("priority"), 90}}));
        QTRY_COMPARE(bridge.ended, QStringList{QStringLiteral("i1")});
        QCOMPARE(sound(h).toString(), QStringLiteral("free"));
        bridge.ended.clear();
        clearCalls();
        bridge.holdBegin = true;
        h.window.pressBack();
        // The camera is gone at once; the takeover stays until the guard is there.
        QVERIFY(!h.window.shown);
        QTRY_COMPARE(bridge.pending(), 1);
        QVERIFY(has(QStringLiteral("bridge.Guard")) && !has(QStringLiteral("bridge.Begin")));
        QVERIFY(bridge.ended.isEmpty() && h.presenter->holdsInterruption());
        bridge.release();
        QTRY_COMPARE(bridge.ended, QStringList{QStringLiteral("i2")});
        QVERIFY(before(QStringLiteral("window.show"), QStringLiteral("bridge.End i2")));
        QCOMPARE(h.presenter->applied().overlayId, below);
        QCOMPARE(h.presenter->applied().interruption, glance::Interruption::Guard);
        QVERIFY(h.window.shown && h.presenter->holdsInterruption());
        QVERIFY(sound(h).isNull());
        QTest::qWait(100);
        QCOMPARE(bridge.ended, QStringList{QStringLiteral("i2")});
        QCOMPARE(bridge.interruptions, 3);
        h.window.pressBack();
        QTRY_COMPARE(bridge.ended, (QStringList{QStringLiteral("i2"), QStringLiteral("i3")}));
    }

    void withoutAGuardTheTakeoverIsKept() {
        FakeBridge bridge;
        QVERIFY(bridge.start());
        Harness h;
        QVERIFY(h.meetBridge());
        h.run(command(QStringLiteral("m"), QStringLiteral("open"),
                      {{QStringLiteral("experience"), QStringLiteral("tv-controls")}}));
        QTRY_VERIFY(h.presenter->holdsInterruption());
        h.run(fullscreen(QStringLiteral("a"), {{QStringLiteral("priority"), 90}}));
        QTRY_COMPARE(bridge.ended, QStringList{QStringLiteral("i1")});
        bridge.begins.clear();
        bridge.beginError = QStringLiteral("org.freedesktop.DBus.Error.Failed");
        h.window.pressBack();
        QTRY_COMPARE(h.window.spec.content.experience, QStringLiteral("tv-controls"));
        QTRY_VERIFY(h.window.shown);
        QTest::qWait(100);
        // Asked once, and nothing is ended while the menu is open.
        QCOMPARE(bridge.begins, QStringList{QStringLiteral("glance_fullscreen")});
        QCOMPARE(bridge.ended, QStringList{QStringLiteral("i1")});
        QCOMPARE(sound(h).toString(), QStringLiteral("free"));
        h.window.pressBack();
        QTRY_COMPARE(bridge.ended, (QStringList{QStringLiteral("i1"), QStringLiteral("i2")}));
        QVERIFY(!h.window.shown);
    }

    // While the guard that replaces the takeover is on its way: another takeover comes, so the hold
    // stays and the guard goes; or everything is closed, and both go.
    void changedDuringTheHandOver_data() {
        QTest::addColumn<bool>("closed");
        QTest::newRow("another takeover") << false;
        QTest::newRow("closed") << true;
    }

    void changedDuringTheHandOver() {
        QFETCH(bool, closed);
        FakeBridge bridge;
        QVERIFY(bridge.start());
        Harness h;
        QVERIFY(h.meetBridge());
        h.run(fullscreen(QStringLiteral("m"), false));
        QTRY_VERIFY(h.presenter->holdsInterruption());
        h.run(fullscreen(QStringLiteral("a"), {{QStringLiteral("priority"), 90}}));
        QTRY_COMPARE(bridge.ended, QStringList{QStringLiteral("i1")});
        bridge.ended.clear();
        bridge.holdBegin = true;
        h.window.pressBack();
        QTRY_COMPARE(bridge.pending(), 1);
        if (closed) {
            h.window.pressBack();
            // Nothing is shown and nothing will be: the takeover does not wait for the guard.
            QTRY_COMPARE(bridge.ended, QStringList{QStringLiteral("i2")});
            bridge.release();
            QTRY_COMPARE(bridge.ended, (QStringList{QStringLiteral("i2"), QStringLiteral("i3")}));
            QVERIFY(!h.window.shown);
            return;
        }
        h.run(fullscreen(QStringLiteral("b"), {{QStringLiteral("priority"), 90}}));
        bridge.release();
        QTRY_COMPARE(bridge.ended, QStringList{QStringLiteral("i3")});
        QVERIFY(h.window.shown);
        QCOMPARE(h.window.spec.priority, 90);
        QCOMPARE(sound(h).toString(), QStringLiteral("free"));
        QCOMPARE(bridge.interruptions, 3);
    }

    // One that only interrupts a takeover leaves it alone: the hold spans the stack.
    void guardedOverlayOverATakeoverKeepsIt() {
        FakeBridge bridge;
        QVERIFY(bridge.start());
        Harness h;
        QVERIFY(h.meetBridge());
        h.run(fullscreen(QStringLiteral("a")));
        QTRY_VERIFY(h.presenter->holdsInterruption());
        QJsonObject over = fullscreen(QStringLiteral("b"), false);
        over.insert(QStringLiteral("priority"), 90);
        h.run(over);
        QCOMPARE(h.window.spec.priority, 90);
        h.window.pressBack();
        QTest::qWait(100);
        QVERIFY(h.window.shown && bridge.ended.isEmpty());
        QCOMPARE(bridge.begins, QStringList{kTake});
        h.window.pressBack();
        QTRY_COMPARE(bridge.ended, QStringList{QStringLiteral("i1")});
    }

    // What an earlier run of Glance left behind ends when the bridge is first seen.
    void leftoversEndAtStart() {
        FakeBridge bridge;
        bridge.active = {QJsonObject{{QStringLiteral("id"), QStringLiteral("old")},
                                     {QStringLiteral("owner"), QStringLiteral("glance")}},
                         QJsonObject{{QStringLiteral("id"), QStringLiteral("theirs")},
                                     {QStringLiteral("owner"), QStringLiteral("cast")}}};
        QVERIFY(bridge.start());
        Harness h;
        QTRY_COMPARE(bridge.ended, QStringList{QStringLiteral("old")});
        QTest::qWait(50);
        QCOMPARE(bridge.ended, QStringList{QStringLiteral("old")});
    }

    void expandingAFocusedOverlayOnlyConfigures() {
        FakeBridge bridge;
        QVERIFY(bridge.start());
        Harness h;
        QVERIFY(h.meetBridge());
        h.run(quiet(QStringLiteral("a"), QStringLiteral("interactive")));
        QTRY_VERIFY(h.presenter->holdsInterruption());
        clearCalls();
        h.run(command(QStringLiteral("b"), QStringLiteral("expand")));
        QCOMPARE(calls(), (QStringList{QStringLiteral("surface.configure exclusive"),
                                       QStringLiteral("window.content notification")}));
        QCOMPARE(h.window.presentation, glance::Presentation::Fullscreen);
    }

    void commandsDuringBeginAreCoalesced() {
        FakeBridge bridge;
        QVERIFY(bridge.start());
        Harness h;
        QVERIFY(h.meetBridge());
        bridge.holdBegin = true;
        h.run(fullscreen(QStringLiteral("a"), true));
        QTRY_COMPARE(bridge.pending(), 1);
        h.run(command(QStringLiteral("d"), QStringLiteral("dismiss")));
        bridge.holdBegin = false;
        bridge.release();
        // The outdated target is never mapped and the interruption is ended again.
        QTRY_COMPARE(bridge.ended, QStringList{QStringLiteral("i1")});
        QVERIFY(!has(QStringLiteral("surface.configure exclusive")));
        QVERIFY(!has(QStringLiteral("window.show")));
        QVERIFY(!h.presenter->holdsInterruption());
    }

    void noBridgeCarriesOn() {
        Harness h;
        h.run(fullscreen(QStringLiteral("a"), true));
        QTRY_VERIFY(has(QStringLiteral("window.show")));
        QVERIFY(has(QStringLiteral("surface.configure exclusive")));
        QVERIFY(!h.presenter->holdsInterruption());
    }

    void unknownOwnerCarriesOn() {
        FakeBridge bridge;
        bridge.beginError = QStringLiteral("org.bigscreen.Bridge.Error.UnknownOwner");
        QVERIFY(bridge.start());
        Harness h;
        QVERIFY(h.meetBridge());
        h.run(fullscreen(QStringLiteral("a"), true));
        QTRY_VERIFY(has(QStringLiteral("window.show")));
        QVERIFY(!h.presenter->holdsInterruption());
    }

    void silentBridgeTimesOut() {
        FakeBridge bridge;
        bridge.silentBegin = true;
        QVERIFY(bridge.start());
        Harness h(300);
        QVERIFY(h.meetBridge());
        h.run(fullscreen(QStringLiteral("a"), false));
        QTest::qWait(100);
        QVERIFY(!has(QStringLiteral("window.show")));
        QTRY_VERIFY_WITH_TIMEOUT(has(QStringLiteral("window.show")), 3000);
        QVERIFY(!h.presenter->holdsInterruption());
    }

    void bridgeWithoutGuardCarriesOn() {
        BridgeInterfaces interfaces;
        interfaces.guard = false;
        FakeBridge bridge(interfaces);
        QVERIFY(bridge.start());
        Harness h;
        QVERIFY(h.meetBridge());
        h.run(fullscreen(QStringLiteral("a"), false));
        QTRY_VERIFY(has(QStringLiteral("window.show")));
        QVERIFY(!h.presenter->holdsInterruption());
    }

    void bridgeLeavingForgetsInterruptions() {
        FakeBridge bridge;
        QVERIFY(bridge.start());
        Harness h;
        QVERIFY(h.meetBridge());
        h.run(fullscreen(QStringLiteral("a"), true));
        QTRY_VERIFY(h.presenter->holdsInterruption());
        bridge.stop();
        QTRY_VERIFY(!h.presenter->holdsInterruption());
        h.run(command(QStringLiteral("d"), QStringLiteral("dismiss")));
        QTest::qWait(50);
        QVERIFY(bridge.ended.isEmpty());
    }

    void lostWindowComesBack() {
        Harness h;
        h.run(notify(QStringLiteral("a")));
        QVERIFY(h.window.shown);
        clearCalls();
        h.window.lose();
        QVERIFY(!h.presenter->applied().shown());
        QCOMPARE(h.window.provider, nullptr);
        // Commands while suspended change nothing on screen ...
        h.run(notify(QStringLiteral("b"), {{QStringLiteral("priority"), 90}}));
        QVERIFY(!has(QStringLiteral("window.show")));
        // ... until an output is back.
        Q_EMIT qGuiApp->screenAdded(nullptr);
        QVERIFY(h.window.shown);
        // The retry timer finds nothing left to do.
        QTest::qWait(100);
        QCOMPARE(h.presenter->applied().overlayId, h.service->engine().active()->id);
        // Losing a window that shows nothing does nothing.
        h.run(command(QStringLiteral("d"), QStringLiteral("dismiss"), {{QStringLiteral("all"), true}}));
        clearCalls();
        h.window.lose();
        QVERIFY(calls().isEmpty());
    }

    void contentWithoutProviderSaysUnavailable() {
        Harness h(1500, "{\"trusted_origins\": [\"http://127.0.0.1:1\"]}");
        // A build without a provider for pictures.
        h.providers = glance::ProviderRegistry();
        const QJsonObject image{{QStringLiteral("type"), QStringLiteral("image")},
                                {QStringLiteral("url"), QStringLiteral("http://127.0.0.1:1/a.png")}};
        QJsonObject request = notify(QStringLiteral("a"));
        request.insert(QStringLiteral("content"), image);
        QVERIFY(h.run(request).value(QStringLiteral("ok")).toBool());
        QVERIFY(h.window.provider);
        QCOMPARE(h.window.provider->status(), QStringLiteral("error"));
        QCOMPARE(h.window.provider->errorText(), QStringLiteral("This content is not available"));
        QVERIFY(h.window.provider->view().isEmpty());
        QCOMPARE(h.window.provider->autoHeight(), 0);
        QVERIFY(!h.window.provider->handleKey(Qt::Key_Return));
        h.run(command(QStringLiteral("d"), QStringLiteral("dismiss")));
        QVERIFY(!h.window.provider);
    }

    void textSizeAndDefaultsFromTheSettings() {
        Harness h(1500, R"({"text_scale": 1.5, "default_position": "bottom_left", "overscan": 0})");
        h.run(notify(QStringLiteral("a")));
        QCOMPARE(h.window.textScale, 1.5);
        // A notification without a message asks for 120 px at 1080p; larger text, a taller card.
        QCOMPARE(h.surface.last.size.height(), 180);
        QCOMPARE(h.window.spec.position, QStringLiteral("bottom_left"));
        QCOMPARE(h.surface.last.anchors, Qt::BottomEdge | Qt::LeftEdge);
    }

    void replacingContentReloads() {
        Harness h;
        h.run(notify(QStringLiteral("a"), {{QStringLiteral("key"), QStringLiteral("k")}}));
        glance::ContentProvider *first = h.window.provider;
        clearCalls();
        h.run(notify(QStringLiteral("b"), {{QStringLiteral("key"), QStringLiteral("k")}}));
        QVERIFY(h.window.provider != first);
        QCOMPARE(calls(),
                 (QStringList{QStringLiteral("window.hide"), QStringLiteral("window.clear"),
                              QStringLiteral("surface.configure passive"),
                              QStringLiteral("window.content notification"), QStringLiteral("window.show")}));
    }

    // The card is the usual 16:9 one until the first picture, then takes the picture's shape; the
    // next overlay of that camera opens in its shape at once.
    void cardTakesThePictureShape() {
        Harness h(1500, "{\"trusted_origins\": [\"http://127.0.0.1:1\"], \"overscan\": 0.05}");
        fakeCameras(h);
        h.run(camera(QStringLiteral("a"), QStringLiteral("camera.door")));
        QCOMPARE(h.surface.last.size, QSize(538, 303));
        auto *door = dynamic_cast<FakeCamera *>(h.window.provider);
        QVERIFY(door);
        clearCalls();
        door->setPicture(QSize(1024, 1024));
        QCOMPARE(calls(), QStringList{QStringLiteral("surface.configure passive")});
        QCOMPARE(h.surface.last.size, QSize(404, 404));
        QCOMPARE(h.surface.last.anchors, Qt::TopEdge | Qt::RightEdge);
        // The same size again changes nothing.
        clearCalls();
        door->setPicture(QSize(512, 512));
        QVERIFY(calls().isEmpty());
        // Fullscreen is the whole screen whatever the picture.
        h.run(command(QStringLiteral("b"), QStringLiteral("expand")));
        QTRY_COMPARE(h.surface.last.size, QSize(1920, 1080));
        clearCalls();
        door->setPicture(QSize(640, 480));
        QVERIFY(calls().isEmpty());
        h.run(command(QStringLiteral("c"), QStringLiteral("dismiss")));
        // Remembered: the door opens square at once, another camera with the usual card.
        h.run(camera(QStringLiteral("d"), QStringLiteral("camera.door")));
        QCOMPARE(h.surface.last.size, QSize(466, 349));
        h.run(command(QStringLiteral("e"), QStringLiteral("dismiss")));
        h.run(camera(QStringLiteral("f"), QStringLiteral("camera.garden")));
        QCOMPARE(h.surface.last.size, QSize(538, 303));
    }

    // A picture size from content that is no longer on screen does not move the card.
    void stalePictureIsIgnored() {
        Harness h(1500, "{\"trusted_origins\": [\"http://127.0.0.1:1\"]}");
        fakeCameras(h);
        h.run(camera(QStringLiteral("a"), QStringLiteral("camera.door"),
                     {{QStringLiteral("key"), QStringLiteral("door")}}));
        QPointer<FakeCamera> first = dynamic_cast<FakeCamera *>(h.window.provider);
        h.run(camera(QStringLiteral("b"), QStringLiteral("camera.door"),
                     {{QStringLiteral("key"), QStringLiteral("door")}}));
        QVERIFY(first);
        QVERIFY(h.window.provider != first);
        clearCalls();
        first->setPicture(QSize(1024, 1024));
        QVERIFY(calls().isEmpty());
    }

    // Sizes of at most kRememberedPictures cameras are kept.
    void rememberedPicturesAreBounded() {
        Harness h(1500, "{\"trusted_origins\": [\"http://127.0.0.1:1\"]}");
        fakeCameras(h);
        for (int i = 0; i <= glance::kRememberedPictures; ++i) {
            h.run(camera(QStringLiteral("s%1").arg(i), QStringLiteral("camera.c%1").arg(i)));
            dynamic_cast<FakeCamera *>(h.window.provider)->setPicture(QSize(1000, 1000));
            h.run(command(QStringLiteral("d%1").arg(i), QStringLiteral("dismiss")));
        }
        // The first camera was forgotten when the 33rd came; the last one is known.
        h.run(camera(QStringLiteral("x"), QStringLiteral("camera.c0")));
        QCOMPARE(h.surface.last.size, QSize(538, 303));
        h.run(command(QStringLiteral("y"), QStringLiteral("dismiss")));
        h.run(camera(QStringLiteral("z"), QStringLiteral("camera.c%1").arg(glance::kRememberedPictures)));
        QCOMPARE(h.surface.last.size.width(), h.surface.last.size.height());
    }
};

QTEST_MAIN(PresenterTest)
#include "tst_presenter.moc"
