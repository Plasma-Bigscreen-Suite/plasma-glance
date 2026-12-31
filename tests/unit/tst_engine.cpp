#include "engine.h"

#include <QJsonObject>
#include <QTest>

using namespace glance;

namespace {

ShowSpec spec(int priority = 50, int duration = 30, Presentation presentation = Presentation::Passive,
              const QString &key = QString()) {
    ShowSpec s;
    s.content.type = QStringLiteral("notification");
    s.content.title = QStringLiteral("t%1").arg(priority);
    s.priority = priority;
    s.duration = duration;
    s.presentation = presentation;
    s.key = key;
    return s;
}

ShowSpec cardThatExpires(int expires, int priority = 50, int duration = 0,
                         Presentation presentation = Presentation::Passive, const QString &key = QString()) {
    ShowSpec s = spec(priority, duration, presentation, key);
    s.content.type = QStringLiteral("card");
    s.content.card.expires = expires;
    return s;
}

ShowSpec experience(const QString &id = QStringLiteral("tv-controls")) {
    ShowSpec s = spec(50, 0, Presentation::Fullscreen);
    s.content.type = id;
    s.content.experience = id;
    return s;
}

} // namespace

class EngineTest : public QObject {
    Q_OBJECT

    qint64 m_now = 1'700'000'000'000;
    Engine engine() {
        return Engine([this] { return m_now; }, QStringLiteral("t"));
    }

    static QString idOf(const Outcome &outcome) {
        return outcome.result.value(QStringLiteral("overlay_id")).toString();
    }

private Q_SLOTS:
    void init() { m_now = 1'700'000'000'000; }

    void idleState() {
        Engine e = engine();
        QCOMPARE(e.stateName(), QStringLiteral("idle"));
        QVERIFY(!e.active());
        QCOMPARE(e.msUntilExpiry(), -1);
        QVERIFY(!e.expire());
        const QJsonObject state = e.stateJson();
        QVERIFY(state.value(QStringLiteral("active")).isNull());
        QVERIFY(state.value(QStringLiteral("experience")).isNull());
        QCOMPARE(state.value(QStringLiteral("queued")).toInt(), 0);
        QCOMPARE(e.toggle(Origin::Person).error->code, ErrorCode::NotFound);
        QCOMPARE(e.expand(QString(), Origin::Person).error->code, ErrorCode::NotFound);
        QCOMPARE(e.minimize(QString()).error->code, ErrorCode::NotFound);
        QCOMPARE(e.dismiss(QString(), false).error->code, ErrorCode::NotFound);
        QVERIFY(!e.dismiss(QString(), true).error);
        QVERIFY(!e.setLocked(true));
        QVERIFY(e.locked());
    }

    void showAndExpire() {
        Engine e = engine();
        const Outcome shown =
            e.show(spec(50, 30, Presentation::Passive, QStringLiteral("door")), Origin::Automation);
        QVERIFY(!shown.error);
        QCOMPARE(idOf(shown), QStringLiteral("t-1"));
        QCOMPARE(e.stateName(), QStringLiteral("passive"));
        QCOMPARE(e.msUntilExpiry(), 30000);
        const QJsonObject active = e.stateJson().value(QStringLiteral("active")).toObject();
        QCOMPARE(active.value(QStringLiteral("overlay_id")).toString(), QStringLiteral("t-1"));
        QCOMPARE(active.value(QStringLiteral("key")).toString(), QStringLiteral("door"));
        QCOMPARE(active.value(QStringLiteral("content_type")).toString(), QStringLiteral("notification"));
        QCOMPARE(active.value(QStringLiteral("presentation")).toString(), QStringLiteral("passive"));
        QCOMPARE(active.value(QStringLiteral("title")).toString(), QStringLiteral("t50"));
        QCOMPARE(active.value(QStringLiteral("priority")).toInt(), 50);
        QCOMPARE(active.value(QStringLiteral("expandable")).toBool(), true);
        QCOMPARE(active.value(QStringLiteral("expires_at")).toInteger(), m_now / 1000 + 30);

        m_now += 29999;
        QVERIFY(!e.expire());
        QCOMPARE(e.msUntilExpiry(), 1);
        m_now += 1;
        QVERIFY(e.expire());
        QCOMPARE(e.stateName(), QStringLiteral("idle"));
    }

    void activeNamesItsCamera() {
        Engine e = engine();
        ShowSpec camera = spec();
        camera.content.type = QStringLiteral("camera");
        camera.content.cameras.append(Camera{QStringLiteral("camera.front_door"), QString(), {}, 5});
        QVERIFY(!e.show(camera, Origin::Automation).error);
        QCOMPARE(e.stateJson()
                     .value(QStringLiteral("active"))
                     .toObject()
                     .value(QStringLiteral("camera"))
                     .toString(),
                 QStringLiteral("camera.front_door"));
        // A grid of cameras and other content name none.
        ShowSpec grid = camera;
        grid.content.type = QStringLiteral("cameras");
        grid.content.cameras.append(Camera{QStringLiteral("camera.garden"), QString(), {}, 5});
        grid.priority = 90;
        QVERIFY(!e.show(grid, Origin::Automation).error);
        QVERIFY(e.stateJson()
                    .value(QStringLiteral("active"))
                    .toObject()
                    .value(QStringLiteral("camera"))
                    .isNull());
        ShowSpec note = spec(95);
        QVERIFY(!e.show(note, Origin::Automation).error);
        const QJsonObject active = e.stateJson().value(QStringLiteral("active")).toObject();
        QVERIFY(active.contains(QStringLiteral("camera")) && active.value(QStringLiteral("camera")).isNull());
    }

    void untilDismissed() {
        Engine e = engine();
        e.show(spec(50, 0), Origin::Automation);
        QCOMPARE(e.msUntilExpiry(), -1);
        QVERIFY(e.stateJson()
                    .value(QStringLiteral("active"))
                    .toObject()
                    .value(QStringLiteral("expires_at"))
                    .isNull());
        QVERIFY(
            e.stateJson().value(QStringLiteral("active")).toObject().value(QStringLiteral("key")).isNull());
        m_now += 3'600'000;
        QVERIFY(!e.expire());
    }

    void titleMayBeNull() {
        Engine e = engine();
        ShowSpec s = spec();
        s.content.title.clear();
        e.show(s, Origin::Automation);
        QVERIFY(
            e.stateJson().value(QStringLiteral("active")).toObject().value(QStringLiteral("title")).isNull());
    }

    void equalPriorityQueuesFifo() {
        Engine e = engine();
        const QString first = idOf(e.show(spec(50), Origin::Automation));
        const QString second = idOf(e.show(spec(50), Origin::Automation));
        const QString third = idOf(e.show(spec(40), Origin::Automation));
        const QString fourth = idOf(e.show(spec(45), Origin::Automation));
        QCOMPARE(e.active()->id, first);
        QCOMPARE(e.queue().size(), 3);
        QCOMPARE(e.stateJson().value(QStringLiteral("queued")).toInt(), 3);
        // Highest priority first, first-in first-out within one priority.
        QCOMPARE(e.queue().at(0).id, second);
        QCOMPARE(e.queue().at(1).id, fourth);
        QCOMPARE(e.queue().at(2).id, third);
        QCOMPARE(e.find(third), &e.queue().at(2));
        QCOMPARE(e.find(e.active()->id), e.active());
        QCOMPARE(e.find(QStringLiteral("none")), nullptr);
        QVERIFY(!e.dismiss(QString(), false).error);
        QCOMPARE(e.active()->id, second);
        QCOMPARE(e.msUntilExpiry(), 30000);
    }

    void queueHoldsEight() {
        Engine e = engine();
        e.show(spec(), Origin::Automation);
        for (int i = 0; i < kMaxQueued; ++i)
            QVERIFY(!e.show(spec(), Origin::Automation).error);
        const Outcome ninth = e.show(spec(), Origin::Automation);
        QVERIFY(ninth.error);
        QCOMPARE(ninth.error->code, ErrorCode::Busy);
        QCOMPARE(e.queue().size(), kMaxQueued);
    }

    void higherPriorityPreemptsWithRemainingTime() {
        Engine e = engine();
        const QString low = idOf(e.show(spec(10, 30), Origin::Automation));
        m_now += 10000;
        const QString high = idOf(e.show(spec(90, 5), Origin::Automation));
        QCOMPARE(e.active()->id, high);
        QCOMPARE(e.queue().first().id, low);
        QCOMPARE(e.queue().first().remainingMs, 20000);
        m_now += 5000;
        QVERIFY(e.expire());
        QCOMPARE(e.active()->id, low);
        QCOMPARE(e.msUntilExpiry(), 20000);
    }

    void preemptedGoesToTheHeadEvenWhenFull() {
        Engine e = engine();
        const QString low = idOf(e.show(spec(10), Origin::Automation));
        for (int i = 0; i < kMaxQueued; ++i)
            e.show(spec(5), Origin::Automation);
        QVERIFY(!e.show(spec(90), Origin::Automation).error);
        QCOMPARE(e.queue().size(), kMaxQueued + 1);
        QCOMPARE(e.queue().first().id, low);
    }

    void personsFullscreenExperienceIsNeverPreempted() {
        Engine e = engine();
        const QString controls = idOf(e.show(experience(), Origin::Person));
        QCOMPARE(e.stateName(), QStringLiteral("fullscreen"));
        QCOMPARE(e.stateJson().value(QStringLiteral("experience")).toString(), QStringLiteral("tv-controls"));
        const QString urgent = idOf(e.show(spec(100), Origin::Automation));
        QCOMPARE(e.active()->id, controls);
        QCOMPARE(e.queue().first().id, urgent);

        // An automation's fullscreen overlay can be preempted.
        Engine other = engine();
        other.show(experience(), Origin::Automation);
        const QString higher = idOf(other.show(spec(60), Origin::Automation));
        QCOMPARE(other.active()->id, higher);
    }

    // ---- takeovers: a fullscreen overlay over another one

    static ShowSpec fullscreen(int priority, int duration = 0, const QString &key = QString()) {
        return spec(priority, duration, Presentation::Fullscreen, key);
    }

    void cameraInterruptsAProfileAndBackReturnsToIt() {
        Engine e = engine();
        const QString profile = idOf(e.show(fullscreen(50, 60), Origin::Person));
        m_now += 10000;
        const QString door = idOf(e.show(fullscreen(80, 30), Origin::Automation));
        QCOMPARE(e.active()->id, door);
        QCOMPARE(e.stateJson().value(QStringLiteral("queued")).toInt(), 1);
        // What arrives meanwhile waits behind the profile, whatever its priority.
        const QString note = idOf(e.show(spec(70), Origin::Automation));
        QCOMPARE(e.active()->id, door);
        m_now += 5000;
        QVERIFY(!e.back().error);
        QCOMPARE(e.active()->id, profile);
        QCOMPARE(e.stateName(), QStringLiteral("fullscreen"));
        QVERIFY(e.active()->person);
        QCOMPARE(e.msUntilExpiry(), 50000);
        // By expiry too.
        e.show(fullscreen(80, 30), Origin::Automation);
        m_now += 30000;
        QVERIFY(e.expire());
        QCOMPARE(e.active()->id, profile);
        QVERIFY(!e.back().error);
        QCOMPARE(e.active()->id, note);
    }

    // A corner card a person expanded comes back expanded, also with new content (signed addresses
    // that arrived meanwhile), and shrinks to its corner as before.
    void interruptedCardKeepsItsExpansion() {
        Engine e = engine();
        const QString card =
            idOf(e.show(spec(50, 30, Presentation::Passive, QStringLiteral("k")), Origin::Automation));
        m_now += 10000;
        QVERIFY(!e.expand(card, Origin::Person).error);
        e.show(fullscreen(80), Origin::Automation);
        QVERIFY(e.active()->id != card);
        QCOMPARE(idOf(e.show(spec(50, 20, Presentation::Passive, QStringLiteral("k")), Origin::Automation)),
                 card);
        QVERIFY(!e.back().error);
        QCOMPARE(e.active()->id, card);
        QCOMPARE(e.active()->revision, 1);
        QCOMPARE(e.stateName(), QStringLiteral("fullscreen"));
        QVERIFY(e.active()->person);
        QCOMPARE(e.msUntilExpiry(), -1);
        QVERIFY(!e.back().error);
        QCOMPARE(e.stateName(), QStringLiteral("passive"));
        QCOMPARE(e.msUntilExpiry(), 20000);
    }

    // The interrupted overlay gets other content that is not fullscreen: it waits in the queue like
    // any other, not in the stack.
    void replacedWhileSuspendedLeavesTheStack() {
        for (const Presentation presentation : {Presentation::Passive, Presentation::Interactive}) {
            Engine e = engine();
            const QString profile = idOf(e.show(fullscreen(50, 0, QStringLiteral("k")), Origin::Person));
            const QString door = idOf(e.show(fullscreen(80), Origin::Automation));
            const QString note = idOf(e.show(spec(70), Origin::Automation));
            QCOMPARE(e.queue().first().id, profile);
            // Other fullscreen content keeps its place.
            QCOMPARE(idOf(e.show(fullscreen(50, 0, QStringLiteral("k")), Origin::Person)), profile);
            QCOMPARE(e.queue().first().id, profile);
            QVERIFY(e.queue().first().suspended);
            QCOMPARE(idOf(e.show(spec(50, 30, presentation, QStringLiteral("k")), Origin::Automation)),
                     profile);
            QCOMPARE(e.active()->id, door);
            QCOMPARE(e.queue().size(), 2);
            QCOMPARE(e.queue().at(0).id, note);
            QCOMPARE(e.queue().at(1).id, profile);
            QVERIFY(!e.queue().at(1).suspended);
            QCOMPARE(e.queue().at(1).remainingMs, 30000);
        }
    }

    // The service stops the time while the overlay waits to get on screen.
    void timeWaitsForTheScreen() {
        Engine e = engine();
        e.setCounting(false); // nothing is shown
        const QString id = idOf(e.show(spec(50, 30), Origin::Automation));
        e.setCounting(false);
        m_now += 60000;
        QVERIFY(!e.expire());
        QCOMPARE(e.msUntilExpiry(), -1);
        QCOMPARE(e.msLeft(), 30000);
        QVERIFY(e.stateJson()
                    .value(QStringLiteral("active"))
                    .toObject()
                    .value(QStringLiteral("expires_at"))
                    .isNull());
        e.setCounting(true);
        QCOMPARE(e.msUntilExpiry(), 30000);
        m_now += 10000;
        e.setCounting(true);
        QCOMPARE(e.msUntilExpiry(), 20000);
        // An expanded overlay has no countdown, on screen or not.
        QVERIFY(!e.expand(id, Origin::Person).error);
        e.setCounting(true);
        QCOMPARE(e.msUntilExpiry(), -1);
        QCOMPARE(e.msLeft(), 20000);
    }

    void equalPriorityDoesNotPreempt() {
        Engine e = engine();
        const QString profile = idOf(e.show(fullscreen(50), Origin::Automation));
        const QString other = idOf(e.show(fullscreen(50), Origin::Person));
        const QString lower = idOf(e.show(fullscreen(40), Origin::Person));
        QCOMPARE(e.active()->id, profile);
        QCOMPARE(e.queue().at(0).id, other);
        QCOMPARE(e.queue().at(1).id, lower);
    }

    // Only a fullscreen overlay interrupts what a person opened, and only a fullscreen one of theirs.
    void onlyFullscreenInterruptsAPerson() {
        Engine e = engine();
        const QString profile = idOf(e.show(fullscreen(50), Origin::Person));
        for (const Presentation presentation : {Presentation::Passive, Presentation::Interactive})
            e.show(spec(90, 0, presentation), Origin::Automation);
        QCOMPARE(e.active()->id, profile);
        Engine card = engine();
        const QString interactive = idOf(card.show(spec(50, 0, Presentation::Interactive), Origin::Person));
        card.show(fullscreen(90), Origin::Automation);
        QCOMPARE(card.active()->id, interactive);
    }

    // Back on an overlay that is still on screen while the one that interrupted it gets ready.
    void backOnTheInterruptedOne() {
        Engine e = engine();
        const QString card = idOf(e.show(spec(50, 30), Origin::Automation));
        QVERIFY(!e.expand(card, Origin::Person).error);
        const QString profile = idOf(e.show(fullscreen(60), Origin::Automation));
        QVERIFY(!e.back(card).error);
        QCOMPARE(e.active()->id, profile);
        QCOMPARE(e.queue().size(), 1);
        QCOMPARE(e.queue().first().presentation, Presentation::Passive);
        QVERIFY(!e.queue().first().suspended);
        const QString door = idOf(e.show(fullscreen(80), Origin::Automation));
        QVERIFY(!e.back(profile).error);
        QCOMPARE(e.active()->id, door);
        QCOMPARE(e.queue().size(), 1);
        QVERIFY(!e.back(door).error);
        QCOMPARE(e.active()->id, card);
        QCOMPARE(e.stateName(), QStringLiteral("passive"));
        QCOMPARE(e.msUntilExpiry(), 30000);
    }

    void stackIsBoundedAtFour() {
        Engine e = engine();
        QStringList ids;
        for (int i = 0; i <= kMaxSuspended; ++i)
            ids.append(idOf(e.show(fullscreen(10 * (i + 1)), Origin::Person)));
        QCOMPARE(e.active()->id, ids.last());
        QCOMPARE(e.queue().size(), kMaxSuspended);
        // One more waits for its turn like any other.
        const QString waiting = idOf(e.show(fullscreen(100), Origin::Automation));
        QCOMPARE(e.active()->id, ids.last());
        QCOMPARE(e.queue().last().id, waiting);
        while (ids.size() > 1) {
            ids.removeLast();
            QVERIFY(!e.back().error);
            QCOMPARE(e.active()->id, ids.last());
        }
        QVERIFY(!e.back().error);
        QCOMPARE(e.active()->id, waiting);
        QVERIFY(!e.back().error);
        QVERIFY(!e.active());
    }

    void lockClearsTheStack() {
        Engine e = engine();
        e.show(fullscreen(50), Origin::Person);
        e.show(fullscreen(80), Origin::Automation);
        QVERIFY(e.setLocked(true));
        QVERIFY(!e.active() && e.queue().isEmpty());
        QVERIFY(!e.setLocked(false));
        QCOMPARE(e.stateName(), QStringLiteral("idle"));
    }

    void dismissReachesIntoTheStack() {
        Engine e = engine();
        const QString first = idOf(e.show(fullscreen(50), Origin::Person));
        const QString second = idOf(e.show(fullscreen(60), Origin::Automation));
        e.show(fullscreen(70), Origin::Automation);
        QVERIFY(!e.dismiss(second, false).error);
        QVERIFY(!e.back().error);
        QCOMPARE(e.active()->id, first);
    }

    // A remote button pressed twice: one menu, whatever the request ids.
    void sameExperienceIsNotOpenedTwice() {
        Engine e = engine();
        const QString controls = idOf(e.show(experience(), Origin::Automation));
        QVERIFY(!e.active()->person);
        QCOMPARE(idOf(e.show(experience(), Origin::Person)), controls);
        QVERIFY(e.queue().isEmpty());
        // Opened again by a person, it is theirs now and not preempted.
        QVERIFY(e.active()->person);
        QCOMPARE(idOf(e.show(experience(), Origin::Automation)), controls);
        QVERIFY(e.active()->person);
        // Waiting behind another person's experience: the waiting one is answered.
        const QString timer = idOf(e.show(experience(QStringLiteral("timer")), Origin::Person));
        QCOMPARE(e.queue().size(), 1);
        QCOMPARE(idOf(e.show(experience(QStringLiteral("timer")), Origin::Person)), timer);
        QCOMPARE(e.queue().size(), 1);
        // Other content of the same experience is another overlay.
        ShowSpec later = experience(QStringLiteral("timer"));
        later.content.timerDuration = 60;
        QVERIFY(idOf(e.show(later, Origin::Person)) != timer);
        QCOMPARE(e.queue().size(), 2);
        // A keyed show of the same content replaces it in place (new signed addresses, for example).
        ShowSpec keyed = experience();
        keyed.key = QStringLiteral("glance.") + controls;
        QCOMPARE(idOf(e.show(keyed, Origin::Person)), controls);
        QCOMPARE(e.active()->revision, 1);
        // Plain content is never merged.
        e.show(spec(), Origin::Person);
        e.show(spec(), Origin::Person);
        QCOMPARE(e.queue().size(), 4);
    }

    void expandedByAPersonIsProtected() {
        Engine e = engine();
        const QString first = idOf(e.show(spec(10), Origin::Automation));
        QVERIFY(!e.expand(QString(), Origin::Person).error);
        e.show(spec(90), Origin::Automation);
        QCOMPARE(e.active()->id, first);

        Engine automated = engine();
        const QString one = idOf(automated.show(spec(10), Origin::Automation));
        QVERIFY(!automated.expand(one, Origin::Automation).error);
        QVERIFY(!automated.active()->person);
        const QString two = idOf(automated.show(spec(90), Origin::Automation));
        QCOMPARE(automated.active()->id, two);
    }

    void keyReplacesInPlace() {
        Engine e = engine();
        const QString door =
            idOf(e.show(spec(50, 30, Presentation::Passive, QStringLiteral("door")), Origin::Automation));
        m_now += 20000;
        ShowSpec again = spec(50, 60, Presentation::Passive, QStringLiteral("door"));
        again.content.title = QStringLiteral("again");
        QCOMPARE(idOf(e.show(again, Origin::Automation)), door);
        QCOMPARE(e.active()->spec.content.title, QStringLiteral("again"));
        QCOMPARE(e.msUntilExpiry(), 60000);
        QVERIFY(e.queue().isEmpty());

        const QString queued =
            idOf(e.show(spec(10, 30, Presentation::Passive, QStringLiteral("q")), Origin::Automation));
        ShowSpec replacement = spec(20, 0, Presentation::Passive, QStringLiteral("q"));
        QCOMPARE(idOf(e.show(replacement, Origin::Person)), queued);
        QCOMPARE(e.queue().size(), 1);
        QCOMPARE(e.queue().first().spec.priority, 20);
        QCOMPARE(e.queue().first().remainingMs, -1);
        QVERIFY(e.queue().first().person);
        QCOMPARE(e.queue().first().revision, 1);

        // Replacing the visible overlay with an untimed one.
        e.show(spec(50, 0, Presentation::Passive, QStringLiteral("door")), Origin::Automation);
        QCOMPARE(e.msUntilExpiry(), -1);
        // A different key is a new overlay.
        QVERIFY(idOf(e.show(spec(50, 30, Presentation::Passive, QStringLiteral("other")),
                            Origin::Automation)) != door);
    }

    void generatedKeyIsReplaceable() {
        Engine e = engine();
        const QString first = idOf(e.show(spec(50, 30), Origin::Automation));
        QCOMPARE(e.active()->key(), QStringLiteral("glance.") + first);
        const QString queued = idOf(e.show(spec(10, 30), Origin::Automation));
        // The visible one, by its generated key.
        ShowSpec again = spec(50, 30, Presentation::Passive, QStringLiteral("glance.") + first);
        again.content.title = QStringLiteral("again");
        QCOMPARE(idOf(e.show(again, Origin::Automation)), first);
        QCOMPARE(e.active()->spec.content.title, QStringLiteral("again"));
        QCOMPARE(e.active()->key(), QStringLiteral("glance.") + first);
        // A queued one too.
        QCOMPARE(idOf(e.show(spec(10, 0, Presentation::Passive, QStringLiteral("glance.") + queued),
                             Origin::Automation)),
                 queued);
        QCOMPARE(e.queue().size(), 1);
    }

    void timeLeft() {
        Engine e = engine();
        QCOMPARE(e.msLeft(), -1);
        const QString id = idOf(e.show(spec(50, 30), Origin::Automation));
        m_now += 10000;
        QCOMPARE(e.msLeft(), 20000);
        // Expanded: the countdown pauses, the time left stays.
        e.expand(id, Origin::Person);
        m_now += 5000;
        QCOMPARE(e.msLeft(), 20000);
        e.dismiss(QString(), true);
        e.show(spec(50, 0), Origin::Automation);
        QCOMPARE(e.msLeft(), -1);
    }

    void keyReplaceKeepsExpansion() {
        Engine e = engine();
        const QString id =
            idOf(e.show(spec(50, 30, Presentation::Passive, QStringLiteral("k")), Origin::Automation));
        QVERIFY(!e.expand(id, Origin::Person).error);
        ShowSpec again = spec(50, 30, Presentation::Passive, QStringLiteral("k"));
        again.content.title = QStringLiteral("refreshed");
        QCOMPARE(idOf(e.show(again, Origin::Automation)), id);
        QCOMPARE(e.stateName(), QStringLiteral("fullscreen"));
        QVERIFY(e.active()->person);
        QCOMPARE(e.msUntilExpiry(), -1);
        QCOMPARE(e.active()->spec.content.title, QStringLiteral("refreshed"));
        QCOMPARE(e.active()->revision, 1);
    }

    void keyReplaceOfUnexpandedResetsTimer() {
        Engine e = engine();
        e.show(spec(50, 30, Presentation::Passive, QStringLiteral("k")), Origin::Person);
        m_now += 10000;
        e.show(spec(50, 30, Presentation::Passive, QStringLiteral("k")), Origin::Automation);
        QCOMPARE(e.msUntilExpiry(), 30000);
        QVERIFY(!e.active()->person);
        QCOMPARE(e.active()->revision, 1);
    }

    void keyReplaceNotExpandableCollapses() {
        Engine e = engine();
        e.show(spec(50, 30, Presentation::Passive, QStringLiteral("k")), Origin::Automation);
        e.expand(QString(), Origin::Person);
        ShowSpec again = spec(50, 30, Presentation::Passive, QStringLiteral("k"));
        again.expandable = false;
        e.show(again, Origin::Automation);
        QCOMPARE(e.stateName(), QStringLiteral("passive"));
        QVERIFY(!e.active()->person);
    }

    void expandMinimizeToggle() {
        Engine e = engine();
        const QString id = idOf(e.show(spec(50, 30), Origin::Automation));
        m_now += 10000;
        QVERIFY(!e.expand(id, Origin::Person).error);
        QCOMPARE(e.stateName(), QStringLiteral("fullscreen"));
        // The time does not run while expanded.
        QCOMPARE(e.msUntilExpiry(), -1);
        m_now += 100000;
        QVERIFY(!e.expire());
        QVERIFY(!e.expand(id, Origin::Person).error);
        QVERIFY(!e.minimize(id).error);
        QCOMPARE(e.stateName(), QStringLiteral("passive"));
        QCOMPARE(e.msUntilExpiry(), 20000);
        // Minimizing a passive overlay changes nothing.
        QVERIFY(!e.minimize(QString()).error);
        QCOMPARE(e.stateName(), QStringLiteral("passive"));

        QVERIFY(!e.toggle(Origin::Person).error);
        QCOMPARE(e.stateName(), QStringLiteral("fullscreen"));
        QVERIFY(!e.toggle(Origin::Person).error);
        QCOMPARE(e.stateName(), QStringLiteral("passive"));
        QVERIFY(!e.back().error);
        QCOMPARE(e.stateName(), QStringLiteral("passive"));
    }

    void directlyOpenedFullscreenIsDismissedByMinimize() {
        Engine e = engine();
        e.show(experience(), Origin::Person);
        const QString waiting = idOf(e.show(spec(), Origin::Automation));
        QVERIFY(!e.minimize(QString()).error);
        QCOMPARE(e.active()->id, waiting);

        Engine toggled = engine();
        toggled.show(experience(), Origin::Person);
        QVERIFY(!toggled.toggle(Origin::Person).error);
        QCOMPARE(toggled.stateName(), QStringLiteral("idle"));

        Engine back = engine();
        back.show(experience(), Origin::Person);
        QVERIFY(!back.back().error);
        QCOMPARE(back.stateName(), QStringLiteral("idle"));
    }

    void interactiveExpandsAndReturns() {
        Engine e = engine();
        e.show(spec(50, 0, Presentation::Interactive), Origin::Person);
        QCOMPARE(e.stateName(), QStringLiteral("interactive"));
        QVERIFY(!e.expand(QString(), Origin::Person).error);
        QCOMPARE(e.stateName(), QStringLiteral("fullscreen"));
        QVERIFY(e.stateJson().value(QStringLiteral("experience")).isNull());
        QVERIFY(!e.minimize(QString()).error);
        QCOMPARE(e.stateName(), QStringLiteral("interactive"));
        QVERIFY(!e.minimize(QString()).error);
        QCOMPARE(e.stateName(), QStringLiteral("idle"));
    }

    void notExpandable() {
        Engine e = engine();
        ShowSpec s = spec();
        s.expandable = false;
        e.show(s, Origin::Automation);
        const Outcome outcome = e.expand(QString(), Origin::Person);
        QCOMPARE(outcome.error->code, ErrorCode::InvalidRequest);
        QCOMPARE(e.toggle(Origin::Person).error->code, ErrorCode::InvalidRequest);
    }

    void targetsByIdOnlyTheVisibleOverlay() {
        Engine e = engine();
        e.show(spec(), Origin::Automation);
        const QString waiting = idOf(e.show(spec(), Origin::Automation));
        Outcome outcome = e.expand(waiting, Origin::Person);
        QCOMPARE(outcome.error->code, ErrorCode::NotFound);
        QVERIFY(outcome.error->message.contains(QStringLiteral("waiting")));
        outcome = e.minimize(QStringLiteral("t-99"));
        QCOMPARE(outcome.error->code, ErrorCode::NotFound);
        QCOMPARE(outcome.error->message, QStringLiteral("no such overlay"));
    }

    void dismissById() {
        Engine e = engine();
        const QString first = idOf(e.show(spec(), Origin::Automation));
        const QString second = idOf(e.show(spec(), Origin::Automation));
        const QString third = idOf(e.show(spec(), Origin::Automation));
        QVERIFY(!e.dismiss(third, false).error);
        QCOMPARE(e.queue().size(), 1);
        QCOMPARE(e.dismiss(QStringLiteral("nope"), false).error->code, ErrorCode::NotFound);
        QVERIFY(!e.dismiss(first, false).error);
        QCOMPARE(e.active()->id, second);
        e.show(spec(), Origin::Automation);
        QVERIFY(!e.dismiss(QString(), true).error);
        QCOMPARE(e.stateName(), QStringLiteral("idle"));
        QVERIFY(e.queue().isEmpty());
    }

    void lockingDismissesAndRefuses() {
        Engine e = engine();
        e.show(spec(), Origin::Automation);
        e.show(spec(), Origin::Automation);
        QVERIFY(e.setLocked(true));
        QCOMPARE(e.stateName(), QStringLiteral("idle"));
        QVERIFY(e.queue().isEmpty());
        const Outcome refused = e.show(spec(), Origin::Person);
        QCOMPARE(refused.error->code, ErrorCode::Locked);
        QCOMPARE(e.show(experience(), Origin::Person).error->code, ErrorCode::Locked);
        QVERIFY(!e.setLocked(false));
        QVERIFY(!e.show(spec(), Origin::Person).error);
    }

    void lockedContentTypes() {
        Content content;
        for (const QString &type :
             {QStringLiteral("camera"), QStringLiteral("cameras"), QStringLiteral("image"),
              QStringLiteral("video"), QStringLiteral("dashboard"), QStringLiteral("tv-controls"),
              QStringLiteral("sensor"), QStringLiteral("timer"), QStringLiteral("weather")}) {
            content.type = type;
            QVERIFY(refusedWhileLocked(content));
        }
        content.type = QStringLiteral("notification");
        QVERIFY(!refusedWhileLocked(content));
        content.message = QStringLiteral("text");
        QVERIFY(refusedWhileLocked(content));
        content.message.clear();
        content.title = QStringLiteral("title");
        QVERIFY(refusedWhileLocked(content));
    }

    void preemptionKeepsExpandedPresentationPaused() {
        Engine e = engine();
        const QString low = idOf(e.show(spec(10, 30), Origin::Automation));
        e.expand(low, Origin::Automation);
        m_now += 5000;
        e.show(spec(90, 10), Origin::Automation);
        QCOMPARE(e.queue().first().remainingMs, 30000);
        m_now += 10000;
        QVERIFY(e.expire());
        QCOMPARE(e.active()->id, low);
        QCOMPARE(e.stateName(), QStringLiteral("fullscreen"));
        QCOMPARE(e.msUntilExpiry(), -1);
    }
    void keysName() {
        Engine e = engine();
        const QString door =
            idOf(e.show(spec(50, 0, Presentation::Passive, QStringLiteral("doorbell")), Origin::Automation));
        const QString waiting =
            idOf(e.show(spec(40, 30, Presentation::Passive, QStringLiteral("parcel")), Origin::Automation));
        e.show(spec(30), Origin::Automation);
        QCOMPARE(e.idOfKey(QStringLiteral("doorbell")), door);
        QCOMPARE(e.idOfKey(QStringLiteral("parcel")), waiting);
        QVERIFY(e.idOfKey(QStringLiteral("garden")).isEmpty());
        // An overlay without a key is not found by the key it is refreshed under.
        QVERIFY(e.idOfKey(QStringLiteral("glance.t-3")).isEmpty());
        QVERIFY(e.idOfKey(QString()).isEmpty());
    }

    void cardGoesAfterTheShorterOfDurationAndExpires_data() {
        QTest::addColumn<int>("duration");
        QTest::addColumn<int>("seconds");
        QTest::newRow("no duration") << 0 << 60;
        QTest::newRow("longer duration") << 300 << 60;
        QTest::newRow("shorter duration") << 20 << 20;
    }

    void cardGoesAfterTheShorterOfDurationAndExpires() {
        QFETCH(int, duration);
        QFETCH(int, seconds);
        Engine e = engine();
        e.show(cardThatExpires(60, 50, duration), Origin::Automation);
        QCOMPARE(e.msUntilExpiry(), seconds * 1000);
        QCOMPARE(e.stateJson()
                     .value(QStringLiteral("active"))
                     .toObject()
                     .value(QStringLiteral("expires_at"))
                     .toInteger(),
                 m_now / 1000 + seconds);
        m_now += seconds * 1000 - 1;
        QVERIFY(!e.expire());
        m_now += 1;
        QVERIFY(e.expire());
        QVERIFY(!e.active());
    }

    // The references of a card are good until then, whatever happens to it meanwhile.
    void expiresIsNotPausedWhileExpanded() {
        Engine e = engine();
        e.show(cardThatExpires(60, 50, 30), Origin::Automation);
        m_now += 10000;
        QVERIFY(!e.expand(QString(), Origin::Person).error);
        // The duration waits, the end does not.
        QCOMPARE(e.msUntilExpiry(), 50000);
        QCOMPARE(e.msLeft(), 20000);
        m_now += 45000;
        QCOMPARE(e.msLeft(), 5000);
        QVERIFY(!e.minimize(QString()).error);
        QCOMPARE(e.msUntilExpiry(), 5000);
        QVERIFY(!e.expand(QString(), Origin::Person).error);
        m_now += 5000;
        QVERIFY(e.expire());
        QVERIFY(!e.active());
    }

    void expiresIsNotPausedBeforeTheScreen() {
        Engine e = engine();
        e.show(cardThatExpires(60, 50, 30, Presentation::Fullscreen), Origin::Person);
        e.setCounting(false);
        m_now += 60000;
        QCOMPARE(e.msUntilExpiry(), 0);
        QVERIFY(e.expire());
    }

    void queuedCardIsDroppedUnseen() {
        Engine e = engine();
        const QString note = idOf(e.show(spec(50, 0), Origin::Automation));
        const QString later = idOf(e.show(cardThatExpires(60), Origin::Automation));
        e.show(cardThatExpires(10), Origin::Automation);
        QCOMPARE(e.queue().size(), 2);
        QVERIFY(e.hasDeadline());
        // Nothing on screen runs out; the next to go waits.
        QCOMPARE(e.msUntilExpiry(), -1);
        QCOMPARE(e.msUntilNextExpiry(), 10000);
        m_now += 10000;
        QCOMPARE(e.msUntilNextExpiry(), 0);
        QVERIFY(e.expire());
        QCOMPARE(e.active()->id, note);
        QCOMPARE(e.queue().size(), 1);
        QCOMPARE(e.queue().first().id, later);
        QCOMPARE(e.msUntilNextExpiry(), 50000);
        // Its turn comes at the very moment it is over: it is never shown.
        m_now += 50000;
        QVERIFY(!e.dismiss(note, false).error);
        QVERIFY(!e.active());
        QVERIFY(e.queue().isEmpty());
        QCOMPARE(e.msUntilNextExpiry(), -1);
    }

    void suspendedCardIsDropped() {
        Engine e = engine();
        e.show(cardThatExpires(60, 50, 0, Presentation::Fullscreen), Origin::Automation);
        const QString door = idOf(e.show(spec(80, 0, Presentation::Fullscreen), Origin::Automation));
        QVERIFY(e.queue().first().suspended);
        m_now += 60000;
        QVERIFY(e.expire());
        QCOMPARE(e.active()->id, door);
        QVERIFY(e.queue().isEmpty());
    }

    // Both run out at once: what follows is what still has time.
    void nothingOverdueFollows() {
        Engine e = engine();
        e.show(cardThatExpires(10, 60), Origin::Automation);
        e.show(cardThatExpires(10), Origin::Automation);
        const QString note = idOf(e.show(spec(40), Origin::Automation));
        m_now += 10000;
        QVERIFY(e.expire());
        QCOMPARE(e.active()->id, note);
    }

    void keyReplaceGivesTheCardItsNewEnd() {
        const QString key = QStringLiteral("k");
        Engine e = engine();
        const QString id =
            idOf(e.show(cardThatExpires(60, 50, 0, Presentation::Passive, key), Origin::Automation));
        QVERIFY(!e.expand(id, Origin::Person).error);
        m_now += 50000;
        QCOMPARE(idOf(e.show(cardThatExpires(30, 50, 0, Presentation::Passive, key), Origin::Automation)),
                 id);
        QCOMPARE(e.stateName(), QStringLiteral("fullscreen"));
        QCOMPARE(e.msUntilExpiry(), 30000);
        QVERIFY(e.hasDeadline());
        // Without `expires` it has no end, also where it waits.
        e.show(spec(80, 0, Presentation::Fullscreen), Origin::Automation);
        QCOMPARE(e.msUntilNextExpiry(), 30000);
        e.show(spec(50, 0, Presentation::Passive, key), Origin::Automation);
        QCOMPARE(e.msUntilNextExpiry(), -1);
        // A duration is none.
        e.show(spec(90, 30, Presentation::Fullscreen), Origin::Automation);
        QVERIFY(e.msUntilNextExpiry() > 0);
        QVERIFY(!e.hasDeadline());
    }
};

QTEST_GUILESS_MAIN(EngineTest)
#include "tst_engine.moc"
