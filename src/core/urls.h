// URL rules (contracts, section 2) and the redaction applied before a URL may be logged.
#pragma once

#include <QString>
#include <QStringList>
#include <QUrl>

namespace glance {

enum class UrlVerdict { Ok, Invalid, Untrusted };

// "scheme://host:port" in lower case with the default port filled in; empty when the URL has no
// usable http(s) origin.
QString originOf(const QUrl &url);

// The origin of a `trusted_origins` entry; empty when the entry is not a bare origin.
QString normalizeOrigin(const QString &text);

// Checks one URL of a request: http or https, no user-info, origin on the trusted list.
UrlVerdict checkUrl(const QString &text, const QStringList &trustedOrigins, QUrl *url = nullptr);

// What may be logged of a URL: its origin and the path segments that are plain lower-case words;
// no user-info, query, fragment, token, entity id or file name.
QString redactUrl(const QString &text);

} // namespace glance
