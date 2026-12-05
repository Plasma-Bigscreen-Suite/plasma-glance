// An MJPEG feed (multipart/x-mixed-replace of JPEG pictures). Fails on an HTTP error, a type
// without boundary, no picture in 5 s, a stall of 10 s, a malformed stream or a picture that does
// not decode, and when the server ends the stream.
#pragma once

#include "framesource.h"
#include "mjpeg.h"

#include <QPointer>
#include <QStringList>
#include <QTimer>
#include <QUrl>

#include <memory>

class QNetworkAccessManager;

namespace glance {

class HttpFetch;

inline constexpr int kFirstPartTimeoutMs = 5000;
inline constexpr int kStallTimeoutMs = 10000;

class MjpegSource : public FrameSource {
    Q_OBJECT

public:
    MjpegSource(QNetworkAccessManager *network, const QUrl &url, const QStringList &trustedOrigins,
                QObject *parent = nullptr);

    void start(QVideoSink *sink) override;
    void stop() override;

    // Shorter waits for tests.
    void setTimeouts(int firstPartMs, int stallMs);

private:
    void onResponse(const QByteArray &contentType);
    void onData(const QByteArray &chunk);
    void fail(const QString &reason);

    HttpFetch *m_fetch;
    QUrl m_url;
    QStringList m_trusted;
    QPointer<QVideoSink> m_sink;
    std::unique_ptr<MjpegParser> m_parser;
    QTimer m_timeout;
    int m_firstPartMs = kFirstPartTimeoutMs;
    int m_stallMs = kStallTimeoutMs;
};

} // namespace glance
