#include "fakehttpserver.h"
#include "fakemedia.h"
#include "providers/cameraprovider.h"
#include "providers/camerasprovider.h"
#include "settingsstore.h"

#include <QBuffer>
#include <QFile>
#include <QNetworkAccessManager>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>
#include <QVideoFrame>

using namespace testing;
using namespace glance;

namespace {

// A generated square test picture (no camera image), encoded as JPEG.
QByteArray squareJpeg(int side) {
    QImage image(side, side, QImage::Format_RGB32);
    image.fill(QColor(0x30, 0x60, 0x90));
    QByteArray bytes;
    QBuffer buffer(&bytes);
    buffer.open(QIODevice::WriteOnly);
    image.save(&buffer, "JPEG");
    return bytes;
}

QByteArray jpeg() {
    QFile file(qEnvironmentVariable("GLANCE_SOURCE_DIR") + QStringLiteral("/tests/fixtures/frame.jpg"));
    return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray();
}

} // namespace

class CameraProviderTest : public QObject {
    Q_OBJECT

private:
    Camera camera(const QStringList &kinds, const QString &prefix = QStringLiteral("/bad")) {
        Camera camera;
        camera.entity = QStringLiteral("camera.door");
        camera.title = QStringLiteral("Door");
        camera.snapshotInterval = 1;
        for (const QString &kind : kinds)
            camera.sources.append({kind, server.url(prefix + QLatin1Char('-') + kind)});
        return camera;
    }

    std::unique_ptr<CameraProvider> provider(const Camera &camera, bool wantsSound = false,
                                             bool fitted = false) {
        ProviderContext context;
        context.network = &network;
        context.settings = settings.get();
        if (withClock)
            context.clock = [this] { return now; };
        context.media = [this](QObject *parent) -> MediaBackend * {
            backend = new FakeMediaBackend(parent);
            return backend;
        };
        auto made = std::make_unique<CameraProvider>(camera, wantsSound, context, nullptr, fitted);
        // Waits of a fiftieth: 1 s backoff -> 20 ms, 8 s first frame -> 160 ms.
        made->scaleDelay = [](int ms) { return ms / 50; };
        return made;
    }

    QTemporaryDir dir;
    QNetworkAccessManager network;
    FakeHttpServer server;
    std::unique_ptr<SettingsStore> settings;
    QPointer<FakeMediaBackend> backend;
    bool withClock = false;
    qint64 now = 1'700'000'000'000;

private Q_SLOTS:
    void initTestCase() {
        QFile file(dir.path() + QStringLiteral("/settings.json"));
        QVERIFY(file.open(QIODevice::WriteOnly));
        file.write("{\"trusted_origins\": [\"" + server.origin().toUtf8() + "\"]}");
        file.close();
        settings = std::make_unique<SettingsStore>(dir.path());
        server.route(QStringLiteral("/good-snapshot"), body(jpeg(), "image/jpeg"));
        server.route(QStringLiteral("/square-snapshot"), body(squareJpeg(600), "image/jpeg"));
    }

    void init() {
        clearCalls();
        withClock = false;
    }

    void asksAgainWhenSignedUrlsExpire() {
        HttpResponse refused;
        refused.status = 403;
        server.route(QStringLiteral("/signed-mjpeg"), refused);
        refused.status = 401;
        server.route(QStringLiteral("/signed-snapshot"), refused);
        auto cam = provider(
            camera({QStringLiteral("mjpeg"), QStringLiteral("snapshot")}, QStringLiteral("/signed")));
        QSignalSpy expired(cam.get(), &ContentProvider::sourcesExpired);
        cam->start();
        QTRY_COMPARE(expired.size(), 1);
        // The next round fails the same way: asked again (the service limits how often).
        QTRY_COMPARE(expired.size(), 2);
        cam->stop();
    }

    void unreachableIsNotExpiredAtFirst() {
        withClock = true;
        auto cam = provider(camera({QStringLiteral("mjpeg"), QStringLiteral("snapshot")}));
        QSignalSpy expired(cam.get(), &ContentProvider::sourcesExpired);
        cam->start();
        // 404s: a round fails, nothing expired yet.
        QTRY_COMPARE(cam->status(), QStringLiteral("error"));
        QCOMPARE(expired.size(), 0);
        // A minute on, a failing round means the signed URLs may have run out.
        now += kSignedUrlsSuspectMs;
        QTRY_COMPARE(expired.size(), 1);
        cam->stop();
    }

    void expiryRelayedByTheGrid() {
        HttpResponse refused;
        refused.status = 410;
        server.route(QStringLiteral("/gone-snapshot"), refused);
        ProviderContext context;
        context.network = &network;
        context.settings = settings.get();
        CamerasProvider grid({camera({QStringLiteral("snapshot")}, QStringLiteral("/gone")),
                              camera({QStringLiteral("snapshot")}, QStringLiteral("/good"))},
                             context);
        QSignalSpy expired(&grid, &ContentProvider::sourcesExpired);
        grid.start();
        QTRY_VERIFY(expired.size() >= 1);
        grid.stop();
    }

    void hlsThenMjpegThenSnapshot() {
        auto cam =
            provider(camera({QStringLiteral("hls"), QStringLiteral("mjpeg"), QStringLiteral("snapshot")}));
        QCOMPARE(cam->view().fileName(), QStringLiteral("CameraView.qml"));
        QCOMPARE(cam->title(), QStringLiteral("Door"));
        cam->setPresentation(Presentation::Passive);
        cam->start();
        QCOMPARE(cam->currentKind(), QStringLiteral("hls"));
        QVERIFY(backend);
        Q_EMIT backend->failed(QStringLiteral("decode"));
        QTRY_COMPARE(cam->currentKind(), QStringLiteral("mjpeg"));
        // 404 from the server; then the snapshot, also 404 twice.
        QTRY_COMPARE(cam->currentKind(), QStringLiteral("snapshot"));
        QCOMPARE(cam->status(), QStringLiteral("loading"));
        // A full round failed with nothing shown: the error state while waiting.
        QTRY_COMPARE(cam->status(), QStringLiteral("error"));
        QCOMPARE(cam->errorText(), QStringLiteral("The camera is not reachable"));
        QTRY_COMPARE(cam->currentKind(), QStringLiteral("hls"));
        cam->stop();
        QCOMPARE(cam->currentKind(), QString());
    }

    void recoversAndKeepsLastPicture() {
        auto cam =
            provider(camera({QStringLiteral("hls"), QStringLiteral("snapshot")}, QStringLiteral("/good")));
        QVideoSink view;
        cam->setSink(&view);
        cam->setSink(&view);
        cam->start();
        backend->deliver(QSize(16, 9));
        QCOMPARE(cam->status(), QStringLiteral("ready"));
        QCOMPARE(view.videoFrame().size(), QSize(16, 9));
        // The stream drops: the picture stays while the snapshot takes over.
        Q_EMIT backend->ended();
        QCOMPARE(cam->status(), QStringLiteral("ready"));
        QCOMPARE(view.videoFrame().size(), QSize(16, 9));
        QTRY_COMPARE(view.videoFrame().size(), QSize(64, 36));
        QCOMPARE(cam->currentKind(), QStringLiteral("snapshot"));
        // A view that loads later gets the last picture at once.
        QVideoSink late;
        QSignalSpy changed(cam.get(), &CameraProvider::sinkChanged);
        cam->setSink(&late);
        QCOMPARE(changed.size(), 1);
        QCOMPARE(cam->sink(), &late);
        QCOMPARE(late.videoFrame().size(), QSize(64, 36));
        cam->stop();
    }

    void backoffAfterFullRoundAndReset() {
        auto cam = provider(camera({QStringLiteral("hls")}));
        cam->start();
        QPointer<FakeMediaBackend> first = backend;
        Q_EMIT backend->failed(QStringLiteral("decode"));
        QCOMPARE(cam->status(), QStringLiteral("error"));
        QCOMPARE(cam->currentKind(), QString());
        // Backoff of 1 s, scaled: the stream is tried again.
        QTRY_VERIFY(backend && backend != first);
        backend->deliver();
        QCOMPARE(cam->status(), QStringLiteral("ready"));
        backend->deliver();
        QCOMPARE(cam->status(), QStringLiteral("ready"));
    }

    void firstFrameTimeout() {
        auto cam = provider(camera({QStringLiteral("hls")}));
        cam->start();
        QPointer<FakeMediaBackend> first = backend;
        QTRY_VERIFY(backend != first);
        QCOMPARE(cam->status(), QStringLiteral("error"));
    }

    void mutedUnlessFullscreenAndAsked() {
        auto quiet = provider(camera({QStringLiteral("hls")}), false);
        quiet->setPresentation(Presentation::Fullscreen);
        QVERIFY(quiet->muted());
        auto loud = provider(camera({QStringLiteral("hls")}), true);
        loud->setPresentation(Presentation::Passive);
        loud->start();
        QVERIFY(backend->muted);
        loud->setPresentation(Presentation::Fullscreen);
        QVERIFY(!loud->muted());
        QVERIFY(!backend->muted);
        loud->setPresentation(Presentation::Interactive);
        QVERIFY(backend->muted);
    }

    void noSourcesIsAnError() {
        auto cam = provider(camera({}));
        cam->start();
        QCOMPARE(cam->status(), QStringLiteral("error"));
    }

    void stopReleasesEverything() {
        auto cam = provider(camera({QStringLiteral("mjpeg")}, QStringLiteral("/hang")));
        HttpResponse hang;
        hang.hang = true;
        server.route(QStringLiteral("/hang-mjpeg"), hang);
        cam->start();
        QTRY_VERIFY(server.requested.contains(QStringLiteral("/hang-mjpeg")));
        cam->stop();
        QTRY_COMPARE(server.open(), 0);
        QTest::qWait(100);
        QCOMPARE(cam->status(), QStringLiteral("loading"));
    }

    void destroyedWhileRunning() {
        auto cam = provider(camera({QStringLiteral("hls")}));
        cam->start();
        QPointer<FakeMediaBackend> player = backend;
        cam.reset();
        QVERIFY(!player || !player->playing);
    }

    // The size the picture is seen at, from the stream and from snapshots, told once per change.
    void pictureSizeFromTheStream() {
        auto cam = provider(camera({QStringLiteral("hls")}));
        QSignalSpy changed(cam.get(), &ContentProvider::pictureSizeChanged);
        cam->start();
        QVERIFY(cam->pictureSize().isEmpty());
        backend->deliver(QSize(1024, 1024));
        QCOMPARE(cam->pictureSize(), QSize(1024, 1024));
        QCOMPARE(changed.size(), 1);
        backend->deliver(QSize(1024, 1024));
        QCOMPARE(changed.size(), 1);
        backend->deliver(QSize(640, 480));
        QCOMPARE(cam->pictureSize(), QSize(640, 480));
        QCOMPARE(changed.size(), 2);
        // An empty frame (a player that stops) is passed on but changes no size.
        backend->sink->setVideoFrame(QVideoFrame());
        QCOMPARE(cam->pictureSize(), QSize(640, 480));
        cam->stop();
    }

    void pictureSizeFromSnapshots() {
        auto cam = provider(camera({QStringLiteral("snapshot")}, QStringLiteral("/square")));
        QSignalSpy changed(cam.get(), &ContentProvider::pictureSizeChanged);
        cam->start();
        QTRY_COMPARE(cam->pictureSize(), QSize(600, 600));
        QCOMPARE(changed.size(), 1);
        cam->stop();
    }

    // The name goes in a strip below the picture of a card in the picture's shape.
    void titleStrip() {
        auto cam = provider(camera({QStringLiteral("hls")}), false, true);
        QSignalSpy changed(cam.get(), &CameraProvider::layoutChanged);
        QVERIFY(!cam->titleBelow());
        cam->setPresentation(Presentation::Passive);
        QCOMPARE(changed.size(), 0);
        cam->setScreen(QSize(1920, 1080), 0.05);
        QVERIFY(cam->titleBelow());
        QCOMPARE(cam->titleHeight(), 48);
        cam->setScreen(QSize(1280, 720), 0.05);
        QCOMPARE(cam->titleHeight(), 32);
        // Fullscreen: the name lies over the bars.
        cam->setPresentation(Presentation::Fullscreen);
        QVERIFY(!cam->titleBelow());
        QCOMPARE(changed.size(), 3);
        // A cell of a grid, and a camera without a name, have no strip.
        auto cell = provider(camera({QStringLiteral("hls")}));
        cell->setScreen(QSize(1920, 1080), 0.05);
        QVERIFY(!cell->titleBelow());
        Camera nameless = camera({QStringLiteral("hls")});
        nameless.title.clear();
        auto plain = provider(nameless, false, true);
        plain->setScreen(QSize(1920, 1080), 0.05);
        QCOMPARE(plain->titleHeight(), 0);
    }

    // A camera that shows nothing for two minutes gives up instead of retrying for ever.
    void givesUpWhenNothingComes() {
        withClock = true;
        auto cam = provider(camera({QStringLiteral("snapshot")}));
        QSignalSpy gaveUp(cam.get(), &ContentProvider::gaveUp);
        cam->start();
        QTRY_COMPARE(cam->status(), QStringLiteral("error"));
        QCOMPARE(gaveUp.size(), 0);
        server.requested.clear();
        now += kCameraGiveUpMs;
        QTRY_COMPARE(gaveUp.size(), 1);
        QCOMPARE(cam->status(), QStringLiteral("error"));
        QCOMPARE(cam->currentKind(), QString());
        // No more tries.
        const qsizetype tries = server.requested.size();
        QTest::qWait(200);
        QCOMPARE(server.requested.size(), tries);
    }

    // Each picture starts the two minutes again: a stream that drops after an hour retries.
    void picturesKeepItAlive() {
        withClock = true;
        auto cam = provider(camera({QStringLiteral("hls")}));
        QSignalSpy gaveUp(cam.get(), &ContentProvider::gaveUp);
        cam->start();
        now += 3600 * 1000;
        backend->deliver();
        now += kCameraGiveUpMs - 1;
        QPointer<FakeMediaBackend> first = backend;
        Q_EMIT backend->failed(QStringLiteral("network"));
        QTRY_VERIFY(backend && backend != first);
        QCOMPARE(gaveUp.size(), 0);
        cam->stop();
    }
};

QTEST_MAIN(CameraProviderTest)
#include "tst_cameraprovider.moc"
