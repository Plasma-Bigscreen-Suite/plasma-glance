#include "iconimages.h"

#include <QIcon>
#include <QPainter>

namespace glance {

QPixmap IconImages::requestPixmap(const QString &id, QSize *size, const QSize &requestedSize) {
    // Before its layout an Image may ask for nothing at all.
    const int asked = qMax(requestedSize.width(), requestedSize.height());
    const int side = asked > 0 ? asked : 64;
    QIcon icon = QIcon::fromTheme(id);
    if (icon.isNull())
        icon = QIcon::fromTheme(QLatin1String(kFallbackIcon));
    QPixmap pixmap = icon.pixmap(side, side);
    if (pixmap.isNull()) {
        // No icon theme at all: a light disc, so the layout keeps its shape.
        pixmap = QPixmap(side, side);
        pixmap.fill(Qt::transparent);
        QPainter painter(&pixmap);
        painter.setRenderHint(QPainter::Antialiasing);
        painter.setPen(Qt::NoPen);
        painter.setBrush(QColor(255, 255, 255, 200));
        painter.drawEllipse(QRectF(side * 0.15, side * 0.15, side * 0.7, side * 0.7));
    }
    *size = pixmap.size();
    return pixmap;
}

} // namespace glance
