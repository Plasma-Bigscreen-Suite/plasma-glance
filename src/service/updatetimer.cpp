#include "updatetimer.h"

#include "logging.h"

#include <QDBusMessage>
#include <QDBusPendingCallWatcher>
#include <QFile>

namespace glance {

namespace {

const QString kSystemd = QStringLiteral("org.freedesktop.systemd1");
const QString kSystemdPath = QStringLiteral("/org/freedesktop/systemd1");
const QString kManager = QStringLiteral("org.freedesktop.systemd1.Manager");

} // namespace

UpdateTimer::UpdateTimer(const QDBusConnection &bus, int timeoutMs, const QString &dataDir,
                         const QString &installed, QObject *parent)
    : QObject(parent), m_bus(bus), m_timeoutMs(timeoutMs), m_dataDir(dataDir), m_installed(installed) {
    refresh();
}

void UpdateTimer::call(const QString &method, const QVariantList &arguments, std::function<void(bool)> done) {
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

void UpdateTimer::setState(State state) {
    if (state == m_state)
        return;
    m_state = state;
    Q_EMIT stateChanged();
}

void UpdateTimer::readState(std::function<void(State)> done) {
    QDBusMessage message =
        QDBusMessage::createMethodCall(kSystemd, kSystemdPath, kManager, QStringLiteral("GetUnitFileState"));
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

void UpdateTimer::refresh() {
    readState([this](State state) { setState(state); });
}

void UpdateTimer::setEnabled(bool enabled, std::function<void(bool)> done) {
    const QStringList units{QLatin1String(kUpdateTimerUnit)};
    const QString unit = QLatin1String(kUpdateTimerUnit);
    const auto finish = [this, done](bool ok) {
        refresh();
        done(ok);
    };
    // The order of systemctl enable --now and disable --now: the unit files, a reload, the unit.
    if (enabled) {
        call(QStringLiteral("EnableUnitFiles"), {units, false, true}, [this, unit, finish](bool ok) {
            if (!ok)
                return finish(false);
            call(QStringLiteral("Reload"), {}, [this, unit, finish](bool) {
                call(QStringLiteral("StartUnit"), {unit, QStringLiteral("replace")}, finish);
            });
        });
    } else {
        call(QStringLiteral("StopUnit"), {unit, QStringLiteral("replace")}, [this, units, finish](bool) {
            call(QStringLiteral("DisableUnitFiles"), {units, false}, [this, finish](bool ok) {
                if (!ok)
                    return finish(false);
                call(QStringLiteral("Reload"), {}, finish);
            });
        });
    }
}

void UpdateTimer::updateNow(std::function<void(bool)> done) {
    qCInfo(lcService) << "update asked for from the settings";
    call(QStringLiteral("StartUnit"), {QLatin1String(kUpdateServiceUnit), QStringLiteral("replace")},
         std::move(done));
}

void UpdateTimer::startIfOn(const QString &why) {
    readState([this, why](State state) {
        setState(state);
        // The timer off (or not installed) turns every automatic update off.
        if (state != State::On)
            return;
        qCInfo(lcService).noquote() << "starting the update:" << why;
        call(QStringLiteral("StartUnit"), {QLatin1String(kUpdateServiceUnit), QStringLiteral("replace")},
             [](bool) {});
    });
}

UpdateRecord UpdateTimer::record() const {
    // Not told where the updater keeps it.
    if (m_dataDir.isEmpty())
        return {};
    QFile file(m_dataDir + QLatin1Char('/') + QLatin1String(kUpdateStateFile));
    return parseUpdateRecord(file.open(QIODevice::ReadOnly) ? file.read(64 * 1024) : QByteArray());
}

QString UpdateTimer::waiting() const {
    QFile failed(m_dataDir + QStringLiteral("/failed-version"));
    const QString failedVersion =
        failed.open(QIODevice::ReadOnly) ? QString::fromUtf8(failed.readLine()).trimmed() : QString();
    return waitingRelease(record(), m_installed, failedVersion);
}

} // namespace glance
