#include "iconimages.h"

#include <QGuiApplication>
#include <QIcon>
#include <QPainter>

namespace glance {

namespace {

// Pictures of this kind are made on the GUI thread only.
double askedRatio = 0;

} // namespace

void IconImages::setRatio(double ratio) {
    askedRatio = ratio;
}

QPixmap IconImages::requestPixmap(const QString &id, QSize *size, const QSize &requestedSize) {
    // Before its layout an Image may ask for nothing at all.
    const int asked = qMax(requestedSize.width(), requestedSize.height());
    const int side = asked > 0 ? asked : 64;
    // name@rrggbb: the icon in one colour (monochrome symbols on a dark or a light tile).
    const qsizetype at = id.lastIndexOf(QLatin1Char('@'));
    const QString name = at >= 0 ? id.left(at) : id;
    const QColor tint = at >= 0 ? QColor(QLatin1Char('#') + id.mid(at + 1)) : QColor();
    QIcon icon = QIcon::fromTheme(name);
    if (icon.isNull())
        icon = QIcon::fromTheme(QLatin1String(kFallbackIcon));
    QPixmap pixmap = icon.pixmap(QSize(side, side), qMax(askedRatio, qApp->devicePixelRatio()));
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
    if (tint.isValid()) {
        QPainter painter(&pixmap);
        painter.setCompositionMode(QPainter::CompositionMode_SourceIn);
        painter.fillRect(pixmap.rect(), tint);
    }
    *size = pixmap.size();
    return pixmap;
}

} // namespace glance
