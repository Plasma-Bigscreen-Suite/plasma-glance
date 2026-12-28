// HTTP GET for pictures and MJPEG streams (plan D11): redirects only to trusted origins, at most
// three hops or as many as the limits say, a transfer timeout and a size limit. Failures are fixed reason
// words; URLs are only ever logged redacted.
#pragma once

#include <QByteArray>
#include <QPointer>
#include <QStringList>
#include <QTimer>
#include <QUrl>

class QNetworkAccessManager;
class QNetworkReply;

namespace glance {

inline constexpr qint64 kMaxImageBytes = 20 * 1024 * 1024;
inline constexpr int kFetchTimeoutMs = 15000;
inline constexpr int kMaxRedirects = 3;

struct FetchLimits {
    // The whole body (get) or nothing (stream: 0, the consumer limits each part).
    qint64 maxBytes = kMaxImageBytes;
    // For the whole transfer; 0: none (a stream watches its own stalls).
    int timeoutMs = kFetchTimeoutMs;
    int maxRedirects = kMaxRedirects;
    // Sends no cookie, no sign-in used before and not the language of this machine, and stores
    // nothing. The body comes uncompressed, so `maxBytes` is what goes over the network.
    bool anonymous = false;
};

class HttpFetch : public QObject {
    Q_OBJECT

public:
    HttpFetch(QNetworkAccessManager *network, QObject *parent = nullptr);
    ~HttpFetch() override;

    // Fetches the whole body: finished(body) or failed(reason).
    void get(const QUrl &url, const QStringList &trustedOrigins, const FetchLimits &limits = {});
    // Delivers the body as it arrives: response(contentType), then data(chunk)..., then failed(reason)
    // ("ended" when the server closed the stream).
    void stream(const QUrl &url, const QStringList &trustedOrigins, const FetchLimits &limits = {0, 0});
    // Stops without a signal.
    void abort();
    bool running() const;

Q_SIGNALS:
    void response(const QByteArray &contentType);
    void data(const QByteArray &chunk);
    void finished(const QByteArray &body);
    // http_<status>, timeout, too_large, truncated, redirect, network, ended
    void failed(const QString &reason);

private:
    void start(const QUrl &url, const QStringList &trustedOrigins, const FetchLimits &limits, bool streaming);
    void fail(const QString &reason);
    void onRedirect(const QUrl &target);
    void onReadyRead();
    void onFinished();

    QNetworkAccessManager *m_network;
    QPointer<QNetworkReply> m_reply;
    QStringList m_trusted;
    FetchLimits m_limits;
    bool m_streaming = false;
    bool m_responded = false;
    int m_hops = 0;
    QByteArray m_body;
    qint64 m_received = 0;
    QTimer m_timeout;
};

} // namespace glance
