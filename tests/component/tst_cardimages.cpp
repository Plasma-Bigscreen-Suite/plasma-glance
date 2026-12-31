// The pictures on a card: the only thing a card can make Glance fetch. A server in this process, the real
// provider and, for what is on the screen, the real window.
#include "carddesk.h"
#include "cardspecs.h"
#include "fakehttpserver.h"
#include "overlaywindow.h"
#include "settingsstore.h"

#include <QBuffer>
#include <QElapsedTimer>
#include <QFile>
#include <QImageReader>
#include <QImageWriter>
#include <QNetworkAccessManager>
#include <QNetworkCookieJar>
#include <QQmlEngine>
#include <QQuickItem>
#include <QQuickView>
#include <QSemaphore>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>
#include <QThreadPool>
#include <QtEndian>

#include <memory>

using namespace testing;
using namespace glance;

namespace {

QByteArray encoded(const QSize &size, const char *format, const QColor &color = Qt::red) {
    QImage image(size, QImage::Format_RGB32);
    image.fill(color);
    QByteArray bytes;
    QBuffer buffer(&bytes);
    buffer.open(QIODevice::WriteOnly);
    return image.save(&buffer, format) ? bytes : QByteArray();
}

// A progressive JPEG of 7.8 million pixels that is decoded in this many passes, each of a few bytes.
QByteArray passes(int count) {
    QImage image(2800, 2800, QImage::Format_Grayscale8);
    image.fill(Qt::gray);
    QByteArray bytes;
    QBuffer buffer(&bytes);
    buffer.open(QIODevice::WriteOnly);
    QImageWriter writer(&buffer, "jpeg");
    writer.setProgressiveScanWrite(true);
    if (!writer.write(image))
        return {};
    // The last one again and again, before the marker of the end.
    const QByteArray last = bytes.sliced(bytes.lastIndexOf("\xff\xda")).chopped(2);
    const auto more = count - bytes.count("\xff\xda");
    return bytes.insert(bytes.size() - 2, last.repeated(more));
}

// Keeps every thread of the pool that decodes busy until it is released or gone.
class BusyPool {
public:
    BusyPool() {
        m_pool->setMaxThreadCount(1);
        m_pool->start([this] { m_gate.acquire(); });
    }
    ~BusyPool() {
        release();
        m_pool->waitForDone();
        m_pool->setMaxThreadCount(m_threads);
    }
    void release() { m_gate.release(); }

private:
    QThreadPool *m_pool = QThreadPool::globalInstance();
    int m_threads = m_pool->maxThreadCount();
    QSemaphore m_gate;
};

// A PNG that says it is this large; nothing else in it is.
QByteArray claiming(quint32 width, quint32 height) {
    QByteArray png = encoded(QSize(1, 1), "PNG");
    // The size is at byte 16; the checksum of its chunk, from byte 12 on, at byte 29.
    qToBigEndian(width, png.data() + 16);
    qToBigEndian(height, png.data() + 20);
    quint32 crc = 0xffffffff;
    for (int i = 12; i < 29; ++i) {
        crc ^= quint8(png.at(i));
        for (int bit = 0; bit < 8; ++bit)
            crc = (crc >> 1) ^ (crc & 1 ? 0xedb88320 : 0);
    }
    qToBigEndian(~crc, png.data() + 29);
    return png;
}

} // namespace

class CardImagesTest : public QObject {
    Q_OBJECT

private:
    // A poster card, shown with the keyboard; `items` from posters().
    std::unique_ptr<ContentProvider> card(const QJsonArray &items, const QJsonObject &extra = {}) {
        QJsonObject more{{QStringLiteral("expires"), 60}};
        for (auto it = extra.begin(); it != extra.end(); ++it)
            more.insert(it.key(), it.value());
        spec = cardSpec(cardJson(QStringLiteral("poster_grid"), items, more), Presentation::Interactive,
                        settings->settings().trustedOrigins);
        ProviderContext context;
        context.network = &network;
        context.settings = settings.get();
        context.cards = desk;
        return cardProvider(spec, context);
    }

    static QStringList pictures(const ContentProvider &provider) {
        return provider.property("pictures").toStringList();
    }

    void trust(const QString &origin) {
        QFile file(dir.path() + QStringLiteral("/settings.json"));
        QVERIFY(file.open(QIODevice::WriteOnly | QIODevice::Truncate));
        file.write("{\"trusted_origins\": [\"" + origin.toUtf8() + "\"]}");
        file.close();
        settings = std::make_unique<SettingsStore>(dir.path());
    }

    // The tiles in `window`, once the view is there.
    static QList<QQuickItem *> tiles(const QuickOverlayWindow &window) {
        const auto *grid = window.view()->rootObject()->findChild<QQuickItem *>(QStringLiteral("tiles"));
        QList<QQuickItem *> tiles;
        const QList<QQuickItem *> children = grid ? grid->childItems() : QList<QQuickItem *>();
        for (QQuickItem *child : children) {
            if (child->property("entry").isValid())
                tiles.append(child);
        }
        return tiles;
    }

    std::shared_ptr<CardDesk> desk;
    QTemporaryDir dir;
    ShowSpec spec;
    QNetworkAccessManager network;
    std::unique_ptr<FakeHttpServer> server;
    std::unique_ptr<SettingsStore> settings;

private Q_SLOTS:
    void init() {
        desk = std::make_shared<CardDesk>();
        server = std::make_unique<FakeHttpServer>();
        trust(server->origin());
    }

    void imageFromTrustedOriginIsShown() {
        // The server offers a cookie and has a sign-in from elsewhere; neither goes with the request.
        HttpResponse picture = body(encoded(QSize(200, 300), "PNG"), "image/png");
        picture.headers.emplaceBack("Set-Cookie", "seen=1");
        server->route(QStringLiteral("/poster/1"), picture);
        server->route(QStringLiteral("/poster/2"), picture);
        const auto provider = card(posters(2, server->origin()));
        QCOMPARE(provider->status(), QStringLiteral("ready"));
        QuickOverlayWindow window;
        window.view()->engine()->addImageProvider(QStringLiteral("card"), new CardImages(desk->pictures));
        window.view()->resize(960, provider->autoHeight());
        window.setContent(provider.get(), spec, Presentation::Interactive, 0, 1.0);
        window.show();
        QTRY_COMPARE(pictures(*provider).count(QString()), 0);
        QVERIFY(pictures(*provider).first().startsWith(QStringLiteral("image://card/")));
        QTRY_COMPARE(tiles(window).size(), 2);
        const auto *shown = tiles(window).first()->findChild<QQuickItem *>(QStringLiteral("picture"));
        QVERIFY(shown);
        QTRY_VERIFY(shown->isVisible() && shown->property("paintedWidth").toDouble() > 10);
        const QPointF middle = shown->mapToScene(QPointF(shown->width() / 2, shown->height() / 2));
        QTRY_COMPARE(window.view()->grabWindow().pixelColor(middle.toPoint()), QColor(Qt::red));
        QCOMPARE(server->heads.size(), 2);
        for (const QByteArray &head : std::as_const(server->heads)) {
            for (const char *name : {"cookie:", "authorization:", "referer:"})
                QVERIFY2(!head.toLower().contains(name), head.constData());
        }
        QVERIFY(network.cookieJar()->cookiesForUrl(server->url(QStringLiteral("/"))).isEmpty());
        // Nothing is stored either.
        QVERIFY(!network.cache());
        window.clearContent();
    }

    void untrustedOrFailedImageLeavesTextTile_data() {
        QTest::addColumn<HttpResponse>("answer");
        QTest::addColumn<bool>("trusted");
        const HttpResponse good = body(encoded(QSize(20, 30), "PNG"), "image/png");
        QTest::newRow("untrusted") << good << false;
        HttpResponse missing = good;
        missing.status = 404;
        QTest::newRow("404 with a picture") << missing << true;
        // Also to an address that is trusted.
        QTest::newRow("redirect") << redirect(QStringLiteral("/poster/2")) << true;
        QTest::newRow("not a picture") << body("hello", "image/png") << true;
        QTest::newRow("cut short") << body(encoded(QSize(20, 30), "PNG").left(20), "image/png") << true;
        QTest::newRow("svg") << body("<svg xmlns=\"http://www.w3.org/2000/svg\" width=\"9\" height=\"9\"/>",
                                     "image/svg+xml")
                             << true;
        QTest::newRow("gif") << body("GIF89a\x01", "image/gif") << true;
        HttpResponse slow;
        slow.hang = true;
        QTest::newRow("no answer in 2 s") << slow << true;
        HttpResponse stalled = body(good.chunks.first().left(30), "image/png");
        stalled.keepOpen = true;
        QTest::newRow("stalls") << stalled << true;
    }

    void untrustedOrFailedImageLeavesTextTile() {
        QFETCH(HttpResponse, answer);
        QFETCH(bool, trusted);
        server->route(QStringLiteral("/poster/1"), answer);
        server->route(QStringLiteral("/poster/2"), body(encoded(QSize(20, 30), "PNG"), "image/png"));
        // The same machine, but "localhost" is not on the list.
        QString origin = server->origin();
        if (!trusted)
            origin.replace(QStringLiteral("127.0.0.1"), QStringLiteral("localhost"));
        QElapsedTimer time;
        time.start();
        const auto provider = card(posters(1, origin));
        if (trusted) {
            QTRY_COMPARE(server->requested, QStringList{QStringLiteral("/poster/1")});
            // Its request ends by itself.
            QTRY_COMPARE_WITH_TIMEOUT(server->open(), 0, 4000);
            QVERIFY(time.elapsed() < 3500);
        }
        QTest::qWait(100);
        QCOMPARE(server->requested.size(), trusted ? 1 : 0);
        // The card is as good as any other.
        QCOMPARE(provider->status(), QStringLiteral("ready"));
        QCOMPARE(pictures(*provider), QStringList{QString()});
        QCOMPARE(desk->pictures->size(), 0);
        QuickOverlayWindow window;
        window.view()->resize(960, provider->autoHeight());
        window.setContent(provider.get(), spec, Presentation::Interactive, 0, 1.0);
        window.show();
        QTRY_COMPARE(tiles(window).size(), 1);
        QVERIFY(!tiles(window).first()->findChild<QQuickItem *>(QStringLiteral("picture"))->isVisible());
        window.clearContent();
    }

    // The list is asked again when a picture is due, which can be long after the card came.
    void trustThatWasTakenBack() {
        const QJsonArray items = posters(1, server->origin());
        const QString origin = server->origin();
        const auto first = card(items);
        QTRY_COMPARE(server->requested.size(), 1);
        first->stop();
        trust(QStringLiteral("http://127.0.0.1:1"));
        CardArtwork later(&network, settings.get(), desk->pictures);
        later.load(0, QUrl(origin + QStringLiteral("/poster/1")));
        QTest::qWait(200);
        QCOMPARE(server->requested.size(), 1);
    }

    void imageLargerThanLimitIsDropped() {
        QByteArray most = encoded(QSize(20, 30), "PNG");
        most.append(QByteArray(kMaxCardImageBytes - most.size(), '\0'));
        QCOMPARE(most.size(), 256 * 1024);
        server->route(QStringLiteral("/poster/1"), body(most, "image/png"));
        server->route(QStringLiteral("/poster/2"), body(most + '\0', "image/png"));
        // One that never ends is cut off while it comes, long before its time is over.
        HttpResponse endless = body(most.left(64 * 1024), "image/png");
        endless.repeat = true;
        server->route(QStringLiteral("/poster/3"), endless);
        QElapsedTimer time;
        time.start();
        const auto provider = card(posters(3, server->origin()));
        QTRY_VERIFY(server->requested.size() == 3 && server->open() == 0);
        QVERIFY(time.elapsed() < kCardImageTimeoutMs);
        QTRY_VERIFY(!pictures(*provider).first().isEmpty());
        QTest::qWait(100);
        QCOMPARE(pictures(*provider).count(QString()), 2);
    }

    // Four at once and no more; when the card goes, every transfer ends and every picture is forgotten.
    void imagesStopWithTheProvider() {
        HttpResponse slow;
        slow.hang = true;
        for (int i = 2; i <= 8; ++i)
            server->route(QStringLiteral("/poster/%1").arg(i), slow);
        server->route(QStringLiteral("/poster/1"), body(encoded(QSize(20, 30), "PNG"), "image/png"));
        for (const bool byStop : {true, false}) {
            server->requested.clear();
            auto provider = card(posters(8, server->origin()), {{QStringLiteral("page_size"), 8}});
            QTRY_COMPARE(server->requested.size(), 5);
            QTRY_COMPARE(server->open(), kCardImagesAtOnce);
            QTRY_COMPARE(desk->pictures->size(), 1);
            QCOMPARE(server->open(), kCardImagesAtOnce);
            if (byStop)
                provider->stop();
            else
                provider.reset();
            QTRY_COMPARE(server->open(), 0);
            QCOMPARE(desk->pictures->size(), 0);
            QTest::qWait(200);
            QCOMPARE(server->requested.size(), 5);
        }
    }

    // Not on the thread that draws and takes the keys, which goes on while a picture waits for its turn.
    void decodedAwayFromTheGuiThread() {
        server->route(QStringLiteral("/poster/1"), body(encoded(QSize(20, 30), "PNG"), "image/png"));
        BusyPool pool;
        const auto provider = card(posters(1, server->origin()));
        QTRY_VERIFY(server->requested.size() == 1 && server->open() == 0);
        QTest::qWait(200);
        QCOMPARE(pictures(*provider), QStringList{QString()});
        QCOMPARE(desk->pictures->size(), 0);
        pool.release();
        QTRY_VERIFY(!pictures(*provider).first().isEmpty());
        QCOMPARE(desk->pictures->size(), 1);
    }

    // The card goes between the last byte of a picture and the end of its decoding.
    void cardThatGoesWhileAPictureIsDecoded() {
        server->route(QStringLiteral("/poster/1"), body(encoded(QSize(20, 30), "PNG"), "image/png"));
        for (const bool byStop : {true, false}) {
            server->requested.clear();
            {
                BusyPool pool;
                auto provider = card(posters(1, server->origin()));
                QTRY_VERIFY(server->requested.size() == 1 && server->open() == 0);
                QTest::qWait(200);
                QSignalSpy changed(provider.get(), SIGNAL(picturesChanged()));
                QVERIFY(changed.isValid());
                if (byStop)
                    provider->stop();
                else
                    provider.reset();
                pool.release();
                QThreadPool::globalInstance()->waitForDone();
                QTest::qWait(100);
                QCOMPARE(changed.size(), 0);
            }
            QCOMPARE(desk->pictures->size(), 0);
        }
    }

    // A picture of few bytes can take a minute to decode. It is not begun, and the next one has its turn.
    void imageOfTooManyPassesIsDropped() {
        QByteArray slow = passes(9000);
        QVERIFY2(slow.size() > 100 * 1024 && slow.size() <= kMaxCardImageBytes,
                 qPrintable(QString::number(slow.size())));
        for (int i = 1; i <= kCardImagesAtOnce; ++i)
            server->route(QStringLiteral("/poster/%1").arg(i), body(slow, "image/jpeg"));
        server->route(QStringLiteral("/poster/5"), body(encoded(QSize(20, 30), "PNG"), "image/png"));
        const auto provider = card(posters(5, server->origin()));
        QTRY_VERIFY_WITH_TIMEOUT(!pictures(*provider).last().isEmpty(), 5000);
        QCOMPARE(pictures(*provider).count(QString()), kCardImagesAtOnce);
        QThreadPool::globalInstance()->waitForDone();
        QCOMPARE(desk->pictures->size(), 1);
    }

    // A page's pictures are fetched when it is turned to, once.
    void picturesOfThePage() {
        for (int i = 1; i <= 3; ++i)
            server->route(QStringLiteral("/poster/%1").arg(i),
                          body(encoded(QSize(20, 30), "PNG"), "image/png"));
        const auto provider = card(posters(3, server->origin()), {{QStringLiteral("page_size"), 2}});
        QTRY_COMPARE(pictures(*provider).count(QString()), 0);
        const QStringList first = pictures(*provider);
        QCOMPARE(server->requested.size(), 2);
        QVERIFY(provider->handleKey(Qt::Key_Down));
        QVERIFY(provider->handleKey(Qt::Key_Down));
        QCOMPARE(pictures(*provider).size(), 1);
        QTRY_COMPARE(pictures(*provider).count(QString()), 0);
        QVERIFY(provider->handleKey(Qt::Key_Up));
        QCOMPARE(pictures(*provider), first);
        QTest::qWait(100);
        QCOMPARE(server->requested.size(), 3);
        // Another card never shows them.
        const auto other = card(posters(2, server->origin()));
        QTRY_COMPARE(pictures(*other).count(QString()), 0);
        QVERIFY(!first.contains(pictures(*other).first()));
    }

    void decoding() {
        QCOMPARE(decodeCardImage(encoded(QSize(40, 60), "PNG")).size(), QSize(40, 60));
        QCOMPARE(decodeCardImage(encoded(QSize(40, 60), "JPEG")).size(), QSize(40, 60));
        if (QImageReader::supportedImageFormats().contains("webp"))
            QCOMPARE(decodeCardImage(encoded(QSize(40, 60), "WEBP")).size(), QSize(40, 60));
        // A WebP header with nothing behind it is no picture, with or without the plugin.
        QVERIFY(decodeCardImage(QByteArray("RIFF\0\0\0\0WEBPVP8 \0\0\0\0", 20)).isNull());
        // Smaller than it was, in its shape.
        QCOMPARE(decodeCardImage(encoded(QSize(1400, 2100), "JPEG")).size(), QSize(682, 1024));
        QCOMPARE(decodeCardImage(encoded(QSize(4096, 2), "PNG")).size(), QSize(1024, 1));
        // More pixels than are ever decoded, by what the file says.
        QByteArray large = claiming(4097, 10);
        QBuffer buffer(&large);
        QCOMPARE(QImageReader(&buffer, "png").size(), QSize(4097, 10));
        QVERIFY(decodeCardImage(claiming(4097, 10)).isNull());
        QVERIFY(decodeCardImage(claiming(4096, 1954)).isNull());
        QVERIFY(decodeCardImage(QByteArray()).isNull());
        QVERIFY(decodeCardImage(encoded(QSize(40, 60), "BMP")).isNull());
        QVERIFY(decodeCardImage("RIFF....WAVE").isNull());
        // As many passes as there may be, and one more.
        QElapsedTimer time;
        time.start();
        QCOMPARE(decodeCardImage(passes(kMaxCardImageScans)).size(), QSize(1024, 1024));
        qInfo() << "written and decoded in" << time.elapsed() << "ms";
        QVERIFY(decodeCardImage(passes(kMaxCardImageScans + 1)).isNull());
    }

    void imageProvider() {
        auto pictures = std::make_shared<CardPictures>();
        QImage image(100, 150, QImage::Format_ARGB32_Premultiplied);
        image.fill(Qt::blue);
        pictures->insert(QStringLiteral("1/0"), image);
        CardImages images(pictures);
        QSize size;
        QCOMPARE(images.requestImage(QStringLiteral("1/0"), &size, QSize()).size(), QSize(100, 150));
        QCOMPARE(images.requestImage(QStringLiteral("1/0"), &size, QSize(500, 500)).size(), QSize(100, 150));
        QCOMPARE(images.requestImage(QStringLiteral("1/0"), &size, QSize(60, 60)).size(), QSize(40, 60));
        QCOMPARE(size, QSize(100, 150));
        // Forgotten while a view still asks: nothing to see, and no complaint.
        pictures->remove(QStringLiteral("1/0"));
        const QImage none = images.requestImage(QStringLiteral("1/0"), &size, QSize());
        QCOMPARE(none.pixelColor(0, 0).alpha(), 0);
    }
};

QTEST_MAIN(CardImagesTest)
#include "tst_cardimages.moc"
