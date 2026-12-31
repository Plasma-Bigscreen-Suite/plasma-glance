#include "cards.h"

#include <QHash>

#include <algorithm>
#include <cmath>

namespace glance {

QString clockText(qint64 seconds) {
    seconds = std::max<qint64>(0, seconds);
    const qint64 hours = seconds / 3600;
    const QString minutesAndSeconds = QStringLiteral("%1:%2")
                                          .arg((seconds % 3600) / 60, 2, 10, QLatin1Char('0'))
                                          .arg(seconds % 60, 2, 10, QLatin1Char('0'));
    return hours > 0 ? QStringLiteral("%1:").arg(hours) + minutesAndSeconds : minutesAndSeconds;
}

TimerFace timerFace(double endsAt, int duration, qint64 nowMs) {
    const qint64 remaining = std::llround(endsAt * 1000) - nowMs;
    if (remaining <= 0)
        return {QStringLiteral("Done"), 1.0, true, -1};
    const qint64 seconds = (remaining + 999) / 1000;
    const double total = std::max(1, duration) * 1000.0;
    const double progress = std::clamp(1.0 - remaining / total, 0.0, 1.0);
    return {clockText(seconds), progress, false, remaining - (seconds - 1) * 1000};
}

namespace {

struct Condition {
    const char *icon;
    const char *label;
};

// Home Assistant's weather condition ids (homeassistant.components.weather).
const QHash<QString, Condition> &conditions() {
    static const QHash<QString, Condition> table{
        {QStringLiteral("clear-night"), {"weather-clear-night", "Clear"}},
        {QStringLiteral("cloudy"), {"weather-overcast", "Cloudy"}},
        {QStringLiteral("fog"), {"weather-fog", "Fog"}},
        {QStringLiteral("hail"), {"weather-hail", "Hail"}},
        {QStringLiteral("lightning"), {"weather-storm", "Thunderstorm"}},
        {QStringLiteral("lightning-rainy"), {"weather-showers-scattered-storm", "Thunderstorm and rain"}},
        {QStringLiteral("partlycloudy"), {"weather-few-clouds", "Partly cloudy"}},
        {QStringLiteral("pouring"), {"weather-showers", "Pouring rain"}},
        {QStringLiteral("rainy"), {"weather-showers-scattered", "Rain"}},
        {QStringLiteral("snowy"), {"weather-snow", "Snow"}},
        {QStringLiteral("snowy-rainy"), {"weather-snow-rain", "Sleet"}},
        {QStringLiteral("sunny"), {"weather-clear", "Sunny"}},
        {QStringLiteral("windy"), {"weather-clear-wind", "Windy"}},
        {QStringLiteral("windy-variant"), {"weather-few-clouds-wind", "Windy and cloudy"}},
        {QStringLiteral("exceptional"), {"weather-severe-alert", "Severe weather"}},
    };
    return table;
}

} // namespace

QString weatherIcon(const QString &condition) {
    const auto found = conditions().constFind(condition);
    return QLatin1String(found == conditions().constEnd() ? kUnknownWeatherIcon : found->icon);
}

QString weatherLabel(const QString &condition) {
    const auto found = conditions().constFind(condition);
    if (found != conditions().constEnd())
        return QLatin1String(found->label);
    QString text = condition;
    text.replace(QLatin1Char('-'), QLatin1Char(' '));
    if (!text.isEmpty())
        text[0] = text.at(0).toUpper();
    return text;
}

QString temperatureText(double value, const QString &unit) {
    // + 0.0 turns -0 into 0.
    QString number = QString::number(std::round(value * 10) / 10 + 0.0, 'f', 1);
    if (number.endsWith(QLatin1String(".0")))
        number.chop(2);
    return unit.startsWith(QChar(0x00B0)) ? number + unit : number + QLatin1Char(' ') + unit;
}

VideoKey videoKey(int key) {
    switch (key) {
    case Qt::Key_Return:
    case Qt::Key_Enter:
    case Qt::Key_Select:
    case Qt::Key_MediaTogglePlayPause:
    case Qt::Key_MediaPlay:
    case Qt::Key_MediaPause:
        return VideoKey::TogglePause;
    case Qt::Key_Left:
        return VideoKey::SeekBack;
    case Qt::Key_Right:
        return VideoKey::SeekForward;
    default:
        return VideoKey::None;
    }
}

qint64 seekTarget(qint64 positionMs, qint64 durationMs, qint64 deltaMs) {
    const qint64 target = std::max<qint64>(0, positionMs + deltaMs);
    return durationMs > 0 ? std::min(target, durationMs) : target;
}

} // namespace glance
