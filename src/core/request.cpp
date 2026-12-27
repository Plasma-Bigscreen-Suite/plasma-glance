#include "request.h"

#include "urls.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QRegularExpression>
#include <QSet>

#include <algorithm>
#include <cmath>

namespace glance {

namespace {

// The key of an overlay (contracts, section 2).
const QRegularExpression &keyPattern() {
    static const QRegularExpression pattern(QStringLiteral("^[a-z0-9_.-]{1,64}$"));
    return pattern;
}

// Overlay and experience ids (contracts, section 1).
const QRegularExpression &idPattern() {
    static const QRegularExpression pattern(QStringLiteral("^[A-Za-z0-9_.:-]{1,128}$"));
    return pattern;
}

const QStringList kPresentations{QStringLiteral("passive"), QStringLiteral("interactive"),
                                 QStringLiteral("fullscreen")};

// Reads the fields of one JSON object, remembers the first problem and reports unknown fields.
class Fields {
public:
    Fields(const QJsonObject &object, const QString &where) : m_object(object), m_where(where) {}

    bool failed() const { return m_error.has_value(); }
    const std::optional<Error> &error() const { return m_error; }
    bool has(const QString &key) const { return m_object.contains(key); }

    void fail(ErrorCode code, const QString &message) {
        if (!m_error)
            m_error = Error{code, message};
    }

    void invalid(const QString &key, const QString &problem) {
        fail(ErrorCode::InvalidRequest, QStringLiteral("%1%2 %3").arg(m_where, key, problem));
    }

    // Text never carries control characters (U+0000..U+001F, U+007F); `allowNewline` lets "\n"
    // through for multi-line messages. Text is shown as plain text, never interpreted.
    QString string(const QString &key, bool required, int minimum, int maximum, bool allowNewline = false) {
        const QJsonValue value = take(key);
        if (value.isUndefined()) {
            if (required)
                invalid(key, QStringLiteral("is required"));
            return {};
        }
        const QString text = value.toString();
        if (!value.isString() || text.size() < minimum || text.size() > maximum) {
            invalid(key, QStringLiteral("must be a string of %1 to %2 characters").arg(minimum).arg(maximum));
            return {};
        }
        for (const QChar c : text) {
            if ((c.unicode() < 0x20 && !(allowNewline && c == QLatin1Char('\n'))) || c.unicode() == 0x7f) {
                invalid(key, QStringLiteral("must not contain control characters"));
                return {};
            }
        }
        return text;
    }

    // A string of `minimum`..`maximum` characters or a finite number, shown as text.
    QString textOrNumber(const QString &key, int minimum, int maximum) {
        const QJsonValue value = m_object.value(key);
        if (value.isDouble()) {
            take(key);
            return QString::number(value.toDouble(), 'g', 15);
        }
        return string(key, true, minimum, maximum);
    }

    QString pattern(const QString &key, bool required, const QRegularExpression &expression) {
        const QString text = string(key, required, 1, 300);
        if (!text.isEmpty() && !expression.match(text).hasMatch()) {
            invalid(key, QStringLiteral("has characters or a form that is not allowed"));
            return {};
        }
        return text;
    }

    QString choice(const QString &key, const QStringList &options, const QString &fallback) {
        const QJsonValue value = take(key);
        if (value.isUndefined())
            return fallback;
        if (!value.isString() || !options.contains(value.toString())) {
            invalid(key, QStringLiteral("must be one of: ") + options.join(QStringLiteral(", ")));
            return fallback;
        }
        return value.toString();
    }

    double number(const QString &key, double minimum, double maximum, double fallback) {
        const QJsonValue value = take(key);
        if (value.isUndefined())
            return fallback;
        if (!value.isDouble() || value.toDouble() < minimum || value.toDouble() > maximum) {
            invalid(key, QStringLiteral("must be a number from %1 to %2").arg(minimum).arg(maximum));
            return fallback;
        }
        return value.toDouble();
    }

    int integer(const QString &key, int minimum, int maximum, int fallback, bool required = false) {
        const QJsonValue value = take(key);
        if (value.isUndefined()) {
            if (required)
                invalid(key, QStringLiteral("is required"));
            return fallback;
        }
        const double number = value.toDouble();
        if (!value.isDouble() || number < minimum || number > maximum || std::floor(number) != number) {
            invalid(key, QStringLiteral("must be a whole number from %1 to %2").arg(minimum).arg(maximum));
            return fallback;
        }
        return static_cast<int>(number);
    }

    // A required number of `minimum`..`maximum`; a boolean or a string is never one.
    double requiredNumber(const QString &key, double minimum, double maximum) {
        if (!has(key)) {
            take(key);
            invalid(key, QStringLiteral("is required"));
            return 0;
        }
        return number(key, minimum, maximum, 0);
    }

    // A required finite number of any size.
    double finite(const QString &key) {
        const QJsonValue value = take(key);
        if (!value.isDouble() || !std::isfinite(value.toDouble())) {
            invalid(key, QStringLiteral("must be a finite number"));
            return 0;
        }
        return value.toDouble();
    }

    bool boolean(const QString &key, bool fallback) {
        const QJsonValue value = take(key);
        if (value.isUndefined())
            return fallback;
        if (!value.isBool()) {
            invalid(key, QStringLiteral("must be true or false"));
            return fallback;
        }
        return value.toBool();
    }

    QJsonObject object(const QString &key, bool required) {
        const QJsonValue value = take(key);
        if (value.isUndefined() && !required)
            return {};
        if (!value.isObject())
            invalid(key, QStringLiteral("must be an object"));
        return value.toObject();
    }

    QJsonArray array(const QString &key, int minimum, int maximum) {
        const QJsonValue value = take(key);
        const QJsonArray list = value.toArray();
        if (!value.isArray() || list.size() < minimum || list.size() > maximum) {
            invalid(key, QStringLiteral("must be a list of %1 to %2 entries").arg(minimum).arg(maximum));
            return {};
        }
        return list;
    }

    QUrl url(const QString &key, const QStringList &trustedOrigins) {
        const QJsonValue value = take(key);
        QUrl url;
        if (!value.isString()) {
            invalid(key, QStringLiteral("must be an http or https URL"));
            return url;
        }
        switch (checkUrl(value.toString(), trustedOrigins, &url)) {
        case UrlVerdict::Invalid:
            invalid(key, QStringLiteral("must be an http or https URL without user name or password"));
            break;
        case UrlVerdict::Untrusted:
            fail(ErrorCode::Untrusted,
                 QStringLiteral("%1%2 is not from an origin in trusted_origins").arg(m_where, key));
            break;
        case UrlVerdict::Ok:
            break;
        }
        return url;
    }

    // Call last: every field that was not read is unknown.
    void finish() {
        for (auto it = m_object.constBegin(); it != m_object.constEnd(); ++it) {
            if (!m_seen.contains(it.key())) {
                fail(ErrorCode::InvalidRequest,
                     m_where + it.key().left(64) + QStringLiteral(" is not a known field"));
                return;
            }
        }
    }

private:
    QJsonValue take(const QString &key) {
        m_seen.insert(key);
        return m_object.value(key);
    }

    QJsonObject m_object;
    QString m_where;
    QSet<QString> m_seen;
    std::optional<Error> m_error;
};

QString title(Fields &fields) {
    return fields.has(QStringLiteral("title")) ? fields.string(QStringLiteral("title"), true, 1, 200)
                                               : QString();
}

std::optional<Error> parseCamera(const QJsonValue &value, const QString &where, const ParseContext &context,
                                 Camera *camera, bool *needsResolve, bool typed) {
    if (!value.isObject())
        return Error{ErrorCode::InvalidRequest, where.chopped(1) + QStringLiteral(" must be an object")};
    Fields fields(value.toObject(), where);
    if (typed)
        fields.string(QStringLiteral("type"), true, 1, 32);
    static const QRegularExpression entity(QStringLiteral("^camera\\.[a-z0-9_]{1,255}$"));
    camera->entity = fields.pattern(QStringLiteral("entity"), true, entity);
    camera->title = title(fields);
    camera->snapshotInterval = fields.integer(QStringLiteral("snapshot_interval"), 1, 60, 5);
    if (!fields.has(QStringLiteral("sources"))) {
        *needsResolve = true;
    } else {
        static const QStringList kinds{QStringLiteral("hls"), QStringLiteral("mjpeg"),
                                       QStringLiteral("snapshot")};
        const QJsonArray sources = fields.array(QStringLiteral("sources"), 1, 8);
        for (const QJsonValue &entry : sources) {
            if (!entry.isObject()) {
                fields.invalid(QStringLiteral("sources"), QStringLiteral("must hold objects"));
                break;
            }
            Fields source(entry.toObject(), where + QStringLiteral("sources."));
            CameraSource parsed;
            parsed.kind = source.choice(QStringLiteral("kind"), kinds, QString());
            if (parsed.kind.isEmpty())
                source.invalid(QStringLiteral("kind"), QStringLiteral("is required"));
            parsed.url = source.url(QStringLiteral("url"), context.trustedOrigins);
            source.finish();
            if (source.failed())
                return source.error();
            camera->sources.append(parsed);
        }
    }
    fields.finish();
    return fields.error();
}

std::optional<Error> parseMedia(Fields &fields, const ParseContext &context, Content *content) {
    content->url = fields.url(QStringLiteral("url"), context.trustedOrigins);
    content->title = title(fields);
    fields.finish();
    return fields.error();
}

// Home Assistant's weather condition ids are lower case words joined by hyphens.
const QRegularExpression &conditionPattern() {
    static const QRegularExpression pattern(QStringLiteral("^[a-z-]{1,32}$"));
    return pattern;
}

std::optional<Error> parseTimer(Fields &fields, Content *content) {
    content->endsAt = fields.requiredNumber(QStringLiteral("ends_at"), 0, kMaxUtcSeconds);
    content->timerDuration = fields.integer(QStringLiteral("duration"), 1, kMaxTimerSeconds, 0, true);
    if (fields.has(QStringLiteral("label")))
        content->title = fields.string(QStringLiteral("label"), true, 1, 200);
    fields.finish();
    return fields.error();
}

std::optional<Error> parseWeather(Fields &fields, Content *content) {
    Weather &weather = content->weather;
    content->title = title(fields);
    const QJsonObject current = fields.object(QStringLiteral("current"), true);
    if (fields.failed())
        return fields.error();
    Fields now(current, QStringLiteral("params.current."));
    weather.condition = now.pattern(QStringLiteral("condition"), true, conditionPattern());
    weather.temperature = now.finite(QStringLiteral("temperature"));
    weather.unit = now.string(QStringLiteral("unit"), true, 1, 16);
    now.finish();
    if (now.failed())
        return now.error();
    if (fields.has(QStringLiteral("hours"))) {
        static const QRegularExpression time(QStringLiteral("^([01][0-9]|2[0-3]):[0-5][0-9]$"));
        const QJsonArray hours = fields.array(QStringLiteral("hours"), 0, kMaxWeatherHours);
        for (const QJsonValue &entry : hours) {
            if (!entry.isObject()) {
                fields.invalid(QStringLiteral("hours"), QStringLiteral("must hold objects"));
                break;
            }
            Fields hour(entry.toObject(), QStringLiteral("params.hours."));
            WeatherHour parsed;
            parsed.time = hour.pattern(QStringLiteral("time"), true, time);
            parsed.condition = hour.pattern(QStringLiteral("condition"), true, conditionPattern());
            parsed.temperature = hour.finite(QStringLiteral("temperature"));
            hour.finish();
            if (hour.failed())
                return hour.error();
            weather.hours.append(parsed);
        }
    }
    fields.finish();
    return fields.error();
}

std::optional<Error> resolveExperience(const QString &id, const QJsonObject &params,
                                       const ParseContext &context, Content *content, bool *needsResolve) {
    const ExperienceInfo *info = context.registry->find(id);
    if (!info) {
        if (context.registry->leftOut(id))
            return Error{ErrorCode::Unsupported, QStringLiteral("this build has no web engine")};
        return Error{ErrorCode::NotFound, QStringLiteral("no such experience")};
    }
    const QString where = QStringLiteral("params.");
    content->experience = id;
    content->type = info->contentType;
    if (id == QLatin1String("camera")) {
        Camera camera;
        const auto error = parseCamera(params, where, context, &camera, needsResolve, false);
        content->cameras.append(camera);
        content->title = camera.title;
        return error;
    }
    Fields fields(params, where);
    if (id == QLatin1String("cameras")) {
        const QJsonArray cameras = fields.array(QStringLiteral("cameras"), 2, 6);
        for (const QJsonValue &entry : cameras) {
            Camera camera;
            const auto error =
                parseCamera(entry, QStringLiteral("params.cameras."), context, &camera, needsResolve, false);
            if (error)
                return error;
            content->cameras.append(camera);
        }
        fields.finish();
        return fields.error();
    }
    if (id == QLatin1String("tv-controls")) {
        fields.finish();
        return fields.error();
    }
    if (id == QLatin1String("timer"))
        return parseTimer(fields, content);
    if (id == QLatin1String("weather"))
        return parseWeather(fields, content);
    // image, video, dashboard
    return parseMedia(fields, context, content);
}

std::optional<Error> parseContent(const QJsonObject &object, const ParseContext &context, Content *content,
                                  bool *needsResolve) {
    const QString where = QStringLiteral("content.");
    const QString type = object.value(QStringLiteral("type")).toString();
    if (type == QLatin1String("camera")) {
        Camera camera;
        const auto error = parseCamera(object, where, context, &camera, needsResolve, true);
        content->type = type;
        content->cameras.append(camera);
        content->title = camera.title;
        return error;
    }
    Fields fields(object, where);
    content->type = fields.string(QStringLiteral("type"), true, 1, 32);
    if (type == QLatin1String("image") || type == QLatin1String("video"))
        return parseMedia(fields, context, content);
    if (type == QLatin1String("notification")) {
        static const QRegularExpression icon(QStringLiteral("^[A-Za-z0-9_.-]{1,128}$"));
        content->title = fields.string(QStringLiteral("title"), true, 1, 200);
        if (fields.has(QStringLiteral("message")))
            content->message = fields.string(QStringLiteral("message"), true, 1, 500, true);
        content->icon = fields.pattern(QStringLiteral("icon"), false, icon);
    } else if (type == QLatin1String("sensor")) {
        content->title = fields.string(QStringLiteral("title"), true, 1, 200);
        const QJsonArray items = fields.array(QStringLiteral("items"), 1, 8);
        for (const QJsonValue &entry : items) {
            if (!entry.isObject()) {
                fields.invalid(QStringLiteral("items"), QStringLiteral("must hold objects"));
                break;
            }
            Fields item(entry.toObject(), QStringLiteral("content.items."));
            SensorItem parsed;
            parsed.label = item.string(QStringLiteral("label"), true, 1, 64);
            parsed.value = item.textOrNumber(QStringLiteral("value"), 1, 64);
            if (item.has(QStringLiteral("unit")))
                parsed.unit = item.string(QStringLiteral("unit"), true, 1, 16);
            item.finish();
            if (item.failed())
                return item.error();
            content->items.append(parsed);
        }
    } else if (type == QLatin1String("experience")) {
        const QString id = fields.pattern(QStringLiteral("experience"), true, idPattern());
        const QJsonObject params = fields.object(QStringLiteral("params"), false);
        fields.finish();
        if (fields.failed())
            return fields.error();
        return resolveExperience(id, params, context, content, needsResolve);
    } else {
        fields.invalid(QStringLiteral("type"), QStringLiteral("is not a known content type"));
    }
    fields.finish();
    return fields.error();
}

Presentation presentationOf(const QString &name) {
    return static_cast<Presentation>(kPresentations.indexOf(name));
}

// The presentation must be one the experience supports.
void checkPresentation(Fields &fields, const ShowSpec &spec, const ParseContext &context) {
    const ExperienceInfo *info = context.registry->find(spec.content.experience);
    if (info && !info->presentations.contains(presentationName(spec.presentation)))
        fields.invalid(QStringLiteral("presentation"), QStringLiteral("is not supported by this experience"));
}

// The quick menu takes the keyboard only: what plays goes on.
bool neverInterrupts(const ParseContext &context, const ShowSpec &spec) {
    const ExperienceInfo *info = context.registry->find(spec.content.experience);
    return info && info->interruption == QLatin1String("never");
}

std::optional<Error> parseShow(Fields &fields, const ParseContext &context, Request *request) {
    ShowSpec &spec = request->show;
    const QJsonObject content = fields.object(QStringLiteral("content"), true);
    if (fields.failed())
        return fields.error();
    if (const auto error = parseContent(content, context, &spec.content, &request->needsResolve))
        return error;
    const bool text =
        spec.content.type == QLatin1String("notification") || spec.content.type == QLatin1String("sensor");
    // Text is as tall as it needs; a camera takes the shape of its picture.
    const bool ownShape = text || spec.content.type == QLatin1String("camera");
    spec.position = context.defaultPosition;
    spec.duration = context.defaultDuration;
    spec.presentation =
        presentationOf(fields.choice(QStringLiteral("presentation"), kPresentations, kPresentations.first()));
    spec.position = fields.choice(QStringLiteral("position"),
                                  {QStringLiteral("top_right"), QStringLiteral("top_left"),
                                   QStringLiteral("bottom_right"), QStringLiteral("bottom_left"),
                                   QStringLiteral("center")},
                                  spec.position);
    spec.width = fields.number(QStringLiteral("width"), 0.10, 1.0, spec.width);
    spec.aspect = fields.choice(
        QStringLiteral("aspect"),
        {QStringLiteral("16:9"), QStringLiteral("4:3"), QStringLiteral("1:1"), QStringLiteral("auto")},
        ownShape ? QStringLiteral("auto") : spec.aspect);
    spec.margin = fields.integer(QStringLiteral("margin"), 0, 400, spec.margin);
    spec.radius = fields.integer(QStringLiteral("radius"), 0, 64, spec.radius);
    spec.opacity = fields.number(QStringLiteral("opacity"), 0.2, 1.0, spec.opacity);
    spec.duration = fields.integer(QStringLiteral("duration"), 0, 3600, spec.duration);
    spec.priority = fields.integer(QStringLiteral("priority"), 0, 100, spec.priority);
    spec.muted = fields.boolean(QStringLiteral("muted"), spec.muted);
    spec.pauseMedia = fields.boolean(QStringLiteral("pause_media"), context.defaultPauseMedia) &&
                      !neverInterrupts(context, spec);
    spec.expandable = fields.boolean(QStringLiteral("expandable"), spec.expandable);
    spec.animation = fields.choice(QStringLiteral("animation"),
                                   {QStringLiteral("fade"), QStringLiteral("slide"), QStringLiteral("none")},
                                   spec.animation);
    spec.key = fields.pattern(QStringLiteral("key"), false, keyPattern());
    checkPresentation(fields, spec, context);
    fields.finish();
    return fields.error();
}

std::optional<Error> parseOpen(Fields &fields, const ParseContext &context, Request *request) {
    ShowSpec &spec = request->show;
    const QString id = fields.pattern(QStringLiteral("experience"), true, idPattern());
    const QJsonObject params = fields.object(QStringLiteral("params"), false);
    if (fields.failed())
        return fields.error();
    if (const auto error = resolveExperience(id, params, context, &spec.content, &request->needsResolve))
        return error;
    const ExperienceInfo *info = context.registry->find(id);
    spec.presentation =
        presentationOf(fields.choice(QStringLiteral("presentation"), kPresentations, kPresentations.last()));
    spec.position = QStringLiteral("center");
    spec.width = 0.5;
    if (spec.content.type == QLatin1String("camera"))
        spec.aspect = QStringLiteral("auto");
    spec.duration = 0;
    spec.muted = info->audio != QLatin1String("on");
    const bool never = neverInterrupts(context, spec);
    spec.pauseMedia = fields.boolean(QStringLiteral("pause_media"), !never);
    if (spec.pauseMedia && never)
        fields.invalid(QStringLiteral("pause_media"), QStringLiteral("is not available for this experience"));
    checkPresentation(fields, spec, context);
    fields.finish();
    return fields.error();
}

} // namespace

QString presentationName(Presentation presentation) {
    return kPresentations.at(static_cast<int>(presentation));
}

QStringList commandNames() {
    return {QStringLiteral("show"),     QStringLiteral("open"),    QStringLiteral("expand"),
            QStringLiteral("minimize"), QStringLiteral("dismiss"), QStringLiteral("toggle"),
            QStringLiteral("get_state")};
}

ParseResult parseRequest(const QByteArray &text, const ParseContext &context) {
    ParseResult result;
    const auto reject = [&result](ErrorCode code, const QString &message) {
        result.error = Error{code, message};
        return result;
    };
    if (text.size() > kMaxRequestBytes)
        return reject(ErrorCode::InvalidRequest, QStringLiteral("the request is larger than 16 KiB"));
    const QJsonDocument document = QJsonDocument::fromJson(text);
    if (!document.isObject())
        return reject(ErrorCode::InvalidRequest, QStringLiteral("the request is not a JSON object"));
    const QJsonObject object = document.object();
    const QJsonValue id = object.value(QStringLiteral("id"));
    if (!id.isString() || id.toString().isEmpty() || id.toString().size() > 128)
        return reject(ErrorCode::InvalidRequest,
                      QStringLiteral("id must be a string of 1 to 128 characters"));
    result.id = id.toString();
    result.request.id = result.id;
    const QJsonValue command = object.value(QStringLiteral("command"));
    if (!command.isString())
        return reject(ErrorCode::InvalidRequest, QStringLiteral("command must be a string"));
    const int index = commandNames().indexOf(command.toString());
    if (index < 0)
        return reject(ErrorCode::Unsupported, QStringLiteral("unknown command"));
    result.request.command = static_cast<Command>(index);

    QJsonObject arguments = object;
    arguments.remove(QStringLiteral("id"));
    arguments.remove(QStringLiteral("command"));
    result.request.arguments = arguments;
    Fields fields(arguments, QString());
    switch (result.request.command) {
    case Command::Show:
        result.error = parseShow(fields, context, &result.request);
        break;
    case Command::Open:
        result.error = parseOpen(fields, context, &result.request);
        break;
    case Command::Dismiss:
        result.request.all = fields.boolean(QStringLiteral("all"), false);
        [[fallthrough]];
    case Command::Expand:
    case Command::Minimize:
        if (fields.has(QStringLiteral("overlay_id")) && fields.has(QStringLiteral("key")))
            fields.invalid(QStringLiteral("key"), QStringLiteral("cannot go with overlay_id"));
        if (fields.has(QStringLiteral("overlay_id")))
            result.request.overlayId = fields.pattern(QStringLiteral("overlay_id"), true, idPattern());
        if (fields.has(QStringLiteral("key")))
            result.request.key = fields.pattern(QStringLiteral("key"), true, keyPattern());
        [[fallthrough]];
    case Command::Toggle:
    case Command::GetState:
        fields.finish();
        result.error = fields.error();
        break;
    }
    return result;
}

namespace {

QJsonObject byEntity(const Camera &camera) {
    QJsonObject object{{QStringLiteral("entity"), camera.entity},
                       {QStringLiteral("snapshot_interval"), camera.snapshotInterval}};
    if (!camera.title.isEmpty())
        object.insert(QStringLiteral("title"), camera.title);
    return object;
}

} // namespace

std::optional<QJsonObject> refreshRequest(const ShowSpec &spec, const QString &key, qint64 durationMs) {
    const Content &content = spec.content;
    if (content.cameras.isEmpty())
        return std::nullopt;
    for (const Camera &camera : content.cameras) {
        if (camera.entity.isEmpty())
            return std::nullopt;
    }
    QJsonObject asked;
    if (content.experience.isEmpty()) {
        asked = byEntity(content.cameras.first());
        asked.insert(QStringLiteral("type"), QStringLiteral("camera"));
    } else {
        QJsonObject params = byEntity(content.cameras.first());
        if (content.experience == QLatin1String("cameras")) {
            QJsonArray cameras;
            for (const Camera &camera : content.cameras)
                cameras.append(byEntity(camera));
            params = {{QStringLiteral("cameras"), cameras}};
        }
        asked = {{QStringLiteral("type"), QStringLiteral("experience")},
                 {QStringLiteral("experience"), content.experience},
                 {QStringLiteral("params"), params}};
    }
    // Seconds left, rounded up; 0: until dismissed.
    const qint64 duration = durationMs < 0 ? 0 : std::clamp<qint64>((durationMs + 999) / 1000, 1, 3600);
    QJsonObject request{{QStringLiteral("command"), QStringLiteral("show")},
                        {QStringLiteral("content"), asked},
                        {QStringLiteral("key"), key},
                        {QStringLiteral("presentation"), presentationName(spec.presentation)},
                        {QStringLiteral("position"), spec.position},
                        {QStringLiteral("width"), spec.width},
                        {QStringLiteral("aspect"), spec.aspect},
                        {QStringLiteral("radius"), spec.radius},
                        {QStringLiteral("opacity"), spec.opacity},
                        {QStringLiteral("duration"), duration},
                        {QStringLiteral("priority"), spec.priority},
                        {QStringLiteral("muted"), spec.muted},
                        {QStringLiteral("pause_media"), spec.pauseMedia},
                        {QStringLiteral("expandable"), spec.expandable},
                        {QStringLiteral("animation"), QJsonValue(spec.animation)}};
    if (spec.margin >= 0)
        request.insert(QStringLiteral("margin"), spec.margin);
    return request;
}

namespace {

// The camera objects of a `show` or `open`, wherever they sit, without checking them.
QList<QJsonObject> cameraObjects(Command command, const QJsonObject &arguments) {
    QString experience;
    QJsonObject params;
    if (command == Command::Show) {
        const QJsonObject content = arguments.value(QStringLiteral("content")).toObject();
        const QString type = content.value(QStringLiteral("type")).toString();
        if (type == QLatin1String("camera"))
            return {content};
        if (type != QLatin1String("experience"))
            return {};
        experience = content.value(QStringLiteral("experience")).toString();
        params = content.value(QStringLiteral("params")).toObject();
    } else if (command == Command::Open) {
        experience = arguments.value(QStringLiteral("experience")).toString();
        params = arguments.value(QStringLiteral("params")).toObject();
    }
    if (experience == QLatin1String("camera"))
        return {params};
    QList<QJsonObject> cameras;
    if (experience == QLatin1String("cameras")) {
        for (const QJsonValue &camera : params.value(QStringLiteral("cameras")).toArray())
            cameras.append(camera.toObject());
    }
    return cameras;
}

} // namespace

QString untrustedCameraOrigin(Command command, const QJsonObject &arguments,
                              const QStringList &trustedOrigins) {
    for (const QJsonObject &camera : cameraObjects(command, arguments)) {
        for (const QJsonValue &source : camera.value(QStringLiteral("sources")).toArray()) {
            const QString text = source.toObject().value(QStringLiteral("url")).toString();
            if (checkUrl(text, trustedOrigins) != UrlVerdict::Untrusted)
                continue;
            const QString origin = originOf(QUrl(text, QUrl::StrictMode));
            return origin.size() <= kMaxOriginLength ? origin : QString();
        }
    }
    return {};
}

} // namespace glance
