// Settings read from ~/.config/plasma-glance/settings.json. Every setting has a default.
#pragma once

#include <QByteArray>
#include <QJsonObject>
#include <QString>
#include <QStringList>

namespace glance {

inline constexpr int kMaxTrustedOrigins = 32;
inline constexpr int kMaxCameras = 12;
inline constexpr double kMinTextScale = 0.8;
inline constexpr double kMaxTextScale = 1.5;
inline constexpr double kMaxOverscan = 0.15;

struct Settings {
    // Origins ("scheme://host:port") that content URLs may come from. Empty: no URL is accepted.
    QStringList trustedOrigins;
    // Margin kept free on every edge, as a fraction of the screen (0..0.15).
    double overscan = 0.05;
    // "full", "reduced" or "none".
    QString motion = QStringLiteral("full");
    // Camera entities offered by the tv-controls panel (at most 12).
    QStringList cameras;
    // What a `show` gets when the request leaves out `position`, `duration` or `pause_media`.
    QString defaultPosition = QStringLiteral("top_right");
    int defaultDuration = 30;
    // True only for a file without the key; see SettingsStore::save().
    bool defaultPauseMedia = true;
    // Factor on the text of every view (0.8..1.5).
    double textScale = 1.0;
    // What was wrong with the file; each entry fell back to its default
    // (`default_pause_media` to false).
    QStringList warnings;
};

Settings parseSettings(const QByteArray &json);

// Every setting under its key in settings.json; the warnings are left out.
QJsonObject settingsToJson(const Settings &settings);

// The result of changeSettings: the new settings, or what was wrong (then nothing changed).
struct SettingsChange {
    Settings settings;
    QString problem;
    bool ok() const { return problem.isEmpty(); }
};

// Applies `changes` (keys as in settings.json) with the checks the file loader makes. Unlike the
// loader it is strict: an unknown key, a wrong value or a list entry the loader would drop refuses
// the whole change.
SettingsChange changeSettings(const Settings &current, const QJsonObject &changes);

// Whether `text` is a camera entity (`camera.<object_id>`) as the loader accepts it.
bool isCameraEntity(const QString &text);

// Milliseconds an animation may take under a motion setting.
int motionDuration(const QString &motion);

} // namespace glance
