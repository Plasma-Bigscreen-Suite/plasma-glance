// Replies, error codes and the reply cache shared by every command (contracts, section 1).
#pragma once

#include <QByteArray>
#include <QHash>
#include <QJsonObject>
#include <QString>
#include <QStringList>

#include <optional>

namespace glance {

inline constexpr int kProtocol = 1;
inline constexpr int kMaxRequestBytes = 16 * 1024;
inline constexpr int kReplyCacheSize = 128;

enum class ErrorCode {
    InvalidRequest,
    Unsupported,
    NotReady,
    NotFound,
    Busy,
    Unavailable,
    Locked,
    Untrusted,
    Timeout,
    Internal
};

QString errorCodeName(ErrorCode code);
// The code of a name from the closed list; nothing for any other name.
std::optional<ErrorCode> errorCodeFromName(const QString &name);

struct Error {
    ErrorCode code = ErrorCode::Internal;
    QString message;
};

QJsonObject okReply(const QString &id, const QJsonObject &result);
QJsonObject errorReply(const QString &id, const Error &error);
// An `untrusted` reply that also names the origin that was refused (`error.origin`), so a client can
// say which address the television has to trust.
QJsonObject errorReply(const QString &id, const Error &error, const QString &origin);
QString encodeReply(const QJsonObject &reply);
// The error in another component's reply envelope, or nothing when it is `ok`. An answer that is
// not an envelope, or names a code outside the list, is `unavailable` with `notUnderstood`.
std::optional<Error> envelopeError(const QString &text, const QString &notUnderstood);

// Remembers the last replies by request id, so a repeated id is answered without acting again.
class ReplyCache {
public:
    explicit ReplyCache(int capacity = kReplyCacheSize);
    const QString *find(const QString &id) const;
    void insert(const QString &id, const QString &reply);
    int size() const { return m_order.size(); }

private:
    int m_capacity;
    QStringList m_order;
    QHash<QString, QString> m_replies;
};

} // namespace glance
