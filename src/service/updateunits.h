// The nightly update's timer and service (plasma-glance-update.*) behind one interface, whatever runs
// them: the user's systemd over D-Bus, as it always was, or the suite's command where install.sh
// recorded that systemd does not (suiteservice.h). Every call is asynchronous.
#pragma once

#include <QDBusConnection>
#include <QObject>

#include <functional>
#include <memory>

namespace glance {

inline constexpr auto kUpdateTimerUnit = "plasma-glance-update.timer";
inline constexpr auto kUpdateServiceUnit = "plasma-glance-update.service";

class UpdateUnits : public QObject {
public:
    enum class State { Unknown, On, Off, Missing };
    using Done = std::function<void(bool ok)>;

    // Which one it is for the installation in `dataDir` (empty: systemd). `bus` and `timeoutMs`: the
    // session bus and the limit of a call, for systemd.
    static std::unique_ptr<UpdateUnits> make(const QDBusConnection &bus, int timeoutMs,
                                             const QString &dataDir);

    // Who is asked, for messages.
    virtual QString manager() const = 0;
    // Whether the timer is on.
    virtual void readState(std::function<void(State)> done) = 0;
    // Enables and starts, or stops and disables, the timer.
    virtual void setEnabled(bool enabled, Done done) = 0;
    // Starts the update once.
    virtual void startUpdate(Done done) = 0;
};

} // namespace glance
