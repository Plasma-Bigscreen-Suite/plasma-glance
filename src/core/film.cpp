#include "film.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>

#include <cmath>

namespace glance {

namespace {

// Larger than any display; positions in the interface end here too.
constexpr int kMaxSide = 8192;

int round(double value) {
    return static_cast<int>(std::lround(value));
}

QSize pixelsOf(const QSize &size, double scale) {
    return QSize(round(size.width() * scale), round(size.height() * scale));
}

} // namespace

QSize FilmInfo::screen() const {
    return QSize(round(safe.width() / scale), round(safe.height() / scale));
}

FilmInfo parseFilmInfo(const QString &json) {
    const QJsonObject object = QJsonDocument::fromJson(json.toUtf8()).object();
    const QJsonObject limits = object.value(QStringLiteral("limits")).toObject();
    const QRect whole(0, 0, object.value(QStringLiteral("width")).toInt(),
                      object.value(QStringLiteral("height")).toInt());
    FilmInfo info;
    info.scale = object.value(QStringLiteral("scale")).toDouble();
    info.updateHz = object.value(QStringLiteral("max_update_hz")).toDouble();
    info.motion = object.value(QStringLiteral("motion")).toString();
    info.pixels = limits.value(QStringLiteral("pixels")).toInt();
    const bool usable =
        whole.width() <= kMaxSide && whole.height() <= kMaxSide && info.scale >= 0.5 && info.scale <= 8 &&
        info.updateHz >= 1 && info.pixels > 0 && limits.value(QStringLiteral("overlays")).toInt() > 0 &&
        object.value(QStringLiteral("format")) == QLatin1String("rgba8888-premultiplied-srgb");
    if (!usable)
        return {};
    const QJsonArray safe = object.value(QStringLiteral("safe")).toArray();
    info.safe = safe.isEmpty() ? whole
                               : whole.intersected(QRect(safe.at(0).toInt(), safe.at(1).toInt(),
                                                         safe.at(2).toInt(), safe.at(3).toInt()));
    return info;
}

bool shownInFilm(const Content &content) {
    static const QStringList still{QStringLiteral("notification"), QStringLiteral("sensor"),
                                   QStringLiteral("image"),        QStringLiteral("timer"),
                                   QStringLiteral("weather"),      QStringLiteral("card")};
    return still.contains(content.type);
}

QSize fitFilm(const QSize &size, const FilmInfo &info) {
    const QSize pixels = pixelsOf(size, info.scale);
    const double area = static_cast<double>(pixels.width()) * pixels.height();
    if (area <= info.pixels)
        return size;
    const double factor = std::sqrt(info.pixels / area);
    // One less: a side that is rounded up again in pixels must not be too long.
    return QSize(qMax(1, static_cast<int>(size.width() * factor) - 1),
                 qMax(1, static_cast<int>(size.height() * factor) - 1));
}

QRect filmRect(const Placement &placement, const FilmInfo &info) {
    Placement fitted = placement;
    fitted.size = fitFilm(placement.size, info);
    const QRect logical = rectOf(info.screen(), fitted);
    const QSize size = pixelsOf(logical.size(), info.scale).boundedTo(info.safe.size());
    // The logical size is rounded, so the last pixel can be one too far.
    const int x = qBound(0, round(logical.x() * info.scale), info.safe.width() - size.width());
    const int y = qBound(0, round(logical.y() * info.scale), info.safe.height() - size.height());
    return QRect(info.safe.topLeft() + QPoint(x, y), size);
}

int filmMotion(int motionMs, const FilmInfo &info) {
    if (info.motion == QLatin1String("none"))
        return 0;
    return info.motion == QLatin1String("reduced") ? qMin(motionMs, 120) : motionMs;
}

} // namespace glance
