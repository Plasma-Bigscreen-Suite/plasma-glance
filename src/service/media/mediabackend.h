// A media player behind a seam: tests drive the HLS source with a fake one.
#pragma once

#include <QObject>
#include <QUrl>

class QAudioOutput;
class QMediaPlayer;
class QVideoSink;

namespace glance {

class MediaBackend : public QObject {
    Q_OBJECT

public:
    using QObject::QObject;

    virtual void play(const QUrl &url, QVideoSink *sink, bool muted) = 0;
    virtual void setMuted(bool muted) = 0;
    virtual void stop() = 0;
    // Pauses or plays on; nothing before play().
    virtual void setPaused(bool paused) = 0;
    // Moves by `deltaMs`, within the video; nothing when it cannot seek (a live stream).
    virtual void seekBy(qint64 deltaMs) = 0;

Q_SIGNALS:
    void firstFrame();
    // Where the playback is, and the video's length (0 when unknown).
    void progress(qint64 positionMs, qint64 durationMs);
    void failed(const QString &reason);
    void ended();
};

// QMediaPlayer and QAudioOutput (the FFmpeg backend; hardware decoding is chosen by the systemd
// unit's environment).
class QtMediaBackend : public MediaBackend {
    Q_OBJECT

public:
    explicit QtMediaBackend(QObject *parent = nullptr);

    void play(const QUrl &url, QVideoSink *sink, bool muted) override;
    void setMuted(bool muted) override;
    void stop() override;
    void setPaused(bool paused) override;
    void seekBy(qint64 deltaMs) override;

private:
    QMediaPlayer *m_player;
    QAudioOutput *m_audio;
    QMetaObject::Connection m_frames;
    bool m_playing = false;
};

} // namespace glance
