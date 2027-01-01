#include "updateunits.h"

#include "logging.h"
#include "suiteservice.h"

#include <QDBusMessage>
#include <QDBusPendingCallWatcher>
#include <QFileInfo>
#include <QProcess>
#include <QTimer>

namespace glance {

namespace {

const QString kSystemd = QStringLiteral("org.freedesktop.systemd1");
const QString kSystemdPath = QStringLiteral("/org/freedesktop/systemd1");
const QString kManager = QStringLiteral("org.freedesktop.systemd1.Manager");
// Longer than the suite waits for a program that does not end.
constexpr int kSuiteTimeoutMs = 60000;

class SystemdUnits : public UpdateUnits {
public:
    SystemdUnits(const QDBusConnection &bus, int timeoutMs) : m_bus(bus), m_timeoutMs(timeoutMs) {}

    QString manager() const override { return QStringLiteral("systemd"); }

    void readState(std::function<void(State)> done) override {
        QDBusMessage message = QDBusMessage::createMethodCall(kSystemd, kSystemdPath, kManager,
                                                              QStringLiteral("GetUnitFileState"));
        message << QLatin1String(kUpdateTimerUnit);
        message.setAutoStartService(false);
        auto *watcher = new QDBusPendingCallWatcher(m_bus.asyncCall(message, m_timeoutMs), this);
        connect(watcher, &QDBusPendingCallWatcher::finished, this,
                [done = std::move(done)](QDBusPendingCallWatcher *pending) {
                    pending->deleteLater();
                    const QDBusMessage reply = pending->reply();
                    // No systemd, or no such unit: installed without the timer, or not installed at all.
                    if (reply.type() != QDBusMessage::ReplyMessage)
                        return done(State::Missing);
                    const QString state = reply.arguments().value(0).toString();
                    done(state == QLatin1String("enabled") ? State::On : State::Off);
                });
    }

    void setEnabled(bool enabled, Done done) override {
        const QString unit = QLatin1String(kUpdateTimerUnit);
        const QStringList units{unit};
        // The order of systemctl enable --now and disable --now: the unit files, a reload, the unit.
        if (enabled) {
            call(QStringLiteral("EnableUnitFiles"), {units, false, true}, [this, unit, done](bool ok) {
                if (!ok)
                    return done(false);
                call(QStringLiteral("Reload"), {}, [this, unit, done](bool) {
                    call(QStringLiteral("StartUnit"), {unit, QStringLiteral("replace")}, done);
                });
            });
        } else {
            call(QStringLiteral("StopUnit"), {unit, QStringLiteral("replace")}, [this, units, done](bool) {
                call(QStringLiteral("DisableUnitFiles"), {units, false}, [this, done](bool ok) {
                    if (!ok)
                        return done(false);
                    call(QStringLiteral("Reload"), {}, done);
                });
            });
        }
    }

    void startUpdate(Done done) override {
        call(QStringLiteral("StartUnit"), {QLatin1String(kUpdateServiceUnit), QStringLiteral("replace")},
             std::move(done));
    }

private:
    // Calls a method of systemd's manager; `done` gets whether it answered without an error.
    void call(const QString &method, const QVariantList &arguments, Done done) {
        QDBusMessage message = QDBusMessage::createMethodCall(kSystemd, kSystemdPath, kManager, method);
        message.setArguments(arguments);
        // Never starts systemd; it is there in every session that has the timer.
        message.setAutoStartService(false);
        auto *watcher = new QDBusPendingCallWatcher(m_bus.asyncCall(message, m_timeoutMs), this);
        connect(watcher, &QDBusPendingCallWatcher::finished, this,
                [method, done = std::move(done)](QDBusPendingCallWatcher *pending) {
                    pending->deleteLater();
                    const bool ok = pending->reply().type() == QDBusMessage::ReplyMessage;
                    if (!ok)
                        qCWarning(lcService) << "systemd refused" << method << pending->reply().errorName();
                    done(ok);
                });
    }

    QDBusConnection m_bus;
    int m_timeoutMs;
};

class SuiteUnits : public UpdateUnits {
public:
    QString manager() const override { return QStringLiteral("bigscreen-suite"); }

    void readState(std::function<void(State)> done) override {
        run({QStringLiteral("status"), QLatin1String(kUpdateTimerUnit), QStringLiteral("--json")},
            [done = std::move(done)](int code, const QByteArray &printed) {
                const SuiteUnit timer = parseSuiteUnit(code, printed);
                done(!timer.installed ? State::Missing : timer.enabled ? State::On : State::Off);
            });
    }

    void setEnabled(bool enabled, Done done) override {
        run({QStringLiteral("auto-update"), QLatin1String(kUpdateTimerUnit),
             enabled ? QStringLiteral("on") : QStringLiteral("off")},
            agreed(std::move(done)));
    }

    void startUpdate(Done done) override {
        run({QStringLiteral("start"), QLatin1String(kUpdateServiceUnit)}, agreed(std::move(done)));
    }

private:
    using Ended = std::function<void(int code, const QByteArray &printed)>;

    static Ended agreed(Done done) {
        return [done = std::move(done)](int code, const QByteArray &printed) {
            if (code != 0)
                qCWarning(lcService) << "bigscreen-suite refused" << code << printed.trimmed();
            done(code == 0);
        };
    }

    // Runs `bigscreen-suite service arguments`; `ended` gets its exit status (-1: it did not start, or
    // not end by itself) and what it printed.
    void run(const QStringList &arguments, Ended ended) {
        auto *process = new QProcess(this);
        process->setProcessChannelMode(QProcess::ForwardedErrorChannel);
        process->setStandardInputFile(QProcess::nullDevice());
        connect(process, &QProcess::finished, this, [process, ended](int code, QProcess::ExitStatus status) {
            process->deleteLater();
            ended(status == QProcess::NormalExit ? code : -1, process->readAllStandardOutput());
        });
        connect(process, &QProcess::errorOccurred, this, [process, ended](QProcess::ProcessError error) {
            // One that started ends: finished() follows.
            if (error != QProcess::FailedToStart)
                return;
            process->deleteLater();
            ended(-1, {});
        });
        QTimer::singleShot(kSuiteTimeoutMs, process, &QProcess::kill);
        process->start(suiteCommand(), QStringList{QStringLiteral("service")} + arguments);
    }
};

} // namespace

std::unique_ptr<UpdateUnits> UpdateUnits::make(const QDBusConnection &bus, int timeoutMs,
                                               const QString &dataDir) {
    if (!dataDir.isEmpty() && QFileInfo::exists(dataDir + QLatin1Char('/') + QLatin1String(kServicesFile)))
        return std::make_unique<SuiteUnits>();
    return std::make_unique<SystemdUnits>(bus, timeoutMs);
}

} // namespace glance
