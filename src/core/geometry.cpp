#include "geometry.h"

#include <cmath>

namespace glance {

namespace {

int round(double value) {
    return static_cast<int>(std::lround(value));
}

// Height over width of a fixed aspect; 0 for "auto".
double ratioOf(const QString &aspect) {
    if (aspect == QLatin1String("16:9"))
        return 9.0 / 16.0;
    if (aspect == QLatin1String("4:3"))
        return 3.0 / 4.0;
    if (aspect == QLatin1String("1:1"))
        return 1.0;
    return 0.0;
}

} // namespace

double referenceScale(const QSize &screen) {
    return screen.height() > 0 ? static_cast<double>(screen.height()) / kReferenceHeight : 1.0;
}

Placement place(const QSize &screen, const ShowSpec &spec, Presentation presentation, double overscan,
                int autoHeight) {
    if (presentation == Presentation::Fullscreen) {
        return {Qt::TopEdge | Qt::BottomEdge | Qt::LeftEdge | Qt::RightEdge, QMargins(), screen};
    }
    const double scale = referenceScale(screen);
    const int marginX = spec.margin < 0 ? round(overscan * screen.width()) : round(spec.margin * scale);
    const int marginY = spec.margin < 0 ? round(overscan * screen.height()) : round(spec.margin * scale);
    const int roomX = qMax(1, screen.width() - 2 * marginX);
    const int roomY = qMax(1, screen.height() - 2 * marginY);

    const double ratio = ratioOf(spec.aspect);
    int width = qBound(1, round(spec.width * screen.width()), roomX);
    int height = ratio > 0 ? round(width * ratio) : round(autoHeight * scale);
    if (height > roomY) {
        height = roomY;
        if (ratio > 0)
            width = qMax(1, round(height / ratio));
    }
    height = qMax(1, height);

    Placement placement;
    placement.size = QSize(width, height);
    const QString &position = spec.position;
    if (position == QLatin1String("center"))
        return placement;
    const bool top = position.startsWith(QLatin1String("top"));
    const bool left = position.endsWith(QLatin1String("left"));
    placement.anchors = (top ? Qt::TopEdge : Qt::BottomEdge) | (left ? Qt::LeftEdge : Qt::RightEdge);
    placement.margins =
        QMargins(left ? marginX : 0, top ? marginY : 0, left ? 0 : marginX, top ? 0 : marginY);
    return placement;
}

QRect rectOf(const QSize &screen, const Placement &placement) {
    const QSize &size = placement.size;
    const QMargins &m = placement.margins;
    int x = (screen.width() - size.width()) / 2;
    int y = (screen.height() - size.height()) / 2;
    if (placement.anchors.testFlag(Qt::LeftEdge))
        x = m.left();
    else if (placement.anchors.testFlag(Qt::RightEdge))
        x = screen.width() - m.right() - size.width();
    if (placement.anchors.testFlag(Qt::TopEdge))
        y = m.top();
    else if (placement.anchors.testFlag(Qt::BottomEdge))
        y = screen.height() - m.bottom() - size.height();
    return QRect(QPoint(x, y), size);
}

} // namespace glance
