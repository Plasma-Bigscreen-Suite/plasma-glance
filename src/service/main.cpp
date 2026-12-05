// plasma-glance-service: owns org.bigscreen.Glance on the session bus and shows the overlays.
#include "bridgeclient.h"
#include "dbusadaptor.h"
#include "glanceservice.h"
#include "lockmonitor.h"
#include "logging.h"
#include "overlaywindow.h"
#include "presenter.h"
#include "provider.h"
#include "settingsstore.h"
#include "surface.h"
#include "unixsignals.h"

#include <QDateTime>
#include <QGuiApplication>
#include <QJsonDocument>
#include <QNetworkAccessManager>
#include <QQmlComponent>
#include <QQmlEngine>
#include <QRandomGenerator>

#include <cstdio>

using namespace glance;

namespace {

#ifdef GLANCE_HAS_WEBENGINE
constexpr bool kWebEngine = true;
#else
constexpr bool kWebEngine = false;
#endif

// Loads every view: proves the binary, its Qt and its QML imports work on this machine.
int selfCheck() {
    QQmlEngine engine;
    QuickOverlayWindow window;
    QStringList errors = window.errors();
    for (const QString &view : builtinViews(kWebEngine)) {
        QQmlComponent component(&engine, viewUrl(view));
        for (const QQmlError &error : component.errors())
            errors.append(error.toString());
    }
    if (!errors.isEmpty()) {
        std::fprintf(stderr, "self-check failed:\n%s\n", qPrintable(errors.join(QLatin1Char('\n'))));
        return 1;
    }
    std::printf("ok %s qt %s\n", GLANCE_VERSION, qVersion());
    return 0;
}

} // namespace

int main(int argc, char **argv) {
    QGuiApplication app(argc, argv);
    QGuiApplication::setApplicationName(QStringLiteral("plasma-glance"));
    QGuiApplication::setApplicationVersion(QStringLiteral(GLANCE_VERSION));
    QGuiApplication::setQuitOnLastWindowClosed(false);
    const QStringList arguments = app.arguments().mid(1);
    if (arguments == QStringList{QStringLiteral("--version")}) {
        std::printf("plasma-glance-service %s\n", GLANCE_VERSION);
        return 0;
    }
    if (arguments == QStringList{QStringLiteral("--self-check")})
        return selfCheck();
    if (!arguments.isEmpty()) {
        std::fprintf(stderr, "Usage: plasma-glance-service [--version | --self-check]\n");
        return 2;
    }

    QDBusConnection bus = QDBusConnection::sessionBus();
    if (!bus.isConnected()) {
        std::fprintf(stderr, "plasma-glance-service: no session bus\n");
        return 3;
    }
    UnixSignals signals_;
    QObject::connect(&signals_, &UnixSignals::quitRequested, &app, &QCoreApplication::quit);

    SettingsStore settings(SettingsStore::defaultDirectory());
    LockMonitor lock(bus);
    BridgeClient bridge(bus);
    QNetworkAccessManager network;
    const std::unique_ptr<SurfaceBackend> surface = makeSurfaceBackend(QGuiApplication::platformName());
    qCInfo(lcSurface) << "surface backend" << surface->name();
    QuickOverlayWindow window;
    ProviderRegistry providers;
    registerBuiltinProviders(providers, kWebEngine);

    const Clock clock = [] { return QDateTime::currentMSecsSinceEpoch(); };
    GlanceService *service = nullptr;
    ProviderContext context;
    context.network = &network;
    context.settings = &settings;
    context.bridge = &bridge;
    context.clock = clock;
    context.execute = [&service](const QJsonObject &request) {
        service->execute(QJsonDocument(request).toJson(QJsonDocument::Compact), QString(),
                         [](const QString &) {});
    };
    PresenterDeps presenterDeps;
    presenterDeps.surface = surface.get();
    presenterDeps.window = &window;
    presenterDeps.bridge = &bridge;
    presenterDeps.providers = &providers;
    presenterDeps.settings = &settings;
    presenterDeps.context = context;
    Presenter presenter(presenterDeps);
    GlanceService glance({clock, &settings, &lock, &bridge, &presenter, kWebEngine,
                          QStringLiteral(GLANCE_VERSION),
                          QString::number(QRandomGenerator::global()->bounded(0x1000, 0xffff), 16)});
    service = &glance;
    new DBusAdaptor(&glance, bus, QStringLiteral(GLANCE_VERSION));
    switch (registerOnBus(bus, &glance)) {
    case Registration::NameTaken:
        std::printf("plasma-glance is already running\n");
        return 0;
    case Registration::Failed:
        std::fprintf(stderr, "plasma-glance-service: cannot register on the session bus\n");
        return 3;
    case Registration::Registered:
        break;
    }
    qCInfo(lcService) << "plasma-glance" << GLANCE_VERSION << "ready";
    return app.exec();
}
