#include "protocol.h"

#include <QJsonDocument>

namespace glance {

QString errorCodeName(ErrorCode code)
{
    static const char *const names[] = {"invalid_request", "unsupported", "not_ready", "not_found",
                                        "busy",            "unavailable", "locked",    "untrusted",
                                        "timeout",         "internal"};
    return QString::fromLatin1(names[static_cast<int>(code)]);
}

QJsonObject okReply(const QString &id, const QJsonObject &result)
{
    return {{QStringLiteral("id"), id}, {QStringLiteral("ok"), true}, {QStringLiteral("result"), result}};
}

QJsonObject errorReply(const QString &id, const Error &error)
{
    const QJsonObject detail{{QStringLiteral("code"), errorCodeName(error.code)},
                             {QStringLiteral("message"), error.message}};
    return {{QStringLiteral("id"), id}, {QStringLiteral("ok"), false}, {QStringLiteral("error"), detail}};
}

QString encodeReply(const QJsonObject &reply)
{
    return QString::fromUtf8(QJsonDocument(reply).toJson(QJsonDocument::Compact));
}

ReplyCache::ReplyCache(int capacity) : m_capacity(capacity) {}

const QString *ReplyCache::find(const QString &id) const
{
    const auto found = m_replies.constFind(id);
    return found == m_replies.constEnd() ? nullptr : &found.value();
}

void ReplyCache::insert(const QString &id, const QString &reply)
{
    if (m_replies.contains(id))
        return;
    m_order.append(id);
    m_replies.insert(id, reply);
    while (m_order.size() > m_capacity)
        m_replies.remove(m_order.takeFirst());
}

} // namespace glance
