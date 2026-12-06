// Strict parsing of Execute requests (contracts, sections 1 and 2). Nothing is guessed or coerced.
#pragma once

#include "experiences.h"
#include "protocol.h"

#include <QJsonObject>
#include <QList>
#include <QUrl>

#include <optional>

namespace glance {

enum class Presentation { Passive, Interactive, Fullscreen };

QString presentationName(Presentation presentation);

struct CameraSource {
    QString kind; // "hls", "mjpeg", "snapshot"
    QUrl url;
};

struct Camera {
    QString entity;
    QString title;
    QList<CameraSource> sources;
    int snapshotInterval = 5;
};

struct SensorItem {
    QString label;
    QString value;
    QString unit;
};

struct Content {
    // "camera", "cameras", "image", "video", "notification", "sensor", "tv-controls", "dashboard".
    QString type;
    QString title;
    QString message;
    QString icon;
    QUrl url;
    QList<Camera> cameras;
    QList<SensorItem> items;
    // The experience this content was opened as; empty for plain content.
    QString experience;
};

struct ShowSpec {
    Content content;
    Presentation presentation = Presentation::Passive;
    QString position = QStringLiteral("top_right");
    double width = 0.28;
    QString aspect = QStringLiteral("16:9");
    int margin = -1; // -1: the overscan-safe margin
    int radius = 24;
    double opacity = 1.0;
    int duration = 30;
    int priority = 50;
    bool muted = true;
    bool pauseMedia = false;
    bool expandable = true;
    QString animation = QStringLiteral("fade");
    QString key;
};

enum class Command { Show, Open, Expand, Minimize, Dismiss, Toggle, GetState };

QStringList commandNames();

struct Request {
    QString id;
    Command command = Command::GetState;
    ShowSpec show;
    QString overlayId;
    bool all = false;
    // A camera was named by entity only: Home Assistant has to resolve it (contracts, section 6).
    bool needsResolve = false;
    // The request without `id` and `command`, for forwarding.
    QJsonObject arguments;
};

struct ParseContext {
    QStringList trustedOrigins;
    const ExperienceRegistry *registry = nullptr;
    // What a `show` gets for the arguments it leaves out (the settings' defaults).
    QString defaultPosition = QStringLiteral("top_right");
    int defaultDuration = 30;
    bool defaultPauseMedia = false;
};

struct ParseResult {
    // The request's id when it had a usable one, else empty.
    QString id;
    std::optional<Error> error;
    Request request;
};

ParseResult parseRequest(const QByteArray &text, const ParseContext &context);

// The `show` (without id) that asks Home Assistant again for a camera overlay whose signed URLs
// expired: the overlay as it is, under `key`, with `durationMs` left (-1: until dismissed) and
// every camera named by its entity only. Nothing when the content is not cameras that all have an
// entity.
std::optional<QJsonObject> refreshRequest(const ShowSpec &spec, const QString &key, qint64 durationMs);

// The longest origin Glance reports or remembers ("https://" + a 253-character host + ":65535").
inline constexpr int kMaxOriginLength = 270;

// The origin of the first camera source URL in a `show` or `open` that is a URL but not from a
// trusted origin; empty when there is none, or when it is longer than kMaxOriginLength. Pictures,
// videos and dashboards are not looked at: only Home Assistant sends camera sources.
QString untrustedCameraOrigin(Command command, const QJsonObject &arguments,
                              const QStringList &trustedOrigins);

} // namespace glance
