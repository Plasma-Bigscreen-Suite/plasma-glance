#include "events.h"

#include <QJsonArray>
#include <QTest>

using namespace glance;

namespace {

ShowSpec camera(const QString &key = QStringLiteral("doorbell"), int priority = 50, int duration = 0) {
    ShowSpec s;
    s.content.type = QStringLiteral("camera");
    s.content.cameras = {Camera{QStringLiteral("camera.front_door"), QStringLiteral("Front door"), {}, 5}};
    s.key = key;
    s.priority = priority;
    s.duration = duration;
    return s;
}

ShowSpec note(int priority = 50) {
    ShowSpec s;
    s.content.type = QStringLiteral("notification");
    s.content.title = QStringLiteral("Hi");
    s.priority = priority;
    return s;
}

QStringList names(const QList<QJsonObject> &events) {
    QStringList list;
    for (const QJsonObject &event : events) {
        const QString reason = event.value(QStringLiteral("reason")).toString();
        list.append(event.value(QStringLiteral("event")).toString() +
                    (reason.isEmpty() ? QString() : QLatin1Char(':') + reason) + QLatin1Char(' ') +
                    event.value(QStringLiteral("overlay_id")).toString());
    }
    return list;
}

} // namespace

class EventsTest : public QObject {
    Q_OBJECT

    qint64 m_now = 1'700'000'000'000;
    Engine m_engine{[this] { return m_now; }, QStringLiteral("g")};
    Snapshot m_before;

    // The events of what happened since the last call.
    QStringList step(const QString &reason = reason::command) {
        const Snapshot after = snapshotOf(m_engine);
        const QStringList events = names(overlayEvents(m_before, after, reason));
        m_before = after;
        return events;
    }

private Q_SLOTS:
    void init() {
        m_engine = Engine([this] { return m_now; }, QStringLiteral("g"));
        m_before = Snapshot();
    }

    void payload() {
        m_engine.show(camera(), Origin::Automation);
        const QList<QJsonObject> events = overlayEvents(Snapshot(), snapshotOf(m_engine), reason::command);
        QCOMPARE(events.size(), 1);
        const QJsonObject expected{
            {QStringLiteral("event"), QStringLiteral("shown")},
            {QStringLiteral("overlay_id"), QStringLiteral("g-1")},
            {QStringLiteral("key"), QStringLiteral("doorbell")},
            {QStringLiteral("content_type"), QStringLiteral("camera")},
            {QStringLiteral("presentation"), QStringLiteral("passive")},
            {QStringLiteral("camera"), QStringLiteral("camera.front_door")},
            {QStringLiteral("cameras"), QJsonArray{QStringLiteral("camera.front_door")}},
            {QStringLiteral("experience"), QJsonValue(QJsonValue::Null)},
            {QStringLiteral("reason"), QJsonValue(QJsonValue::Null)},
        };
        QCOMPARE(events.first(), expected);

        ShowSpec grid;
        grid.content.type = grid.content.experience = QStringLiteral("cameras");
        grid.content.cameras = {Camera{QStringLiteral("camera.a"), {}, {}, 5},
                                Camera{QStringLiteral("camera.b"), {}, {}, 5}};
        Overlay overlay;
        overlay.id = QStringLiteral("g-9");
        overlay.spec = grid;
        overlay.presentation = Presentation::Fullscreen;
        const QJsonObject event = overlayEvent(QStringLiteral("dismissed"), overlay, reason::user);
        QVERIFY(event.value(QStringLiteral("key")).isNull());
        QVERIFY(event.value(QStringLiteral("camera")).isNull());
        QCOMPARE(event.value(QStringLiteral("cameras")).toArray().size(), 2);
        QCOMPARE(event.value(QStringLiteral("experience")).toString(), QStringLiteral("cameras"));
        QCOMPARE(event.value(QStringLiteral("presentation")).toString(), QStringLiteral("fullscreen"));
        QCOMPARE(event.value(QStringLiteral("reason")).toString(), QStringLiteral("user"));

        overlay.spec = note();
        QCOMPARE(
            overlayEvent(QStringLiteral("shown"), overlay).value(QStringLiteral("cameras")).toArray().size(),
            0);
        // A camera content without its camera (never parsed so) has no camera either.
        overlay.spec.content.type = QStringLiteral("camera");
        QVERIFY(overlayEvent(QStringLiteral("shown"), overlay).value(QStringLiteral("camera")).isNull());
    }

    void lifecycle() {
        QVERIFY(step().isEmpty());
        m_engine.show(camera(), Origin::Automation);
        QCOMPARE(step(), QStringList{QStringLiteral("shown g-1")});
        // The same show again (new signed URLs, or the person rang again): updated in place.
        m_engine.show(camera(), Origin::Automation);
        QCOMPARE(step(), QStringList{QStringLiteral("updated g-1")});
        m_engine.expand(QStringLiteral("g-1"), Origin::Person);
        QCOMPARE(step(reason::user), QStringList{QStringLiteral("expanded g-1")});
        m_engine.back();
        QCOMPARE(step(reason::user), QStringList{QStringLiteral("minimized g-1")});
        m_engine.dismiss(QStringLiteral("g-1"), false);
        QCOMPARE(step(reason::command), QStringList{QStringLiteral("dismissed:command g-1")});
        QVERIFY(step().isEmpty());
    }

    void updatedAndPresentationTogether() {
        m_engine.show(camera(), Origin::Automation);
        step();
        ShowSpec bigger = camera();
        bigger.presentation = Presentation::Interactive;
        m_engine.show(bigger, Origin::Automation);
        QCOMPARE(step(), (QStringList{QStringLiteral("updated g-1"), QStringLiteral("expanded g-1")}));
        m_engine.show(camera(), Origin::Automation);
        QCOMPARE(step(), (QStringList{QStringLiteral("updated g-1"), QStringLiteral("minimized g-1")}));
    }

    void preemptedAndBack() {
        m_engine.show(camera(), Origin::Automation);
        step();
        m_engine.show(note(90), Origin::Automation);
        QCOMPARE(step(), (QStringList{QStringLiteral("hidden:preempted g-1"), QStringLiteral("shown g-2")}));
        m_now += 31'000;
        QVERIFY(m_engine.expire());
        QCOMPARE(step(reason::timeout),
                 (QStringList{QStringLiteral("dismissed:timeout g-2"), QStringLiteral("shown g-1")}));
    }

    void queueRemovals() {
        m_engine.show(camera(), Origin::Automation);
        m_engine.show(note(40), Origin::Automation);
        m_engine.show(note(30), Origin::Automation);
        QCOMPARE(step(), QStringList{QStringLiteral("shown g-1")});
        m_engine.dismiss(QStringLiteral("g-3"), false);
        QCOMPARE(step(reason::user), QStringList{QStringLiteral("dismissed:user g-3")});
        m_engine.show(note(30), Origin::Automation);
        QVERIFY(step().isEmpty());
        QVERIFY(m_engine.setLocked(true));
        QCOMPARE(step(reason::locked),
                 (QStringList{QStringLiteral("dismissed:locked g-1"), QStringLiteral("dismissed:locked g-2"),
                              QStringLiteral("dismissed:locked g-4")}));
    }

    void promotedFromTheQueue() {
        m_engine.show(camera(), Origin::Automation);
        m_engine.show(note(40), Origin::Automation);
        step();
        m_engine.dismiss(QString(), false);
        QCOMPARE(step(reason::command),
                 (QStringList{QStringLiteral("dismissed:command g-1"), QStringLiteral("shown g-2")}));
    }

    // A card that ran out while it waited went for that reason, whatever made room for it.
    void overdueCardsLeaveWithTimeout() {
        ShowSpec card = note();
        card.content.type = QStringLiteral("card");
        card.content.card.expires = 60;
        m_engine.show(note(), Origin::Automation);
        m_engine.show(card, Origin::Automation);
        m_engine.show(note(), Origin::Automation);
        step();
        m_now += 60000;
        m_engine.dismiss(QString(), false);
        QCOMPARE(step(reason::user),
                 (QStringList{QStringLiteral("dismissed:user g-1"), QStringLiteral("shown g-3"),
                              QStringLiteral("dismissed:timeout g-2")}));
        // One that still had time goes for the reason given.
        m_engine.show(card, Origin::Automation);
        m_engine.dismiss(QString(), true);
        step();
        m_engine.show(card, Origin::Automation);
        step();
        m_engine.dismiss(QString(), false);
        QCOMPARE(step(reason::user), QStringList{QStringLiteral("dismissed:user g-5")});
    }
};

QTEST_GUILESS_MAIN(EventsTest)
#include "tst_events.moc"
