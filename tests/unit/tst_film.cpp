#include "film.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QTest>

using namespace glance;

namespace {

QJsonObject info4k() {
    return {{QStringLiteral("width"), 3840},
            {QStringLiteral("height"), 2160},
            {QStringLiteral("scale"), 2.25},
            {QStringLiteral("safe"), QJsonArray{0, 0, 3840, 2160}},
            {QStringLiteral("max_update_hz"), 24},
            {QStringLiteral("motion"), QStringLiteral("full")},
            {QStringLiteral("format"), QStringLiteral("rgba8888-premultiplied-srgb")},
            {QStringLiteral("limits"),
             QJsonObject{{QStringLiteral("overlays"), 6}, {QStringLiteral("pixels"), 4000000}}}};
}

FilmInfo parse(const QJsonObject &info) {
    return parseFilmInfo(QString::fromUtf8(QJsonDocument(info).toJson()));
}

FilmInfo with(const QString &key, const QJsonValue &value) {
    QJsonObject info = info4k();
    info.insert(key, value);
    return parse(info);
}

Placement corner(const QSize &size, Qt::Edges anchors = Qt::TopEdge | Qt::RightEdge) {
    Placement placement;
    placement.anchors = anchors;
    placement.margins = QMargins(85, 48, 85, 48);
    placement.size = size;
    return placement;
}

} // namespace

class FilmTest : public QObject {
    Q_OBJECT

private Q_SLOTS:
    void infoOfAFilm() {
        const FilmInfo info = parse(info4k());
        QVERIFY(info.valid());
        QCOMPARE(info.safe, QRect(0, 0, 3840, 2160));
        QCOMPARE(info.scale, 2.25);
        QCOMPARE(info.updateHz, 24.0);
        QCOMPARE(info.motion, QStringLiteral("full"));
        QCOMPARE(info.pixels, 4000000);
        // What Qt makes of this display on the desktop.
        QCOMPARE(info.screen(), QSize(1707, 960));
    }

    void partThatIsSeen() {
        const FilmInfo info = with(QStringLiteral("safe"), QJsonArray{100, 50, 3600, 2000});
        QCOMPARE(info.safe, QRect(100, 50, 3600, 2000));
        QCOMPARE(info.screen(), QSize(1600, 889));
        // Without one: everything. Never more than there is.
        QJsonObject none = info4k();
        none.remove(QStringLiteral("safe"));
        QCOMPARE(parse(none).safe, QRect(0, 0, 3840, 2160));
        QCOMPARE(with(QStringLiteral("safe"), QJsonArray{-10, 0, 9000, 9000}).safe, QRect(0, 0, 3840, 2160));
        QVERIFY(!with(QStringLiteral("safe"), QJsonArray{5000, 0, 10, 10}).valid());
    }

    void unusableInfo_data() {
        QTest::addColumn<QString>("key");
        QTest::addColumn<QJsonValue>("value");
        QTest::newRow("no width") << QStringLiteral("width") << QJsonValue(0);
        QTest::newRow("too wide") << QStringLiteral("width") << QJsonValue(100000);
        QTest::newRow("too high") << QStringLiteral("height") << QJsonValue(100000);
        QTest::newRow("scale 0") << QStringLiteral("scale") << QJsonValue(0);
        QTest::newRow("scale 100") << QStringLiteral("scale") << QJsonValue(100);
        QTest::newRow("no updates") << QStringLiteral("max_update_hz") << QJsonValue(0);
        QTest::newRow("format") << QStringLiteral("format") << QJsonValue(QStringLiteral("bgra"));
        QTest::newRow("no limits") << QStringLiteral("limits") << QJsonValue(QJsonObject());
        QTest::newRow("no images") << QStringLiteral("limits")
                                   << QJsonValue(QJsonObject{{QStringLiteral("overlays"), 0},
                                                             {QStringLiteral("pixels"), 4000000}});
    }

    void unusableInfo() {
        QFETCH(QString, key);
        QFETCH(QJsonValue, value);
        QVERIFY(!with(key, value).valid());
        QVERIFY(!parseFilmInfo(QStringLiteral("{}")).valid());
        QVERIFY(!parseFilmInfo(QStringLiteral("nonsense")).valid());
    }

    void whatIsShown() {
        const auto shown = [](const QString &type) {
            Content content;
            content.type = type;
            return shownInFilm(content);
        };
        for (const QString &type :
             {QStringLiteral("notification"), QStringLiteral("sensor"), QStringLiteral("image"),
              QStringLiteral("timer"), QStringLiteral("weather"), QStringLiteral("card")})
            QVERIFY2(shown(type), qPrintable(type));
        for (const QString &type :
             {QStringLiteral("camera"), QStringLiteral("cameras"), QStringLiteral("video"),
              QStringLiteral("dashboard"), QStringLiteral("tv-controls")})
            QVERIFY2(!shown(type), qPrintable(type));
    }

    // The same corner and margins as on the desktop, in the film's pixels.
    void rectangles() {
        const FilmInfo info = parse(info4k());
        QCOMPARE(filmRect(corner(QSize(478, 160)), info), QRect(2574, 108, 1076, 360));
        QCOMPARE(filmRect(corner(QSize(478, 160), Qt::TopEdge | Qt::LeftEdge), info),
                 QRect(191, 108, 1076, 360));
        QCOMPARE(filmRect(corner(QSize(478, 160), Qt::BottomEdge | Qt::LeftEdge), info),
                 QRect(191, 1692, 1076, 360));
        QCOMPARE(filmRect(corner(QSize(400, 160), {}), info), QRect(1469, 900, 900, 360));
        // Inside the part that is seen.
        const FilmInfo part = with(QStringLiteral("safe"), QJsonArray{100, 50, 3600, 2000});
        QCOMPARE(filmRect(corner(QSize(400, 160), Qt::TopEdge | Qt::LeftEdge), part),
                 QRect(291, 158, 900, 360));
        // Without a margin the rounded screen would end a pixel after the film.
        Placement edge = corner(QSize(400, 160));
        edge.margins = QMargins();
        QCOMPARE(filmRect(edge, info), QRect(2940, 0, 900, 360));
    }

    // A card of more pixels than the film takes is made smaller, in its shape and its corner.
    void tooManyPixels() {
        const FilmInfo info = parse(info4k());
        QCOMPARE(fitFilm(QSize(800, 900), info), QSize(800, 900));
        for (const QSize &size : {QSize(1707, 960), QSize(1500, 900), QSize(1000, 960)}) {
            const QSize fitted = fitFilm(size, info);
            QVERIFY(fitted.width() < size.width());
            QVERIFY(qAbs(double(fitted.width()) / fitted.height() - double(size.width()) / size.height()) <
                    0.01);
            const QRect rect = filmRect(corner(size), info);
            QVERIFY(rect.width() * rect.height() <= info.pixels);
            QVERIFY(rect.width() * rect.height() > info.pixels * 0.98);
            QCOMPARE(rect.top(), 108);
            QVERIFY(qAbs(3840 - 191 - rect.right()) <= 2);
        }
        QCOMPARE(fitFilm(QSize(1707, 960),
                         with(QStringLiteral("limits"),
                              QJsonObject{{QStringLiteral("overlays"), 1}, {QStringLiteral("pixels"), 1}})),
                 QSize(1, 1));
    }

    void motion() {
        QCOMPARE(filmMotion(240, parse(info4k())), 240);
        QCOMPARE(filmMotion(240, with(QStringLiteral("motion"), QStringLiteral("reduced"))), 120);
        QCOMPARE(filmMotion(0, with(QStringLiteral("motion"), QStringLiteral("reduced"))), 0);
        QCOMPARE(filmMotion(240, with(QStringLiteral("motion"), QStringLiteral("none"))), 0);
    }
};

QTEST_GUILESS_MAIN(FilmTest)
#include "tst_film.moc"
