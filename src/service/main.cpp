// plasma-glance-service: owns org.bigscreen.Glance on the session bus and shows the overlays.
#include "bridgeclient.h"
#include "carddesk.h"
#include "controlsbackend.h"
#include "dbusadaptor.h"
#include "displayclient.h"
#include "filmwindow.h"
#include "glanceservice.h"
#include "lockmonitor.h"
#include "logging.h"
#include "media/mediabackend.h"
#include "overlaywindow.h"
#include "presenter.h"
#include "provider.h"
#include "settingsstore.h"
#include "settingswindow.h"
#include "surface.h"
#include "unixsignals.h"
#include "updatetimer.h"
#include "updatetriggers.h"

#include <QDateTime>
#include <QGuiApplication>
#include <QNetworkAccessManager>
#include <QQmlEngine>
#include <QQuickView>
#include <QRandomGenerator>
#include <QStandardPaths>

#include <cstdio>

#ifdef GLANCE_HAS_WEBENGINE
#include <QtWebEngineQuick/qtwebenginequickglobal.h>
#endif

using namespace glance;

namespace {

#ifdef GLANCE_HAS_WEBENGINE
constexpr bool kWebEngine = true;
#else
constexpr bool kWebEngine = false;
#endif

} // namespace

int main(int argc, char **argv) {
#ifdef GLANCE_HAS_WEBENGINE
    QtWebEngineQuick::initialize();
#endif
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
        return runSelfCheck(builtinViews(kWebEngine) << QStringLiteral("Settings.qml"),
                            QStringLiteral(GLANCE_VERSION), stdout, stderr);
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

    SettingsStore settings(SettingsStore::defaultDirectory());
    LockMonitor lock(bus);
    BridgeClient bridge(bus);
    ControlsBackend controls(bus, &bridge, &settings);
    QNetworkAccessManager network;
    const std::unique_ptr<SurfaceBackend> surface = makeSurfaceBackend(QGuiApplication::platformName());
    qCInfo(lcSurface) << "surface backend" << surface->name();
    QuickOverlayWindow window;
    DisplayClient display(bus);
    FilmWindow film(&display, window.view()->engine());
    ProviderRegistry providers;
    registerBuiltinProviders(providers, kWebEngine);

    const Clock clock = [] { return QDateTime::currentMSecsSinceEpoch(); };
    ProviderContext context;
    context.network = &network;
    context.settings = &settings;
    context.bridge = &bridge;
    context.controls = &controls;
    context.clock = clock;
    context.media = [](QObject *parent) -> MediaBackend * { return new QtMediaBackend(parent); };
    GlanceService *service = nullptr;
    context.cards = std::make_shared<CardDesk>();
    window.view()->engine()->addImageProvider(QStringLiteral("card"),
                                              new CardImages(context.cards->pictures));
    context.execute = [&service](const QJsonObject &request) { service->runOwn(request); };
    PresenterDeps presenterDeps;
    presenterDeps.surface = surface.get();
    presenterDeps.window = &window;
    presenterDeps.film = &film;
    presenterDeps.bridge = &bridge;
    presenterDeps.providers = &providers;
    presenterDeps.settings = &settings;
    presenterDeps.context = context;
    Presenter presenter(presenterDeps);
    GlanceService glance({clock, &settings, &lock, &bridge, &presenter, kWebEngine,
                          QStringLiteral(GLANCE_VERSION),
                          QString::number(QRandomGenerator::global()->bounded(0x1000, 0xffff), 16),
                          kForwardGiveUpMs, context.cards});
    service = &glance;
    QObject::connect(&signals_, &UnixSignals::quitRequested, &presenter,
                     [&presenter] { presenter.shutdown(&QCoreApplication::quit); });
    new DBusAdaptor(&glance, bus, QStringLiteral(GLANCE_VERSION));
    UpdateTimer updates(bus, 5000,
                        QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation) +
                            QStringLiteral("/plasma-glance"),
                        QStringLiteral(GLANCE_VERSION));
    UpdateTriggers updateTriggers(updates, QDBusConnection::systemBus(), clock);
    QObject::connect(&glance, &GlanceService::stateNameChanged, &updateTriggers,
                     &UpdateTriggers::glanceStateChanged);
    SettingsWindow settingsWindow(settings, glance, bridge, updates, lock);
    const auto openSettings = [&settingsWindow] { return settingsWindow.open(); };
    const auto closeSettings = [&settingsWindow] { settingsWindow.close(); };
    new LocalAdaptor(&glance, bus, openSettings, closeSettings);
    const Registration registration = registerOnBus(bus, &glance);
    if (registration != Registration::Registered)
        return reportRegistration(registration, stdout, stderr);
    qCInfo(lcService) << "plasma-glance" << GLANCE_VERSION << "ready";
    return app.exec();
}
