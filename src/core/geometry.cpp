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

bool followsPicture(const ShowSpec &spec) {
    return spec.content.type == QLatin1String("camera") && spec.aspect == QLatin1String("auto");
}

QSize displaySize(const QSize &frame, const QRect &viewport, int rotation) {
    const QSize seen = viewport.isEmpty() ? frame : viewport.size();
    const int quarterTurns = ((rotation % 360 + 360) % 360) / 90;
    return quarterTurns % 2 ? seen.transposed() : seen;
}

int cameraTitleHeight(const QSize &screen, bool titled, Presentation presentation) {
    if (!titled || presentation == Presentation::Fullscreen)
        return 0;
    return round(kCameraTitleHeight * referenceScale(screen));
}

QSize pictureBox(int width, const QSize &picture, const QSize &room) {
    const bool known = !picture.isEmpty();
    const double ratio = known ? static_cast<double>(picture.height()) / picture.width() : 9.0 / 16.0;
    // The same area as the 16:9 card the request asked for, so a square or tall camera is not
    // smaller than a wide one.
    double w = std::sqrt(width * (width * 9.0 / 16.0) / ratio);
    if (known)
        w = qMin(w, picture.width() * kMaxPictureUpscale);
    w = qMin<double>(w, room.width());
    double h = w * ratio;
    if (h > room.height()) {
        h = room.height();
        w = h / ratio;
    }
    return QSize(qMax(1, round(w)), qMax(1, round(h)));
}

double referenceScale(const QSize &screen) {
    return screen.height() > 0 ? static_cast<double>(screen.height()) / kReferenceHeight : 1.0;
}

bool sidePanel(const Content &content) {
    return content.type == QLatin1String("tv-controls");
}

MenuLayout menuLayout(const QSize &screen, double overscan) {
    const double scale = referenceScale(screen);
    MenuLayout layout;
    layout.scale = scale;
    layout.padding = round(MenuMetrics::padding * scale);
    layout.headerHeight = round(MenuMetrics::headerHeight * scale);
    layout.footerHeight = round(MenuMetrics::footerHeight * scale);
    layout.spacing = round(MenuMetrics::spacing * scale);
    layout.tileWidth = round(MenuMetrics::tileWidth * scale);
    layout.tileHeight = round(MenuMetrics::tileHeight * scale);
    layout.gap = round(MenuMetrics::gap * scale);
    const int marginX = round(overscan * screen.width());
    const int marginY = round(overscan * screen.height());
    const int width =
        2 * layout.padding + layout.columns * layout.tileWidth + (layout.columns - 1) * layout.gap;
    layout.panel = QRect(marginX, marginY, qMin(width, qMax(1, screen.width() - 2 * marginX)),
                         qMax(1, screen.height() - 2 * marginY));
    const int room = layout.panel.height() - 2 * layout.padding - layout.headerHeight - layout.footerHeight -
                     2 * layout.spacing;
    layout.rowsFit = qMax(0, (room + layout.gap) / qMax(1, layout.tileHeight + layout.gap));
    return layout;
}

Placement place(const QSize &screen, const ShowSpec &spec, Presentation presentation, double overscan,
                int autoHeight, const QSize &picture) {
    if (sidePanel(spec.content)) {
        const QRect panel = menuLayout(screen, overscan).panel;
        return {Qt::TopEdge | Qt::LeftEdge, QMargins(panel.x(), panel.y(), 0, 0), panel.size()};
    }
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
    int height = 1;
    if (followsPicture(spec)) {
        const int title =
            cameraTitleHeight(screen, !spec.content.cameras.value(0).title.isEmpty(), presentation);
        const QSize box = pictureBox(width, picture, QSize(roomX, qMax(1, roomY - title)));
        width = box.width();
        height = box.height() + title;
    } else {
        height = ratio > 0 ? round(width * ratio) : round(autoHeight * scale);
        if (height > roomY) {
            height = roomY;
            if (ratio > 0)
                width = qMax(1, round(height / ratio));
        }
        height = qMax(1, height);
    }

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
