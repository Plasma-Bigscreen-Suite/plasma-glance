// The quick menu, the timer and the weather card and camera cards in the real overlay window, at 1280x720
// and 1920x1080 (shots.h): every tile is inside the panel, nothing is clipped, and a camera's whole
// picture is shown. And, without pictures: what a screen reader gets from every view of a card.
#include "bridgeclient.h"
#include "controlsbackend.h"
#include "fakebridge.h"
#include "fakehttpserver.h"
#include "fakemedia.h"
#include "fakeplayers.h"
#include "providers/cameraprovider.h"
#include "providers/controlsprovider.h"
#include "providers/timerprovider.h"
#include "providers/weatherprovider.h"
#include "settingsstore.h"
#include "shots.h"

#include <QAccessible>
#include <QBuffer>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QNetworkAccessManager>
#include <QVideoFrame>
#include <QVideoSink>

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

// All items below `item` that are shown, in order.
QList<QQuickItem *> shownItems(const QQuickItem *item) {
    QList<QQuickItem *> shown;
    for (QQuickItem *child : item->childItems()) {
        if (child->isVisible())
            shown << child << shownItems(child);
    }
    return shown;
}

// The name a screen reader gets for `item`; empty where it passes over it.
QString spokenName(QQuickItem *item) {
    QAccessibleInterface *reader = QAccessible::queryAccessibleInterface(item);
    return reader ? reader->text(QAccessible::Name) : QString();
}

// Every text on the screen is plain text, has a name itself or inside something that has, and is said:
// as it stands or, for the number of the page, in words. What holds a text and says it is not repeated
// by the text.
void checkSpoken(const QList<QQuickItem *> &shown) {
    QStringList names;
    for (QQuickItem *item : shown)
        names.append(spokenName(item));
    const QString all = names.join(QLatin1Char('\n'));
    for (QQuickItem *item : shown) {
        const QString text = item->inherits("QQuickText") ? item->property("text").toString() : QString();
        if (text.isEmpty())
            continue;
        const QByteArray where = text.toUtf8();
        QVERIFY2(item->property("textFormat").toInt() == Qt::PlainText, where);
        const QString own = spokenName(item);
        QStringList around;
        for (QQuickItem *above = item->parentItem(); above; above = above->parentItem())
            around.append(spokenName(above));
        around.removeAll(QString());
        QVERIFY2(!own.isEmpty() || !around.isEmpty(), "no name: " + where);
        QVERIFY2(all.contains(text) || (item->objectName() == QLatin1String("page") && !own.isEmpty()),
                 "not said: " + where);
        QVERIFY2(own.isEmpty() || !around.join(QLatin1Char('\n')).contains(text), "said twice: " + where);
    }
}

// The names of what has the focus.
QStringList focusedNames(const QList<QQuickItem *> &shown) {
    QStringList names;
    for (QQuickItem *item : shown) {
        QAccessibleInterface *reader = QAccessible::queryAccessibleInterface(item);
        if (reader && reader->state().focused)
            names.append(reader->text(QAccessible::Name));
    }
    return names;
}

} // namespace

class ScreenshotsTest : public Shots {
    Q_OBJECT

private Q_SLOTS:
    void initTestCase() { prepare(); }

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

    // `order`: what has the focus, from the first page on with every press of Down.
    void everyCardViewNamesItsContent_data() {
        QTest::addColumn<QJsonObject>("content");
        QTest::addColumn<QStringList>("order");
        const QString page = QStringLiteral("Tonight. In short");
        const QString more = QStringLiteral("More");
        const QJsonObject common{{QStringLiteral("summary"), QStringLiteral("In short")},
                                 {QStringLiteral("expires"), 60},
                                 {QStringLiteral("page_size"), 2}};
        QJsonObject withButton = common;
        withButton.insert(QStringLiteral("actions"), QJsonArray{cardAction(more)});
        const auto add = [](const char *name, const char *layout, const QJsonArray &items,
                            const QJsonObject &extra, const QStringList &order) {
            QTest::newRow(name) << cardJson(QString::fromLatin1(layout), items, extra) << order;
        };

        const QStringList paragraphs{QStringLiteral("One"), QStringLiteral("Two"), QStringLiteral("Three")};
        add("text", "text", textItems(paragraphs), common, {page, page});
        add("key_value", "key_value", readings(3), common, {page, page});
        add("key_value, a few rows", "key_value", readings(3), {}, {QStringLiteral("Tonight")});
        // The second one cannot be chosen.
        QJsonArray list = films(3);
        QJsonObject plain = list.at(1).toObject();
        plain.remove(QStringLiteral("ref"));
        list[1] = plain;
        const QStringList chosen{QStringLiteral("Film 1, 1921"), more, QStringLiteral("Film 3, 1923"), more};
        add("list", "list", list, withButton, chosen);
        // The first has a picture, the others are tiles of text.
        QJsonArray tiles = list;
        QJsonObject pictured = tiles.at(0).toObject();
        pictured.insert(QStringLiteral("image"), QStringLiteral("<origin>/poster/1"));
        tiles[0] = pictured;
        add("poster_grid", "poster_grid", tiles, withButton, chosen);
        // The server has none at this address: a tile of text as well.
        pictured.insert(QStringLiteral("image"), QStringLiteral("<origin>/poster/2"));
        tiles[0] = pictured;
        add("poster_grid, a picture that fails", "poster_grid", tiles, withButton, chosen);
        QJsonObject chart = common;
        chart.insert(QStringLiteral("unit"), QStringLiteral("kg"));
        add("chart", "chart",
            bars({{QStringLiteral("A"), 3}, {QStringLiteral("B"), -1.5}, {QStringLiteral("C"), 0}}), chart,
            {page, page});
        QJsonObject table = withButton;
        table.insert(QStringLiteral("columns"),
                     QJsonArray{QStringLiteral("Left one"), QStringLiteral("Right one")});
        add("comparison", "comparison",
            {compared(QStringLiteral("Year"), {QStringLiteral("1922"), QStringLiteral("1927")}),
             compared(QStringLiteral("Length"), {QStringLiteral("94 min"), QString()}),
             compared(QStringLiteral("Sound"), {QStringLiteral("no"), QStringLiteral("yes")})},
            table, {more, more});
        add("steps", "steps", textItems(paragraphs), common, {page, page});
        for (const char *state : {"empty", "offline", "error"}) {
            QJsonObject extra = common;
            extra.insert(QStringLiteral("state"), QString::fromLatin1(state));
            add(state, "list", {}, extra, {page});
        }
        QJsonObject offline = withButton;
        offline.insert(QStringLiteral("state"), QStringLiteral("offline"));
        add("offline, with a button", "list", {}, offline, {more});
    }

    void everyCardViewNamesItsContent() {
        QFETCH(QJsonObject, content);
        QFETCH(QStringList, order);
        FakeHttpServer server;
        QImage picture(20, 30, QImage::Format_RGB32);
        picture.fill(Qt::darkGreen);
        QByteArray bytes;
        QBuffer buffer(&bytes);
        buffer.open(QIODevice::WriteOnly);
        picture.save(&buffer, "PNG");
        server.route(QStringLiteral("/poster/1"), body(bytes, "image/png"));
        QTemporaryDir dir;
        QFile file(dir.path() + QStringLiteral("/settings.json"));
        QVERIFY(file.open(QIODevice::WriteOnly));
        file.write("{\"trusted_origins\": [\"" + server.origin().toUtf8() + "\"]}");
        file.close();
        SettingsStore settings(dir.path());
        QNetworkAccessManager network;
        ProviderContext context;
        context.settings = &settings;
        context.network = &network;
        context.cards = std::make_shared<CardDesk>();
        context.cards->select = [](const QString &, const std::function<void()> &failed) { failed(); };
        const QJsonObject resolved = QJsonDocument::fromJson(QJsonDocument(content).toJson().replace(
                                                                 "<origin>", server.origin().toUtf8()))
                                         .object();

        for (const Presentation presentation : {Presentation::Passive, Presentation::Interactive}) {
            const ShowSpec spec = cardSpec(resolved, presentation, {server.origin()});
            const auto provider = cardProvider(spec, context);
            QuickOverlayWindow window;
            window.view()->engine()->addImageProvider(QStringLiteral("card"),
                                                      new CardImages(context.cards->pictures));
            window.view()->resize(960, 900);
            window.setContent(provider.get(), spec, presentation, 0, 1.0);
            window.show();
            QVERIFY(QTest::qWaitForWindowExposed(window.view()));
            const auto shown = [&window] { return shownItems(window.view()->rootObject()); };
            if (content.value(QStringLiteral("layout")) == QLatin1String("poster_grid")) {
                const auto pictures = [&shown] {
                    const QList<QQuickItem *> items = shown();
                    return std::count_if(items.cbegin(), items.cend(), [](const QQuickItem *item) {
                        return item->objectName() == QLatin1String("picture");
                    });
                };
                QTRY_COMPARE(server.requested.size(), presentation == Presentation::Passive ? 1 : 2);
                const bool fails = server.requested.contains(QStringLiteral("/poster/2"));
                QTRY_COMPARE(server.open(), 0);
                QTRY_COMPARE(pictures(), fails ? 0 : 1);
            }
            checkSpoken(shown());
            if (QTest::currentTestFailed())
                return;
            if (presentation == Presentation::Passive) {
                QCOMPARE(focusedNames(shown()), QStringList());
                window.clearContent();
                continue;
            }
            for (const QString &name : std::as_const(order)) {
                QTRY_COMPARE(focusedNames(shown()), QStringList{name});
                checkSpoken(shown());
                if (QTest::currentTestFailed())
                    return;
                provider->handleKey(Qt::Key_Down);
            }
            // At the end it stays.
            QCOMPARE(focusedNames(shown()), QStringList{order.last()});
            // Why nothing came of a choice.
            if (provider->handleKey(Qt::Key_Return)) {
                const QString sentence = QStringLiteral("Home Assistant did not answer");
                QStringList names;
                const QList<QQuickItem *> items = shown();
                for (QQuickItem *item : items)
                    names.append(spokenName(item));
                QCOMPARE(names.count(sentence), 1);
                QCOMPARE(focusedNames(shown()), QStringList{order.last()});
                checkSpoken(shown());
            }
            window.clearContent();
        }
    }
};

QTEST_MAIN(ScreenshotsTest)
#include "tst_screenshots.moc"
