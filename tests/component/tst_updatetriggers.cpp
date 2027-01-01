// When a staged release is tried again: wake from suspend (a fake logind) and Glance becoming idle
// after being busy, against a fake user systemd on the test's private bus. The private bus stands
// in for the system bus too.
#include "fakesystemd.h"
#include "stubhome.h"
#include "update.h"
#include "updatetimer.h"
#include "updatetriggers.h"

#include <QRegularExpression>
#include <QScopeGuard>
#include <QTemporaryDir>

#include <optional>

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

    void withoutSystemdTheSuiteIsAsked() {
        make();
        systemd->calls.clear();
        const QString home = data->path();
        const QByteArray before = qgetenv("HOME");
        const auto restore = qScopeGuard([before] { qputenv("HOME", before); });
        qputenv("HOME", home.toUtf8());
        const QString command = home + QStringLiteral("/.local/bin/bigscreen-suite");
        QVERIFY(writeFile(command, readFile(sourceDir() + QStringLiteral("/tests/fixtures/suite-service.sh")),
                          true));
        QVERIFY(writeFile(home + QStringLiteral("/on"), {}));
        // The installer's record that systemd does not run Glance.
        QVERIFY(writeFile(home + QStringLiteral("/services.json"), "{}"));
        const auto asked = [&home] {
            return QString::fromUtf8(readFile(home + QStringLiteral("/suite.log")))
                .split(QLatin1Char('\n'), Qt::SkipEmptyParts);
        };
        UpdateTimer suite(QDBusConnection::sessionBus(), 2000, home, QStringLiteral("0.1.0"));
        QCOMPARE(suite.manager(), QStringLiteral("bigscreen-suite"));
        QTRY_COMPARE(suite.state(), UpdateTimer::State::On);
        QCOMPARE(asked(), QStringList{QStringLiteral("service status plasma-glance-update.timer --json")});

        std::optional<bool> answer;
        const auto done = [&answer](bool ok) { answer = ok; };
        suite.setEnabled(false, done);
        QTRY_COMPARE(suite.state(), UpdateTimer::State::Off);
        QCOMPARE(answer, true);
        QCOMPARE(asked().at(1), QStringLiteral("service auto-update plasma-glance-update.timer off"));
        suite.setEnabled(true, done);
        QTRY_COMPARE(suite.state(), UpdateTimer::State::On);
        QCOMPARE(asked().at(3), QStringLiteral("service auto-update plasma-glance-update.timer on"));
        answer.reset();
        suite.updateNow(done);
        QTRY_COMPARE(answer, true);
        QCOMPARE(asked().last(), QStringLiteral("service start plasma-glance-update.service"));
        // A wake starts it, as with systemd.
        const qsizetype untilNow = asked().size();
        const UpdateTriggers wakes(suite, QDBusConnection::sessionBus(), [this] { return now; });
        triggers.reset();
        logind->prepareForSleep(false);
        QTRY_COMPARE(asked().size(), untilNow + 2);
        QCOMPARE(asked().last(), QStringLiteral("service start plasma-glance-update.service"));

        // It refuses, is killed, or is not there.
        const QRegularExpression refused(QStringLiteral("bigscreen-suite refused"));
        for (const QByteArray &body : {QByteArray("exit 1"), QByteArray("kill -9 $$")}) {
            QVERIFY(writeFile(command, "#!/bin/sh\n" + body + "\n", true));
            answer.reset();
            QTest::ignoreMessage(QtWarningMsg, refused);
            suite.updateNow(done);
            QTRY_COMPARE(answer, false);
        }
        QVERIFY(QFile::remove(command));
        answer.reset();
        QTest::ignoreMessage(QtWarningMsg, refused);
        suite.updateNow(done);
        QTRY_COMPARE(answer, false);
        suite.refresh();
        QTRY_COMPARE(suite.state(), UpdateTimer::State::Missing);
        QCOMPARE(systemd->calls, QStringList());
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
