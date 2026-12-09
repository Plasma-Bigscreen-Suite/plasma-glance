// The `weather` experience: the current conditions large, the next hours in a row.
#pragma once

#include "../provider.h"

#include <QVariantList>

namespace glance {

class WeatherProvider : public ContentProvider {
    Q_OBJECT
    // The title, or "Weather".
    Q_PROPERTY(QString title READ title CONSTANT)
    Q_PROPERTY(QString icon READ icon CONSTANT)
    Q_PROPERTY(QString condition READ condition CONSTANT)
    Q_PROPERTY(QString temperature READ temperature CONSTANT)
    // {time, icon, condition, temperature} per hour, as text.
    Q_PROPERTY(QVariantList hours READ hours CONSTANT)

public:
    explicit WeatherProvider(const Content &content, QObject *parent = nullptr);

    QUrl view() const override;
    void start() override;
    void stop() override {}

    QString title() const;
    QString icon() const;
    QString condition() const;
    QString temperature() const;
    QVariantList hours() const;

private:
    Content m_content;
};

} // namespace glance
