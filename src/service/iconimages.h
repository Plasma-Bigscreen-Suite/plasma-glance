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

    QPixmap requestPixmap(const QString &id, QSize *size, const QSize &requestedSize) override;
};

} // namespace glance
