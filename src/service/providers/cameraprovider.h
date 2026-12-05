// One camera: its sources in the order of SourcePlan (HLS, MJPEG, snapshot), falling back to the
// next on failure and starting over with a growing delay after a full round. The last picture
// stays up while it reconnects.
#pragma once

#include "provider.h"
#include "sourceplan.h"

#include <QPointer>
#include <QTimer>
#include <QVideoSink>

namespace glance {

class FrameSource;
class MediaBackend;

// A full round of failures this long after the start means the signed URLs probably expired.
inline constexpr int kSignedUrlsSuspectMs = 60000;

class CameraProvider : public ContentProvider {
    Q_OBJECT
    Q_PROPERTY(QString title READ title CONSTANT)
    Q_PROPERTY(QVideoSink *sink READ sink WRITE setSink NOTIFY sinkChanged)

public:
    CameraProvider(const Camera &camera, bool wantsSound, const ProviderContext &context,
                   QObject *parent = nullptr);
    ~CameraProvider() override;

    QUrl view() const override;
    void start() override;
    void stop() override;
    void setPresentation(Presentation presentation) override;

    QString title() const { return m_camera.title; }
    QVideoSink *sink() const { return m_sink; }
    void setSink(QVideoSink *sink);

    // The source running now ("hls", "mjpeg", "snapshot"); empty while waiting.
    QString currentKind() const;
    bool muted() const { return m_muted; }
    // Tests shorten the waits: every delay (backoff, first picture, stall) goes through this.
    std::function<int(int ms)> scaleDelay = [](int ms) { return ms; };

Q_SIGNALS:
    void sinkChanged();

private:
    void startCurrent();
    void onFrame();
    void onFailed(const QString &reason);
    void release();

    Camera m_camera;
    bool m_wantsSound;
    ProviderContext m_context;
    SourcePlan m_plan;
    // Sources write here; the view's sink gets every picture, and the last one when it arrives late.
    QVideoSink m_frames;
    QPointer<QVideoSink> m_sink;
    FrameSource *m_source = nullptr;
    MediaBackend *m_backend = nullptr;
    QTimer m_retry;
    bool m_shown = false;
    bool m_delivered = false;
    bool m_muted = true;
    qint64 m_startedAt = 0;
    // Failures in this round, and how many of them were refusals of the URL (401, 403, 410).
    int m_roundFailures = 0;
    int m_roundRefusals = 0;
};

} // namespace glance
