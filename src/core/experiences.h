// The registry of fullscreen experiences and the policy each one declares (contracts, section 2).
#pragma once

#include <QJsonArray>
#include <QList>
#include <QString>
#include <QStringList>

namespace glance {

struct ExperienceInfo {
    QString id;
    QString contentType;
    QStringList params;
    QStringList requiredParams;
    QStringList presentations;
    bool needsKeyboard = false;
    // What happens to media while it is fullscreen: "optional_on" (it is paused and lets go of the
    // sound output, unless the request says `pause_media: false`) or "never".
    QString interruption;
    // "none" (no sound), "muted" (has sound, muted unless asked) or "on".
    QString audio;
    // "back": Back dismisses it when it was opened directly, otherwise minimizes it.
    QString dismissal;
    bool refusedWhileLocked = true;
};

class ExperienceRegistry {
public:
    // `webEngine`: this build can show the `dashboard` experience.
    explicit ExperienceRegistry(bool webEngine = false);
    const ExperienceInfo *find(const QString &id) const;
    const QList<ExperienceInfo> &all() const { return m_entries; }
    // Whether `id` is a known experience that this build leaves out.
    bool leftOut(const QString &id) const;
    // The `experiences` list of get_state.
    QJsonArray toJson() const;

private:
    QList<ExperienceInfo> m_entries;
    bool m_webEngine;
};

} // namespace glance
