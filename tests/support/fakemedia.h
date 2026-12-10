// A media backend the test drives: it records play/stop/mute and emits what the test asks for.
#pragma once

#include "media/mediabackend.h"
#include "seq.h"

#include <QImage>
#include <QPointer>
#include <QVideoFrame>
#include <QVideoSink>

namespace testing {

class FakeMediaBackend : public glance::MediaBackend {
    Q_OBJECT

public:
    using MediaBackend::MediaBackend;

    void play(const QUrl &url, QVideoSink *sink, bool muted) override {
        this->url = url;
        this->sink = sink;
        this->muted = muted;
        playing = true;
        record(QStringLiteral("media.play ") + url.path());
    }
    void setMuted(bool muted) override { this->muted = muted; }
    void stop() override {
        playing = false;
        record(QStringLiteral("media.stop"));
    }
    void setPaused(bool paused) override {
        this->paused = paused;
        record(paused ? QStringLiteral("media.pause") : QStringLiteral("media.resume"));
    }
    void seekBy(qint64 deltaMs) override { record(QStringLiteral("media.seek %1").arg(deltaMs)); }

    // Delivers a picture as a real player would.
    void deliver(const QSize &size = QSize(64, 36)) {
        QImage image(size, QImage::Format_RGB32);
        image.fill(Qt::red);
        sink->setVideoFrame(QVideoFrame(image));
        Q_EMIT firstFrame();
    }

    QUrl url;
    QPointer<QVideoSink> sink;
    bool muted = true;
    bool playing = false;
    bool paused = false;
};

} // namespace testing
