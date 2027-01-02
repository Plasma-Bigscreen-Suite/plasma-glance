// One card of each kind that is shown inside a film, as the presenter would place and fill it.
#pragma once

#include "cardspecs.h"
#include "filmwindow.h"
#include "overlaywindow.h"

#include <QQuickView>

#include <cmath>
#include <cstdlib>

namespace testing {

inline glance::ShowSpec plainSpec(const QString &type, const QString &title) {
    glance::ShowSpec spec;
    spec.content.type = type;
    spec.content.title = title;
    spec.aspect = QStringLiteral("auto");
    return spec;
}

inline QList<glance::ShowSpec> filmCards() {
    using namespace glance;
    ShowSpec note = plainSpec(QStringLiteral("notification"), QStringLiteral("Front door"));
    note.content.message = QStringLiteral("Somebody rang the bell a minute ago and is still waiting.");
    note.content.icon = QStringLiteral("dialog-information");
    ShowSpec faint = note;
    faint.opacity = 0.6;
    faint.position = QStringLiteral("bottom_left");
    ShowSpec sensor = plainSpec(QStringLiteral("sensor"), QStringLiteral("Climate"));
    sensor.content.items = {
        {QStringLiteral("Temperature"), QStringLiteral("21.5"), QString::fromUtf8("\u00b0C")},
        {QStringLiteral("Humidity"), QStringLiteral("48"), QStringLiteral("%")}};
    ShowSpec timer = plainSpec(QStringLiteral("timer"), QStringLiteral("Tea"));
    timer.aspect = QStringLiteral("16:9");
    timer.content.endsAt = 1'765'280'207;
    timer.content.timerDuration = 300;
    ShowSpec weather = plainSpec(QStringLiteral("weather"), QStringLiteral("Home"));
    weather.content.weather.condition = QStringLiteral("partlycloudy");
    weather.content.weather.temperature = 21.5;
    weather.content.weather.unit = QString::fromUtf8("\u00b0C");
    weather.width = 0.4;
    weather.aspect = QStringLiteral("16:9");
    for (int i = 0; i < 6; ++i)
        weather.content.weather.hours.append(
            {QStringLiteral("%1:00").arg(15 + i), QStringLiteral("rainy"), 21.0 - i});
    ShowSpec text = cardSpec(
        cardJson(QStringLiteral("text"), textItems({QStringLiteral("The film begins at eight."),
                                                    QStringLiteral("Dinner is in the oven until then.")})));
    ShowSpec values = cardSpec(cardJson(QStringLiteral("key_value"), readings(4)));
    return {note, faint, sensor, timer, weather, text, values};
}

// The provider of a card, with the clock standing still.
inline std::unique_ptr<glance::ContentProvider> filmProvider(const glance::ShowSpec &spec) {
    glance::ProviderContext context;
    context.clock = [] { return qint64(1'765'280'000'000); };
    return cardProvider(spec, context);
}

inline glance::Placement placementOf(const glance::ShowSpec &spec, glance::ContentProvider *provider,
                                     const QSize &screen) {
    provider->setScreen(screen, 0.05);
    return glance::place(screen, spec, glance::Presentation::Passive, 0.05, provider->autoHeight());
}

// The window of the desktop on a screen of another size than the test's.
class DesktopWindow : public glance::QuickOverlayWindow {
public:
    explicit DesktopWindow(const QSize &screen) : m_screen(screen) {}
    QSize screenSize() const override { return m_screen; }

private:
    QSize m_screen;
};

struct Difference {
    // The largest one of a channel, of 255, and how many pixels differ at all.
    int largest = 0;
    int pixels = 0;
};

inline Difference difference(const QImage &a, const QImage &b) {
    if (a.size() != b.size())
        return {256, a.width() * a.height()};
    const QImage left = a.convertToFormat(QImage::Format_RGBA8888_Premultiplied);
    const QImage right = b.convertToFormat(QImage::Format_RGBA8888_Premultiplied);
    Difference found;
    for (int y = 0; y < left.height(); ++y) {
        const uchar *l = left.constScanLine(y);
        const uchar *r = right.constScanLine(y);
        for (int x = 0; x < left.width(); ++x) {
            int most = 0;
            for (int channel = 0; channel < 4; ++channel)
                most = qMax(most, std::abs(l[4 * x + channel] - r[4 * x + channel]));
            found.largest = qMax(found.largest, most);
            found.pixels += most > 0;
        }
    }
    return found;
}

} // namespace testing
