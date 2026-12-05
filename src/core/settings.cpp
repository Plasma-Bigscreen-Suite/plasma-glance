#include "settings.h"

#include "urls.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>

namespace glance {

namespace {

constexpr int kMaxCameras = 12;
constexpr int kMaxOrigins = 32;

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
    static const QRegularExpression entity(QStringLiteral("^camera\\.[a-z0-9_]{1,128}$"));
    for (auto it = object.constBegin(); it != object.constEnd(); ++it) {
        const QString key = it.key();
        const QJsonValue value = it.value();
        if (key == QLatin1String("trusted_origins")) {
            for (const QString &entry : stringList(value, key, &settings.warnings)) {
                const QString origin = normalizeOrigin(entry);
                if (origin.isEmpty())
                    settings.warnings.append(key +
                                             QStringLiteral(": ignored an entry that is not an origin"));
                else if (settings.trustedOrigins.size() < kMaxOrigins &&
                         !settings.trustedOrigins.contains(origin))
                    settings.trustedOrigins.append(origin);
            }
        } else if (key == QLatin1String("overscan")) {
            if (value.isDouble() && value.toDouble() >= 0.0 && value.toDouble() <= 0.15)
                settings.overscan = value.toDouble();
            else
                settings.warnings.append(key + QStringLiteral(": must be a number from 0 to 0.15"));
        } else if (key == QLatin1String("motion")) {
            const QString motion = value.toString();
            if (motion == QLatin1String("full") || motion == QLatin1String("reduced") ||
                motion == QLatin1String("none"))
                settings.motion = motion;
            else
                settings.warnings.append(key + QStringLiteral(": must be full, reduced or none"));
        } else if (key == QLatin1String("cameras")) {
            for (const QString &entry : stringList(value, key, &settings.warnings)) {
                if (!entity.match(entry).hasMatch())
                    settings.warnings.append(
                        key + QStringLiteral(": ignored an entry that is not a camera entity"));
                else if (settings.cameras.size() < kMaxCameras && !settings.cameras.contains(entry))
                    settings.cameras.append(entry);
            }
        } else {
            settings.warnings.append(QStringLiteral("settings: unknown key ignored"));
        }
    }
    return settings;
}

int motionDuration(const QString &motion) {
    if (motion == QLatin1String("none"))
        return 0;
    return motion == QLatin1String("reduced") ? 120 : 240;
}

} // namespace glance
