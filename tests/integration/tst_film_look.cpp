// Every kind of card that is shown inside a film, drawn for the film and in the window of the desktop, both
// with OpenGL under a private, headless KWin, and compared. CMakeLists.txt runs it at two scales.
#include "fakedisplay.h"
#include "fakehttpserver.h"
#include "filmcards.h"
#include "filmwindow.h"
#include "providers/pictureprovider.h"
#include "serviceprocess.h"
#include "settingsstore.h"

#include <QBuffer>
#include <QDir>
#include <QFile>
#include <QGuiApplication>
#include <QLinearGradient>
#include <QNetworkAccessManager>
#include <QPainter>
#include <QQmlEngine>
#include <QQuickItem>
#include <QSGRendererInterface>
#include <QTemporaryDir>
#include <QTest>

using namespace glance;
using namespace testing;

namespace {

const QSize kFilm(3840, 2160);

double ratio() {
    return qEnvironmentVariable("QT_SCALE_FACTOR").toDouble();
}

QJsonObject filmInfo() {
    QJsonObject info = FakeDisplay::info4k();
    info.insert(QStringLiteral("scale"), ratio());
    return info;
}

// Keeps what was compared, to be looked at.
void keep(const QString &name, const QImage &image) {
    const QString dir = qEnvironmentVariable("GLANCE_SHOTS_DIR");
    if (!dir.isEmpty() && QDir().mkpath(dir))
        image.save(dir + QLatin1Char('/') + name + QStringLiteral(".png"));
}

} // namespace

class FilmLookTest : public QObject {
    Q_OBJECT

private:
    // Shows `spec` both ways and compares. `make` makes a provider for each.
    void compare(const ShowSpec &spec, const std::function<std::unique_ptr<ContentProvider>()> &make,
                 const QString &name) {
        FakeDisplay fake;
        QVERIFY(fake.start());
        DesktopWindow desktop(QSize(qRound(kFilm.width() / ratio()), qRound(kFilm.height() / ratio())));
        DisplayClient client(QDBusConnection::sessionBus());
        FilmWindow film(&client, desktop.view()->engine());
        fake.play(filmInfo());
        QTRY_VERIFY(film.available());
        QCOMPARE(film.screenSize(), desktop.screenSize());

        const auto inFilm = make();
        const Placement placement = placementOf(spec, inFilm.get(), film.screenSize());
        film.configure(film.window(), placement, false);
        film.setContent(inFilm.get(), spec, Presentation::Passive, 0, 1.0);
        film.show();
        const auto inWindow = make();
        QCOMPARE(placementOf(spec, inWindow.get(), desktop.screenSize()).size, placement.size);
        desktop.view()->resize(placement.size);
        desktop.setContent(inWindow.get(), spec, Presentation::Passive, 0, 1.0);
        desktop.show();
        QTRY_VERIFY(desktop.view()->isExposed());
        QCOMPARE(desktop.view()->rendererInterface()->graphicsApi(), QSGRendererInterface::OpenGL);
        QCOMPARE(desktop.view()->devicePixelRatio(), ratio());
        QTRY_COMPARE(inFilm->status(), QStringLiteral("ready"));
        QTRY_COMPARE(inWindow->status(), QStringLiteral("ready"));
        QTRY_VERIFY(fake.has());
        // Its last picture: quiet for a while.
        for (qsizetype calls = -1; calls != fake.calls.size();) {
            calls = fake.calls.size();
            QTest::qWait(400);
        }
        const QImage window = desktop.view()->grabWindow();
        const QImage picture = fake.image().picture;
        const Difference found = difference(picture, window);
        keep(name + QStringLiteral("-window"), window);
        keep(name + QStringLiteral("-film"), picture);
        qInfo("LOOK scale %g, %s, %dx%d: largest difference %d of 255, %d pixels differ", ratio(),
              qPrintable(name), picture.width(), picture.height(), found.largest, found.pixels);
        QCOMPARE(picture.size(), window.size());
        // Every card is the same to the bit, but for the edges of the weather's small hour labels.
        QVERIFY(found.largest <= (spec.content.type == QLatin1String("weather") ? 8 : 0));
        QVERIFY(found.pixels <= picture.width() * picture.height() / 100);
        film.hide();
        film.clearContent();
        desktop.hide();
        desktop.clearContent();
    }

private Q_SLOTS:
    void cards_data() {
        QTest::addColumn<int>("card");
        for (int i = 0; i < filmCards().size(); ++i)
            QTest::addRow("%d-%s", i, qPrintable(filmCards().at(i).content.type)) << i;
    }

    void cards() {
        QFETCH(int, card);
        const ShowSpec spec = filmCards().at(card);
        compare(spec, [&spec] { return filmProvider(spec); }, QString::fromLatin1(QTest::currentDataTag()));
    }

    // A picture goes through Qt Multimedia's video item.
    void image() {
        QImage picture(640, 360, QImage::Format_RGB32);
        QPainter painter(&picture);
        QLinearGradient sky(0, 0, 640, 360);
        sky.setColorAt(0, Qt::darkBlue);
        sky.setColorAt(1, Qt::yellow);
        painter.fillRect(picture.rect(), sky);
        painter.end();
        QByteArray png;
        QBuffer buffer(&png);
        QVERIFY(buffer.open(QIODevice::WriteOnly) && picture.save(&buffer, "PNG"));
        FakeHttpServer server;
        server.route(QStringLiteral("/a.png"), body(png, "image/png"));
        QTemporaryDir dir;
        QFile file(dir.path() + QStringLiteral("/settings.json"));
        QVERIFY(file.open(QIODevice::WriteOnly));
        file.write("{\"trusted_origins\": [\"" + server.origin().toUtf8() + "\"]}");
        file.close();
        SettingsStore settings(dir.path());
        QNetworkAccessManager network;
        ShowSpec spec = plainSpec(QStringLiteral("image"), QString());
        spec.aspect = QStringLiteral("16:9");
        spec.content.url = QUrl(server.origin() + QStringLiteral("/a.png"));
        compare(
            spec,
            [&] {
                auto provider = std::make_unique<PictureProvider>(spec.content, &network, &settings);
                provider->start();
                return provider;
            },
            QStringLiteral("image"));
    }

    // The real service, with the windows of a desktop that is there: a film begins and ends under a card.
    void serviceMovesACard() {
        FakeDisplay fake;
        QVERIFY(fake.start());
        ServiceProcess service;
        QVERIFY(service.startReady());
        QVERIFY(service.waitForLine(QStringLiteral("cards in films can be drawn")));
        QCOMPARE(
            runCli({QStringLiteral("show"), QStringLiteral("--notify"), QStringLiteral("Doorbell")}).exitCode,
            0);
        QVERIFY(service.waitForLine(QStringLiteral("surface passive")));
        fake.take();
        QVERIFY(service.waitForLine(QStringLiteral("surface unmapped")));
        fake.play(filmInfo());
        QVERIFY(service.waitForLine(QStringLiteral("surface in the film")));
        QTRY_COMPARE(fake.image().opacity, 1.0);
        service.lines.clear();
        fake.returning();
        fake.free();
        QVERIFY(service.waitForLine(QStringLiteral("surface passive")));
        QCOMPARE(service.stop(), 0);
    }
};

QTEST_MAIN(FilmLookTest)
#include "tst_film_look.moc"
