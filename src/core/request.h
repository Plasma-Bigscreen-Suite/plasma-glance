// Strict parsing of Execute requests (contracts, sections 1 and 2). Nothing is guessed or coerced.
#pragma once

#include "card.h"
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

    bool operator==(const CameraSource &) const = default;
};

struct Camera {
    QString entity;
    QString title;
    QList<CameraSource> sources;
    int snapshotInterval = 5;

    bool operator==(const Camera &) const = default;
};

struct SensorItem {
    QString label;
    QString value;
    QString unit;

    bool operator==(const SensorItem &) const = default;
};

// One hour of a weather forecast: "HH:MM", a Home Assistant condition id and a temperature.
struct WeatherHour {
    QString time;
    QString condition;
    double temperature = 0;

    bool operator==(const WeatherHour &) const = default;
};

// The `weather` experience: the current conditions and the next hours, in one unit.
struct Weather {
    QString condition;
    double temperature = 0;
    QString unit;
    QList<WeatherHour> hours;

    bool operator==(const Weather &) const = default;
};

// The latest `ends_at` a timer accepts: 9999-12-31T23:59:59Z.
inline constexpr double kMaxUtcSeconds = 253402300799.0;
inline constexpr int kMaxTimerSeconds = 86400;
inline constexpr int kMaxWeatherHours = 8;

struct Content {
    // "camera", "cameras", "image", "video", "notification", "sensor", "tv-controls", "dashboard",
    // "timer", "weather", "card".
    QString type;
    QString title;
    QString message;
    QString icon;
    QUrl url;
    QList<Camera> cameras;
    QList<SensorItem> items;
    // The experience this content was opened as; empty for plain content.
    QString experience;
    // timer: when it ends (UTC seconds) and how long it runs in all (seconds). Its label is `title`.
    double endsAt = 0;
    int timerDuration = 0;
    Weather weather;
    // card: its title is also `title`.
    Card card;

    bool operator==(const Content &) const = default;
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
    // Fullscreen: what plays is paused and lets go of the sound output. Only false opts out.
    bool pauseMedia = true;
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
    // expand, minimize, dismiss: the overlay shown (or, for dismiss, also queued) with this key.
    QString key;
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
    bool defaultPauseMedia = true;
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
