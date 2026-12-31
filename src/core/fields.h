// Reads the fields of a request's objects strictly (contracts, section 1): shared by the parsers.
#pragma once

#include "protocol.h"
#include "urls.h"

#include <QJsonArray>
#include <QJsonObject>
#include <QRegularExpression>
#include <QSet>

#include <cmath>
#include <optional>

namespace glance {

// Reads the fields of one JSON object, remembers the first problem and reports unknown fields.
class Fields {
public:
    Fields(const QJsonObject &object, const QString &where) : m_object(object), m_where(where) {}

    bool failed() const { return m_error.has_value(); }
    const std::optional<Error> &error() const { return m_error; }
    bool has(const QString &key) const { return m_object.contains(key); }

    void fail(ErrorCode code, const QString &message) {
        if (!m_error)
            m_error = Error{code, message};
    }

    void invalid(const QString &key, const QString &problem) {
        fail(ErrorCode::InvalidRequest, QStringLiteral("%1%2 %3").arg(m_where, key, problem));
    }

    // Text never carries control characters (U+0000..U+001F, U+007F); `allowNewline` lets "\n"
    // through for multi-line messages. Text is shown as plain text, never interpreted.
    QString string(const QString &key, bool required, int minimum, int maximum, bool allowNewline = false) {
        const QJsonValue value = take(key);
        if (value.isUndefined()) {
            if (required)
                invalid(key, QStringLiteral("is required"));
            return {};
        }
        const QString text = value.toString();
        if (!value.isString() || text.size() < minimum || text.size() > maximum) {
            invalid(key, QStringLiteral("must be a string of %1 to %2 characters").arg(minimum).arg(maximum));
            return {};
        }
        for (const QChar c : text) {
            if ((c.unicode() < 0x20 && !(allowNewline && c == QLatin1Char('\n'))) || c.unicode() == 0x7f) {
                invalid(key, QStringLiteral("must not contain control characters"));
                return {};
            }
        }
        return text;
    }

    // A string of `minimum`..`maximum` characters or a finite number, shown as text.
    QString textOrNumber(const QString &key, int minimum, int maximum) {
        const QJsonValue value = m_object.value(key);
        if (value.isDouble()) {
            take(key);
            return QString::number(value.toDouble(), 'g', 15);
        }
        return string(key, true, minimum, maximum);
    }

    QString pattern(const QString &key, bool required, const QRegularExpression &expression) {
        const QString text = string(key, required, 1, 300);
        if (!text.isEmpty() && !expression.match(text).hasMatch()) {
            invalid(key, QStringLiteral("has characters or a form that is not allowed"));
            return {};
        }
        return text;
    }

    QString choice(const QString &key, const QStringList &options, const QString &fallback) {
        const QJsonValue value = take(key);
        if (value.isUndefined())
            return fallback;
        if (!value.isString() || !options.contains(value.toString())) {
            invalid(key, QStringLiteral("must be one of: ") + options.join(QStringLiteral(", ")));
            return fallback;
        }
        return value.toString();
    }

    double number(const QString &key, double minimum, double maximum, double fallback) {
        const QJsonValue value = take(key);
        if (value.isUndefined())
            return fallback;
        // Written so that NaN, which is on neither side of a bound, is refused.
        if (!value.isDouble() || !(value.toDouble() >= minimum && value.toDouble() <= maximum)) {
            invalid(key, QStringLiteral("must be a number from %1 to %2").arg(minimum).arg(maximum));
            return fallback;
        }
        return value.toDouble();
    }

    int integer(const QString &key, int minimum, int maximum, int fallback, bool required = false) {
        const QJsonValue value = take(key);
        if (value.isUndefined()) {
            if (required)
                invalid(key, QStringLiteral("is required"));
            return fallback;
        }
        const double number = value.toDouble();
        if (!value.isDouble() || number < minimum || number > maximum || std::floor(number) != number) {
            invalid(key, QStringLiteral("must be a whole number from %1 to %2").arg(minimum).arg(maximum));
            return fallback;
        }
        return static_cast<int>(number);
    }

    // A required number of `minimum`..`maximum`; a boolean or a string is never one.
    double requiredNumber(const QString &key, double minimum, double maximum) {
        if (!has(key)) {
            take(key);
            invalid(key, QStringLiteral("is required"));
            return 0;
        }
        return number(key, minimum, maximum, 0);
    }

    // A required finite number of any size.
    double finite(const QString &key) {
        const QJsonValue value = take(key);
        if (!value.isDouble() || !std::isfinite(value.toDouble())) {
            invalid(key, QStringLiteral("must be a finite number"));
            return 0;
        }
        return value.toDouble();
    }

    bool boolean(const QString &key, bool fallback) {
        const QJsonValue value = take(key);
        if (value.isUndefined())
            return fallback;
        if (!value.isBool()) {
            invalid(key, QStringLiteral("must be true or false"));
            return fallback;
        }
        return value.toBool();
    }

    QJsonObject object(const QString &key, bool required) {
        const QJsonValue value = take(key);
        if (value.isUndefined() && !required)
            return {};
        if (!value.isObject())
            invalid(key, QStringLiteral("must be an object"));
        return value.toObject();
    }

    QJsonArray array(const QString &key, int minimum, int maximum) {
        const QJsonValue value = take(key);
        const QJsonArray list = value.toArray();
        if (!value.isArray() || list.size() < minimum || list.size() > maximum) {
            invalid(key, QStringLiteral("must be a list of %1 to %2 entries").arg(minimum).arg(maximum));
            return {};
        }
        return list;
    }

    QUrl url(const QString &key, const QStringList &trustedOrigins) {
        const QJsonValue value = take(key);
        QUrl url;
        if (!value.isString()) {
            invalid(key, QStringLiteral("must be an http or https URL"));
            return url;
        }
        switch (checkUrl(value.toString(), trustedOrigins, &url)) {
        case UrlVerdict::Invalid:
            invalid(key, QStringLiteral("must be an http or https URL without user name or password"));
            break;
        case UrlVerdict::Untrusted:
            fail(ErrorCode::Untrusted,
                 QStringLiteral("%1%2 is not from an origin in trusted_origins").arg(m_where, key));
            break;
        case UrlVerdict::Ok:
            break;
        }
        return url;
    }

    // Call last: every field that was not read is unknown.
    void finish() {
        for (auto it = m_object.constBegin(); it != m_object.constEnd(); ++it) {
            if (!m_seen.contains(it.key())) {
                fail(ErrorCode::InvalidRequest,
                     m_where + it.key().left(64) + QStringLiteral(" is not a known field"));
                return;
            }
        }
    }

protected:
    // The value of a field, which counts as known from now on.
    QJsonValue take(const QString &key) {
        m_seen.insert(key);
        return m_object.value(key);
    }

private:
    QJsonObject m_object;
    QString m_where;
    QSet<QString> m_seen;
    std::optional<Error> m_error;
};

} // namespace glance
