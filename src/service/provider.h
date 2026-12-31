// Content providers: one per content type, behind one interface. A provider loads its content
// (network, players, D-Bus) and exposes what its QML view shows; the view holds no logic.
#pragma once

#include "engine.h"

#include <QHash>
#include <QJsonObject>
#include <QObject>
#include <QSize>
#include <QUrl>

#include <functional>
#include <memory>

class QNetworkAccessManager;

namespace glance {

class BridgeClient;
struct CardDesk;
class ControlsBackend;
class MediaBackend;
class SettingsStore;

class ContentProvider : public QObject {
    Q_OBJECT
    Q_PROPERTY(QString status READ status NOTIFY statusChanged)
    Q_PROPERTY(QString errorText READ errorText NOTIFY statusChanged)
    Q_PROPERTY(QUrl view READ view CONSTANT)

public:
    using QObject::QObject;

    // The qrc URL of the QML view that shows this provider.
    virtual QUrl view() const = 0;
    // Height at the 1080p reference for aspect "auto"; 0 when the content has no own height.
    virtual int autoHeight() const { return 0; }
    // Begins loading; called once.
    virtual void start() = 0;
    // Releases network requests, players and timers.
    virtual void stop() = 0;
    virtual void setPresentation(Presentation) {}
    // The screen the overlay is on and the overscan-safe margin, before it is shown.
    virtual void setScreen(const QSize &screen, double overscan) {
        Q_UNUSED(screen);
        Q_UNUSED(overscan);
    }
    // The size the content's picture is seen at, for a card that takes its shape; invalid until
    // the first picture, and for content without one.
    virtual QSize pictureSize() const { return {}; }
    // A key press on a focused overlay; true when consumed.
    virtual bool handleKey(int key) {
        Q_UNUSED(key);
        return false;
    }
    // The same key again while it is held down.
    virtual bool handleRepeat(int key) { return handleKey(key); }

    // "loading", "ready" or "error".
    QString status() const { return m_status; }
    // A fixed sentence for the error state; never a URL or a token.
    QString errorText() const { return m_errorText; }

Q_SIGNALS:
    void statusChanged();
    // The content's signed URLs look expired: Home Assistant should be asked for new ones.
    void sourcesExpired();
    // pictureSize() changed.
    void pictureSizeChanged();
    // The content stopped trying: nothing it could show came for too long. The overlay goes away.
    void gaveUp();

protected:
    void setStatus(const QString &status, const QString &errorText = QString());

private:
    QString m_status = QStringLiteral("loading");
    QString m_errorText;
};

using MediaBackendFactory = std::function<MediaBackend *(QObject *parent)>;

struct ProviderContext {
    QNetworkAccessManager *network = nullptr;
    const SettingsStore *settings = nullptr;
    BridgeClient *bridge = nullptr;
    ControlsBackend *controls = nullptr;
    MediaBackendFactory media;
    Clock clock;
    // Runs a command as if a person had sent it (TV controls, the end of a video).
    std::function<void(const QJsonObject &request)> execute;
    // What cards share with the service.
    std::shared_ptr<CardDesk> cards;
};

using ProviderFactory =
    std::function<ContentProvider *(const ShowSpec &, const ProviderContext &, QObject *parent)>;

class ProviderRegistry {
public:
    void add(const QString &contentType, ProviderFactory factory);
    // For a type nothing is registered for: a provider that only shows "not available".
    ContentProvider *create(const ShowSpec &spec, const ProviderContext &context, QObject *parent) const;

private:
    QHash<QString, ProviderFactory> m_factories;
};

void registerBuiltinProviders(ProviderRegistry &registry, bool webEngine);

// qrc:/qt/qml/org/bigscreen/glance/<file>
QUrl viewUrl(const QString &file);
// The QML file of every view this build has (the self-check loads each).
QStringList builtinViews(bool webEngine);

} // namespace glance
