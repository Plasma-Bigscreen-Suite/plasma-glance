#include "updatetimer.h"

#include "logging.h"

#include <QDBusMessage>
#include <QDBusPendingCallWatcher>

namespace glance {

namespace {

const QString kSystemd = QStringLiteral("org.freedesktop.systemd1");
const QString kSystemdPath = QStringLiteral("/org/freedesktop/systemd1");
const QString kManager = QStringLiteral("org.freedesktop.systemd1.Manager");

} // namespace

UpdateTimer::UpdateTimer(const QDBusConnection &bus, int timeoutMs, QObject *parent)
    : QObject(parent), m_bus(bus), m_timeoutMs(timeoutMs) {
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

void UpdateTimer::refresh() {
    QDBusMessage message =
        QDBusMessage::createMethodCall(kSystemd, kSystemdPath, kManager, QStringLiteral("GetUnitFileState"));
    message << QLatin1String(kUpdateTimerUnit);
    message.setAutoStartService(false);
    auto *watcher = new QDBusPendingCallWatcher(m_bus.asyncCall(message, m_timeoutMs), this);
    connect(watcher, &QDBusPendingCallWatcher::finished, this, [this](QDBusPendingCallWatcher *pending) {
        pending->deleteLater();
        const QDBusMessage reply = pending->reply();
        if (reply.type() != QDBusMessage::ReplyMessage) {
            // No systemd, or no such unit: installed without the timer, or not installed at all.
            setState(State::Missing);
            return;
        }
        const QString state = reply.arguments().value(0).toString();
        setState(state == QLatin1String("enabled") ? State::On : State::Off);
    });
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

} // namespace glance
