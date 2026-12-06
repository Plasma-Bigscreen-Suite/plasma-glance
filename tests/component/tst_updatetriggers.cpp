// When a staged release is tried again: wake from suspend (a fake logind) and Glance becoming idle
// after being busy, against a fake user systemd on the test's private bus. The private bus stands
// in for the system bus too.
#include "fakesystemd.h"
#include "stubhome.h"
#include "update.h"
#include "updatetimer.h"
#include "updatetriggers.h"

#include <QTemporaryDir>

using namespace testing;
using glance::UpdateTimer;
using glance::UpdateTriggers;

namespace {

const QString kStart = QStringLiteral("StartUnit plasma-glance-update.service replace");

} // namespace

class UpdateTriggersTest : public QObject {
    Q_OBJECT

private:
    std::unique_ptr<FakeSystemd> systemd;
    std::unique_ptr<FakeLogind> logind;
    std::unique_ptr<QTemporaryDir> data;
    std::unique_ptr<UpdateTimer> updates;
    std::unique_ptr<UpdateTriggers> triggers;
    qint64 now = 1'000'000;

    qsizetype count(const QString &call) const { return systemd->calls.count(call); }
    qsizetype stateReads() const {
        return systemd->calls.count(QStringLiteral("GetUnitFileState plasma-glance-update.timer"));
    }

    void make(const QString &timerState = QStringLiteral("enabled")) {
        systemd = std::make_unique<FakeSystemd>();
        systemd->timerState = timerState;
        QVERIFY(systemd->start());
        logind = std::make_unique<FakeLogind>();
        QVERIFY(logind->start());
        data = std::make_unique<QTemporaryDir>();
        updates = std::make_unique<UpdateTimer>(QDBusConnection::sessionBus(), 2000, data->path(),
                                                QStringLiteral("0.1.0"));
        QTRY_VERIFY(updates->state() != UpdateTimer::State::Unknown);
        triggers =
            std::make_unique<UpdateTriggers>(*updates, QDBusConnection::sessionBus(), [this] { return now; });
        QVERIFY(triggers->listening());
    }

    void stage(const QString &tag) {
        glance::UpdateRecord record;
        record.staged = tag;
        record.reason = QStringLiteral("waiting until nothing is showing");
        QVERIFY(writeFile(data->path() + QStringLiteral("/update-state.json"),
                          glance::updateRecordToJson(record)));
    }

    // Glance showed something and went back to idle.
    void busyThenIdle() {
        triggers->glanceStateChanged(QStringLiteral("passive"));
        triggers->glanceStateChanged(QStringLiteral("idle"));
    }

    // Waits until systemd was asked for the timer's state `reads` times, and a moment more.
    void settle(qsizetype reads) {
        QTRY_COMPARE(stateReads(), reads);
        QTest::qWait(100);
    }

private Q_SLOTS:
    void cleanup() {
        triggers.reset();
        updates.reset();
        logind.reset();
        systemd.reset();
    }

    void wakeStartsTheUpdate() {
        make();
        logind->prepareForSleep(true);
        settle(1);
        QCOMPARE(count(kStart), 0);
        logind->prepareForSleep(false);
        QTRY_COMPARE(count(kStart), 1);
        // Every wake, no staged release needed: it also looks for a newer one.
        logind->prepareForSleep(false);
        QTRY_COMPARE(count(kStart), 2);
    }

    void wakeWithTheTimerOff() {
        make(QStringLiteral("disabled"));
        logind->prepareForSleep(false);
        settle(2);
        QCOMPARE(count(kStart), 0);
        QCOMPARE(updates->state(), UpdateTimer::State::Off);
    }

    void wakeWithoutTheTimer() {
        make(QString());
        logind->prepareForSleep(false);
        settle(2);
        QCOMPARE(count(kStart), 0);
        QCOMPARE(updates->state(), UpdateTimer::State::Missing);
    }

    void timerTurnedOffSinceItWasRead() {
        make();
        QCOMPARE(updates->state(), UpdateTimer::State::On);
        // systemctl --user disable, behind Glance's back: asked again, nothing starts.
        systemd->timerState = QStringLiteral("disabled");
        logind->prepareForSleep(false);
        settle(2);
        QCOMPARE(count(kStart), 0);
        QCOMPARE(updates->state(), UpdateTimer::State::Off);
    }

    void idleAfterBusyWithAStagedRelease() {
        make();
        stage(QStringLiteral("v0.2.0"));
        QCOMPARE(updates->waiting(), QStringLiteral("v0.2.0"));
        // Idle without having been busy: nothing.
        triggers->glanceStateChanged(QStringLiteral("idle"));
        busyThenIdle();
        QTRY_COMPARE(count(kStart), 1);
        // Busy and idle again within 10 minutes: not again.
        now += glance::kIdleUpdateIntervalMs - 1;
        busyThenIdle();
        QTest::qWait(100);
        QCOMPARE(count(kStart), 1);
        QCOMPARE(stateReads(), 2);
        now += 1;
        // Still busy (passive to fullscreen): not yet.
        triggers->glanceStateChanged(QStringLiteral("passive"));
        triggers->glanceStateChanged(QStringLiteral("fullscreen"));
        QTest::qWait(100);
        QCOMPARE(count(kStart), 1);
        triggers->glanceStateChanged(QStringLiteral("idle"));
        QTRY_COMPARE(count(kStart), 2);
    }

    void idleWithNothingWaiting() {
        make();
        busyThenIdle();
        // Installed already, or it failed here: nothing either.
        stage(QStringLiteral("v0.1.0"));
        busyThenIdle();
        stage(QStringLiteral("v0.2.0"));
        QVERIFY(writeFile(data->path() + QStringLiteral("/failed-version"), "0.2.0\n"));
        QVERIFY(updates->waiting().isEmpty());
        busyThenIdle();
        QTest::qWait(100);
        QCOMPARE(stateReads(), 1);
        QCOMPARE(count(kStart), 0);
    }

    void idleWithTheTimerOff() {
        make(QStringLiteral("disabled"));
        stage(QStringLiteral("v0.2.0"));
        busyThenIdle();
        settle(2);
        QCOMPARE(count(kStart), 0);
    }

    void recordAsTheSettingsShowIt() {
        make();
        QVERIFY(updates->record().checked.isEmpty());
        stage(QStringLiteral("v0.2.0"));
        QCOMPARE(updates->record().staged, QStringLiteral("v0.2.0"));
        QCOMPARE(updates->installed(), QStringLiteral("0.1.0"));
    }

    void noSystemBus() {
        make();
        const UpdateTriggers deaf(*updates, QDBusConnection(QStringLiteral("no-such-connection")),
                                  [this] { return now; });
        QVERIFY(!deaf.listening());
    }
};

QTEST_GUILESS_MAIN(UpdateTriggersTest)
#include "tst_updatetriggers.moc"
