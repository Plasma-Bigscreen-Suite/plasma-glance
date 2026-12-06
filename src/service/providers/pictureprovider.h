// An image from a trusted origin, fetched once and handed to the view's video sink.
#pragma once

#include "provider.h"

#include <QImage>
#include <QPointer>
#include <QVideoSink>

namespace glance {

class HttpFetch;

class PictureProvider : public ContentProvider {
    Q_OBJECT
    Q_PROPERTY(QVideoSink *sink READ sink WRITE setSink NOTIFY sinkChanged)

public:
    PictureProvider(const Content &content, QNetworkAccessManager *network, const SettingsStore *settings,
                    QObject *parent = nullptr);

    QUrl view() const override;
    void start() override;
    void stop() override;

    QVideoSink *sink() const { return m_sink; }
    void setSink(QVideoSink *sink);
    QImage image() const { return m_image; }

Q_SIGNALS:
    void sinkChanged();

private:
    void show(const QByteArray &bytes);
    void push();

    Content m_content;
    const SettingsStore *m_settings;
    HttpFetch *m_fetch;
    QPointer<QVideoSink> m_sink;
    QImage m_image;
};

// A decoded picture as a video frame.
void pushImage(QVideoSink *sink, const QImage &image);

} // namespace glance
