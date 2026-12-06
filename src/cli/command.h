// The command line and the plasma-glance:// links, turned into one Execute request. Both are thin:
// a link maps onto the same options as the command line and can only build what Execute accepts.
#pragma once

#include <QJsonObject>
#include <QString>
#include <QStringList>

namespace glance::cli {

enum class Action { Execute, Settings, CloseSettings, Update, Version, Help };

struct Parsed {
    Action action = Action::Help;
    // The request without its id (the caller adds one).
    QJsonObject request;
    // Set when the input was not valid; then nothing may be sent.
    QString error;
};

// `arguments` excludes the program name.
Parsed parseArguments(const QStringList &arguments);
Parsed parseUrl(const QString &url);
bool isUrl(const QString &argument);
QString usage();

} // namespace glance::cli
