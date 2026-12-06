// Sends one request to org.bigscreen.Glance and turns the answer into what the command prints and
// its exit status: 0 done, 1 Glance refused (error reply), 3 Glance not reachable.
#pragma once

#include <QDBusConnection>
#include <QJsonObject>
#include <QString>

namespace glance::cli {

struct ClientResult {
    int exitCode = 3;
    // The compact reply, for stdout.
    QString output;
    // A sentence for stderr.
    QString error;
};

// Adds a fresh id to `request`. D-Bus activation may start the service.
ClientResult runExecute(const QDBusConnection &bus, QJsonObject request, int timeoutMs = 5000);

// org.bigscreen.Glance.Local OpenSettings(): 0 shown, 1 refused (the session is locked), 3 not
// reachable.
ClientResult runOpenSettings(const QDBusConnection &bus, int timeoutMs = 5000);

// org.bigscreen.Glance.Local CloseSettings(): 0 closed (or it was not open), 3 not reachable.
ClientResult runCloseSettings(const QDBusConnection &bus, int timeoutMs = 5000);

} // namespace glance::cli
