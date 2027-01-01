// plasma-glance: the command line and the plasma-glance:// link handler. Thin: it builds one
// Execute request and prints the answer.
#include "buildrecord.h"
#include "client.h"
#include "command.h"
#include "updater.h"

#include <QCoreApplication>
#include <QDBusConnection>

#include <cstdio>

using namespace glance::cli;

int main(int argc, char **argv) {
    QCoreApplication app(argc, argv);
    const QStringList arguments = app.arguments().mid(1);
    const Parsed parsed = arguments.size() == 1 && isUrl(arguments.first()) ? parseUrl(arguments.first())
                                                                            : parseArguments(arguments);
    if (!parsed.error.isEmpty()) {
        std::fprintf(stderr, "plasma-glance: %s\n\n%s", qPrintable(parsed.error), qPrintable(usage()));
        return 2;
    }
    switch (parsed.action) {
    case Action::Help:
        std::printf("%s", qPrintable(usage()));
        return 0;
    case Action::Version:
        std::printf("plasma-glance %s\n", GLANCE_VERSION);
        return 0;
    case Action::Update:
        return runUpdate(installedVersion(dataDirectory(), QStringLiteral(GLANCE_VERSION)), dataDirectory(),
                         processRunner(), stdout, stderr);
    case Action::Settings:
    case Action::CloseSettings:
    case Action::Execute:
        break;
    }
    const QDBusConnection bus = QDBusConnection::sessionBus();
    ClientResult result = parsed.action == Action::Settings        ? runOpenSettings(bus)
                          : parsed.action == Action::CloseSettings ? runCloseSettings(bus)
                                                                   : runExecute(bus, parsed.request);
    if (parsed.request.value(QStringLiteral("command")) == QLatin1String("get_state"))
        result.output = glance::withBuiltHere(result.output, dataDirectory());
    if (!result.output.isEmpty())
        std::printf("%s\n", qPrintable(result.output));
    if (!result.error.isEmpty())
        std::fprintf(stderr, "plasma-glance: %s\n", qPrintable(result.error));
    return result.exitCode;
}
