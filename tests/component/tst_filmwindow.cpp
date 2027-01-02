// The overlay inside a film: what Glance draws and sends, against a fake display service. Here with Qt
// Quick's software renderer; tests/integration/tst_film_look.cpp has OpenGL.
#include "fakedisplay.h"
#include "filmcards.h"
#include "filmwindow.h"
#include "iconimages.h"
#include "providers/textprovider.h"

#include <QQmlEngine>
#include <QQuickItem>
#include <QSignalSpy>
#include <QTest>

using namespace glance;
using namespace testing;

namespace {

// Content that says "loading" for as long as the test wants: the spinner turns.
class SlowProvider : public TextProvider {
public:
    using TextProvider::TextProvider;
    void start() override {}
    void finish() { setStatus(QStringLiteral("ready")); }
};

struct Film {
    explicit Film(const QJsonObject &info = FakeDisplay::info4k(), int ttlMs = kFilmTtlMs)
        : client(QDBusConnection::sessionBus()), window(&client, desktop.view()->engine(), nullptr, ttlMs) {
        fake.start();
        fake.play(info);
        if (!QTest::qWaitFor([this] { return window.available(); }, 10000))
            qWarning("no film");
    }

    void show(const ShowSpec &spec, int motionMs = 0) {
        provider = filmProvider(spec);
        show(spec, provider.get(), motionMs);
    }
    void show(const ShowSpec &spec, ContentProvider *content, int motionMs = 0) {
        window.configure(window.window(), placementOf(spec, content, window.screenSize()), false);
        window.setContent(content, spec, Presentation::Passive, motionMs, 1.0);
        window.show();
    }
    bool settled() {
        return QTest::qWaitFor([this] { return fake.has() && fake.image().opacity == 1; }, 10000);
    }

    FakeDisplay fake;
    DisplayClient client;
    QuickOverlayWindow desktop;
    std::unique_ptr<ContentProvider> provider;
    FilmWindow window;
};

QJsonObject infoWith(const QString &key, const QJsonValue &value) {
    QJsonObject info = FakeDisplay::info4k();
    info.insert(key, value);
    return info;
}

ShowSpec animated(const QString &animation, const QString &position = QStringLiteral("top_right")) {
    ShowSpec spec = filmCards().first();
    spec.animation = animation;
    spec.position = position;
    return spec;
}

} // namespace

class FilmWindowTest : public QObject {
    Q_OBJECT

private Q_SLOTS:
    void nothingWithoutTheService() {
        DisplayClient client(QDBusConnection::sessionBus());
        QuickOverlayWindow desktop;
        FilmWindow window(&client, desktop.view()->engine());
        QSignalSpy changed(&window, &FilmWindow::displayChanged);
        QTest::qWait(100);
        QVERIFY(!window.available());
        QVERIFY(!window.displayTaken());
        QCOMPARE(changed.size(), 0);
    }

    void takesNoKeys() {
        Film film;
        SurfaceBackend &surface = film.window;
        QCOMPARE(surface.name(), QStringLiteral("film"));
        surface.attach(film.window.window());
        QVERIFY(!film.window.window()->isVisible());
        QVERIFY(film.window.displayTaken());
    }

    // What the film gets is what the window on the desktop shows, in the same place.
    void sameLookAsTheWindow_data() {
        QTest::addColumn<int>("card");
        for (int i = 0; i < filmCards().size(); ++i)
            QTest::addRow("%d %s", i, qPrintable(filmCards().at(i).content.type)) << i;
    }

    void sameLookAsTheWindow() {
        QFETCH(int, card);
        const ShowSpec spec = filmCards().at(card);
        QJsonObject info = infoWith(QStringLiteral("scale"), 1);
        info.insert(QStringLiteral("width"), 1920);
        info.insert(QStringLiteral("height"), 1080);
        info.insert(QStringLiteral("safe"), QJsonArray{0, 0, 1920, 1080});
        Film film(info);
        film.show(spec);
        QVERIFY(film.settled());
        QTest::qWait(150);

        DesktopWindow desktop(QSize(1920, 1080));
        const auto provider = filmProvider(spec);
        const Placement placement = placementOf(spec, provider.get(), desktop.screenSize());
        QCOMPARE(QRect(film.fake.image().at, film.fake.image().picture.size()),
                 rectOf(desktop.screenSize(), placement));
        desktop.view()->resize(placement.size);
        desktop.setContent(provider.get(), spec, Presentation::Passive, 0, 1.0);
        desktop.show();
        QTRY_VERIFY(desktop.view()->isExposed());
        const Difference found = difference(film.fake.image().picture, desktop.view()->grabWindow());
        qInfo("%s: largest difference %d of 255, %d pixels differ", qPrintable(spec.content.type),
              found.largest, found.pixels);
        // The software renderer draws the edges of large text a little differently in a window. What the
        // television shows is drawn with OpenGL: tests/integration/tst_film_look.cpp is stricter.
        QVERIFY(found.largest <= 24);
        QVERIFY(found.pixels <= placement.size.width() * placement.size.height() / 50);
    }

    // At a television's scale: as many pixels as the window has there, translucent, premultiplied.
    void pixelsOfATelevision() {
        Film film;
        const ShowSpec spec = filmCards().first();
        film.show(spec);
        QVERIFY(film.settled());
        const FakeDisplay::Image image = film.fake.image();
        const Placement placement = placementOf(spec, film.provider.get(), QSize(1707, 960));
        QCOMPARE(QRect(image.at, image.picture.size()), filmRect(placement, film.client.info()));
        QCOMPARE(film.window.rect(), QRect(image.at, image.picture.size()));
        QCOMPARE(image.picture.width(), 1076);
        // The card's own colour at 90 %, over nothing but its shadow; nothing in the corner.
        const int body = image.picture.constScanLine(image.picture.height() - 30)[4 * 500 + 3];
        QVERIFY(body > 200 && body < 255);
        QCOMPARE(int(image.picture.constScanLine(0)[3]), 0);
        int bright = 0;
        for (int y = 0; y < image.picture.height(); ++y) {
            const uchar *line = image.picture.constScanLine(y);
            for (int x = 0; x < image.picture.width(); ++x) {
                const uchar *p = line + 4 * x;
                QVERIFY(qMax(p[0], qMax(p[1], p[2])) <= p[3] + 1);
                bright += p[0] > 240;
            }
        }
        QVERIFY2(bright > 500, "the text is there");
    }

    void standsStillForNothing() {
        Film film;
        film.show(filmCards().first());
        QVERIFY(film.settled());
        QTest::qWait(300);
        const qsizetype calls = film.fake.calls.size();
        QTest::qWait(1000);
        QCOMPARE(film.fake.calls.size(), calls);
        QCOMPARE(film.fake.count(QStringLiteral("Submit")), 1);
        film.window.hide();
        QTRY_VERIFY(!film.fake.has());
        film.window.clearContent();
        QTest::qWait(150);
        QVERIFY(film.window.picture().isNull());
        QCOMPARE(film.fake.calls.last().method, QStringLiteral("Clear"));
    }

    // One picture; the player fades it.
    void fadesIn() {
        Film film;
        film.show(animated(QStringLiteral("fade")), 240);
        QVERIFY(film.settled());
        QCOMPARE(film.fake.count(QStringLiteral("Submit")), 1);
        QCOMPARE(film.fake.count(QStringLiteral("Update")), 0);
        QCOMPARE(film.fake.calls.first().params.value(QStringLiteral("opacity")).toDouble(), 0.0);
        const int steps = film.fake.count(QStringLiteral("Touch"));
        QVERIFY2(steps >= 2 && steps <= 8, qPrintable(QString::number(steps)));
        double last = 0;
        for (const FakeDisplay::Call &call : std::as_const(film.fake.calls)) {
            const double opacity = call.params.value(QStringLiteral("opacity")).toDouble();
            QVERIFY(opacity >= last);
            last = opacity;
            QCOMPARE(call.params.value(QStringLiteral("x")).toInt(), film.window.rect().x());
        }
        QCOMPARE(last, 1.0);
        QTest::qWait(150);
        QCOMPARE(film.fake.count(QStringLiteral("Touch")), steps);
    }

    void slidesIn_data() {
        QTest::addColumn<QString>("position");
        QTest::addColumn<int>("way");
        QTest::newRow("from the right") << QStringLiteral("top_right") << 1;
        QTest::newRow("from the left") << QStringLiteral("bottom_left") << -1;
    }

    void slidesIn() {
        QFETCH(QString, position);
        QFETCH(int, way);
        Film film;
        film.show(animated(QStringLiteral("slide"), position), 240);
        QVERIFY(film.settled());
        // 64 units at 1080p are 128 pixels here.
        const int x = film.window.rect().x();
        QCOMPARE(film.fake.calls.first().params.value(QStringLiteral("x")).toInt(), x + way * 128);
        QCOMPARE(film.fake.image().at, film.window.rect().topLeft());
    }

    void noMotion_data() {
        QTest::addColumn<QString>("animation");
        QTest::addColumn<QString>("motion");
        QTest::newRow("the card") << QStringLiteral("none") << QStringLiteral("full");
        QTest::newRow("the film") << QStringLiteral("fade") << QStringLiteral("none");
    }

    void noMotion() {
        QFETCH(QString, animation);
        QFETCH(QString, motion);
        Film film(infoWith(QStringLiteral("motion"), motion));
        film.show(animated(animation), 240);
        QVERIFY(film.settled());
        QTest::qWait(150);
        QCOMPARE(film.fake.count(QStringLiteral("Touch")), 0);
    }

    // The spinner turns only as often as the film takes pictures.
    void keepsToTheRate() {
        Film film(infoWith(QStringLiteral("max_update_hz"), 10));
        const ShowSpec spec = filmCards().first();
        SlowProvider slow(spec.content);
        film.show(spec, &slow);
        QVERIFY(film.settled());
        const int before = film.fake.count(QStringLiteral("Update"));
        QElapsedTimer clock;
        clock.start();
        QTest::qWait(2000);
        const int updates = film.fake.count(QStringLiteral("Update")) - before;
        QVERIFY2(updates >= 5 && updates <= clock.elapsed() / 100 + 1, qPrintable(QString::number(updates)));
        slow.finish();
        QTest::qWait(300);
        const qsizetype calls = film.fake.calls.size();
        QTest::qWait(500);
        QCOMPARE(film.fake.calls.size(), calls);
        film.window.hide();
        film.window.clearContent();
    }

    void isRenewed() {
        Film film(FakeDisplay::info4k(), 300);
        film.show(filmCards().first());
        QVERIFY(film.settled());
        QCOMPARE(film.fake.image().ttl, 300);
        QTRY_VERIFY(film.fake.count(QStringLiteral("Touch")) >= 3);
        QCOMPARE(film.fake.count(QStringLiteral("Submit")), 1);
    }

    void comesBackWhenDropped_data() {
        QTest::addColumn<QString>("reason");
        QTest::newRow("expired") << QStringLiteral("expired");
        QTest::newRow("player") << QStringLiteral("player");
    }

    void comesBackWhenDropped() {
        QFETCH(QString, reason);
        Film film(FakeDisplay::info4k(), 600);
        film.show(filmCards().first());
        QVERIFY(film.settled());
        // Until nothing in the card asks for another picture.
        QTest::qWait(300);
        film.fake.drop(reason);
        QVERIFY(!film.fake.has());
        QTRY_VERIFY(film.fake.has());
        QCOMPARE(film.fake.image().picture, film.window.picture());
        // Not after the card went.
        film.window.hide();
        QTRY_VERIFY(!film.fake.has());
        film.fake.drop(reason);
        QTest::qWait(300);
        QVERIFY(!film.fake.has());
    }

    // The service lost it without a word.
    void comesBackWhenForgotten() {
        Film film(FakeDisplay::info4k(), 300);
        film.show(filmCards().first());
        QVERIFY(film.settled());
        film.fake.images.clear();
        QTRY_VERIFY(film.fake.has());
    }

    void refusedCardIsTriedAgain() {
        Film film(FakeDisplay::info4k(), 600);
        film.fake.refuse = QStringLiteral("Limit");
        film.show(filmCards().first());
        QTRY_COMPARE(film.fake.count(QStringLiteral("Submit")), 1);
        QVERIFY(!film.fake.has());
        QVERIFY(film.settled());
        QCOMPARE(film.fake.count(QStringLiteral("Submit")), 2);
    }

    // A service that does not answer gets one picture, not all of them.
    void onePictureAtATime() {
        Film film;
        film.fake.silent = true;
        const ShowSpec spec = filmCards().first();
        SlowProvider slow(spec.content);
        film.show(spec, &slow);
        QTest::qWait(600);
        QCOMPARE(film.fake.calls.size(), 1);
        film.window.hide();
        film.window.clearContent();
    }

    void newSizeIsANewImage() {
        Film film;
        const ShowSpec spec = filmCards().first();
        film.show(spec);
        QVERIFY(film.settled());
        Placement larger = placementOf(spec, film.provider.get(), film.window.screenSize());
        larger.size += QSize(40, 20);
        film.window.configure(film.window.window(), larger, false);
        QTRY_COMPARE(film.fake.image().picture.size(), filmRect(larger, film.client.info()).size());
        QCOMPARE(film.fake.count(QStringLiteral("Submit")), 2);
        QCOMPARE(film.fake.image().opacity, 1.0);
    }

    // The display went back before the picture was drawn.
    void nothingAfterTheFilm() {
        Film film;
        film.show(filmCards().first());
        film.fake.returning();
        QVERIFY(QTest::qWaitFor([&] { return !film.window.available(); }, 10000));
        film.fake.calls.clear();
        film.window.hide();
        film.window.show();
        QTest::qWait(200);
        film.window.hide();
        QVERIFY(film.fake.calls.isEmpty());
    }

    void answersAfterTheWindow() {
        FakeDisplay fake;
        QVERIFY(fake.start());
        DisplayClient client(QDBusConnection::sessionBus());
        QuickOverlayWindow desktop;
        const ShowSpec spec = filmCards().first();
        const auto provider = filmProvider(spec);
        auto window = std::make_unique<FilmWindow>(&client, desktop.view()->engine(), nullptr, 90);
        fake.play();
        QTRY_VERIFY(window->available());
        window->configure(window->window(), placementOf(spec, provider.get(), window->screenSize()), false);
        window->setContent(provider.get(), spec, Presentation::Passive, 0, 1.0);
        window->show();
        // Gone with a call on its way.
        QTRY_VERIFY(fake.count(QStringLiteral("Touch")) > 0);
        window.reset();
        QTest::qWait(200);
    }

    // Without the desktop the screen's ratio is 1: icons are still drawn for the film's.
    void iconsForTheFilm() {
        IconImages icons;
        QSize size;
        QCOMPARE(icons.requestPixmap(QStringLiteral("nothing"), &size, QSize(40, 40)).size(), QSize(40, 40));
        IconImages::setRatio(2.25);
        icons.requestPixmap(QStringLiteral("nothing"), &size, QSize(40, 40));
        IconImages::setRatio(0);
        QVERIFY(size.width() >= 40);
    }
};

QTEST_MAIN(FilmWindowTest)
#include "tst_filmwindow.moc"
