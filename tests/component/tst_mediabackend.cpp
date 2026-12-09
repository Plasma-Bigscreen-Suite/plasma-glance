// The real player (QMediaPlayer, FFmpeg backend) against the HLS fixture on the local HTTP
// server. Muted throughout; under the offscreen platform nothing is shown.
#include "fakehttpserver.h"
#include "media/mediabackend.h"

#include <QFile>
#include <QImage>
#include <QMediaFormat>
#include <QSignalSpy>
#include <QTest>
#include <QVideoFrame>
#include <QVideoSink>

using namespace testing;
using glance::QtMediaBackend;

namespace {

QByteArray fixture(const QString &name) {
    QFile file(qEnvironmentVariable("GLANCE_SOURCE_DIR") + QStringLiteral("/tests/fixtures/hls/") + name);
    return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray();
}

} // namespace

class MediaBackendTest : public QObject {
    Q_OBJECT

private:
    FakeHttpServer server;

private Q_SLOTS:
    void initTestCase() {
        QVERIFY(!fixture(QStringLiteral("index.m3u8")).isEmpty());
        server.route(QStringLiteral("/index.m3u8"),
                     body(fixture(QStringLiteral("index.m3u8")), "application/vnd.apple.mpegurl"));
        HttpResponse hang;
        hang.hang = true;
        server.route(QStringLiteral("/hang.m3u8"), hang);
        server.route(QStringLiteral("/index0.ts"), body(fixture(QStringLiteral("index0.ts")), "video/mp2t"));
    }

    void playsFixture() {
        QtMediaBackend backend;
        QVideoSink sink;
        QSignalSpy first(&backend, &glance::MediaBackend::firstFrame);
        QSignalSpy failed(&backend, &glance::MediaBackend::failed);
        QSignalSpy ended(&backend, &glance::MediaBackend::ended);
        backend.play(server.url(QStringLiteral("/index.m3u8")), &sink, true);
        backend.setMuted(true);
        QVERIFY2(first.wait(20000),
                 qPrintable(failed.isEmpty() ? QString() : failed.first().first().toString()));
        QCOMPARE(sink.videoFrame().size(), QSize(64, 36));
        // Two seconds of video, then the end.
        QVERIFY(ended.wait(20000));
        QCOMPARE(failed.size(), 0);
    }

    // Pausing, playing on and seeking the real player; nothing happens before it plays.
    void pauseAndSeek() {
        QtMediaBackend backend;
        QVideoSink sink;
        backend.setPaused(true);
        backend.seekBy(1000);
        QSignalSpy first(&backend, &glance::MediaBackend::firstFrame);
        QSignalSpy progress(&backend, &glance::MediaBackend::progress);
        QSignalSpy ended(&backend, &glance::MediaBackend::ended);
        backend.play(server.url(QStringLiteral("/index.m3u8")), &sink, true);
        QVERIFY(first.wait(20000));
        // Playing reports where it is.
        QTRY_VERIFY_WITH_TIMEOUT(!progress.isEmpty(), 10000);
        backend.setPaused(true);
        backend.seekBy(-60000);
        QVERIFY(progress.last().at(0).toLongLong() >= 0);
        QTest::qWait(2500);
        // Paused: the two-second clip has not ended.
        QCOMPARE(ended.size(), 0);
        backend.setPaused(false);
        QVERIFY(ended.wait(20000));
    }

    void missingPlaylistFails() {
        QtMediaBackend backend;
        QVideoSink sink;
        QSignalSpy failed(&backend, &glance::MediaBackend::failed);
        backend.play(server.url(QStringLiteral("/missing.m3u8")), &sink, true);
        QVERIFY(failed.wait(20000));
        QVERIFY(failed.first().first().toString() == QStringLiteral("network") ||
                failed.first().first().toString() == QStringLiteral("decode"));
    }

    void emptyFrameIsNotAPicture() {
        QtMediaBackend backend;
        QVideoSink sink;
        QImage image(8, 8, QImage::Format_RGB32);
        image.fill(Qt::black);
        sink.setVideoFrame(QVideoFrame(image));
        QSignalSpy first(&backend, &glance::MediaBackend::firstFrame);
        // Nothing listens at this path: only the cleared frame reaches the sink.
        backend.play(server.url(QStringLiteral("/hang.m3u8")), &sink, true);
        sink.setVideoFrame(QVideoFrame());
        QCOMPARE(first.size(), 0);
        backend.stop();
    }

    void stopIsSafe() {
        QtMediaBackend backend;
        QVideoSink sink;
        QSignalSpy ended(&backend, &glance::MediaBackend::ended);
        backend.stop();
        backend.play(server.url(QStringLiteral("/index.m3u8")), &sink, true);
        backend.stop();
        backend.stop();
        QTest::qWait(500);
        QCOMPARE(ended.size(), 0);
    }
};

QTEST_MAIN(MediaBackendTest)
#include "tst_mediabackend.moc"
