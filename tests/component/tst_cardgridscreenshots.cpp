// The posters Home Assistant composed, in the real overlay window: in the corner, in the middle and on the
// whole screen, at 1280x720, 1920x1080 and 3840x2160 (shots.h). On their own, as decoding and drawing
// pictures of this size takes its time.
#include "fakehttpserver.h"
#include "settingsstore.h"
#include "shots.h"

#include <QBuffer>
#include <QFile>
#include <QJsonArray>
#include <QNetworkAccessManager>

using namespace testing;

namespace {

// A stand-in for a poster: a sky, a sun and a hill, another one for every number.
QByteArray poster(int number) {
    QImage image(400, 600, QImage::Format_RGB32);
    QPainter painter(&image);
    painter.setRenderHint(QPainter::Antialiasing);
    QLinearGradient sky(0, 0, 0, image.height());
    sky.setColorAt(0, QColor::fromHsv(number * 47 % 360, 180, 90));
    sky.setColorAt(1, QColor::fromHsv((number * 47 + 40) % 360, 160, 220));
    painter.fillRect(image.rect(), sky);
    painter.setPen(Qt::NoPen);
    painter.setBrush(QColor(255, 236, 190));
    painter.drawEllipse(QPointF(80 + number * 53 % 240, 200), 60, 60);
    painter.setBrush(QColor(20, 24, 34));
    painter.drawEllipse(QRectF(-100, 430, 600, 400));
    painter.end();
    QByteArray bytes;
    QBuffer buffer(&bytes);
    buffer.open(QIODevice::WriteOnly);
    image.save(&buffer, "JPEG");
    return bytes;
}

} // namespace

class CardGridScreenshotsTest : public Shots {
    Q_OBJECT

    FakeHttpServer m_server;
    QNetworkAccessManager m_network;
    QTemporaryDir m_config;
    std::unique_ptr<SettingsStore> m_settings;

    // The poster grid, with or without pictures; the films of the 1920s have no detail of their own.
    QJsonObject grid(int count, bool pictures, const QJsonObject &extra = {}) const {
        const QStringList titles{
            QStringLiteral("Nosferatu"),    QStringLiteral("The General"),   QStringLiteral("Metropolis"),
            QStringLiteral("Safety Last!"), QStringLiteral("Sunrise"),       QStringLiteral("The Kid"),
            QStringLiteral("Faust"),        QStringLiteral("Greed"),         QStringLiteral("Wings"),
            QStringLiteral("The Circus"),   QStringLiteral("Pandora's Box"), QStringLiteral("City Lights")};
        QJsonArray items = pictures ? posters(count, m_server.origin()) : films(count);
        for (int i = 0; i < count; ++i) {
            QJsonObject item = items.at(i).toObject();
            item.insert(QStringLiteral("label"), titles.at(i));
            items[i] = item;
        }
        QJsonObject all{{QStringLiteral("title"), QStringLiteral("Silent films")},
                        {QStringLiteral("expires"), 60}};
        for (auto it = extra.begin(); it != extra.end(); ++it)
            all.insert(it.key(), it.value());
        return cardJson(QStringLiteral("poster_grid"), items, all);
    }

private Q_SLOTS:
    void initTestCase() {
        prepare();
        for (int i = 1; i <= 12; ++i)
            m_server.route(QStringLiteral("/poster/%1").arg(i), body(poster(i), "image/jpeg"));
        QFile file(m_config.path() + QStringLiteral("/settings.json"));
        QVERIFY(file.open(QIODevice::WriteOnly));
        file.write("{\"trusted_origins\": [\"" + m_server.origin().toUtf8() + "\"]}");
        file.close();
        m_settings = std::make_unique<SettingsStore>(m_config.path());
        m_context.network = &m_network;
        m_context.settings = m_settings.get();
        m_context.cards->select = [](const QString &, const std::function<void()> &failed) { failed(); };
        m_trusted = {m_server.origin()};
    }

    // One tile, six on a page, and twelve on two pages, with the second in focus.
    void cardGrid_data() { screens(); }

    void cardGrid() {
        QFETCH(QSize, screen);
        for (const bool pictures : {true, false}) {
            const QString kind = pictures ? QStringLiteral("grid") : QStringLiteral("grid-text");
            // Every picture is on the screen, whole and not stretched.
            const auto drawn = [pictures](QQuickItem *view) {
                const QList<QQuickItem *> images = namedItems(view, QStringLiteral("picture"));
                QVERIFY(!images.isEmpty());
                for (const QQuickItem *image : images) {
                    QCOMPARE(image->isVisible(), pictures);
                    if (!pictures)
                        continue;
                    const double width = image->property("paintedWidth").toDouble();
                    const double height = image->property("paintedHeight").toDouble();
                    QVERIFY2(height > 20 && qAbs(width * 1.5 - height) <= 2,
                             qPrintable(QStringLiteral("%1x%2").arg(width).arg(height)));
                }
            };
            shootCard(kind + QStringLiteral("-1"), screen, grid(1, pictures), drawn);
            shootCard(kind + QStringLiteral("-6"), screen, grid(6, pictures), drawn, false, 1);
            shootCard(kind + QStringLiteral("-12"), screen, grid(12, pictures), drawn, false, 7);
        }
        // A picture that is not there, one without a reference, a button, and a choice that failed.
        QJsonObject mixed = grid(
            5, true,
            {{QStringLiteral("actions"), QJsonArray{cardAction(QStringLiteral("Something else"), 'z')}}});
        QJsonArray items = mixed.value(QStringLiteral("items")).toArray();
        for (const char *key : {"image", "ref"}) {
            QJsonObject item = items.at(key[0] == 'i' ? 1 : 3).toObject();
            item.remove(QLatin1String(key));
            items[key[0] == 'i' ? 1 : 3] = item;
        }
        mixed.insert(QStringLiteral("items"), items);
        shootCard(QStringLiteral("grid-mixed"), screen, mixed, {}, false, 1, {}, true);
    }

    // As much as a grid may hold, also where there is hardly any room.
    void crowdedGrid_data() { screens(); }

    void crowdedGrid() {
        QFETCH(QSize, screen);
        const QString words = QStringLiteral("lorem ipsum dolor ").repeated(40);
        QJsonArray buttons;
        for (const char mark : {'w', 'x', 'y', 'z'})
            buttons.append(cardAction(words.left(40), mark));
        QJsonObject full = grid(12, true,
                                {{QStringLiteral("title"), words.left(200)},
                                 {QStringLiteral("summary"), words.left(500)},
                                 {QStringLiteral("page_size"), 8},
                                 {QStringLiteral("actions"), buttons}});
        QJsonArray items = full.value(QStringLiteral("items")).toArray();
        for (int i = 0; i < items.size(); ++i) {
            QJsonObject item = items.at(i).toObject();
            item.insert(QStringLiteral("label"), QString::number(i) + QLatin1Char(' ') + words.left(116));
            item.insert(QStringLiteral("detail"), words.left(80));
            items[i] = item;
        }
        full.insert(QStringLiteral("items"), items);
        shootCard(QStringLiteral("crowded-grid"), screen, full, {}, true, 2, {}, true);
        shootCard(QStringLiteral("crowded-grid-wide"), screen, full, {}, true, 2,
                  [](ShowSpec *spec) { spec->aspect = QStringLiteral("16:9"); });
        shootCard(QStringLiteral("crowded-grid-narrow"), screen, full, {}, true, 2,
                  [](ShowSpec *spec) { spec->width = 0.15; });
    }
};

QTEST_MAIN(CardGridScreenshotsTest)
#include "tst_cardgridscreenshots.moc"
