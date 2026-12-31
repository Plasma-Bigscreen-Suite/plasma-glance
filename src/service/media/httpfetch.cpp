#include "httpfetch.h"

#include "logging.h"
#include "urls.h"

#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>

namespace glance {

HttpFetch::HttpFetch(QNetworkAccessManager *network, QObject *parent) : QObject(parent), m_network(network) {
    m_timeout.setSingleShot(true);
    connect(&m_timeout, &QTimer::timeout, this, [this] { fail(QStringLiteral("timeout")); });
}

HttpFetch::~HttpFetch() {
    abort();
}

bool HttpFetch::running() const {
    return m_reply != nullptr;
}

void HttpFetch::get(const QUrl &url, const QStringList &trustedOrigins, const FetchLimits &limits) {
    start(url, trustedOrigins, limits, false);
}

void HttpFetch::stream(const QUrl &url, const QStringList &trustedOrigins, const FetchLimits &limits) {
    start(url, trustedOrigins, limits, true);
}

void HttpFetch::start(const QUrl &url, const QStringList &trustedOrigins, const FetchLimits &limits,
                      bool streaming) {
    abort();
    m_trusted = trustedOrigins;
    m_limits = limits;
    m_streaming = streaming;
    m_responded = false;
    m_hops = 0;
    m_body.clear();
    m_received = 0;
    QNetworkRequest request(url);
    request.setAttribute(QNetworkRequest::RedirectPolicyAttribute,
                         QNetworkRequest::UserVerifiedRedirectPolicy);
    // The hop count is checked in onRedirect; Qt's own limit is never the one reached.
    request.setMaximumRedirectsAllowed(kMaxRedirects + 1);
    request.setTransferTimeout(0);
    if (m_limits.anonymous) {
        for (const auto attribute :
             {QNetworkRequest::CookieLoadControlAttribute, QNetworkRequest::CookieSaveControlAttribute,
              QNetworkRequest::AuthenticationReuseAttribute})
            request.setAttribute(attribute, QNetworkRequest::Manual);
        request.setAttribute(QNetworkRequest::CacheLoadControlAttribute, QNetworkRequest::AlwaysNetwork);
        request.setAttribute(QNetworkRequest::CacheSaveControlAttribute, false);
        request.setRawHeader("Accept-Language", "*");
        request.setRawHeader("Accept-Encoding", "identity");
    }
    m_reply = m_network->get(request);
    connect(m_reply, &QNetworkReply::redirected, this, &HttpFetch::onRedirect);
    connect(m_reply, &QIODevice::readyRead, this, &HttpFetch::onReadyRead);
    connect(m_reply, &QNetworkReply::finished, this, &HttpFetch::onFinished);
    if (m_limits.timeoutMs > 0)
        m_timeout.start(m_limits.timeoutMs);
    qCDebug(lcMedia) << "fetch" << redactUrl(url.toString());
}

void HttpFetch::abort() {
    m_timeout.stop();
    if (!m_reply)
        return;
    QNetworkReply *reply = m_reply;
    m_reply = nullptr;
    reply->disconnect(this);
    reply->abort();
    reply->deleteLater();
}

void HttpFetch::fail(const QString &reason) {
    abort();
    qCInfo(lcMedia) << "fetch failed:" << reason;
    Q_EMIT failed(reason);
}

void HttpFetch::onRedirect(const QUrl &target) {
    // Each hop must stay on the trusted list (a relative target was already resolved).
    if (++m_hops > m_limits.maxRedirects || checkUrl(target.toString(), m_trusted) != UrlVerdict::Ok) {
        fail(QStringLiteral("redirect"));
        return;
    }
    Q_EMIT m_reply->redirectAllowed();
}

void HttpFetch::onReadyRead() {
    const int status = m_reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
    // Bodies of redirects and errors are not content.
    if (status < 200 || status > 299)
        return;
    if (!m_responded) {
        m_responded = true;
        Q_EMIT response(m_reply->header(QNetworkRequest::ContentTypeHeader).toByteArray());
        // A slot may have stopped the fetch.
        if (!m_reply)
            return;
    }
    const QByteArray chunk = m_reply->readAll();
    m_received += chunk.size();
    if (m_limits.maxBytes > 0 && m_received > m_limits.maxBytes) {
        fail(QStringLiteral("too_large"));
        return;
    }
    if (m_streaming)
        Q_EMIT data(chunk);
    else
        m_body.append(chunk);
}

void HttpFetch::onFinished() {
    const int status = m_reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
    const QNetworkReply::NetworkError error = m_reply->error();
    if (status != 0 && (status < 200 || status > 299)) {
        fail(QStringLiteral("http_%1").arg(status));
        return;
    }
    if (error != QNetworkReply::NoError) {
        // A body cut short (the server closed early) is "truncated"; anything else is the network.
        fail(m_received > 0 || error == QNetworkReply::RemoteHostClosedError ? QStringLiteral("truncated")
                                                                             : QStringLiteral("network"));
        return;
    }
    // Every byte was delivered through readyRead before finished.
    const QByteArray body = std::exchange(m_body, {});
    abort();
    if (m_streaming)
        Q_EMIT failed(QStringLiteral("ended"));
    else
        Q_EMIT finished(body);
}

} // namespace glance
