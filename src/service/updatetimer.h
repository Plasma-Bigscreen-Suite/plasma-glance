// The nightly update (plasma-glance-update.timer) as the settings window sees it: whether it is on,
// turning it on or off, running the update now, and what the updater did last (update-state.json in
// the data directory). What runs the timer is asked through updateunits.h: systemd, or the suite where
// there is none. Every call is asynchronous.
#pragma once

#include "update.h"
#include "updateunits.h"

#include <QDBusConnection>
#include <QObject>

#include <functional>
#include <memory>

namespace glance {

class UpdateTimer : public QObject {
    Q_OBJECT

public:
    using State = UpdateUnits::State;

    // `dataDir`: where the updater keeps its record; `installed`: the running version.
    explicit UpdateTimer(const QDBusConnection &bus, int timeoutMs = 5000, const QString &dataDir = QString(),
                         const QString &installed = QString(), QObject *parent = nullptr);

    State state() const { return m_state; }
    // Who runs the timer, for messages.
    QString manager() const { return m_units->manager(); }
    // Reads the timer's state again.
    void refresh();
    // Enables and starts, or stops and disables, the timer. `done` gets whether it was done.
    void setEnabled(bool enabled, std::function<void(bool ok)> done);
    // Starts plasma-glance-update.service once, for a person: a release whose build failed before is
    // built again. `done` gets whether it was done.
    void updateNow(std::function<void(bool ok)> done);
    // Starts plasma-glance-update.service if the timer is on (asked again, not remembered): for the
    // moments a waiting release may be switched to. `why` goes to the log.
    void startIfOn(const QString &why);

    QString installed() const { return m_installed; }
    // Whether the installed release was built on this computer.
    bool builtHere() const;
    // What the updater did last, read now.
    UpdateRecord record() const;
    // The staged release still waiting to be switched to; empty when none.
    QString waiting() const;

Q_SIGNALS:
    void stateChanged();

private:
    void setState(State state);

    QString m_dataDir;
    QString m_installed;
    State m_state = State::Unknown;
    std::unique_ptr<UpdateUnits> m_units;
};

} // namespace glance
