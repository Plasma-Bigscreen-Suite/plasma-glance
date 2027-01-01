#include "updatetimer.h"

#include "buildrecord.h"
#include "logging.h"

#include <QFile>

namespace glance {

UpdateTimer::UpdateTimer(const QDBusConnection &bus, int timeoutMs, const QString &dataDir,
                         const QString &installed, QObject *parent)
    : QObject(parent), m_dataDir(dataDir), m_installed(installed),
      m_units(UpdateUnits::make(bus, timeoutMs, dataDir)) {
    refresh();
}

void UpdateTimer::setState(State state) {
    if (state == m_state)
        return;
    m_state = state;
    Q_EMIT stateChanged();
}

void UpdateTimer::refresh() {
    m_units->readState([this](State state) { setState(state); });
}

void UpdateTimer::setEnabled(bool enabled, std::function<void(bool)> done) {
    m_units->setEnabled(enabled, [this, done = std::move(done)](bool ok) {
        refresh();
        done(ok);
    });
}

void UpdateTimer::updateNow(std::function<void(bool)> done) {
    qCInfo(lcService) << "update asked for from the settings";
    forgetFailedBuild(m_dataDir);
    m_units->startUpdate(std::move(done));
}

void UpdateTimer::startIfOn(const QString &why) {
    m_units->readState([this, why](State state) {
        setState(state);
        // The timer off (or not installed) turns every automatic update off.
        if (state != State::On)
            return;
        qCInfo(lcService).noquote() << "starting the update:" << why;
        m_units->startUpdate([](bool) {});
    });
}

bool UpdateTimer::builtHere() const {
    return !m_dataDir.isEmpty() && !builtHereReason(m_dataDir, m_installed).isEmpty();
}

UpdateRecord UpdateTimer::record() const {
    // Not told where the updater keeps it.
    if (m_dataDir.isEmpty())
        return {};
    QFile file(m_dataDir + QLatin1Char('/') + QLatin1String(kUpdateStateFile));
    return parseUpdateRecord(file.open(QIODevice::ReadOnly) ? file.read(64 * 1024) : QByteArray());
}

QString UpdateTimer::waiting() const {
    return waitingRelease(record(), m_installed, firstLine(m_dataDir + QStringLiteral("/failed-version")));
}

} // namespace glance
