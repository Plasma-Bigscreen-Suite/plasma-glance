// The quick menu, the timer and the weather card, camera cards and the cards Home Assistant composes,
// in the real overlay window (offscreen), at 1280x720 and 1920x1080, the last ones also at 3840x2160:
// the views load without errors, every tile is inside the
// panel and nothing is clipped, a camera's whole picture is shown, and each is drawn over a
// stand-in for the programme as the television would show it.
// The pictures go to $GLANCE_SHOTS_DIR when it is set, else to a temporary folder.
#include "bridgeclient.h"
#include "cardspecs.h"
#include "controlsbackend.h"
#include "fakebridge.h"
#include "fakemedia.h"
#include "fakeplayers.h"
#include "geometry.h"
#include "overlaywindow.h"
#include "providers/cameraprovider.h"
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
#include <QQmlEngine>
#include <QQuickItem>
#include <QQuickView>
#include <QTemporaryDir>
#include <QTest>
#include <QVideoFrame>
#include <QVideoSink>

#include <functional>
#include <numeric>

using namespace testing;
using namespace glance;

namespace {

QJsonObject bridgeSnapshot() {
    const QJsonObject player{
        {QStringLiteral("id"), QStringLiteral("mpris:test")},
        {QStringLiteral("app"), QStringLiteral("videos")},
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
    const QJsonArray apps{QJsonObject{{QStringLiteral("id"), QStringLiteral("videos")},
                                      {QStringLiteral("name"), QStringLiteral("Videos")},
                                      {QStringLiteral("installed"), true}},
                          QJsonObject{{QStringLiteral("id"), QStringLiteral("music")},
                                      {QStringLiteral("name"), QStringLiteral("Music")},
                                      {QStringLiteral("installed"), true}}};
    return {{QStringLiteral("active_app"), QStringLiteral("videos")},
            {QStringLiteral("now_playing"),
             QJsonObject{{QStringLiteral("app"), QStringLiteral("videos")},
                         {QStringLiteral("title"), QStringLiteral("Nosferatu (1922)")},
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

// A generated test picture (no camera image): a coloured field with a grid, a circle in the middle
// and a bright frame along every edge, so a cropped or stretched picture shows at once.
QImage testPicture(const QSize &size, const QString &label) {
    QImage image(size, QImage::Format_RGB32);
    QPainter painter(&image);
    painter.setRenderHint(QPainter::Antialiasing);
    QLinearGradient field(0, 0, size.width(), size.height());
    field.setColorAt(0, QColor(0x1d, 0x5c, 0x63));
    field.setColorAt(1, QColor(0x2e, 0x3a, 0x6e));
    painter.fillRect(image.rect(), field);
    painter.setPen(QPen(QColor(255, 255, 255, 60), qMax(1, size.width() / 400)));
    const int step = qMin(size.width(), size.height()) / 8;
    for (int x = step; x < size.width(); x += step)
        painter.drawLine(x, 0, x, size.height());
    for (int y = step; y < size.height(); y += step)
        painter.drawLine(0, y, size.width(), y);
    const double radius = 0.3 * qMin(size.width(), size.height());
    painter.setPen(QPen(QColor(0xf6, 0xc1, 0x77), qMax(2, size.width() / 120)));
    painter.setBrush(Qt::NoBrush);
    painter.drawEllipse(QPointF(size.width() / 2.0, size.height() / 2.0), radius, radius);
    const int edge = qMax(4, size.width() / 60);
    painter.setPen(QPen(QColor(0xff, 0x4f, 0x8b), edge));
    painter.drawRect(QRectF(edge / 2.0, edge / 2.0, size.width() - edge, size.height() - edge));
    QFont font = painter.font();
    font.setPixelSize(qMax(12, size.height() / 12));
    font.setBold(true);
    painter.setFont(font);
    painter.setPen(Qt::white);
    painter.drawText(image.rect(), Qt::AlignCenter, label);
    return image;
}

// The first item below `item` of class `className`.
QQuickItem *findItem(QQuickItem *item, const char *className) {
    for (QQuickItem *child : item->childItems()) {
        if (child->inherits(className))
            return child;
        if (QQuickItem *found = findItem(child, className))
            return found;
    }
    return nullptr;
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

// Where a Text really draws, which can be more than its box (scene coordinates).
QRectF drawn(QQuickItem *text) {
    const double height = text->property("contentHeight").toDouble();
    const bool centred = text->property("verticalAlignment").toInt() == Qt::AlignVCenter;
    return text->mapRectToScene(
        QRectF(0, centred ? (text->height() - height) / 2 : 0, text->width(), height));
}

// What a card is made of: its texts, and its rows and buttons, which hold the other texts.
struct Part {
    QRectF rect;
    bool box = false;
    QString name;
};

void collectParts(QQuickItem *item, QList<Part> *parts) {
    for (QQuickItem *child : item->childItems()) {
        if (!child->isVisible() || child->width() <= 0 || child->height() <= 0)
            continue;
        if (child->inherits("QQuickText")) {
            if (!child->property("text").toString().isEmpty())
                parts->append({drawn(child), false, child->property("text").toString().left(20)});
        } else if (child->inherits("QQuickRectangle")) {
            const QRectF rect = child->mapRectToScene(QRectF(0, 0, child->width(), child->height()));
            parts->append({rect, true, QStringLiteral("box at %1,%2").arg(rect.x()).arg(rect.y())});
            // Its own texts are inside it, but for a pixel or so of a font higher than its line.
            QList<Part> inside;
            collectParts(child, &inside);
            for (const Part &part : std::as_const(inside))
                QVERIFY2(rect.adjusted(-0.5, -2, 0.5, 2).contains(part.rect),
                         qPrintable(QStringLiteral("\"%1\" is drawn outside its box").arg(part.name)));
        } else {
            collectParts(child, parts);
        }
    }
}

// Nothing on a card touches what is above, below or, for a button, beside it.
void checkApart(QQuickItem *view, const QString &where) {
    constexpr double gap = 2;
    QList<Part> parts;
    collectParts(view, &parts);
    if (QTest::currentTestFailed())
        return;
    for (qsizetype i = 0; i < parts.size(); ++i) {
        for (qsizetype j = i + 1; j < parts.size(); ++j) {
            const Part &a = parts.at(i);
            const Part &b = parts.at(j);
            // A label may reach as far as the value beside it.
            const double beside = a.box && b.box ? gap : -0.5;
            QVERIFY2(!a.rect.adjusted(-beside, -gap, beside, gap).intersects(b.rect),
                     qPrintable(QStringLiteral("%1: \"%2\" (to y %3) touches \"%4\" (from y %5)")
                                    .arg(where, a.name)
                                    .arg(a.rect.bottom())
                                    .arg(b.name)
                                    .arg(b.rect.top())));
        }
    }
}

// The sentence of a card that is not ready is clear of the title above it and the buttons below.
void checkSentence(QQuickItem *view) {
    // The view is in a loader; ErrorState is beside that.
    QQuickItem *sentence = nullptr;
    const QList<QQuickItem *> beside = view->parentItem()->parentItem()->childItems();
    for (QQuickItem *item : beside) {
        if (QByteArray(item->metaObject()->className()).startsWith("ErrorState"))
            sentence = findItem(item, "QQuickText");
    }
    QVERIFY(sentence && sentence->isVisible());
    const QRectF rect = drawn(sentence);
    QVERIFY(view->mapRectToScene(QRectF(0, 0, view->width(), view->height())).contains(rect));
    QVERIFY(sentence->property("contentWidth").toDouble() <= sentence->width() + 0.5);
    QQuickItem *title = findItem(view, "QQuickText");
    QVERIFY(title->mapRectToScene(QRectF(0, 0, title->width(), title->height())).bottom() <= rect.top());
    const auto *buttons = view->findChild<QQuickItem *>(QStringLiteral("actions"));
    QVERIFY(buttons && buttons->isVisible());
    QVERIFY(buttons->mapToScene(QPointF(0, 0)).y() >= rect.bottom());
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
    // `check` looks at the view before the window closes. `video`: the picture a VideoOutput shows.
    // The offscreen software renderer draws no video, so the picture is painted where the view's
    // own VideoOutput says it shows it (its contentRect): the geometry is the view's, not the test's.
    void shoot(const QString &name, const QSize &screen, ContentProvider *provider, const ShowSpec &spec,
               Presentation presentation, const std::function<void(QQuickItem *view)> &check = {},
               const QImage &video = QImage(), bool mayElide = false) {
        const QRect rect = rectOf(
            screen, place(screen, spec, presentation, 0.05, provider->autoHeight(), provider->pictureSize()));
        QuickOverlayWindow window;
        QStringList warnings;
        connect(window.view()->engine(), &QQmlEngine::warnings, &window,
                [&warnings](const QList<QQmlError> &errors) {
                    for (const QQmlError &error : errors)
                        warnings.append(error.toString());
                });
        window.view()->resize(rect.size());
        provider->setScreen(screen, 0.05);
        provider->setPresentation(presentation);
        window.setContent(provider, spec, presentation, 0, 1.0);
        // The offscreen platform has a small screen of its own; ErrorState and the corners follow it.
        if (spec.content.type == QLatin1String("card"))
            window.model()->set(spec, presentation, 0, referenceScale(screen), 1.0);
        window.show();
        QVERIFY(QTest::qWaitForWindowExposed(window.view()));
        QTest::qWait(300);
        QVERIFY2(window.errors().isEmpty(), qPrintable(window.errors().join(QLatin1Char('\n'))));
        QVERIFY2(warnings.isEmpty(), qPrintable(warnings.join(QLatin1Char('\n'))));
        QQuickItem *view = viewOf(window.view()->rootObject(), provider);
        QVERIFY(view);
        checkInside(view, QRectF(QPointF(0, 0), rect.size()), name);
        if (spec.content.type == QLatin1String("card"))
            checkApart(view, name);
        if (QTest::currentTestFailed())
            return;
        if (!mayElide)
            checkText(view, name);
        if (check)
            check(view);
        QImage surface = window.view()->grabWindow();
        if (!video.isNull()) {
            QQuickItem *output = findItem(view, "QQuickVideoOutput");
            QVERIFY(output);
            const QRectF where = output->mapRectToScene(output->property("contentRect").toRectF());
            QPainter onSurface(&surface);
            onSurface.setRenderHint(QPainter::SmoothPixmapTransform);
            onSurface.drawImage(where, video);
        }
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

    void screens() {
        QTest::addColumn<QSize>("screen");
        QTest::newRow("720p") << QSize(1280, 720);
        QTest::newRow("1080p") << QSize(1920, 1080);
        QTest::newRow("2160p") << QSize(3840, 2160);
    }

    // `content` as a card in the corner, in the middle and on the whole screen: card-<name>...png.
    void shootCard(const QString &name, const QSize &screen, const QJsonObject &content,
                   const std::function<void(QQuickItem *view)> &check = {}, bool mayElide = false,
                   int presses = 0, const std::function<void(ShowSpec *spec)> &change = {}) {
        const QString size = QString::number(screen.height()) + QLatin1Char('p');
        for (const Presentation presentation :
             {Presentation::Passive, Presentation::Interactive, Presentation::Fullscreen}) {
            ShowSpec spec = cardSpec(content, presentation);
            if (presentation == Presentation::Interactive) {
                spec.position = QStringLiteral("center");
                spec.width = 0.5;
            }
            if (change)
                change(&spec);
            const auto provider = cardProvider(spec);
            for (int i = 0; i < presses; ++i)
                provider->handleKey(Qt::Key_Down);
            shoot(QStringLiteral("card-%1-%2-%3").arg(name, presentationName(presentation), size), screen,
                  provider.get(), spec, presentation, check, QImage(), mayElide);
            if (QTest::currentTestFailed())
                return;
        }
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
        QTRY_COMPARE(menu.nowPlaying(), QStringLiteral("Videos: Nosferatu (1922) (playing)"));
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

    // A square and a 16:9 camera: the card has the picture's shape, the whole picture is shown
    // without bars or cropping, and the name is in its own strip below it. Fullscreen: the whole
    // picture between bars.
    void cameras_data() { quickMenu_data(); }

    void cameras() {
        QFETCH(QSize, screen);
        const QString size = QString::number(screen.height()) + QLatin1Char('p');
        struct Shape {
            QString name;
            QSize picture;
        };
        for (const Shape &shape : {Shape{QStringLiteral("square"), QSize(1024, 1024)},
                                   Shape{QStringLiteral("wide"), QSize(1280, 720)}}) {
            QPointer<FakeMediaBackend> backend;
            QTemporaryDir dir;
            SettingsStore settings(dir.path());
            ProviderContext context;
            context.settings = &settings;
            context.media = [&backend](QObject *parent) -> MediaBackend * {
                backend = new FakeMediaBackend(parent);
                return backend;
            };
            ShowSpec spec;
            spec.content.type = QStringLiteral("camera");
            spec.aspect = QStringLiteral("auto");
            const Camera camera{
                QStringLiteral("camera.front_door"),
                QStringLiteral("Front door"),
                {{QStringLiteral("hls"), QUrl(QStringLiteral("http://127.0.0.1:1/stream.m3u8"))}},
                5};
            spec.content.cameras = {camera};
            for (const Presentation presentation : {Presentation::Passive, Presentation::Fullscreen}) {
                CameraProvider provider(camera, false, context, nullptr, followsPicture(spec));
                provider.setScreen(screen, 0.05);
                provider.setPresentation(presentation);
                provider.start();
                QVERIFY(backend);
                const QImage picture = testPicture(
                    shape.picture,
                    QStringLiteral("%1:%2 test picture")
                        .arg(shape.picture.width() / std::gcd(shape.picture.width(), shape.picture.height()))
                        .arg(shape.picture.height() /
                             std::gcd(shape.picture.width(), shape.picture.height())));
                backend->sink->setVideoFrame(QVideoFrame(picture));
                Q_EMIT backend->firstFrame();
                QCOMPARE(provider.pictureSize(), shape.picture);
                const bool full = presentation == Presentation::Fullscreen;
                const QString name =
                    QStringLiteral("camera-%1%2-%3")
                        .arg(shape.name, full ? QStringLiteral("-fullscreen") : QString(), size);
                shoot(
                    name, screen, &provider, spec, presentation,
                    [&](QQuickItem *view) {
                        QQuickItem *output = findItem(view, "QQuickVideoOutput");
                        QVERIFY(output);
                        const QRectF content = output->property("contentRect").toRectF();
                        const double want =
                            static_cast<double>(shape.picture.width()) / shape.picture.height();
                        // Never stretched.
                        QVERIFY2(qAbs(content.width() / content.height() - want) / want < 0.01,
                                 qPrintable(QStringLiteral("%1 %2x%3")
                                                .arg(name)
                                                .arg(content.width())
                                                .arg(content.height())));
                        // Never cropped.
                        QVERIFY(QRectF(0, 0, output->width(), output->height())
                                    .adjusted(-0.5, -0.5, 0.5, 0.5)
                                    .contains(content));
                        if (full) {
                            QCOMPARE(output->height(), view->height());
                            return;
                        }
                        // The card is the picture: no bars, and the name below, not over it.
                        QVERIFY2(qAbs(content.width() - output->width()) <= 1 &&
                                     qAbs(content.height() - output->height()) <= 1,
                                 qPrintable(name));
                        QCOMPARE(qRound(view->height() - output->height()), provider.titleHeight());
                    },
                    picture);
                provider.stop();
            }
        }
    }

    void cardText_data() { screens(); }

    void cardText() {
        QFETCH(QSize, screen);
        const QString plot = QStringLiteral(
            "In 1838 the estate agent Thomas Hutter travels to the Carpathians to sell a house to Count "
            "Orlok, who never appears by day. When the count sees a picture of Hutter's wife he signs at "
            "once, and sets out by ship with coffins full of earth. The plague follows him into the town, "
            "and only Ellen, who has read the book her husband brought home, knows how it can be ended.");
        shootCard(QStringLiteral("text"), screen,
                  cardJson(QStringLiteral("text"),
                           textItems({plot, QStringLiteral("Directed by F. W. Murnau.")}),
                           {{QStringLiteral("title"), QStringLiteral("Nosferatu")},
                            {QStringLiteral("summary"), QStringLiteral("1922, 1 h 34 min, horror")}}));
        shootCard(QStringLiteral("text-buttons"), screen,
                  cardJson(QStringLiteral("text"),
                           textItems({QStringLiteral("The film goes on where it "
                                                     "stopped last night.")}),
                           {{QStringLiteral("title"), QStringLiteral("Go on watching?")},
                            {QStringLiteral("expires"), 60},
                            {QStringLiteral("actions"),
                             QJsonArray{cardAction(QStringLiteral("Go on")),
                                        cardAction(QStringLiteral("From the start"), 'b'),
                                        cardAction(QStringLiteral("Not now"), 'c')}}}));
        shootCard(QStringLiteral("offline"), screen,
                  cardJson(QStringLiteral("text"), {},
                           {{QStringLiteral("title"), QStringLiteral("Films")},
                            {QStringLiteral("state"), QStringLiteral("offline")},
                            {QStringLiteral("expires"), 60},
                            {QStringLiteral("actions"), QJsonArray{cardAction(QStringLiteral("Try again"))}},
                            {QStringLiteral("summary"), QStringLiteral("The film library does not answer. "
                                                                       "Is the server on?")}}),
                  checkSentence);
    }

    void cardKeyValue_data() { screens(); }

    void cardKeyValue() {
        QFETCH(QSize, screen);
        const QJsonObject title{{QStringLiteral("title"), QStringLiteral("Climate")}};
        shootCard(QStringLiteral("key-value"), screen,
                  cardJson(QStringLiteral("key_value"), readings(5), title));
        // The most rows of the sensor card, and one more.
        shootCard(QStringLiteral("key-value-six"), screen,
                  cardJson(QStringLiteral("key_value"), readings(6), title));
        shootCard(QStringLiteral("key-value-seven"), screen,
                  cardJson(QStringLiteral("key_value"), readings(7), title));
        shootCard(QStringLiteral("key-value-pages"), screen,
                  cardJson(QStringLiteral("key_value"), readings(9), title));
        QJsonObject full = title;
        full.insert(QStringLiteral("summary"), QStringLiteral("All rooms, a minute ago"));
        full.insert(QStringLiteral("page_size"), 8);
        full.insert(QStringLiteral("expires"), 60);
        full.insert(QStringLiteral("actions"), QJsonArray{cardAction(QStringLiteral("Refresh")),
                                                          cardAction(QStringLiteral("Outside"), 'b')});
        shootCard(QStringLiteral("key-value-full"), screen,
                  cardJson(QStringLiteral("key_value"), readings(24), full));
    }

    // As much as a card may hold: everything is cut, nothing leaves the card.
    void crowdedCards_data() { screens(); }

    void crowdedCards() {
        QFETCH(QSize, screen);
        const QString words = QStringLiteral("lorem ipsum dolor ").repeated(40);
        QJsonArray buttons;
        for (const char mark : {'a', 'b', 'c', 'd'})
            buttons.append(cardAction(words.left(40), mark));
        const QJsonObject full{{QStringLiteral("title"), words.left(200)},
                               {QStringLiteral("summary"), QString(500, QLatin1Char('m'))},
                               {QStringLiteral("page_size"), 8},
                               {QStringLiteral("expires"), 60},
                               {QStringLiteral("actions"), buttons}};
        shootCard(QStringLiteral("crowded-text"), screen,
                  cardJson(QStringLiteral("text"), textItems(QStringList(12, words.left(600))), full), {},
                  true);
        QJsonArray rows;
        for (int i = 0; i < 12; ++i)
            rows.append(QJsonObject{{QStringLiteral("label"), words.left(64)},
                                    {QStringLiteral("value"), words.left(120)},
                                    {QStringLiteral("unit"), QString(16, QLatin1Char('m'))}});
        shootCard(QStringLiteral("crowded-key-value"), screen,
                  cardJson(QStringLiteral("key_value"), rows, full), {}, true);
    }

    // A long sentence where a card has little room: cut, and clear of the title and the buttons.
    void crowdedSentence_data() { screens(); }

    void crowdedSentence() {
        QFETCH(QSize, screen);
        const auto offline = [](const QString &sentence, int count) {
            QJsonArray buttons;
            for (int i = 0; i < count; ++i)
                buttons.append(cardAction(QStringLiteral("Try again"), static_cast<char>('a' + i)));
            return cardJson(QStringLiteral("list"), {},
                            {{QStringLiteral("title"), QStringLiteral("Films")},
                             {QStringLiteral("state"), QStringLiteral("offline")},
                             {QStringLiteral("expires"), 60},
                             {QStringLiteral("actions"), buttons},
                             {QStringLiteral("summary"), sentence}});
        };
        const QString words = QStringLiteral("lorem ipsum dolor ").repeated(40).left(499);
        const auto shape = [](double width, const char *aspect) {
            return [width, aspect](ShowSpec *spec) {
                if (width > 0)
                    spec->width = width;
                spec->aspect = QString::fromLatin1(aspect);
            };
        };
        shootCard(QStringLiteral("sentence-wide"), screen, offline(words, 4), checkSentence, true, 0,
                  shape(0, "16:9"));
        shootCard(QStringLiteral("sentence-narrow"), screen, offline(words, 2), checkSentence, true, 0,
                  shape(0.1, "auto"));
        shootCard(QStringLiteral("sentence-small"), screen, offline(words, 4), checkSentence, true, 0,
                  shape(0.1, "16:9"));
        // One word that no line holds.
        shootCard(QStringLiteral("sentence-word"), screen, offline(QString(500, QLatin1Char('m')), 1),
                  checkSentence, true, 0, shape(0, "16:9"));
    }

    // Separators of lines and paragraphs are allowed in every text; a text of one line stays that.
    void brokenLines_data() { quickMenu_data(); }

    void brokenLines() {
        QFETCH(QSize, screen);
        const auto broken = [](const char *first) {
            return QString::fromLatin1(first) + QChar(0x2028) + QStringLiteral("two") + QChar(0x2029) +
                   QStringLiteral("three") + QChar(0x2028) + QStringLiteral("four");
        };
        const auto rows = [&](int count, const QString &detail) {
            QJsonArray items;
            for (int i = 0; i < count; ++i) {
                QJsonObject item{{QStringLiteral("label"), broken("Room")}};
                item.insert(detail, broken("one"));
                items.append(item);
            }
            return items;
        };
        const QJsonObject title{{QStringLiteral("title"), broken("Title")}};
        QJsonObject full = title;
        full.insert(QStringLiteral("summary"), broken("Summary"));
        full.insert(QStringLiteral("expires"), 60);
        full.insert(QStringLiteral("actions"),
                    QJsonArray{cardAction(broken("Go")), cardAction(broken("Stop"), 'b')});
        const QString value = QStringLiteral("value");
        shootCard(QStringLiteral("broken-sensor"), screen,
                  cardJson(QStringLiteral("key_value"), rows(3, value), title), {}, true);
        shootCard(QStringLiteral("broken-key-value"), screen,
                  cardJson(QStringLiteral("key_value"), rows(3, value), full), {}, true);
        shootCard(QStringLiteral("broken-list"), screen,
                  cardJson(QStringLiteral("list"), rows(3, QStringLiteral("detail")), full), {}, true);
        shootCard(QStringLiteral("broken-text"), screen,
                  cardJson(QStringLiteral("text"), textItems({broken("One")}), full), {}, true);
    }

    // The first page with the second row in focus, and the last page.
    void cardList_data() { screens(); }

    void cardList() {
        QFETCH(QSize, screen);
        const auto film = [](const char *label, const char *detail, char mark) {
            return QJsonObject{{QStringLiteral("label"), QString::fromUtf8(label)},
                               {QStringLiteral("detail"), QString::fromUtf8(detail)},
                               {QStringLiteral("ref"), QString(22, QLatin1Char(mark))}};
        };
        const QJsonObject content = cardJson(
            QStringLiteral("list"),
            {film("Nosferatu", "1922, horror", 'a'), film("The General", "1926, comedy", 'b'),
             film("The Cabinet of Dr. Caligari", "1920, horror", 'c'),
             QJsonObject{{QStringLiteral("label"), QStringLiteral("Metropolis")},
                         {QStringLiteral("detail"), QStringLiteral("Not in the library")}},
             film("Safety Last!", "1923, comedy", 'd'), film("Sunrise", "1927, drama", 'e')},
            {{QStringLiteral("title"), QStringLiteral("Silent films")},
             {QStringLiteral("page_size"), 4},
             {QStringLiteral("expires"), 60},
             {QStringLiteral("actions"), QJsonArray{cardAction(QStringLiteral("Something else"), 'f')}}});
        shootCard(QStringLiteral("list-first"), screen, content, {}, false, 1);
        shootCard(QStringLiteral("list-last"), screen, content, {}, false, 4);
        shootCard(QStringLiteral("list-button"), screen, content, {}, false, 3);
    }

    void cardSteps_data() { screens(); }

    void cardSteps() {
        QFETCH(QSize, screen);
        QJsonArray steps =
            textItems({QStringLiteral("Boil four litres of water with a spoon of salt."),
                       QStringLiteral("Cook the pasta until it is almost done, and keep a cup of the water."),
                       QStringLiteral("Fry the garlic slowly; it must not turn brown."),
                       QStringLiteral("Mix everything with the water that was kept.")});
        steps[1] = QJsonObject{{QStringLiteral("text"), steps[1].toObject().value(QStringLiteral("text"))},
                               {QStringLiteral("detail"), QStringLiteral("About 9 minutes")}};
        const QJsonObject content = cardJson(
            QStringLiteral("steps"), steps,
            {{QStringLiteral("title"), QStringLiteral("Aglio e olio")}, {QStringLiteral("page_size"), 3}});
        shootCard(QStringLiteral("steps-first"), screen, content);
        shootCard(QStringLiteral("steps-last"), screen, content, {}, false, 1);
    }

    void crowdedRows_data() { screens(); }

    void crowdedRows() {
        QFETCH(QSize, screen);
        const QString words = QStringLiteral("lorem ipsum dolor ").repeated(40);
        QJsonArray films, steps;
        for (int i = 0; i < 12; ++i) {
            films.append(QJsonObject{{QStringLiteral("label"), words.left(120)},
                                     {QStringLiteral("detail"), words.left(160)},
                                     {QStringLiteral("ref"), QString(22, QLatin1Char('a' + i))}});
            steps.append(QJsonObject{{QStringLiteral("text"), words.left(400)},
                                     {QStringLiteral("detail"), words.left(160)}});
        }
        const QJsonObject full{{QStringLiteral("summary"), words.left(500)},
                               {QStringLiteral("page_size"), 8},
                               {QStringLiteral("expires"), 60},
                               {QStringLiteral("actions"), QJsonArray{cardAction(words.left(40))}}};
        shootCard(QStringLiteral("crowded-list"), screen, cardJson(QStringLiteral("list"), films, full), {},
                  true, 1);
        shootCard(QStringLiteral("crowded-list-narrow"), screen,
                  cardJson(QStringLiteral("list"), films, full), {}, true, 1,
                  [](ShowSpec *spec) { spec->width = 0.15; });
        shootCard(QStringLiteral("crowded-steps"), screen, cardJson(QStringLiteral("steps"), steps, full), {},
                  true);
    }
};

QTEST_MAIN(ScreenshotsTest)
#include "tst_screenshots.moc"
