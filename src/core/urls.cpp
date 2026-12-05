#include "urls.h"

#include <QRegularExpression>

namespace glance {

namespace {

constexpr int kMaxUrlLength = 2048;

// Only plain words survive in a logged path ("api", "hls", "camera_proxy_stream"). Tokens, entity
// ids ("camera.front_door") and file names are replaced.
bool plainWord(const QString &segment)
{
    static const QRegularExpression word(QStringLiteral("^[a-z_]{1,32}$"));
    return segment.isEmpty() || word.match(segment).hasMatch();
}

} // namespace

QString originOf(const QUrl &url)
{
    const QString scheme = url.scheme().toLower();
    const bool http = scheme == QLatin1String("http");
    if ((!http && scheme != QLatin1String("https")) || url.host().isEmpty())
        return {};
    const int port = url.port(http ? 80 : 443);
    return QStringLiteral("%1://%2:%3").arg(scheme, url.host().toLower()).arg(port);
}

QString normalizeOrigin(const QString &text)
{
    const QUrl url(text, QUrl::StrictMode);
    if (!url.isValid() || !url.userInfo().isEmpty() || url.hasQuery() || url.hasFragment())
        return {};
    if (!url.path().isEmpty() && url.path() != QLatin1String("/"))
        return {};
    return originOf(url);
}

UrlVerdict checkUrl(const QString &text, const QStringList &trustedOrigins, QUrl *url)
{
    if (text.isEmpty() || text.size() > kMaxUrlLength)
        return UrlVerdict::Invalid;
    const QUrl parsed(text, QUrl::StrictMode);
    if (!parsed.isValid() || !parsed.userInfo().isEmpty())
        return UrlVerdict::Invalid;
    const QString origin = originOf(parsed);
    if (origin.isEmpty())
        return UrlVerdict::Invalid;
    if (!trustedOrigins.contains(origin))
        return UrlVerdict::Untrusted;
    if (url)
        *url = parsed;
    return UrlVerdict::Ok;
}

QString redactUrl(const QString &text)
{
    const QUrl url(text);
    const QString origin = originOf(url);
    if (origin.isEmpty())
        return QStringLiteral("<redacted>");
    QStringList segments = url.path().split(QLatin1Char('/'));
    for (QString &segment : segments) {
        if (!plainWord(segment))
            segment = QStringLiteral("***");
    }
    return origin + segments.join(QLatin1Char('/'));
}

} // namespace glance
