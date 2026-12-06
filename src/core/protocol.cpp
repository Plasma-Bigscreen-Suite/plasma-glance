#include "protocol.h"

#include <QJsonDocument>

namespace glance {

QString errorCodeName(ErrorCode code) {
    static const char *const names[] = {
        "invalid_request", "unsupported", "not_ready", "not_found", "busy",
        "unavailable",     "locked",      "untrusted", "timeout",   "internal"};
    return QString::fromLatin1(names[static_cast<int>(code)]);
}

std::optional<ErrorCode> errorCodeFromName(const QString &name) {
    for (int i = 0; i <= static_cast<int>(ErrorCode::Internal); ++i) {
        if (errorCodeName(static_cast<ErrorCode>(i)) == name)
            return static_cast<ErrorCode>(i);
    }
    return std::nullopt;
}

QJsonObject okReply(const QString &id, const QJsonObject &result) {
    return {{QStringLiteral("id"), id}, {QStringLiteral("ok"), true}, {QStringLiteral("result"), result}};
}

QJsonObject errorReply(const QString &id, const Error &error) {
    const QJsonObject detail{{QStringLiteral("code"), errorCodeName(error.code)},
                             {QStringLiteral("message"), error.message}};
    return {{QStringLiteral("id"), id}, {QStringLiteral("ok"), false}, {QStringLiteral("error"), detail}};
}

QJsonObject errorReply(const QString &id, const Error &error, const QString &origin) {
    QJsonObject reply = errorReply(id, error);
    QJsonObject detail = reply.value(QStringLiteral("error")).toObject();
    detail.insert(QStringLiteral("origin"), origin);
    reply.insert(QStringLiteral("error"), detail);
    return reply;
}

QString encodeReply(const QJsonObject &reply) {
    return QString::fromUtf8(QJsonDocument(reply).toJson(QJsonDocument::Compact));
}

std::optional<Error> envelopeError(const QString &text, const QString &notUnderstood) {
    const QJsonObject reply = QJsonDocument::fromJson(text.toUtf8()).object();
    if (reply.value(QStringLiteral("ok")) == QJsonValue(true))
        return std::nullopt;
    const QJsonObject error = reply.value(QStringLiteral("error")).toObject();
    const auto code = errorCodeFromName(error.value(QStringLiteral("code")).toString());
    if (!code)
        return Error{ErrorCode::Unavailable, notUnderstood};
    // The component's own fixed message, cut short; it never carries a secret.
    return Error{*code, error.value(QStringLiteral("message")).toString().left(200)};
}

ReplyCache::ReplyCache(int capacity) : m_capacity(capacity) {}

const QString *ReplyCache::find(const QString &id) const {
    const auto found = m_replies.constFind(id);
    return found == m_replies.constEnd() ? nullptr : &found.value();
}

void ReplyCache::insert(const QString &id, const QString &reply) {
    if (m_replies.contains(id))
        return;
    m_order.append(id);
    m_replies.insert(id, reply);
    while (m_order.size() > m_capacity)
        m_replies.remove(m_order.takeFirst());
}

} // namespace glance
