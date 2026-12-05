// Settings read from ~/.config/plasma-glance/settings.json. Every setting has a default.
#pragma once

#include <QByteArray>
#include <QString>
#include <QStringList>

namespace glance {

struct Settings {
    // Origins ("scheme://host:port") that content URLs may come from. Empty: no URL is accepted.
    QStringList trustedOrigins;
    // Margin kept free on every edge, as a fraction of the screen (0..0.15).
    double overscan = 0.05;
    // "full", "reduced" or "none".
    QString motion = QStringLiteral("full");
    // Camera entities offered by the tv-controls panel (at most 12).
    QStringList cameras;
    // What was wrong with the file; each entry fell back to its default.
    QStringList warnings;
};

Settings parseSettings(const QByteArray &json);

// Milliseconds an animation may take under a motion setting.
int motionDuration(const QString &motion);

} // namespace glance
