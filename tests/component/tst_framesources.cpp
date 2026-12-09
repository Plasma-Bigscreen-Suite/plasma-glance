// The three camera sources against the local HTTP server and the fake media backend.
#include "fakehttpserver.h"
#include "fakemedia.h"
#include "media/hlssource.h"
#include "media/mjpegsource.h"
#include "media/snapshotsource.h"

#include <QBuffer>
#include <QFile>
#include <QNetworkAccessManager>
#include <QSignalSpy>
#include <QTest>

using namespace testing;
using namespace glance;

namespace {

QByteArray jpeg(const QSize &size = QSize(64, 36)) {
    QFile file(qEnvironmentVariable("GLANCE_SOURCE_DIR") + QStringLiteral("/tests/fixtures/frame.jpg"));
    if (size == QSize(64, 36) && file.open(QIODevice::ReadOnly))
        return file.readAll();
    QImage image(size, QImage::Format_RGB32);
    image.fill(Qt::blue);
    QByteArray bytes;
    QBuffer buffer(&bytes);
    buffer.open(QIODevice::WriteOnly);
    image.save(&buffer, "JPEG");
    return bytes;
}

QByteArray part(const QByteArray &picture) {
    return "--frame\r\nContent-Type: image/jpeg\r\n\r\n" + picture + "\r\n";
}

HttpResponse mjpeg(const QList<QByteArray> &chunks, int delayMs = 20) {
    HttpResponse response;
    response.headers = {{"Content-Type", "multipart/x-mixed-replace;boundary=frame"}};
    response.chunks = chunks;
    response.delayMs = delayMs;
    return response;
}

} // namespace

class FrameSourcesTest : public QObject {
    Q_OBJECT

private:
    QStringList trusted() const { return {server.origin()}; }

    QNetworkAccessManager network;
    FakeHttpServer server;

private Q_SLOTS:
    void init() { clearCalls(); }

    // ---- snapshots ----

    void snapshotPolls() {
        server.route(QStringLiteral("/snap.jpg"), body(jpeg(), "image/jpeg"));
        server.requested.clear();
        SnapshotSource source(&network, server.url(QStringLiteral("/snap.jpg")), trusted(), 50);
        QVideoSink sink;
        QSignalSpy frames(&source, &FrameSource::frame);
        source.start(&sink);
        QTRY_VERIFY(frames.size() >= 3);
        QCOMPARE(sink.videoFrame().size(), QSize(64, 36));
        source.stop();
        const qsizetype requests = server.requested.size();
        QTest::qWait(150);
        QCOMPARE(server.requested.size(), requests);
        source.setMuted(false); // a still has no sound: nothing happens
    }

    void snapshotOneFailureTolerated() {
        // Every other fetch fails: never two in a row.
        server.route(QStringLiteral("/flaky.jpg"), body(jpeg(), "image/jpeg"));
        SnapshotSource source(&network, server.url(QStringLiteral("/flaky.jpg")), trusted(), 50);
        QVideoSink sink;
        QSignalSpy frames(&source, &FrameSource::frame);
        QSignalSpy failed(&source, &FrameSource::failed);
        source.start(&sink);
        QVERIFY(frames.wait(5000));
        server.route(QStringLiteral("/flaky.jpg"), body("not a picture", "image/jpeg"));
        QTest::qWait(60);
        server.route(QStringLiteral("/flaky.jpg"), body(jpeg(), "image/jpeg"));
        const qsizetype before = frames.size();
        QTRY_VERIFY(frames.size() > before + 1);
        QCOMPARE(failed.size(), 0);
        source.stop();
    }

    void snapshotTwoFailuresFail() {
        SnapshotSource source(&network, server.url(QStringLiteral("/missing.jpg")), trusted(), 50);
        QVideoSink sink;
        QSignalSpy failed(&source, &FrameSource::failed);
        source.start(&sink);
        QVERIFY(failed.wait(5000));
        QCOMPARE(failed.first().first().toString(), QStringLiteral("http_404"));
        QCOMPARE(server.requested.count(QStringLiteral("/missing.jpg")), 2);

        // A body that is not a picture counts as a failure too.
        server.route(QStringLiteral("/text"), body("hello", "text/plain"));
        SnapshotSource text(&network, server.url(QStringLiteral("/text")), trusted(), 50);
        QSignalSpy textFailed(&text, &FrameSource::failed);
        text.start(&sink);
        QVERIFY(textFailed.wait(5000));
        QCOMPARE(textFailed.first().first().toString(), QStringLiteral("decode"));
    }

    // ---- MJPEG ----

    void mjpegDeliversParts() {
        server.route(QStringLiteral("/stream"),
                     mjpeg({part(jpeg()), part(jpeg(QSize(32, 18))), part(jpeg())}));
        MjpegSource source(&network, server.url(QStringLiteral("/stream")), trusted());
        QVideoSink sink;
        QSignalSpy frames(&source, &FrameSource::frame);
        QSignalSpy failed(&source, &FrameSource::failed);
        source.start(&sink);
        QTRY_COMPARE(frames.size(), 2);
        QCOMPARE(sink.videoFrame().size(), QSize(32, 18));
        // The server closes after the third part.
        QTRY_COMPARE(failed.size(), 1);
        QCOMPARE(failed.first().first().toString(), QStringLiteral("ended"));
    }

    void mjpegFailures_data() {
        QTest::addColumn<QString>("path");
        QTest::addColumn<QString>("reason");
        QTest::newRow("401") << QStringLiteral("/401") << QStringLiteral("http_401");
        QTest::newRow("no boundary") << QStringLiteral("/plain") << QStringLiteral("decode");
        QTest::newRow("stall") << QStringLiteral("/stall") << QStringLiteral("timeout");
        QTest::newRow("nothing") << QStringLiteral("/nothing") << QStringLiteral("timeout");
        QTest::newRow("truncated") << QStringLiteral("/cut") << QStringLiteral("truncated");
        QTest::newRow("not jpeg") << QStringLiteral("/notjpeg") << QStringLiteral("decode");
        QTest::newRow("malformed") << QStringLiteral("/malformed") << QStringLiteral("decode");
    }

    void mjpegFailures() {
        QFETCH(QString, path);
        QFETCH(QString, reason);
        HttpResponse unauthorized = body("no");
        unauthorized.status = 401;
        server.route(QStringLiteral("/401"), unauthorized);
        server.route(QStringLiteral("/plain"), body(jpeg(), "image/jpeg"));
        HttpResponse stall = mjpeg({part(jpeg()), part(jpeg())});
        stall.keepOpen = true;
        server.route(QStringLiteral("/stall"), stall);
        HttpResponse nothing = mjpeg({});
        nothing.keepOpen = true;
        server.route(QStringLiteral("/nothing"), nothing);
        HttpResponse cut = mjpeg({part(jpeg()), part(jpeg())});
        cut.closeAfter = 40;
        server.route(QStringLiteral("/cut"), cut);
        server.route(QStringLiteral("/notjpeg"), mjpeg({part("hello"), part("world")}));
        server.route(QStringLiteral("/malformed"), mjpeg({"--frame\r\n" + QByteArray(5000, 'x')}));

        MjpegSource source(&network, server.url(path), trusted());
        source.setTimeouts(300, 300);
        QVideoSink sink;
        QSignalSpy failed(&source, &FrameSource::failed);
        source.start(&sink);
        QVERIFY(failed.wait(5000));
        QCOMPARE(failed.first().first().toString(), reason);
        source.stop();
    }

    // ---- HLS ----

    void hlsFirstFrameSucceeds() {
        FakeMediaBackend backend;
        HlsSource source(&backend, QUrl(QStringLiteral("http://127.0.0.1:1/index.m3u8")), true);
        QVideoSink sink;
        QSignalSpy frames(&source, &FrameSource::frame);
        source.start(&sink);
        QCOMPARE(backend.sink, &sink);
        QVERIFY(backend.muted);
        backend.deliver();
        QCOMPARE(frames.size(), 1);
        source.setMuted(false);
        QVERIFY(!backend.muted);
        source.stop();
        QVERIFY(!backend.playing);
    }

    void hlsNoFrameTimesOut() {
        FakeMediaBackend backend;
        HlsSource source(&backend, QUrl(QStringLiteral("http://127.0.0.1:1/index.m3u8")), true, 100);
        QVideoSink sink;
        QSignalSpy failed(&source, &FrameSource::failed);
        source.start(&sink);
        QVERIFY(failed.wait(3000));
        QCOMPARE(failed.first().first().toString(), QStringLiteral("timeout"));
        QVERIFY(!backend.playing);
    }

    // A stream whose playback stops moving after its first picture (a camera or server that no
    // longer answers; the player itself reports nothing) fails, so the next source is tried. One
    // that moves on does not.
    void hlsStallAfterFirstFrameTimesOut() {
        FakeMediaBackend backend;
        HlsSource source(&backend, QUrl(QStringLiteral("http://127.0.0.1:1/index.m3u8")), true, 60000);
        source.setStallTimeout(1000);
        QVideoSink sink;
        QSignalSpy failed(&source, &FrameSource::failed);
        source.start(&sink);
        backend.deliver();
        for (int i = 1; i <= 8; ++i) {
            QTest::qWait(200);
            Q_EMIT backend.progress(i * 200, 0);
        }
        QCOMPARE(failed.size(), 0);
        QVERIFY(failed.wait(5000));
        QCOMPARE(failed.first().first().toString(), QStringLiteral("timeout"));
        QVERIFY(!backend.playing);
    }

    // Before the first picture the first-picture limit applies, whatever the player reports.
    void hlsProgressBeforeFirstFrameKeepsItsLimit() {
        FakeMediaBackend backend;
        HlsSource source(&backend, QUrl(QStringLiteral("http://127.0.0.1:1/index.m3u8")), true, 300);
        source.setStallTimeout(60000);
        QVideoSink sink;
        QSignalSpy failed(&source, &FrameSource::failed);
        source.start(&sink);
        Q_EMIT backend.progress(0, 0);
        QVERIFY(failed.wait(5000));
        QCOMPARE(failed.first().first().toString(), QStringLiteral("timeout"));
    }

    // The player reports its position as it stops: a stopped source stays quiet.
    void hlsStoppedSourceStaysQuiet() {
        FakeMediaBackend backend;
        HlsSource source(&backend, QUrl(QStringLiteral("http://127.0.0.1:1/index.m3u8")), true, 60000);
        source.setStallTimeout(100);
        QVideoSink sink;
        QSignalSpy failed(&source, &FrameSource::failed);
        source.start(&sink);
        backend.deliver();
        source.stop();
        Q_EMIT backend.progress(0, 0);
        QTest::qWait(500);
        QCOMPARE(failed.size(), 0);
    }

    void hlsBackendErrorAndEnd() {
        FakeMediaBackend backend;
        HlsSource source(&backend, QUrl(QStringLiteral("http://127.0.0.1:1/index.m3u8")), false);
        QVideoSink sink;
        QSignalSpy failed(&source, &FrameSource::failed);
        source.start(&sink);
        Q_EMIT backend.failed(QStringLiteral("network"));
        source.start(&sink);
        backend.deliver();
        Q_EMIT backend.ended();
        QCOMPARE(failed.size(), 2);
        QCOMPARE(failed.at(0).first().toString(), QStringLiteral("network"));
        QCOMPARE(failed.at(1).first().toString(), QStringLiteral("ended"));
    }

    void hlsWithoutPlayer() {
        HlsSource source(nullptr, QUrl(QStringLiteral("http://127.0.0.1:1/index.m3u8")), true);
        QVideoSink sink;
        QSignalSpy failed(&source, &FrameSource::failed);
        source.start(&sink);
        QCOMPARE(failed.size(), 0);
        QVERIFY(failed.wait(1000));
        QCOMPARE(failed.first().first().toString(), QStringLiteral("unsupported"));
        source.setMuted(false);
        source.stop();
    }
};

QTEST_MAIN(FrameSourcesTest)
#include "tst_framesources.moc"
