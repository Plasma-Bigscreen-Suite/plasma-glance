#include "settings.h"

#include "urls.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QRegularExpression>

namespace glance {

namespace {

const QStringList kPositions{QStringLiteral("top_right"), QStringLiteral("top_left"),
                             QStringLiteral("bottom_right"), QStringLiteral("bottom_left"),
                             QStringLiteral("center")};
const QStringList kMotions{QStringLiteral("full"), QStringLiteral("reduced"), QStringLiteral("none")};

QStringList stringList(const QJsonValue &value, const QString &name, QStringList *warnings) {
    QStringList out;
    if (!value.isArray())
        warnings->append(name + QStringLiteral(": must be a list of strings"));
    // Not a list: toArray() is empty.
    for (const QJsonValue &entry : value.toArray()) {
        if (entry.isString())
            out.append(entry.toString());
        else
            warnings->append(name + QStringLiteral(": ignored an entry that is not a string"));
    }
    return out;
}

// Adds `entry` unless it is there already; past `limit` entries the rest are dropped, once with a
// warning.
void addLimited(QStringList *list, const QString &entry, int limit, const QString &name,
                QStringList *warnings) {
    if (list->contains(entry))
        return;
    if (list->size() < limit) {
        list->append(entry);
        return;
    }
    const QString warning = name + QStringLiteral(": at most %1 entries; the rest are ignored").arg(limit);
    if (!warnings->contains(warning))
        warnings->append(warning);
}

bool number(const QJsonValue &value, double low, double high) {
    return value.isDouble() && value.toDouble() >= low && value.toDouble() <= high;
}

// Sets one key from its JSON value. What is wrong goes to `warnings`, and a value that is wrong as a
// whole leaves the setting as it was (except `default_pause_media`, see there).
void setKey(Settings *settings, const QString &key, const QJsonValue &value, QStringList *warnings) {
    if (key == QLatin1String("trusted_origins")) {
        settings->trustedOrigins.clear();
        for (const QString &entry : stringList(value, key, warnings)) {
            const QString origin = normalizeOrigin(entry);
            if (origin.isEmpty())
                warnings->append(key + QStringLiteral(": ignored an entry that is not an origin"));
            else
                addLimited(&settings->trustedOrigins, origin, kMaxTrustedOrigins, key, warnings);
        }
    } else if (key == QLatin1String("overscan")) {
        if (number(value, 0.0, kMaxOverscan))
            settings->overscan = value.toDouble();
        else
            warnings->append(key + QStringLiteral(": must be a number from 0 to 0.15"));
    } else if (key == QLatin1String("motion")) {
        if (kMotions.contains(value.toString()))
            settings->motion = value.toString();
        else
            warnings->append(key + QStringLiteral(": must be full, reduced or none"));
    } else if (key == QLatin1String("cameras")) {
        settings->cameras.clear();
        for (const QString &entry : stringList(value, key, warnings)) {
            if (!isCameraEntity(entry))
                warnings->append(key + QStringLiteral(": ignored an entry that is not a camera entity"));
            else
                addLimited(&settings->cameras, entry, kMaxCameras, key, warnings);
        }
    } else if (key == QLatin1String("default_position")) {
        if (kPositions.contains(value.toString()))
            settings->defaultPosition = value.toString();
        else
            warnings->append(
                key + QStringLiteral(": must be top_right, top_left, bottom_right, bottom_left or center"));
    } else if (key == QLatin1String("default_duration")) {
        // A whole number of seconds; a boolean is never a number.
        if (number(value, 0, 3600) && value.toDouble() == static_cast<int>(value.toDouble()))
            settings->defaultDuration = static_cast<int>(value.toDouble());
        else
            warnings->append(key + QStringLiteral(": must be a whole number of seconds from 0 to 3600"));
    } else if (key == QLatin1String("default_pause_media")) {
        // Off for a value that is neither, unlike the default: a file that has the key keeps the
        // meaning it had when Off was the default.
        settings->defaultPauseMedia = value.toBool(false);
        if (!value.isBool())
            warnings->append(key + QStringLiteral(": must be true or false"));
    } else if (key == QLatin1String("text_scale")) {
        if (number(value, kMinTextScale, kMaxTextScale))
            settings->textScale = value.toDouble();
        else
            warnings->append(key + QStringLiteral(": must be a number from 0.8 to 1.5"));
    } else {
        warnings->append(QStringLiteral("settings: unknown key ignored"));
    }
}

} // namespace

Settings parseSettings(const QByteArray &json) {
    Settings settings;
    if (json.trimmed().isEmpty())
        return settings;
    const QJsonDocument document = QJsonDocument::fromJson(json);
    if (!document.isObject()) {
        settings.warnings.append(QStringLiteral("settings: not a JSON object; using the defaults"));
        return settings;
    }
    const QJsonObject object = document.object();
    for (auto it = object.constBegin(); it != object.constEnd(); ++it)
        setKey(&settings, it.key(), it.value(), &settings.warnings);
    return settings;
}

QJsonObject settingsToJson(const Settings &settings) {
    return {{QStringLiteral("trusted_origins"), QJsonArray::fromStringList(settings.trustedOrigins)},
            {QStringLiteral("overscan"), settings.overscan},
            {QStringLiteral("motion"), settings.motion},
            {QStringLiteral("cameras"), QJsonArray::fromStringList(settings.cameras)},
            {QStringLiteral("default_position"), settings.defaultPosition},
            {QStringLiteral("default_duration"), settings.defaultDuration},
            {QStringLiteral("default_pause_media"), settings.defaultPauseMedia},
            {QStringLiteral("text_scale"), settings.textScale}};
}

SettingsChange changeSettings(const Settings &current, const QJsonObject &changes) {
    SettingsChange change;
    change.settings = current;
    change.settings.warnings.clear();
    const QJsonObject known = settingsToJson(current);
    QStringList problems;
    for (auto it = changes.constBegin(); it != changes.constEnd(); ++it) {
        if (!known.contains(it.key())) {
            change.problem = QStringLiteral("%1: not a setting").arg(it.key());
            break;
        }
        setKey(&change.settings, it.key(), it.value(), &problems);
        if (!problems.isEmpty()) {
            change.problem = problems.first();
            break;
        }
    }
    if (!change.ok())
        change.settings = current;
    return change;
}

bool isCameraEntity(const QString &text) {
    static const QRegularExpression entity(QStringLiteral("^camera\\.[a-z0-9_]{1,255}$"));
    return entity.match(text).hasMatch();
}

int motionDuration(const QString &motion) {
    if (motion == QLatin1String("none"))
        return 0;
    return motion == QLatin1String("reduced") ? 120 : 240;
}

} // namespace glance
