#include "weatherprovider.h"

#include "cards.h"

namespace glance {

WeatherProvider::WeatherProvider(const Content &content, QObject *parent)
    : ContentProvider(parent), m_content(content) {}

QUrl WeatherProvider::view() const {
    return viewUrl(QStringLiteral("WeatherView.qml"));
}

void WeatherProvider::start() {
    setStatus(QStringLiteral("ready"));
}

QString WeatherProvider::title() const {
    return m_content.title.isEmpty() ? QStringLiteral("Weather") : m_content.title;
}

QString WeatherProvider::icon() const {
    return weatherIcon(m_content.weather.condition);
}

QString WeatherProvider::condition() const {
    return weatherLabel(m_content.weather.condition);
}

QString WeatherProvider::temperature() const {
    return temperatureText(m_content.weather.temperature, m_content.weather.unit);
}

QVariantList WeatherProvider::hours() const {
    QVariantList hours;
    for (const WeatherHour &hour : m_content.weather.hours) {
        hours.append(QVariantMap{
            {QStringLiteral("time"), hour.time},
            {QStringLiteral("icon"), weatherIcon(hour.condition)},
            {QStringLiteral("condition"), weatherLabel(hour.condition)},
            {QStringLiteral("temperature"), temperatureText(hour.temperature, m_content.weather.unit)}});
    }
    return hours;
}

} // namespace glance
