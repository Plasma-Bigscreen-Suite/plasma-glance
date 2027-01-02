#include "fakebridge.h"
#include "fakedisplay.h"
#include "fakescreensaver.h"
#include "filmwindow.h"
#include "harness.h"

#include <QElapsedTimer>
#include <QGuiApplication>
#include <QJsonArray>
#include <QQuickView>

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

// The service with a film window, whose film the test plays.
struct FilmHarness {
    explicit FilmHarness(const QByteArray &settings = QByteArray())
        : display(QDBusConnection::sessionBus()), film(&display, desktop.view()->engine()),
          h(1500, settings, glance::kForwardGiveUpMs, glance::kTakeTimeoutMs, nullptr, &film) {
        fake.start();
        if (!QTest::qWaitFor([this] { return display.present(); }, 10000))
            qWarning("no display service");
    }
    bool play(const QJsonObject &info = FakeDisplay::info4k()) {
        fake.play(info);
        return QTest::qWaitFor([this] { return film.available(); }, 10000);
    }
    bool take() {
        fake.take();
        return QTest::qWaitFor([this] { return display.taken(); }, 10000);
    }
    bool giveBack() {
        fake.returning();
        fake.free();
        return QTest::qWaitFor([this] { return !display.taken(); }, 10000);
    }

    FakeDisplay fake;
    glance::DisplayClient display;
    glance::QuickOverlayWindow desktop;
    glance::FilmWindow film;
    Harness h;
};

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

    // Another overlay takes the sound for itself. The first one waits below it, so nothing is looked up
    // yet; what its unanswered call began ends when the answer comes, and the hold of the one on
    // screen does not.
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
        QTRY_VERIFY(h.presenter->holdsInterruption());
        QTest::qWait(100);
        QVERIFY(bridge.ended.isEmpty() && !has(QStringLiteral("bridge.List")));
        bridge.release();
        QTRY_COMPARE(bridge.ended, QStringList{QStringLiteral("i1")});
        QCOMPARE(sound(h).toString(), QStringLiteral("free"));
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

    // A Begin that was not answered in time is given up when quitting: what its late answer names
    // is ended.
    void quitAfterATimeout() {
        FakeBridge bridge;
        bridge.holdBegin = true;
        QVERIFY(bridge.start());
        Harness h(1500, QByteArray(), glance::kForwardGiveUpMs, 300);
        QVERIFY(h.meetBridge());
        h.run(fullscreen(QStringLiteral("a")));
        QTRY_VERIFY(h.window.shown);
        QCOMPARE(bridge.pending(), 1);
        bool quit = false;
        h.presenter->shutdown([&] { quit = true; });
        QTRY_VERIFY(quit);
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
        // Shrunk and closed at once: the guard it was about to get goes too.
        h.window.pressBack();
        h.window.pressBack();
        QTRY_COMPARE(bridge.ended, (QStringList{QStringLiteral("i2"), QStringLiteral("i1"),
                                                QStringLiteral("i3"), QStringLiteral("i4")}));
        QCOMPARE(bridge.interruptions, 4);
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
        QCOMPARE(h.presenter->applied().revision, 2);
        QCOMPARE(bridge.begins, QStringList{kTake});
        // By one that only guards: it is on screen at once, and the takeover ends when the guard is
        // there.
        QJsonObject optedOut = fullscreen(QStringLiteral("d"), key);
        optedOut.insert(QStringLiteral("pause_media"), false);
        h.run(optedOut);
        QCOMPARE(h.presenter->applied().revision, 3);
        QVERIFY(h.window.shown);
        QTRY_COMPARE(bridge.pending(), 1);
        QVERIFY(bridge.ended.isEmpty() && h.presenter->holdsInterruption());
        bridge.release();
        QTRY_COMPARE(bridge.ended, QStringList{QStringLiteral("i1")});
        QCOMPARE(bridge.active.size(), 1);
        QVERIFY(sound(h).isNull());
        // And back.
        h.run(fullscreen(QStringLiteral("e"), key));
        QTRY_COMPARE(bridge.pending(), 1);
        QCOMPARE(bridge.ended, QStringList{QStringLiteral("i1")});
        QVERIFY(h.window.shown && h.presenter->holdsInterruption());
        bridge.release();
        QTRY_COMPARE(bridge.ended, (QStringList{QStringLiteral("i1"), QStringLiteral("i2")}));
        QCOMPARE(h.presenter->applied().revision, 4);
        QCOMPARE(sound(h).toString(), QStringLiteral("free"));
        QCOMPARE(bridge.begins, (QStringList{kTake, QStringLiteral("glance_fullscreen"), kTake}));
        h.run(command(QStringLiteral("x"), QStringLiteral("dismiss")));
        QTRY_COMPARE(bridge.ended,
                     (QStringList{QStringLiteral("i1"), QStringLiteral("i2"), QStringLiteral("i3")}));
    }

    // Nothing is held after a failed take, so a replacement that only guards gets its guard.
    void optedOutAfterAFailedTakeGuards_data() {
        QTest::addColumn<QString>("error");
        QTest::newRow("refused") << QStringLiteral("org.bigscreen.Bridge.Error.Busy");
        QTest::newRow("unclear") << QStringLiteral("org.freedesktop.DBus.Error.Failed");
    }

    void optedOutAfterAFailedTakeGuards() {
        QFETCH(QString, error);
        FakeBridge bridge;
        bridge.beginError = error;
        QVERIFY(bridge.start());
        Harness h;
        QVERIFY(h.meetBridge());
        QJsonObject shown = fullscreen(QStringLiteral("a"), {{QStringLiteral("key"), QStringLiteral("k")}});
        h.run(shown);
        QTRY_VERIFY(h.window.shown);
        QVERIFY(!h.presenter->holdsInterruption());
        bridge.beginError.clear();
        shown.insert(QStringLiteral("id"), QStringLiteral("b"));
        shown.insert(QStringLiteral("pause_media"), false);
        h.run(shown);
        QTRY_VERIFY(h.presenter->holdsInterruption());
        QCOMPARE(h.presenter->applied().revision, 1);
        QCOMPARE(bridge.begins, (QStringList{kTake, QStringLiteral("glance_fullscreen")}));
        QVERIFY(sound(h).isNull());
        QTest::qWait(100);
        QVERIFY(bridge.ended.isEmpty() && h.window.shown);
        h.window.pressBack();
        QTRY_COMPARE(bridge.ended, QStringList{QStringLiteral("i1")});
    }

    // The takeover stays for as long as any overlay of the stack needs one, whoever began it.
    void takeoverFollowsTheStack_data() {
        QTest::addColumn<bool>("needed");
        QTest::newRow("needed below") << true;
        QTest::newRow("replaced below by one that only guards") << false;
    }

    void takeoverFollowsTheStack() {
        QFETCH(bool, needed);
        FakeBridge bridge;
        QVERIFY(bridge.start());
        Harness h;
        QVERIFY(h.meetBridge());
        QJsonObject lowest = fullscreen(QStringLiteral("a"), {{QStringLiteral("key"), QStringLiteral("k")}});
        h.run(lowest);
        QTRY_VERIFY(h.presenter->holdsInterruption());
        QJsonObject middle = fullscreen(QStringLiteral("m"), false);
        middle.insert(QStringLiteral("priority"), 60);
        h.run(middle);
        h.run(fullscreen(QStringLiteral("t"), {{QStringLiteral("priority"), 90}}));
        QCOMPARE(h.window.spec.priority, 90);
        if (!needed) {
            lowest.insert(QStringLiteral("id"), QStringLiteral("b"));
            lowest.insert(QStringLiteral("pause_media"), false);
            h.run(lowest);
        }
        QTest::qWait(100);
        QCOMPARE(bridge.begins, QStringList{kTake});
        h.window.pressBack();
        QTRY_COMPARE(h.window.spec.priority, 60);
        if (needed) {
            QTest::qWait(100);
            QCOMPARE(bridge.begins, QStringList{kTake});
            QVERIFY(bridge.ended.isEmpty());
            QCOMPARE(sound(h).toString(), QStringLiteral("free"));
        } else {
            QTRY_COMPARE(bridge.ended, QStringList{QStringLiteral("i1")});
            QVERIFY(before(QStringLiteral("bridge.Guard"), QStringLiteral("bridge.End i1")));
            QVERIFY(sound(h).isNull());
        }
        h.window.pressBack();
        QTRY_COMPARE(h.window.spec.priority, 50);
        h.window.pressBack();
        QTRY_COMPARE(bridge.ended.size(), needed ? 1 : 2);
        QCOMPARE(bridge.interruptions, needed ? 1 : 2);
        QVERIFY(bridge.active.isEmpty());
    }

    // The overlay that needed the takeover is dismissed from below the one on screen.
    void takeoverDismissedFromBelowHandsOver() {
        FakeBridge bridge;
        QVERIFY(bridge.start());
        Harness h;
        QVERIFY(h.meetBridge());
        h.run(fullscreen(QStringLiteral("a")));
        QTRY_VERIFY(h.presenter->holdsInterruption());
        const QString below = h.presenter->applied().overlayId;
        QJsonObject over = fullscreen(QStringLiteral("m"), false);
        over.insert(QStringLiteral("priority"), 90);
        h.run(over);
        QCOMPARE(h.window.spec.priority, 90);
        clearCalls();
        h.run(
            command(QStringLiteral("d"), QStringLiteral("dismiss"), {{QStringLiteral("overlay_id"), below}}));
        QTRY_COMPARE(bridge.ended, QStringList{QStringLiteral("i1")});
        QVERIFY(before(QStringLiteral("bridge.Guard"), QStringLiteral("bridge.End i1")));
        QVERIFY(h.window.shown && !has(QStringLiteral("window.")));
        QVERIFY(h.presenter->holdsInterruption() && sound(h).isNull());
        h.window.pressBack();
        QTRY_COMPARE(bridge.ended, (QStringList{QStringLiteral("i1"), QStringLiteral("i2")}));
        QCOMPARE(bridge.interruptions, 2);
    }

    // Two overlays in a row got no answer: nothing is looked up while the second is on screen.
    void twoUnansweredInARow_data() {
        QTest::addColumn<bool>("pauseMedia");
        QTest::newRow("takeover") << true;
        QTest::newRow("guard") << false;
    }

    void twoUnansweredInARow() {
        QFETCH(bool, pauseMedia);
        FakeBridge bridge;
        bridge.holdBegin = true;
        QVERIFY(bridge.start());
        Harness h(300, QByteArray(), glance::kForwardGiveUpMs, 300);
        QVERIFY(h.meetBridge());
        h.run(fullscreen(QStringLiteral("a")));
        QTRY_VERIFY(h.window.shown);
        clearCalls();
        QJsonObject next = fullscreen(QStringLiteral("b"), pauseMedia);
        next.insert(QStringLiteral("priority"), 90);
        h.run(next);
        QTRY_COMPARE(h.window.spec.priority, 90);
        QTest::qWait(200);
        QCOMPARE(bridge.interruptions, 2);
        QVERIFY(h.window.shown && !has(QStringLiteral("bridge.List")) && bridge.ended.isEmpty());
        h.run(command(QStringLiteral("d"), QStringLiteral("dismiss"), {{QStringLiteral("all"), true}}));
        QTRY_VERIFY(bridge.active.isEmpty());
        QVERIFY(has(QStringLiteral("bridge.List")));
        bridge.release();
        QTest::qWait(100);
        QCOMPARE(bridge.ended.size(), 2);
        QCOMPARE(QSet<QString>(bridge.ended.cbegin(), bridge.ended.cend()).size(), 2);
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

    // An overlay that another one interrupts stays on screen, with the keyboard if it has it, until the
    // other is ready: the bridge answered, did not in time, or failed.
    void interruptedOverlayStaysUntilTheNextIsReady_data() {
        QTest::addColumn<QString>("card");
        QTest::addColumn<QString>("outcome");
        for (const char *card : {"passive", "interactive", "guarded fullscreen"}) {
            for (const char *outcome : {"answered", "timeout", "error"})
                QTest::addRow("%s, %s", card, outcome)
                    << QString::fromLatin1(card) << QString::fromLatin1(outcome);
        }
    }

    void interruptedOverlayStaysUntilTheNextIsReady() {
        QFETCH(QString, card);
        QFETCH(QString, outcome);
        FakeBridge bridge;
        QVERIFY(bridge.start());
        const bool timeout = outcome == QLatin1String("timeout");
        Harness h(1500, QByteArray(), glance::kForwardGiveUpMs, timeout ? 600 : 4500);
        QVERIFY(h.meetBridge());
        const bool guarded = card != QLatin1String("passive");
        // From an automation: what a person opened as a card is not interrupted.
        h.run(card.startsWith(QLatin1String("guarded")) ? fullscreen(QStringLiteral("a"), false)
                                                        : shownAs(QStringLiteral("a"), card),
              bridge.uniqueName());
        QTRY_VERIFY(h.window.shown);
        QCOMPARE(h.presenter->holdsInterruption(), guarded);
        const QString below = h.presenter->applied().overlayId;
        clearCalls();
        bridge.holdBegin = true;
        if (outcome == QLatin1String("error")) {
            bridge.beginError = QStringLiteral("org.freedesktop.DBus.Error.Failed");
            bridge.holdErrors = true;
        }
        h.run(fullscreen(QStringLiteral("b"), {{QStringLiteral("priority"), 90}}), bridge.uniqueName());
        QTRY_COMPARE(bridge.pending(), 1);
        QTest::qWait(100);
        QVERIFY(h.window.shown);
        QCOMPARE(h.presenter->applied().overlayId, below);
        QVERIFY(!has(QStringLiteral("window.")) && !has(QStringLiteral("surface.")));
        QVERIFY(bridge.ended.isEmpty());
        QCOMPARE(h.presenter->holdsInterruption(), guarded);
        if (!timeout)
            bridge.release();
        QTRY_COMPARE(h.window.spec.priority, 90);
        QVERIFY(h.window.shown);
        QVERIFY(before(QStringLiteral("window.hide"), QStringLiteral("window.show")));
        h.run(command(QStringLiteral("d"), QStringLiteral("dismiss"), {{QStringLiteral("all"), true}}));
        QTRY_VERIFY(bridge.active.isEmpty());
        QTest::qWait(100);
        QCOMPARE(bridge.ended.size(), bridge.interruptions);
        QCOMPARE(QSet<QString>(bridge.ended.cbegin(), bridge.ended.cend()).size(), bridge.interruptions);
        QVERIFY(!h.window.shown);
    }

    // The one on screen is stopped while the next waits for the bridge: it goes at once.
    void interruptedOverlayStoppedMeanwhile_data() {
        QTest::addColumn<QString>("card");
        QTest::addColumn<QString>("stop");
        QTest::newRow("passive, dismissed") << QStringLiteral("passive") << QStringLiteral("dismiss");
        QTest::newRow("passive, all dismissed") << QStringLiteral("passive") << QStringLiteral("all");
        QTest::newRow("passive, locked") << QStringLiteral("passive") << QStringLiteral("lock");
        QTest::newRow("interactive, dismissed") << QStringLiteral("interactive") << QStringLiteral("dismiss");
        QTest::newRow("interactive, back") << QStringLiteral("interactive") << QStringLiteral("back");
        QTest::newRow("interactive, all dismissed") << QStringLiteral("interactive") << QStringLiteral("all");
        QTest::newRow("interactive, locked") << QStringLiteral("interactive") << QStringLiteral("lock");
    }

    void interruptedOverlayStoppedMeanwhile() {
        QFETCH(QString, card);
        QFETCH(QString, stop);
        FakeBridge bridge;
        QVERIFY(bridge.start());
        FakeScreenSaver saver(false);
        QVERIFY(saver.start());
        Harness h;
        QVERIFY(h.meetBridge());
        const auto automation = [&](const QJsonObject &request) { h.run(request, bridge.uniqueName()); };
        automation(shownAs(QStringLiteral("a"), card));
        QTRY_VERIFY(h.window.shown);
        const QString below = h.presenter->applied().overlayId;
        bridge.holdBegin = true;
        automation(fullscreen(QStringLiteral("b"), {{QStringLiteral("priority"), 90}}));
        QTRY_COMPARE(bridge.pending(), 1);
        QVERIFY(h.window.shown);
        clearCalls();
        bool closed = false;
        if (stop == QLatin1String("dismiss")) {
            h.run(command(QStringLiteral("d"), stop, {{QStringLiteral("overlay_id"), below}}));
        } else if (stop == QLatin1String("back")) {
            h.window.pressBack();
        } else {
            closed = true;
            if (stop == QLatin1String("lock"))
                saver.setActive(true);
            else
                h.run(
                    command(QStringLiteral("d"), QStringLiteral("dismiss"), {{QStringLiteral("all"), true}}));
            QTRY_COMPARE(h.service->state(), QStringLiteral("idle"));
        }
        QCOMPARE(bridge.pending(), 1);
        QVERIFY(!h.window.shown);
        QVERIFY(has(QStringLiteral("window.hide")));
        // The one that waits is not touched by a stop of the other.
        QCOMPARE(h.service->state(), closed ? QStringLiteral("idle") : QStringLiteral("fullscreen"));
        QCOMPARE(h.service->stateJson().value(QStringLiteral("queued")).toInt(), 0);
        bridge.release();
        if (!closed) {
            QTRY_VERIFY(h.window.shown);
            QCOMPARE(h.window.spec.priority, 90);
            h.window.pressBack();
        }
        QTRY_VERIFY(bridge.active.isEmpty());
        QTest::qWait(100);
        QVERIFY(!h.window.shown);
        QCOMPARE(bridge.ended.size(), bridge.interruptions);
        QCOMPARE(QSet<QString>(bridge.ended.cbegin(), bridge.ended.cend()).size(), bridge.interruptions);
    }

    // The next one is dismissed before it was ready: the one on screen never leaves it, and is not
    // asked for again.
    void nextOverlayDismissedMeanwhile_data() {
        QTest::addColumn<QJsonObject>("card");
        QTest::addColumn<QString>("error"); // of the first one's own call
        QTest::addColumn<int>("begins");
        QTest::newRow("passive") << shownAs(QStringLiteral("a"), QStringLiteral("passive")) << QString() << 1;
        QTest::newRow("guarded") << shownAs(QStringLiteral("a"), QStringLiteral("interactive")) << QString()
                                 << 2;
        QTest::newRow("without a hold")
            << fullscreen(QStringLiteral("a")) << QStringLiteral("org.bigscreen.Bridge.Error.Busy") << 2;
    }

    void nextOverlayDismissedMeanwhile() {
        QFETCH(QJsonObject, card);
        QFETCH(QString, error);
        QFETCH(int, begins);
        FakeBridge bridge;
        bridge.beginError = error;
        QVERIFY(bridge.start());
        Harness h;
        QVERIFY(h.meetBridge());
        h.run(card, bridge.uniqueName());
        QTRY_VERIFY(h.window.shown);
        const bool guarded = h.presenter->holdsInterruption();
        bridge.beginError.clear();
        bridge.holdBegin = true;
        clearCalls();
        h.run(fullscreen(QStringLiteral("b"), {{QStringLiteral("priority"), 90}}), bridge.uniqueName());
        QTRY_COMPARE(bridge.pending(), 1);
        h.run(command(QStringLiteral("d"), QStringLiteral("dismiss")));
        QVERIFY(h.window.shown);
        const bool fullscreenBelow = h.service->state() == QLatin1String("fullscreen");
        bridge.release();
        if (fullscreenBelow) {
            // It needed one and had none.
            QTRY_VERIFY(h.presenter->holdsInterruption());
        } else {
            QTRY_COMPARE(bridge.ended, QStringList{guarded ? QStringLiteral("i2") : QStringLiteral("i1")});
        }
        QTest::qWait(100);
        QVERIFY(h.window.shown && !has(QStringLiteral("window.")));
        QCOMPARE(bridge.begins.size(), begins);
        QCOMPARE(h.presenter->holdsInterruption(), guarded || fullscreenBelow);
        h.run(command(QStringLiteral("e"), QStringLiteral("dismiss")));
        QTRY_COMPARE(bridge.ended.size(), bridge.interruptions);
        QVERIFY(bridge.active.isEmpty());
    }

    // The interrupted one itself has no answer yet. What it began does not end while it is on screen.
    void unansweredOverlayIsInterrupted_data() {
        QTest::addColumn<QString>("then");
        QTest::newRow("both answered") << QStringLiteral("answers");
        QTest::newRow("neither answered") << QStringLiteral("timeout");
        QTest::newRow("next dismissed, neither answered") << QStringLiteral("dismiss");
    }

    void unansweredOverlayIsInterrupted() {
        QFETCH(QString, then);
        FakeBridge bridge;
        bridge.holdBegin = true;
        QVERIFY(bridge.start());
        Harness h(1500, QByteArray(), glance::kForwardGiveUpMs, 600);
        QVERIFY(h.meetBridge());
        h.run(fullscreen(QStringLiteral("a")));
        QTRY_VERIFY(h.window.shown);
        clearCalls();
        h.run(fullscreen(QStringLiteral("b"), {{QStringLiteral("priority"), 90}}));
        QTRY_COMPARE(bridge.pending(), 2);
        QVERIFY(h.window.shown);
        QCOMPARE(h.window.spec.priority, 50);
        QVERIFY(bridge.ended.isEmpty() && !has(QStringLiteral("bridge.List")));
        if (then == QLatin1String("answers")) {
            bridge.release();
            QTRY_COMPARE(h.window.spec.priority, 90);
            QTRY_COMPARE(bridge.ended, QStringList{QStringLiteral("i1")});
            QVERIFY(h.presenter->holdsInterruption());
        } else if (then == QLatin1String("timeout")) {
            QTRY_COMPARE(h.window.spec.priority, 90);
            QTest::qWait(100);
            QVERIFY(bridge.ended.isEmpty() && !has(QStringLiteral("bridge.List")));
        } else {
            h.run(command(QStringLiteral("d"), QStringLiteral("dismiss")));
            QTest::qWait(900);
            QVERIFY(h.window.shown);
            QCOMPARE(h.window.spec.priority, 50);
            QVERIFY(!has(QStringLiteral("window.")) && !has(QStringLiteral("bridge.List")));
        }
        QCOMPARE(bridge.begins, (QStringList{kTake, kTake}));
        h.run(command(QStringLiteral("x"), QStringLiteral("dismiss"), {{QStringLiteral("all"), true}}));
        QTRY_VERIFY(bridge.active.isEmpty());
        bridge.release();
        QTest::qWait(100);
        QCOMPARE(bridge.ended.size(), 2);
        QCOMPARE(QSet<QString>(bridge.ended.cbegin(), bridge.ended.cend()).size(), 2);
    }

    // Back on an expanded card is one step back, also when another overlay is about to replace it: it
    // leaves the screen, and comes back in its corner.
    void backOnAnInterruptedExpandedCard() {
        FakeBridge bridge;
        QVERIFY(bridge.start());
        Harness h;
        QVERIFY(h.meetBridge());
        h.run(quiet(QStringLiteral("a")));
        h.run(command(QStringLiteral("e"), QStringLiteral("expand")));
        QTRY_VERIFY(h.presenter->holdsInterruption());
        const QString card = h.presenter->applied().overlayId;
        bridge.holdBegin = true;
        h.run(fullscreen(QStringLiteral("b"), {{QStringLiteral("priority"), 90}}));
        QTRY_COMPARE(bridge.pending(), 1);
        QVERIFY(h.window.shown);
        h.window.pressBack();
        QVERIFY(!h.window.shown);
        QCOMPARE(h.service->state(), QStringLiteral("fullscreen"));
        bridge.release();
        QTRY_VERIFY(h.window.shown);
        QCOMPARE(h.window.spec.priority, 90);
        QTRY_COMPARE(bridge.ended, QStringList{QStringLiteral("i1")});
        h.window.pressBack();
        QCOMPARE(h.presenter->applied().overlayId, card);
        QCOMPARE(h.window.presentation, glance::Presentation::Passive);
        QTRY_COMPARE(bridge.ended, (QStringList{QStringLiteral("i1"), QStringLiteral("i2")}));
    }

    // A take that was refused is not a hold: the next expand is a new request and asks again.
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
        bridge.beginError = QStringLiteral("org.bigscreen.Bridge.Error.Busy");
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

    // A take without an answer is another matter: it may still be answered, so shrinking and expanding
    // again sends no second one, looks nothing up, and the late answer is the hold.
    void unansweredTakeIsNotAskedAgainByTheNextExpand() {
        FakeBridge bridge;
        QVERIFY(bridge.start());
        Harness h(1500, QByteArray(), glance::kForwardGiveUpMs, 300);
        QVERIFY(h.meetBridge());
        h.run(notify(QStringLiteral("a")));
        QTRY_VERIFY(h.window.shown);
        bridge.holdBegin = true;
        h.run(command(QStringLiteral("e"), QStringLiteral("expand")));
        QTRY_COMPARE(h.window.presentation, glance::Presentation::Fullscreen);
        h.run(command(QStringLiteral("m"), QStringLiteral("minimize")));
        QCOMPARE(h.window.presentation, glance::Presentation::Passive);
        QTest::qWait(100);
        QVERIFY(bridge.ended.isEmpty() && !has(QStringLiteral("bridge.List")));
        bridge.holdBegin = false;
        h.run(command(QStringLiteral("x"), QStringLiteral("expand")));
        QCOMPARE(h.window.presentation, glance::Presentation::Fullscreen);
        QTest::qWait(100);
        QCOMPARE(bridge.begins, QStringList{kTake});
        QVERIFY(sound(h).isNull());
        bridge.release();
        QTRY_COMPARE(sound(h).toString(), QStringLiteral("free"));
        QTest::qWait(100);
        QVERIFY(bridge.ended.isEmpty() && !has(QStringLiteral("bridge.List")));
        h.run(command(QStringLiteral("d"), QStringLiteral("dismiss")));
        QTRY_COMPARE(bridge.ended, QStringList{QStringLiteral("i1")});
    }

    // A guard that comes late while its overlay still has the keyboard, because the next one's call is
    // on its way, is kept. When that call gives nothing, it is all there is for the next one.
    void lateGuardWhileTheNextCallIsOnItsWay_data() {
        QTest::addColumn<bool>("expanded");
        QTest::newRow("interrupted") << false;
        QTest::newRow("expanded") << true;
    }

    void lateGuardWhileTheNextCallIsOnItsWay() {
        QFETCH(bool, expanded);
        FakeBridge bridge;
        bridge.holdBegin = true;
        QVERIFY(bridge.start());
        Harness h(300);
        QVERIFY(h.meetBridge());
        h.run(interactive(QStringLiteral("a")), bridge.uniqueName());
        QTRY_VERIFY(h.window.shown);
        QVERIFY(!h.presenter->holdsInterruption());
        bridge.beginError = QStringLiteral("org.bigscreen.Bridge.Error.Busy");
        bridge.holdErrors = true;
        if (expanded)
            h.run(command(QStringLiteral("e"), QStringLiteral("expand")));
        else
            h.run(fullscreen(QStringLiteral("b"), {{QStringLiteral("priority"), 90}}), bridge.uniqueName());
        QTRY_COMPARE(bridge.pending(), 2);
        QCOMPARE(h.window.presentation, glance::Presentation::Interactive);
        // The guard first, then the refusal.
        bridge.release();
        QTRY_COMPARE(h.window.presentation, glance::Presentation::Fullscreen);
        QTest::qWait(100);
        QVERIFY(h.window.shown && h.presenter->holdsInterruption());
        QVERIFY(bridge.ended.isEmpty() && sound(h).isNull());
        QVERIFY(!has(QStringLiteral("bridge.List")));
        QCOMPARE(bridge.begins.size(), 2);
        h.run(command(QStringLiteral("d"), QStringLiteral("dismiss"), {{QStringLiteral("all"), true}}));
        QTRY_COMPARE(bridge.ended, QStringList{QStringLiteral("i1")});
    }

    // A guard that comes late while an overlay that holds nothing covers the one that asked: that one
    // has the keyboard, so the guard is kept, and nothing is asked when the one below comes back.
    void lateGuardBelowAnOverlayWithoutAHold() {
        FakeBridge bridge;
        bridge.holdBegin = true;
        QVERIFY(bridge.start());
        Harness h(300);
        QVERIFY(h.meetBridge());
        h.run(fullscreen(QStringLiteral("a"), false));
        QTRY_VERIFY(h.window.shown);
        bridge.beginError = QStringLiteral("org.bigscreen.Bridge.Error.Busy");
        h.run(fullscreen(QStringLiteral("b"), {{QStringLiteral("priority"), 90}}));
        QTRY_COMPARE(h.window.spec.priority, 90);
        QVERIFY(!h.presenter->holdsInterruption());
        bridge.beginError.clear();
        bridge.release();
        QTRY_VERIFY(h.presenter->holdsInterruption());
        h.window.pressBack();
        QCOMPARE(h.window.spec.priority, 50);
        QTest::qWait(100);
        QVERIFY(h.window.shown && h.presenter->holdsInterruption());
        QVERIFY(bridge.ended.isEmpty() && !has(QStringLiteral("bridge.List")));
        QCOMPARE(bridge.begins.size(), 2);
        h.window.pressBack();
        QTRY_COMPARE(bridge.ended, QStringList{QStringLiteral("i1")});
    }

    // An older bridge refuses the options after the overlay opted out: the plain Begin is not sent, and
    // the overlay gets the guard it now needs.
    void noFallbackForAnOverlayThatOptedOut() {
        FakeBridge bridge;
        bridge.noOptions = true;
        bridge.holdErrors = true;
        QVERIFY(bridge.start());
        Harness h;
        QVERIFY(h.meetBridge());
        QJsonObject shown = fullscreen(QStringLiteral("a"), {{QStringLiteral("key"), QStringLiteral("k")}});
        h.run(shown);
        QTRY_COMPARE(bridge.pending(), 1);
        shown.insert(QStringLiteral("id"), QStringLiteral("b"));
        shown.insert(QStringLiteral("pause_media"), false);
        h.run(shown);
        bridge.release();
        QTRY_VERIFY(h.presenter->holdsInterruption());
        QTRY_VERIFY(h.window.shown);
        QTest::qWait(100);
        QCOMPARE(calls().count(QStringLiteral("bridge.Begin")), 1);
        QCOMPARE(calls().count(QStringLiteral("bridge.Guard")), 1);
        QVERIFY(sound(h).isNull() && bridge.ended.isEmpty());
        h.window.pressBack();
        QTRY_COMPARE(bridge.ended, QStringList{QStringLiteral("i1")});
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

    // Shrunk to an interactive card, it needs only a guard, which replaces the takeover.
    void minimizeToInteractiveHandsOver() {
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
        // It shrinks at once; the takeover ends when the guard is there.
        QCOMPARE(h.window.presentation, glance::Presentation::Interactive);
        QTRY_COMPARE(bridge.ended, (QStringList{QStringLiteral("i1"), QStringLiteral("i2")}));
        QVERIFY(h.presenter->holdsInterruption());
        QVERIFY(sound(h).isNull());
        h.run(command(QStringLiteral("x"), QStringLiteral("expand")));
        QTRY_COMPARE(h.window.presentation, glance::Presentation::Fullscreen);
        QTRY_COMPARE(sound(h).toString(), QStringLiteral("busy"));
        h.run(command(QStringLiteral("d"), QStringLiteral("dismiss")));
        QTRY_COMPARE(bridge.ended, (QStringList{QStringLiteral("i1"), QStringLiteral("i2"),
                                                QStringLiteral("i3"), QStringLiteral("i4")}));
        QCOMPARE(bridge.interruptions, 4);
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
    // ends.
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

    // An older interruption is not ended under an overlay that has none of its own: what it paused
    // would go on. It ends when that overlay closes, also when List had failed before.
    void olderOneStaysUnderAnOverlayWithoutAHold_data() {
        QTest::addColumn<bool>("failed");
        QTest::addColumn<bool>("closedBelow");
        QTest::newRow("left behind, List failed") << true << false;
        QTest::newRow("of an unanswered call") << false << false;
        // Its overlay is closed below the one on screen: looked up only when that one closes too.
        QTest::newRow("of an unanswered call, given up below") << false << true;
    }

    void olderOneStaysUnderAnOverlayWithoutAHold() {
        QFETCH(bool, failed);
        QFETCH(bool, closedBelow);
        FakeBridge bridge;
        if (failed) {
            bridge.active = {QJsonObject{{QStringLiteral("id"), QStringLiteral("i1")},
                                         {QStringLiteral("owner"), QStringLiteral("glance")}}};
            bridge.listError = QStringLiteral("org.freedesktop.DBus.Error.Failed");
        }
        bridge.holdBegin = true;
        QVERIFY(bridge.start());
        Harness h(1500, QByteArray(), glance::kForwardGiveUpMs, 300);
        QVERIFY(h.meetBridge());
        if (!failed) {
            h.run(fullscreen(QStringLiteral("a")));
            QTRY_VERIFY(h.window.shown);
        }
        const QString below = h.presenter->applied().overlayId;
        clearCalls();
        bridge.listError.clear();
        bridge.beginError = QStringLiteral("org.bigscreen.Bridge.Error.Busy");
        h.run(fullscreen(QStringLiteral("b"), {{QStringLiteral("priority"), 90}}));
        QTRY_COMPARE(h.window.spec.priority, 90);
        QTRY_VERIFY(h.window.shown);
        if (closedBelow)
            h.run(command(QStringLiteral("c"), QStringLiteral("dismiss"),
                          {{QStringLiteral("overlay_id"), below}}));
        QTest::qWait(100);
        QVERIFY(!h.presenter->holdsInterruption());
        QVERIFY(!has(QStringLiteral("bridge.List")) && bridge.ended.isEmpty());
        h.run(command(QStringLiteral("d"), QStringLiteral("dismiss"), {{QStringLiteral("all"), true}}));
        QTRY_COMPARE(bridge.ended, QStringList{QStringLiteral("i1")});
        QVERIFY(before(QStringLiteral("window.hide"), QStringLiteral("bridge.List")));
        bridge.release();
        QTest::qWait(100);
        QCOMPARE(bridge.ended, QStringList{QStringLiteral("i1")});
    }

    // A failed List is asked again once a card closed, not when it is shown.
    void failedListIsRepeatedWhenACardCloses() {
        FakeBridge bridge;
        bridge.listError = QStringLiteral("org.freedesktop.DBus.Error.Failed");
        QVERIFY(bridge.start());
        Harness h;
        QVERIFY(h.meetBridge());
        h.run(shownAs(QStringLiteral("a"), QStringLiteral("passive")));
        QTRY_VERIFY(h.window.shown);
        QTest::qWait(100);
        QVERIFY(!has(QStringLiteral("bridge.List")));
        h.run(command(QStringLiteral("d"), QStringLiteral("dismiss")));
        QTRY_VERIFY(has(QStringLiteral("bridge.List")));
    }

    // Expanding ends the guard and a hand-over ends the takeover: neither is the end of what is shown.
    void failedListIsNotRepeatedByAHandOver() {
        FakeBridge bridge;
        bridge.listError = QStringLiteral("org.freedesktop.DBus.Error.Failed");
        QVERIFY(bridge.start());
        Harness h;
        QVERIFY(h.meetBridge());
        h.run(interactive(QStringLiteral("a")));
        QTRY_VERIFY(h.presenter->holdsInterruption());
        h.run(command(QStringLiteral("e"), QStringLiteral("expand")));
        QTRY_COMPARE(bridge.ended, QStringList{QStringLiteral("i1")});
        h.run(command(QStringLiteral("m"), QStringLiteral("minimize")));
        QTRY_COMPARE(bridge.ended, (QStringList{QStringLiteral("i1"), QStringLiteral("i2")}));
        QTest::qWait(100);
        QVERIFY(h.window.shown && !has(QStringLiteral("bridge.List")));
        h.run(command(QStringLiteral("d"), QStringLiteral("dismiss")));
        QTRY_VERIFY(has(QStringLiteral("bridge.List")));
    }

    // Closed while a guard was on its way, so List had to wait: it is asked once that is answered.
    void failedListWaitsForTheGuardOfAClosedOverlay() {
        FakeBridge bridge;
        bridge.listError = QStringLiteral("org.freedesktop.DBus.Error.Failed");
        QVERIFY(bridge.start());
        Harness h;
        QVERIFY(h.meetBridge());
        h.run(shownAs(QStringLiteral("a"), QStringLiteral("passive")));
        QTRY_VERIFY(h.window.shown);
        bridge.holdBegin = true;
        h.run(fullscreen(QStringLiteral("b"), {{QStringLiteral("priority"), 90}}));
        QTRY_COMPARE(bridge.pending(), 1);
        h.run(command(QStringLiteral("d"), QStringLiteral("dismiss"), {{QStringLiteral("all"), true}}));
        QVERIFY(!h.window.shown);
        QTest::qWait(100);
        QVERIFY(!has(QStringLiteral("bridge.List")));
        bridge.release();
        QTRY_VERIFY(has(QStringLiteral("bridge.List")));
        QTRY_COMPARE(bridge.ended, QStringList{QStringLiteral("i1")});
    }

    // A passive overlay over a fullscreen one that needs the takeover: it is neither ended nor begun
    // again, whatever else waits below.
    void passiveOverATakeoverKeepsIt_data() {
        QTest::addColumn<QString>("then");
        QTest::newRow("closed") << QStringLiteral("closed");
        QTest::newRow("over a guarded one") << QStringLiteral("stack");
        QTest::newRow("dismissed below") << QStringLiteral("below");
        QTest::newRow("all dismissed") << QStringLiteral("all");
    }

    void passiveOverATakeoverKeepsIt() {
        QFETCH(QString, then);
        FakeBridge bridge;
        QVERIFY(bridge.start());
        Harness h;
        QVERIFY(h.meetBridge());
        // What a person opened is not covered by a passive one.
        const auto automation = [&](const QJsonObject &request) { h.run(request, bridge.uniqueName()); };
        automation(fullscreen(QStringLiteral("a")));
        QTRY_VERIFY(h.presenter->holdsInterruption());
        const QString first = h.presenter->applied().overlayId;
        if (then == QLatin1String("stack")) {
            QJsonObject middle = fullscreen(QStringLiteral("m"), false);
            middle.insert(QStringLiteral("priority"), 60);
            automation(middle);
        }
        automation(
            shownAs(QStringLiteral("p"), QStringLiteral("passive"), {{QStringLiteral("priority"), 90}}));
        QCOMPARE(h.window.spec.priority, 90);
        QCOMPARE(h.window.presentation, glance::Presentation::Passive);
        QTest::qWait(100);
        QVERIFY(bridge.ended.isEmpty() && h.presenter->holdsInterruption());
        QCOMPARE(sound(h).toString(), QStringLiteral("free"));
        if (then == QLatin1String("below") || then == QLatin1String("all")) {
            const bool all = then == QLatin1String("all");
            h.run(command(QStringLiteral("d"), QStringLiteral("dismiss"),
                          all ? QJsonObject{{QStringLiteral("all"), true}}
                              : QJsonObject{{QStringLiteral("overlay_id"), first}}));
            QTRY_COMPARE(bridge.ended, QStringList{QStringLiteral("i1")});
            QCOMPARE(h.window.shown, !all);
            QCOMPARE(bridge.begins, QStringList{kTake});
            return;
        }
        h.run(command(QStringLiteral("d"), QStringLiteral("dismiss")));
        QVERIFY(h.window.shown);
        if (then == QLatin1String("stack")) {
            QCOMPARE(h.window.spec.priority, 60);
            QTest::qWait(100);
            h.window.pressBack();
        }
        QCOMPARE(h.window.spec.priority, 50);
        QTest::qWait(100);
        QVERIFY(h.window.shown && bridge.ended.isEmpty());
        QCOMPARE(bridge.begins, QStringList{kTake});
        h.window.pressBack();
        QTRY_COMPARE(bridge.ended, QStringList{QStringLiteral("i1")});
    }

    // The same while the take of the one below has no answer: it is not asked again, and what comes
    // late is kept.
    void passiveOverAnUnansweredTake_data() {
        QTest::addColumn<bool>("covered");
        QTest::addColumn<bool>("pauseMedia");
        QTest::addColumn<QString>("presentation");
        const QString whole = QStringLiteral("fullscreen");
        QTest::newRow("answered while covered") << true << true << whole;
        QTest::newRow("answered after it came back") << false << true << whole;
        QTest::newRow("guard, answered after it came back") << false << false << whole;
        // An interactive card is not suspended; it waits in the queue like any other.
        QTest::newRow("guard of a card, answered after it came back")
            << false << false << QStringLiteral("interactive");
    }

    void passiveOverAnUnansweredTake() {
        QFETCH(bool, covered);
        QFETCH(bool, pauseMedia);
        QFETCH(QString, presentation);
        FakeBridge bridge;
        bridge.holdBegin = true;
        QVERIFY(bridge.start());
        Harness h(300, QByteArray(), glance::kForwardGiveUpMs, 300);
        QVERIFY(h.meetBridge());
        h.run(shownAs(QStringLiteral("a"), presentation, {{QStringLiteral("pause_media"), pauseMedia}}),
              bridge.uniqueName());
        QTRY_VERIFY(h.window.shown);
        h.run(shownAs(QStringLiteral("p"), QStringLiteral("passive"), {{QStringLiteral("priority"), 90}}),
              bridge.uniqueName());
        QCOMPARE(h.window.spec.priority, 90);
        QTest::qWait(100);
        if (covered) {
            bridge.release();
            QTRY_VERIFY(h.presenter->holdsInterruption());
        }
        h.run(command(QStringLiteral("d"), QStringLiteral("dismiss")));
        QCOMPARE(h.window.spec.priority, 50);
        QVERIFY(h.window.shown);
        bridge.release();
        QTRY_VERIFY(h.presenter->holdsInterruption());
        QCOMPARE(sound(h).toString(), pauseMedia ? QStringLiteral("free") : QString());
        QTest::qWait(100);
        QVERIFY(bridge.ended.isEmpty() && !has(QStringLiteral("bridge.List")));
        QCOMPARE(bridge.begins.size(), 1);
        h.window.pressBack();
        QTRY_COMPARE(bridge.ended, QStringList{QStringLiteral("i1")});
    }

    // A take or guard that was refused is not tried again because a passive overlay came and went.
    void passiveOverARefusedTake_data() {
        QTest::addColumn<bool>("pauseMedia");
        QTest::addColumn<bool>("covered"); // before the refusal came
        QTest::addColumn<QString>("presentation");
        const QString whole = QStringLiteral("fullscreen");
        QTest::newRow("take") << true << false << whole;
        QTest::newRow("take, covered meanwhile") << true << true << whole;
        QTest::newRow("guard") << false << false << whole;
        QTest::newRow("guard of a card") << false << false << QStringLiteral("interactive");
    }

    void passiveOverARefusedTake() {
        QFETCH(bool, pauseMedia);
        QFETCH(bool, covered);
        QFETCH(QString, presentation);
        FakeBridge bridge;
        bridge.beginError = QStringLiteral("org.bigscreen.Bridge.Error.Busy");
        bridge.holdErrors = covered;
        QVERIFY(bridge.start());
        Harness h;
        QVERIFY(h.meetBridge());
        const auto automation = [&](const QJsonObject &request) { h.run(request, bridge.uniqueName()); };
        automation(shownAs(QStringLiteral("a"), presentation, {{QStringLiteral("pause_media"), pauseMedia}}));
        if (covered)
            QTRY_COMPARE(bridge.pending(), 1);
        else
            QTRY_VERIFY(h.window.shown);
        automation(
            shownAs(QStringLiteral("p"), QStringLiteral("passive"), {{QStringLiteral("priority"), 90}}));
        bridge.release();
        QTRY_COMPARE(h.window.spec.priority, 90);
        QTRY_VERIFY(h.window.shown);
        bridge.beginError.clear();
        h.run(command(QStringLiteral("d"), QStringLiteral("dismiss")));
        QTRY_COMPARE(h.window.spec.priority, 50);
        QTRY_VERIFY(h.window.shown);
        QTest::qWait(100);
        QCOMPARE(bridge.begins.size(), 1);
        QVERIFY(!h.presenter->holdsInterruption() && bridge.ended.isEmpty());
        // Closed and opened again it is a new one.
        h.window.pressBack();
        QVERIFY(!h.window.shown);
        automation(fullscreen(QStringLiteral("b"), pauseMedia));
        QTRY_VERIFY(h.presenter->holdsInterruption());
        QCOMPARE(bridge.begins.size(), 2);
    }

    // An overlay that only guards interrupts one whose take is on its way: that one still needs it.
    void takeForASuspendedOverlayIsKept() {
        FakeBridge bridge;
        QVERIFY(bridge.start());
        Harness h;
        QVERIFY(h.meetBridge());
        const auto automation = [&](const QJsonObject &request) { h.run(request, bridge.uniqueName()); };
        automation(interactive(QStringLiteral("i")));
        QTRY_VERIFY(h.presenter->holdsInterruption());
        bridge.holdBegin = true;
        automation(fullscreen(QStringLiteral("b"), {{QStringLiteral("priority"), 60}}));
        QTRY_COMPARE(bridge.pending(), 1);
        QJsonObject over = fullscreen(QStringLiteral("c"), false);
        over.insert(QStringLiteral("priority"), 90);
        automation(over);
        bridge.release();
        QTRY_COMPARE(h.window.spec.priority, 90);
        QTRY_COMPARE(bridge.ended, QStringList{QStringLiteral("i1")});
        QCOMPARE(sound(h).toString(), QStringLiteral("free"));
        h.window.pressBack();
        QCOMPARE(h.window.spec.priority, 60);
        QTest::qWait(100);
        QCOMPARE(bridge.begins.size(), 2);
        QCOMPARE(bridge.ended, QStringList{QStringLiteral("i1")});
    }

    // A guard that is answered does not end a takeover that an overlay below needs: one that was
    // answered late meanwhile, or one that is needed again.
    void guardDoesNotEndANeededTakeover_data() {
        QTest::addColumn<bool>("late");
        QTest::newRow("answered late meanwhile") << true;
        QTest::newRow("needed again below") << false;
    }

    void guardDoesNotEndANeededTakeover() {
        QFETCH(bool, late);
        FakeBridge bridge;
        bridge.holdBegin = late;
        QVERIFY(bridge.start());
        Harness h(1500, QByteArray(), glance::kForwardGiveUpMs, 300);
        QVERIFY(h.meetBridge());
        QJsonObject below = fullscreen(QStringLiteral("a"), late);
        below.insert(QStringLiteral("key"), QStringLiteral("k"));
        h.run(below);
        QTRY_VERIFY(h.window.shown);
        QJsonObject over = fullscreen(QStringLiteral("m"), false);
        over.insert(QStringLiteral("priority"), 60);
        h.run(over);
        if (!late) {
            // A takeover comes and goes; the guard that follows it is on its way.
            h.run(fullscreen(QStringLiteral("t"), {{QStringLiteral("priority"), 90}}));
            QTRY_COMPARE(bridge.ended, QStringList{QStringLiteral("i1")});
            bridge.holdBegin = true;
            h.window.pressBack();
            QTRY_COMPARE(bridge.pending(), 1);
            below.insert(QStringLiteral("id"), QStringLiteral("again"));
            below.insert(QStringLiteral("pause_media"), true);
            h.run(below);
        } else {
            QTRY_COMPARE(bridge.pending(), 2);
        }
        bridge.release();
        const QStringList guards = late ? QStringList{QStringLiteral("i2")}
                                        : QStringList{QStringLiteral("i1"), QStringLiteral("i3")};
        QTRY_COMPARE(bridge.ended, guards);
        QTRY_COMPARE(h.window.spec.priority, 60);
        QCOMPARE(sound(h).toString(), QStringLiteral("free"));
        const qsizetype begins = bridge.begins.size();
        h.window.pressBack();
        QCOMPARE(h.window.spec.priority, 50);
        QTest::qWait(100);
        QCOMPARE(bridge.begins.size(), begins);
        QCOMPARE(bridge.ended, guards);
        h.window.pressBack();
        QTRY_VERIFY(bridge.active.isEmpty());
        QCOMPARE(bridge.ended.size(), bridge.interruptions);
    }

    // A take without a clear answer is not sent again when its overlay opts out and back in: what
    // comes late is the hold, and nothing is looked up while the overlay is shown.
    void optedOutAndBackAfterAnUnclearTake_data() {
        QTest::addColumn<QString>("take");
        QTest::newRow("answered after it opted in") << QStringLiteral("in");
        QTest::newRow("answered while opted out") << QStringLiteral("out");
        QTest::newRow("guard not answered either") << QStringLiteral("neither");
        QTest::newRow("guard not answered either, stays opted out") << QStringLiteral("neither, out");
        QTest::newRow("unclear error") << QStringLiteral("error");
    }

    void optedOutAndBackAfterAnUnclearTake() {
        QFETCH(QString, take);
        const bool error = take == QLatin1String("error");
        const bool neither = take.startsWith(QLatin1String("neither"));
        FakeBridge bridge;
        bridge.holdBegin = true;
        if (error)
            bridge.beginError = QStringLiteral("org.freedesktop.DBus.Error.Failed");
        QVERIFY(bridge.start());
        Harness h(300, QByteArray(), glance::kForwardGiveUpMs, 300);
        QVERIFY(h.meetBridge());
        QJsonObject shown = fullscreen(QStringLiteral("a"), {{QStringLiteral("key"), QStringLiteral("k")}});
        h.run(shown);
        QTRY_VERIFY(h.window.shown);
        bridge.beginError.clear();
        bridge.holdBegin = neither;
        shown.insert(QStringLiteral("id"), QStringLiteral("b"));
        shown.insert(QStringLiteral("pause_media"), false);
        h.run(shown);
        QTRY_COMPARE(h.presenter->applied().revision, 1);
        QTRY_COMPARE(h.presenter->holdsInterruption(), !neither);
        if (take.endsWith(QLatin1String("out"))) {
            // The guard is what the overlay needs: held, or adopted when it comes late, it stays; the
            // takeover does not.
            bridge.release();
            QTRY_COMPARE(bridge.ended, QStringList{QStringLiteral("i1")});
            QVERIFY(h.presenter->holdsInterruption() && sound(h).isNull());
        } else {
            shown.insert(QStringLiteral("id"), QStringLiteral("c"));
            shown.insert(QStringLiteral("pause_media"), true);
            h.run(shown);
            QTRY_COMPARE(h.presenter->applied().revision, 2);
            QTest::qWait(400);
            QVERIFY(bridge.ended.isEmpty() && sound(h).isNull());
            QVERIFY(!has(QStringLiteral("bridge.List")));
            bridge.release();
            if (!error)
                QTRY_COMPARE(sound(h).toString(), QStringLiteral("free"));
        }
        QTest::qWait(100);
        QCOMPARE(bridge.begins, (QStringList{kTake, QStringLiteral("glance_fullscreen")}));
        QVERIFY(h.window.shown && h.presenter->holdsInterruption());
        // Nothing is given up, so nothing is looked up, while the overlay is shown.
        QVERIFY(!has(QStringLiteral("bridge.List")));
        h.window.pressBack();
        QTRY_VERIFY(bridge.active.isEmpty());
        QTest::qWait(100);
        QCOMPARE(bridge.ended.size(), bridge.interruptions);
        QCOMPARE(QSet<QString>(bridge.ended.cbegin(), bridge.ended.cend()).size(), bridge.interruptions);
    }

    // Opting out and in again below a passive overlay does not give up a take without an answer.
    void optedOutAndInBelowAPassiveOne() {
        FakeBridge bridge;
        bridge.holdBegin = true;
        QVERIFY(bridge.start());
        Harness h(300, QByteArray(), glance::kForwardGiveUpMs, 300);
        QVERIFY(h.meetBridge());
        const auto automation = [&](const QJsonObject &request) { h.run(request, bridge.uniqueName()); };
        QJsonObject below = fullscreen(QStringLiteral("a"), {{QStringLiteral("key"), QStringLiteral("k")}});
        automation(below);
        QTRY_VERIFY(h.window.shown);
        automation(
            shownAs(QStringLiteral("p"), QStringLiteral("passive"), {{QStringLiteral("priority"), 90}}));
        QCOMPARE(h.window.spec.priority, 90);
        below.insert(QStringLiteral("id"), QStringLiteral("b"));
        below.insert(QStringLiteral("pause_media"), false);
        automation(below);
        below.insert(QStringLiteral("id"), QStringLiteral("c"));
        below.insert(QStringLiteral("pause_media"), true);
        automation(below);
        QTest::qWait(100);
        QVERIFY(bridge.ended.isEmpty() && !has(QStringLiteral("bridge.List")));
        h.run(command(QStringLiteral("d"), QStringLiteral("dismiss")));
        QCOMPARE(h.window.spec.priority, 50);
        QVERIFY(h.window.shown);
        bridge.release();
        QTRY_COMPARE(sound(h).toString(), QStringLiteral("free"));
        QTest::qWait(100);
        QVERIFY(bridge.ended.isEmpty() && !has(QStringLiteral("bridge.List")));
        QCOMPARE(bridge.begins, QStringList{kTake});
        h.window.pressBack();
        QTRY_COMPARE(bridge.ended, QStringList{QStringLiteral("i1")});
    }

    // Nor is a take asked again, or given up, because an overlay that has the keyboard covered the
    // one that asked.
    void focusedOverlayOverAnUnmetTake_data() {
        QTest::addColumn<bool>("refused");
        QTest::newRow("refused") << true;
        QTest::newRow("not answered") << false;
    }

    void focusedOverlayOverAnUnmetTake() {
        QFETCH(bool, refused);
        FakeBridge bridge;
        bridge.holdBegin = !refused;
        if (refused)
            bridge.beginError = QStringLiteral("org.bigscreen.Bridge.Error.Busy");
        QVERIFY(bridge.start());
        Harness h(1500, QByteArray(), glance::kForwardGiveUpMs, 300);
        QVERIFY(h.meetBridge());
        h.run(fullscreen(QStringLiteral("a")));
        QTRY_VERIFY(h.window.shown);
        bridge.beginError.clear();
        bridge.holdBegin = false;
        QJsonObject over = fullscreen(QStringLiteral("m"), false);
        over.insert(QStringLiteral("priority"), 90);
        h.run(over);
        QTRY_COMPARE(h.window.spec.priority, 90);
        QTRY_VERIFY(h.presenter->holdsInterruption());
        QTest::qWait(100);
        QVERIFY(bridge.ended.isEmpty() && !has(QStringLiteral("bridge.List")));
        h.window.pressBack();
        QCOMPARE(h.window.spec.priority, 50);
        QTest::qWait(100);
        QCOMPARE(bridge.begins, (QStringList{kTake, QStringLiteral("glance_fullscreen")}));
        QVERIFY(h.window.shown && sound(h).isNull());
        QVERIFY(bridge.ended.isEmpty() && !has(QStringLiteral("bridge.List")));
        if (!refused) {
            // The takeover that comes late replaces the guard that was left.
            bridge.release();
            QTRY_COMPARE(sound(h).toString(), QStringLiteral("free"));
            QTRY_COMPARE(bridge.ended, QStringList{QStringLiteral("i2")});
        }
        h.window.pressBack();
        QTRY_VERIFY(bridge.active.isEmpty());
        QCOMPARE(bridge.ended.size(), bridge.interruptions);
    }

    // What was refused is not asked for new content, but a request that changes what the overlay needs
    // asks once.
    void refusedIsAskedAgainOnlyByANewRequest() {
        FakeBridge bridge;
        bridge.beginError = QStringLiteral("org.bigscreen.Bridge.Error.Busy");
        QVERIFY(bridge.start());
        Harness h;
        QVERIFY(h.meetBridge());
        QJsonObject shown = fullscreen(QStringLiteral("a"), {{QStringLiteral("key"), QStringLiteral("k")}});
        const auto replace = [&](const QString &id, bool pauseMedia, int revision) {
            shown.insert(QStringLiteral("id"), id);
            shown.insert(QStringLiteral("pause_media"), pauseMedia);
            h.run(shown);
            QTRY_COMPARE(h.presenter->applied().revision, revision);
            QTest::qWait(50);
        };
        h.run(shown);
        QTRY_VERIFY(h.window.shown);
        const QString guard = QStringLiteral("glance_fullscreen");
        replace(QStringLiteral("b"), true, 1);
        QCOMPARE(bridge.begins, QStringList{kTake});
        replace(QStringLiteral("c"), false, 2);
        replace(QStringLiteral("d"), false, 3);
        QCOMPARE(bridge.begins, (QStringList{kTake, guard}));
        replace(QStringLiteral("e"), true, 4);
        replace(QStringLiteral("f"), true, 5);
        QCOMPARE(bridge.begins, (QStringList{kTake, guard, kTake}));
        QVERIFY(!h.presenter->holdsInterruption() && bridge.ended.isEmpty());
        QVERIFY(!has(QStringLiteral("bridge.List")));
    }

    // An older bridge refuses the options while a passive overlay covers the one that asked. That one
    // still needs the sound, so the plain Begin is sent, and nothing is asked when it comes back.
    void fallbackForACoveredOverlay() {
        FakeBridge bridge;
        bridge.noOptions = true;
        bridge.holdErrors = true;
        QVERIFY(bridge.start());
        Harness h;
        QVERIFY(h.meetBridge());
        const auto automation = [&](const QJsonObject &request) { h.run(request, bridge.uniqueName()); };
        automation(fullscreen(QStringLiteral("a")));
        QTRY_COMPARE(bridge.pending(), 1);
        automation(
            shownAs(QStringLiteral("p"), QStringLiteral("passive"), {{QStringLiteral("priority"), 90}}));
        bridge.release();
        QTRY_COMPARE(h.window.spec.priority, 90);
        QTRY_VERIFY(h.window.shown);
        QCOMPARE(bridge.begins, (QStringList{kTake, QStringLiteral("glance_fullscreen")}));
        QCOMPARE(sound(h).toString(), QStringLiteral("unknown"));
        h.run(command(QStringLiteral("d"), QStringLiteral("dismiss")));
        QTRY_COMPARE(h.window.spec.priority, 50);
        QTest::qWait(100);
        QCOMPARE(bridge.begins.size(), 2);
        QVERIFY(h.window.shown && bridge.ended.isEmpty());
        h.window.pressBack();
        QTRY_COMPARE(bridge.ended, QStringList{QStringLiteral("i1")});
    }

    // What one bridge refused, or what failed because none was there, says nothing about the next one.
    void newBridgeIsAskedAgain_data() {
        QTest::addColumn<bool>("gone");
        QTest::newRow("refused by the bridge before") << false;
        QTest::newRow("the bridge left before it answered") << true;
    }

    void newBridgeIsAskedAgain() {
        QFETCH(bool, gone);
        FakeBridge first;
        first.holdBegin = gone;
        if (!gone)
            first.beginError = QStringLiteral("org.bigscreen.Bridge.Error.Busy");
        QVERIFY(first.start());
        Harness h(1500, QByteArray(), glance::kForwardGiveUpMs, 300);
        QVERIFY(h.meetBridge());
        h.run(fullscreen(QStringLiteral("a")), first.uniqueName());
        if (gone)
            QTRY_COMPARE(first.pending(), 1);
        else
            QTRY_VERIFY(h.window.shown);
        first.stop();
        QTRY_VERIFY(!h.bridge->present());
        QTRY_VERIFY(h.window.shown);
        FakeBridge second({}, QStringLiteral("second-bridge"));
        QVERIFY(second.start());
        QTRY_VERIFY(h.bridge->isBridge(second.uniqueName()));
        h.run(shownAs(QStringLiteral("p"), QStringLiteral("passive"), {{QStringLiteral("priority"), 90}}),
              second.uniqueName());
        QCOMPARE(h.window.spec.priority, 90);
        h.run(command(QStringLiteral("d"), QStringLiteral("dismiss")));
        QTRY_VERIFY(h.presenter->holdsInterruption());
        QCOMPARE(h.window.spec.priority, 50);
        QCOMPARE(second.begins, QStringList{kTake});
        QCOMPARE(sound(h).toString(), QStringLiteral("free"));
        h.window.pressBack();
        QTRY_COMPARE(second.ended, QStringList{QStringLiteral("i1")});
        QVERIFY(first.ended.isEmpty());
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

    // The display service is there, but nobody plays a film: everything as always.
    void freeDisplayChangesNothing() {
        FilmHarness f;
        f.h.run(notify(QStringLiteral("a")));
        QVERIFY(f.h.window.shown);
        f.h.run(command(QStringLiteral("d"), QStringLiteral("dismiss")));
        QVERIFY(!f.h.window.shown);
        QTest::qWait(100);
        QVERIFY(f.fake.calls.isEmpty());
    }

    void cardInsideAFilm() {
        FilmHarness f;
        QVERIFY(f.play());
        clearCalls();
        f.h.run(notify(QStringLiteral("a")));
        QTRY_VERIFY(f.fake.has());
        // As on the desktop: top right, 5 % from the edges, in the film's pixels.
        const QRect rect(f.fake.image().at, f.fake.image().picture.size());
        QCOMPARE(rect.top(), 108);
        QVERIFY(qAbs(3840 - 191 - rect.right()) <= 2);
        QVERIFY(!has(QStringLiteral("window.show")));
        f.h.run(command(QStringLiteral("d"), QStringLiteral("dismiss")));
        QTRY_VERIFY(!f.fake.has());
        QVERIFY(!has(QStringLiteral("window.show")));
    }

    // One card at a time, as on the desktop: the next one follows when its time is over.
    void cardsInsideAFilmTakeTurns() {
        FilmHarness f;
        QVERIFY(f.play());
        f.h.run(notify(QStringLiteral("a"), {{QStringLiteral("duration"), 5}}));
        f.h.run(notify(QStringLiteral("b"), {{QStringLiteral("priority"), 10}}));
        QTRY_VERIFY(f.fake.has());
        QCOMPARE(f.fake.images.size(), 1);
        const QString first = f.h.presenter->applied().overlayId;
        f.h.now += 5000;
        QTRY_VERIFY_WITH_TIMEOUT(f.h.presenter->applied().overlayId != first, 10000);
        QTRY_COMPARE(f.fake.count(QStringLiteral("Submit")), 2);
        QCOMPARE(f.fake.images.size(), 1);
    }

    // A film begins and ends under a card: it waits while the display changes hands, and its time with it.
    void displayChangesHandsUnderACard() {
        FilmHarness f;
        f.h.run(notify(QStringLiteral("a"), {{QStringLiteral("duration"), 30}}));
        QVERIFY(f.h.window.shown);
        QVERIFY(f.take());
        QTRY_VERIFY(!f.h.window.shown);
        QVERIFY(f.h.presenter->waits());
        const qint64 left = f.h.service->engine().msLeft();
        f.h.now += 60000;
        QCOMPARE(f.h.service->engine().msLeft(), left);
        // What comes meanwhile waits as well.
        f.h.run(notify(QStringLiteral("b"), {{QStringLiteral("priority"), 90}}));
        QVERIFY(!f.h.window.shown);

        QVERIFY(f.play());
        QTRY_VERIFY(f.fake.has());
        QVERIFY(!f.h.presenter->waits());
        QVERIFY(!f.h.window.shown);
        const QString id = f.h.presenter->applied().overlayId;

        f.fake.returning();
        QTRY_VERIFY(f.h.presenter->waits());
        QVERIFY(!f.h.window.shown);
        QVERIFY(f.giveBack());
        QTRY_VERIFY(f.h.window.shown);
        QCOMPARE(f.h.presenter->applied().overlayId, id);
        QCOMPARE(f.h.window.presentation, glance::Presentation::Passive);
    }

    // The service leaves the bus in the middle of a film, and takes the film over when it is back.
    void displayServiceRestarts() {
        FilmHarness f;
        QVERIFY(f.play());
        f.h.run(notify(QStringLiteral("a")));
        QTRY_VERIFY(f.fake.has());
        f.fake.stop();
        f.fake.images.clear();
        QTRY_VERIFY(f.h.window.shown);
        // The window has no output to be on.
        f.h.window.lose();
        QVERIFY(!f.h.presenter->applied().shown());
        QVERIFY(f.fake.start());
        QTRY_VERIFY(f.fake.has());
        QVERIFY(!f.h.window.shown);
    }

    void nextFilmOfAnotherSize() {
        FilmHarness f;
        QVERIFY(f.play());
        f.h.run(notify(QStringLiteral("a")));
        QTRY_VERIFY(f.fake.has());
        QJsonObject info = FakeDisplay::info4k();
        info.insert(QStringLiteral("width"), 1920);
        info.insert(QStringLiteral("height"), 1080);
        info.insert(QStringLiteral("safe"), QJsonArray{0, 0, 1920, 1080});
        info.insert(QStringLiteral("scale"), 1);
        f.fake.play(info);
        QTRY_COMPARE(f.fake.image().at.y(), 54);
        QCOMPARE(f.fake.image().picture.width(), 538);
    }

    // Cameras, videos and the quick menu are not for the film (yet): they stay with the window.
    void camerasStayWithTheWindow() {
        FilmHarness f(kTrusted);
        fakeCameras(f.h);
        QVERIFY(f.play());
        f.h.run(camera(QStringLiteral("a"), QStringLiteral("camera.door")));
        QVERIFY(f.h.window.shown);
        QVERIFY(!f.h.presenter->waits());
        QTest::qWait(100);
        QVERIFY(f.fake.calls.isEmpty());
    }

    // An expanded card has the film give the display back, through the bridge.
    void expandedCardGetsTheDesktop() {
        FakeBridge bridge;
        QVERIFY(bridge.start());
        FilmHarness f;
        QVERIFY(f.h.meetBridge());
        QVERIFY(f.play());
        f.h.run(notify(QStringLiteral("a")));
        QTRY_VERIFY(f.fake.has());
        bridge.holdBegin = true;
        f.h.run(command(QStringLiteral("e"), QStringLiteral("expand")));
        QTRY_COMPARE(bridge.pending(), 1);
        // It stays in the film until then.
        QVERIFY(f.fake.has());
        QVERIFY(f.giveBack());
        QVERIFY(!f.h.window.shown);
        bridge.release();
        QTRY_VERIFY(f.h.window.shown);
        QVERIFY(f.h.window.presentation != glance::Presentation::Passive);
        QVERIFY(has(QStringLiteral("surface.configure exclusive")));
    }

    // The film goes on all the same: the card is shown in it, to be read, and moves once it ends.
    void expandedCardInsideAFilm() {
        FakeBridge bridge;
        QVERIFY(bridge.start());
        FilmHarness f;
        QVERIFY(f.h.meetBridge());
        QVERIFY(f.play());
        f.h.run(fullscreen(QStringLiteral("a")));
        QTRY_VERIFY(f.fake.has());
        QVERIFY(!f.h.window.shown);
        QVERIFY(f.fake.image().picture.width() < 1920);
        QVERIFY(f.h.presenter->holdsInterruption());
        QVERIFY(f.giveBack());
        QTRY_VERIFY(f.h.window.shown);
        QCOMPARE(f.h.window.presentation, glance::Presentation::Fullscreen);
        f.h.run(command(QStringLiteral("d"), QStringLiteral("dismiss")));
        QTRY_VERIFY(!f.h.presenter->holdsInterruption());
    }

    void quitsInsideAFilm() {
        FilmHarness f;
        QVERIFY(f.play());
        f.h.run(notify(QStringLiteral("a")));
        QTRY_VERIFY(f.fake.has());
        bool done = false;
        f.h.presenter->shutdown([&done] { done = true; });
        QVERIFY(done);
        QTRY_VERIFY(!f.fake.has());
        QVERIFY(f.giveBack());
        QVERIFY(!f.h.window.shown);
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
