// image://icon/<name>: a freedesktop icon from the current theme, for every view;
// image://icon/<name>@<rrggbb> draws it in that one colour. A name the theme
// does not have falls back to a generic icon, and without any icon theme to a drawn disc, so a
// missing icon never leaves a hole.
#pragma once

#include <QQuickImageProvider>

namespace glance {

inline constexpr auto kFallbackIcon = "dialog-information";

class IconImages : public QQuickImageProvider {
public:
    IconImages() : QQuickImageProvider(QQuickImageProvider::Pixmap) {}

    // Pixels for each unit of an icon's size, where the screen does not say it: a film player has the
    // display. 0: as the screen says.
    static void setRatio(double ratio);

    QPixmap requestPixmap(const QString &id, QSize *size, const QSize &requestedSize) override;
};

} // namespace glance
