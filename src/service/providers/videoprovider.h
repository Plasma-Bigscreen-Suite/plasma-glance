// A video from a trusted origin through the media backend. At its end the overlay is dismissed.
// While it has the keyboard (expanded or opened directly) the remote controls it: OK pauses and
// plays on, Left and Right seek; Back is not consumed and closes it. A bar shows where it is for a
// few seconds after each key, and for as long as it is paused.
#pragma once

#include "provider.h"

#include <QPointer>
#include <QTimer>
#include <QVideoSink>

namespace glance {

class MediaBackend;

class VideoProvider : public ContentProvider {
    Q_OBJECT
    Q_PROPERTY(QString title READ title CONSTANT)
    Q_PROPERTY(QVideoSink *sink READ sink WRITE setSink NOTIFY sinkChanged)
    Q_PROPERTY(bool paused READ paused NOTIFY controlsChanged)
    Q_PROPERTY(bool controlsVisible READ controlsVisible NOTIFY controlsChanged)
    // The icon of the playback state.
    Q_PROPERTY(QString stateIcon READ stateIcon NOTIFY controlsChanged)
    // "00:42 / 02:00"; without the length while it is unknown.
    Q_PROPERTY(QString timeText READ timeText NOTIFY controlsChanged)
    Q_PROPERTY(double progress READ progress NOTIFY controlsChanged)

public:
    VideoProvider(const Content &content, bool wantsSound, const ProviderContext &context,
                  QObject *parent = nullptr);

    QUrl view() const override;
    void start() override;
    void stop() override;
    void setPresentation(Presentation presentation) override;
    bool handleKey(int key) override;

    QString title() const { return m_content.title; }
    QVideoSink *sink() const { return m_sink; }
    void setSink(QVideoSink *sink);
    bool muted() const { return m_muted; }
    bool paused() const { return m_paused; }
    bool controlsVisible() const { return m_controlsVisible; }
    QString stateIcon() const;
    QString timeText() const;
    double progress() const;

Q_SIGNALS:
    void sinkChanged();
    void controlsChanged();

private:
    Content m_content;
    bool m_wantsSound;
    ProviderContext m_context;
    MediaBackend *m_backend = nullptr;
    // The player writes here; the view's sink gets every picture.
    QVideoSink m_frames;
    QPointer<QVideoSink> m_sink;
    bool m_muted = true;
    bool m_paused = false;
    bool m_controlsVisible = false;
    qint64 m_positionMs = 0;
    qint64 m_durationMs = 0;
    QTimer m_hideControls;
};

} // namespace glance
