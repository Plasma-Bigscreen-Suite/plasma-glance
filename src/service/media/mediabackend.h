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

Q_SIGNALS:
    void firstFrame();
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

private:
    QMediaPlayer *m_player;
    QAudioOutput *m_audio;
    QMetaObject::Connection m_frames;
    bool m_playing = false;
};

} // namespace glance
