// The quick menu, the timer and the weather card in the real overlay window (offscreen), at 1280x720
// and 1920x1080: the views load without errors, every tile is inside the panel and nothing is
// clipped, and each is drawn over a stand-in for the programme as the television would show it.
// The pictures go to $GLANCE_SHOTS_DIR when it is set, else to a temporary folder.
#include "bridgeclient.h"
#include "controlsbackend.h"
#include "fakebridge.h"
#include "fakeplayers.h"
#include "geometry.h"
#include "overlaywindow.h"
#include "providers/controlsprovider.h"
#include "providers/timerprovider.h"
#include "providers/weatherprovider.h"
#include "settingsstore.h"

#include <QDir>
#include <QFile>
#include <QIcon>
#include <QJsonArray>
#include <QLinearGradient>
#include <QPainter>
#include <QQuickItem>
#include <QQuickView>
#include <QTemporaryDir>
#include <QTest>

using namespace testing;
using namespace glance;

namespace {

QJsonObject bridgeSnapshot() {
    const QJsonObject player{
        {QStringLiteral("id"), QStringLiteral("mpris:test")},
        {QStringLiteral("app"), QStringLiteral("stremio")},
        {QStringLiteral("state"), QStringLiteral("playing")},
        {QStringLiteral("bus_name"), QStringLiteral("org.mpris.MediaPlayer2.test")},
        {QStringLiteral("capabilities"),
         QJsonArray{QStringLiteral("pause"), QStringLiteral("stop"), QStringLiteral("seek")}}};
    const QJsonObject audio{
        {QStringLiteral("available"), true},
        {QStringLiteral("volume"), 0.4},
        {QStringLiteral("muted"), false},
        {QStringLiteral("capabilities"),
         QJsonArray{QStringLiteral("set_volume"), QStringLiteral("mute"), QStringLiteral("unmute")}}};
    const QJsonArray apps{QJsonObject{{QStringLiteral("id"), QStringLiteral("stremio")},
                                      {QStringLiteral("name"), QStringLiteral("Stremio TV")},
                                      {QStringLiteral("installed"), true}},
                          QJsonObject{{QStringLiteral("id"), QStringLiteral("flimmer")},
                                      {QStringLiteral("name"), QStringLiteral("Flimmer")},
                                      {QStringLiteral("installed"), true}}};
    return {{QStringLiteral("active_app"), QStringLiteral("stremio")},
            {QStringLiteral("now_playing"),
             QJsonObject{{QStringLiteral("app"), QStringLiteral("stremio")},
                         {QStringLiteral("title"), QStringLiteral("Big Buck Bunny")},
                         {QStringLiteral("state"), QStringLiteral("playing")}}},
            {QStringLiteral("sessions"), QJsonArray{player}},
            {QStringLiteral("audio"), audio},
            {QStringLiteral("apps"), apps}};
}

// A stand-in for the programme: an evening sky with hills, so the panel's translucency shows.
QImage programme(const QSize &screen) {
    QImage image(screen, QImage::Format_ARGB32_Premultiplied);
    QPainter painter(&image);
    QLinearGradient sky(0, 0, 0, screen.height());
    sky.setColorAt(0, QColor(0x2b, 0x4c, 0x7e));
    sky.setColorAt(0.6, QColor(0xe0, 0x8a, 0x4f));
    sky.setColorAt(1, QColor(0x3a, 0x2a, 0x3f));
    painter.fillRect(image.rect(), sky);
    painter.setPen(Qt::NoPen);
    painter.setBrush(QColor(0x23, 0x3d, 0x2b));
    painter.drawEllipse(
        QRectF(-0.2 * screen.width(), 0.7 * screen.height(), 0.9 * screen.width(), 0.6 * screen.height()));
    painter.setBrush(QColor(0x1b, 0x30, 0x22));
    painter.drawEllipse(
        QRectF(0.4 * screen.width(), 0.65 * screen.height(), 0.9 * screen.width(), 0.7 * screen.height()));
    painter.setBrush(QColor(0xff, 0xe6, 0xa8));
    painter.drawEllipse(QPointF(0.75 * screen.width(), 0.35 * screen.height()), 0.05 * screen.height(),
                        0.05 * screen.height());
    return image;
}

// Every item below `item` that is shown lies inside `bounds` (scene coordinates).
void checkInside(QQuickItem *item, const QRectF &bounds, const QString &where) {
    for (QQuickItem *child : item->childItems()) {
        if (!child->isVisible() || child->width() <= 0 || child->height() <= 0)
            continue;
        const QRectF rect = child->mapRectToScene(QRectF(0, 0, child->width(), child->height()));
        QVERIFY2(bounds.adjusted(-0.5, -0.5, 0.5, 0.5).contains(rect),
                 qPrintable(QStringLiteral("%1: %2 %3,%4 %5x%6 outside")
                                .arg(where, QString::fromLatin1(child->metaObject()->className()))
                                .arg(rect.x())
                                .arg(rect.y())
                                .arg(rect.width())
                                .arg(rect.height())));
        checkInside(child, bounds, where);
    }
}

// Every Text under `item` that is shown fits its box or elides.
void checkText(QQuickItem *item, const QString &where) {
    for (QQuickItem *child : item->childItems()) {
        if (!child->isVisible())
            continue;
        if (child->inherits("QQuickText")) {
            const bool truncated = child->property("truncated").toBool();
            QVERIFY2(!truncated, qPrintable(where + QStringLiteral(": elided \"") +
                                            child->property("text").toString() + QLatin1Char('"')));
        }
        checkText(child, where);
    }
}

// The view the overlay's loader made for `provider`.
QQuickItem *viewOf(QQuickItem *item, QObject *provider) {
    for (QQuickItem *child : item->childItems()) {
        if (child->property("provider").value<QObject *>() == provider &&
            child->property("textScale").isValid())
            return child;
        if (QQuickItem *found = viewOf(child, provider))
            return found;
    }
    return nullptr;
}

} // namespace

class ScreenshotsTest : public QObject {
    Q_OBJECT

    QString m_shots;
    QTemporaryDir m_temp;

    // Shows `provider` as Glance would place it on `screen` and saves the screen as `name`.png.
    void shoot(const QString &name, const QSize &screen, ContentProvider *provider, const ShowSpec &spec,
               Presentation presentation) {
        const QRect rect = rectOf(screen, place(screen, spec, presentation, 0.05, 0));
        QuickOverlayWindow window;
        window.view()->resize(rect.size());
        provider->setScreen(screen, 0.05);
        provider->setPresentation(presentation);
        window.setContent(provider, spec, presentation, 0, 1.0);
        window.show();
        QVERIFY(QTest::qWaitForWindowExposed(window.view()));
        QTest::qWait(300);
        QVERIFY2(window.errors().isEmpty(), qPrintable(window.errors().join(QLatin1Char('\n'))));
        QQuickItem *view = viewOf(window.view()->rootObject(), provider);
        QVERIFY(view);
        checkInside(view, QRectF(QPointF(0, 0), rect.size()), name);
        checkText(view, name);
        const QImage surface = window.view()->grabWindow();
        QCOMPARE(surface.size(), rect.size());
        // Inside the overscan-safe margin.
        const QRect safe =
            QRect(QPoint(0, 0), screen)
                .marginsRemoved(QMargins(qRound(0.05 * screen.width()), qRound(0.05 * screen.height()),
                                         qRound(0.05 * screen.width()), qRound(0.05 * screen.height())));
        QVERIFY(presentation == Presentation::Fullscreen && !sidePanel(spec.content) ? true
                                                                                     : safe.contains(rect));
        QImage image = programme(screen);
        QPainter painter(&image);
        painter.drawImage(rect.topLeft(), surface);
        painter.end();
        QVERIFY(image.save(m_shots + QLatin1Char('/') + name + QStringLiteral(".png")));
        window.clearContent();
    }

private Q_SLOTS:
    void initTestCase() {
        m_shots = qEnvironmentVariable("GLANCE_SHOTS_DIR");
        if (m_shots.isEmpty())
            m_shots = m_temp.path();
        QDir().mkpath(m_shots);
        // The television's icon theme when it is installed (the offscreen platform has no theme of its
        // own); without one the views draw discs.
        QIcon::setThemeSearchPaths(QIcon::themeSearchPaths() << QStringLiteral("/usr/share/icons"));
        QIcon::setThemeName(QStringLiteral("breeze"));
    }

    void quickMenu_data() {
        QTest::addColumn<QSize>("screen");
        QTest::newRow("720p") << QSize(1280, 720);
        QTest::newRow("1080p") << QSize(1920, 1080);
    }

    void quickMenu() {
        QFETCH(QSize, screen);
        FakeBridge fake;
        fake.snapshot = bridgeSnapshot();
        QVERIFY(fake.start());
        FakeAmbient ambient;
        QVERIFY(ambient.start());
        QTemporaryDir dir;
        QFile file(dir.path() + QStringLiteral("/settings.json"));
        QVERIFY(file.open(QIODevice::WriteOnly));
        file.write(R"({"cameras": ["camera.front_door", "camera.back_yard"]})");
        file.close();
        SettingsStore settings(dir.path());
        BridgeClient bridge(QDBusConnection::sessionBus(), 1500);
        ControlsBackend backend(QDBusConnection::sessionBus(), &bridge, &settings, 1500);
        QTRY_VERIFY(backend.input().bridgeControl);
        ProviderContext context;
        context.controls = &backend;
        context.execute = [](const QJsonObject &) {};
        ControlsProvider menu(context);
        menu.start();
        QTRY_COMPARE(menu.nowPlaying(), QStringLiteral("Stremio TV: Big Buck Bunny (playing)"));
        QTRY_VERIFY(backend.input().ambientPresent);
        ShowSpec spec;
        spec.content.type = spec.content.experience = QStringLiteral("tv-controls");
        spec.position = QStringLiteral("center");
        const QString size = QString::number(screen.height()) + QLatin1Char('p');
        shoot(QStringLiteral("quick-menu-%1").arg(size), screen, &menu, spec, Presentation::Fullscreen);
        // The Volume level, on Louder.
        QVERIFY(menu.handleKey(Qt::Key_Down));
        QVERIFY(menu.handleKey(Qt::Key_Right));
        QVERIFY(menu.handleKey(Qt::Key_Return));
        QVERIFY(menu.handleKey(Qt::Key_Right));
        QCOMPARE(menu.title(), QStringLiteral("Volume"));
        shoot(QStringLiteral("quick-menu-volume-%1").arg(size), screen, &menu, spec,
              Presentation::Fullscreen);
        menu.stop();
    }

    void cards_data() { quickMenu_data(); }

    void cards() {
        QFETCH(QSize, screen);
        const QString size = QString::number(screen.height()) + QLatin1Char('p');
        qint64 now = 1'765'280'000'000;
        ProviderContext context;
        context.clock = [&now] { return now; };

        ShowSpec spec;
        spec.position = QStringLiteral("center");
        spec.width = 0.5;
        spec.content.type = spec.content.experience = QStringLiteral("timer");
        spec.content.title = QStringLiteral("Tea");
        spec.content.endsAt = 1'765'280'207;
        spec.content.timerDuration = 300;
        TimerProvider timer(spec.content, context);
        timer.start();
        QCOMPARE(timer.text(), QStringLiteral("03:27"));
        shoot(QStringLiteral("timer-%1").arg(size), screen, &timer, spec, Presentation::Interactive);
        timer.stop();

        spec.content = Content();
        spec.content.type = spec.content.experience = QStringLiteral("weather");
        spec.content.title = QStringLiteral("Home");
        spec.content.weather.condition = QStringLiteral("partlycloudy");
        spec.content.weather.temperature = 21.5;
        spec.content.weather.unit = QStringLiteral("°C");
        const QStringList conditions{QStringLiteral("partlycloudy"),    QStringLiteral("cloudy"),
                                     QStringLiteral("rainy"),           QStringLiteral("pouring"),
                                     QStringLiteral("lightning-rainy"), QStringLiteral("cloudy"),
                                     QStringLiteral("clear-night"),     QStringLiteral("clear-night")};
        for (int i = 0; i < 8; ++i)
            spec.content.weather.hours.append(
                {QStringLiteral("%1:00").arg(15 + i), conditions.at(i), 21.0 - i});
        WeatherProvider weather(spec.content);
        weather.start();
        shoot(QStringLiteral("weather-%1").arg(size), screen, &weather, spec, Presentation::Interactive);
    }
};

QTEST_MAIN(ScreenshotsTest)
#include "tst_screenshots.moc"
