// A video from a trusted origin through the media backend. At its end the overlay is dismissed.
#pragma once

#include "provider.h"

#include <QPointer>
#include <QVideoSink>

namespace glance {

class MediaBackend;

class VideoProvider : public ContentProvider {
    Q_OBJECT
    Q_PROPERTY(QString title READ title CONSTANT)
    Q_PROPERTY(QVideoSink *sink READ sink WRITE setSink NOTIFY sinkChanged)

public:
    VideoProvider(const Content &content, bool wantsSound, const ProviderContext &context,
                  QObject *parent = nullptr);

    QUrl view() const override;
    void start() override;
    void stop() override;
    void setPresentation(Presentation presentation) override;

    QString title() const { return m_content.title; }
    QVideoSink *sink() const { return m_sink; }
    void setSink(QVideoSink *sink);
    bool muted() const { return m_muted; }

Q_SIGNALS:
    void sinkChanged();

private:
    Content m_content;
    bool m_wantsSound;
    ProviderContext m_context;
    MediaBackend *m_backend = nullptr;
    // The player writes here; the view's sink gets every picture.
    QVideoSink m_frames;
    QPointer<QVideoSink> m_sink;
    bool m_muted = true;
};

} // namespace glance
