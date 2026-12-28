#include "provider.h"

#include "providers/cameraprovider.h"
#include "providers/camerasprovider.h"
#include "providers/cardprovider.h"
#include "providers/controlsprovider.h"
#include "providers/pictureprovider.h"
#include "providers/textprovider.h"
#include "providers/timerprovider.h"
#include "providers/videoprovider.h"
#include "providers/weatherprovider.h"
#ifdef GLANCE_HAS_WEBENGINE
#include "providers/dashboardprovider.h"
#include "settingsstore.h"
#endif

#include "geometry.h"

#include <QStringList>

namespace glance {

void ContentProvider::setStatus(const QString &status, const QString &errorText) {
    if (status == m_status && errorText == m_errorText)
        return;
    m_status = status;
    m_errorText = errorText;
    Q_EMIT statusChanged();
}

void ProviderRegistry::add(const QString &contentType, ProviderFactory factory) {
    m_factories.insert(contentType, std::move(factory));
}

namespace {

// Content this build cannot show: the card says so instead of staying empty.
class UnavailableProvider : public ContentProvider {
public:
    using ContentProvider::ContentProvider;
    QUrl view() const override { return QUrl(); }
    void start() override {
        setStatus(QStringLiteral("error"), QStringLiteral("This content is not available"));
    }
    void stop() override {}
};

} // namespace

ContentProvider *ProviderRegistry::create(const ShowSpec &spec, const ProviderContext &context,
                                          QObject *parent) const {
    const auto found = m_factories.constFind(spec.content.type);
    if (found == m_factories.constEnd())
        return new UnavailableProvider(parent);
    return (*found)(spec, context, parent);
}

QUrl viewUrl(const QString &file) {
    return QUrl(QStringLiteral("qrc:/qt/qml/org/bigscreen/glance/") + file);
}

QStringList builtinViews(bool webEngine) {
    QStringList views{QStringLiteral("Overlay.qml"),      QStringLiteral("NotificationView.qml"),
                      QStringLiteral("SensorView.qml"),   QStringLiteral("PictureView.qml"),
                      QStringLiteral("CameraView.qml"),   QStringLiteral("CamerasView.qml"),
                      QStringLiteral("VideoView.qml"),    QStringLiteral("ControlsView.qml"),
                      QStringLiteral("TimerView.qml"),    QStringLiteral("WeatherView.qml"),
                      QStringLiteral("CardTextView.qml"), QStringLiteral("CardRowsView.qml"),
                      QStringLiteral("CardGridView.qml")};
    if (webEngine)
        views.append(QStringLiteral("DashboardView.qml"));
    return views;
}

void registerBuiltinProviders(ProviderRegistry &registry, bool webEngine) {
    Q_UNUSED(webEngine); // used only in a build with Qt WebEngine
    const ProviderFactory text = [](const ShowSpec &spec, const ProviderContext &, QObject *parent) {
        return new TextProvider(spec.content, parent);
    };
    registry.add(QStringLiteral("notification"), text);
    registry.add(QStringLiteral("sensor"), text);
    const ProviderFactory picture = [](const ShowSpec &spec, const ProviderContext &context,
                                       QObject *parent) {
        return new PictureProvider(spec.content, context.network, context.settings, parent);
    };
    registry.add(QStringLiteral("image"), picture);
    const ProviderFactory camera = [](const ShowSpec &spec, const ProviderContext &context, QObject *parent) {
        return new CameraProvider(spec.content.cameras.value(0), !spec.muted, context, parent,
                                  followsPicture(spec));
    };
    registry.add(QStringLiteral("camera"), camera);
    const ProviderFactory cameras = [](const ShowSpec &spec, const ProviderContext &context,
                                       QObject *parent) {
        return new CamerasProvider(spec.content.cameras, context, parent);
    };
    registry.add(QStringLiteral("cameras"), cameras);
    const ProviderFactory video = [](const ShowSpec &spec, const ProviderContext &context, QObject *parent) {
        return new VideoProvider(spec.content, !spec.muted, context, parent);
    };
    registry.add(QStringLiteral("video"), video);
    const ProviderFactory controls = [](const ShowSpec &, const ProviderContext &context, QObject *parent) {
        return new ControlsProvider(context, parent);
    };
    registry.add(QStringLiteral("tv-controls"), controls);
    const ProviderFactory timer = [](const ShowSpec &spec, const ProviderContext &context, QObject *parent) {
        return new TimerProvider(spec.content, context, parent);
    };
    registry.add(QStringLiteral("timer"), timer);
    const ProviderFactory weather = [](const ShowSpec &spec, const ProviderContext &, QObject *parent) {
        return new WeatherProvider(spec.content, parent);
    };
    registry.add(QStringLiteral("weather"), weather);
    const ProviderFactory card = [](const ShowSpec &spec, const ProviderContext &context,
                                    QObject *parent) -> ContentProvider * {
        if (!CardProvider::layouts().contains(spec.content.card.layout))
            return new UnavailableProvider(parent);
        return new CardProvider(spec, context, parent);
    };
    registry.add(QStringLiteral("card"), card);
#ifdef GLANCE_HAS_WEBENGINE
    if (webEngine) {
        const ProviderFactory dashboard = [](const ShowSpec &spec, const ProviderContext &context,
                                             QObject *parent) {
            return new DashboardProvider(spec.content.url, context.settings->settings().trustedOrigins,
                                         parent);
        };
        registry.add(QStringLiteral("dashboard"), dashboard);
    }
#endif
}

} // namespace glance
