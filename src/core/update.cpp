#include "update.h"

#include <QRegularExpression>

#include <array>

namespace glance {

namespace {

struct Parsed {
    std::array<qint64, 3> numbers{};
    bool dev = false;
};

std::optional<Parsed> parse(const QString &text) {
    static const QRegularExpression pattern(
        QStringLiteral("^v?(\\d{1,9})\\.(\\d{1,9})\\.(\\d{1,9})(-dev)?$"));
    const QRegularExpressionMatch match = pattern.match(text);
    if (!match.hasMatch())
        return std::nullopt;
    Parsed parsed;
    for (int i = 0; i < 3; ++i)
        parsed.numbers[i] = match.captured(i + 1).toLongLong();
    parsed.dev = match.hasCaptured(4);
    return parsed;
}

QString number(const QString &tag) {
    return tag.startsWith(QLatin1Char('v')) ? tag.mid(1) : tag;
}

} // namespace

bool newerVersion(const QString &candidate, const QString &installed) {
    const auto next = parse(candidate);
    const auto now = parse(installed);
    if (!next || next->dev || !now)
        return false;
    return now->dev || next->numbers > now->numbers;
}

std::optional<QString> tagFromReleaseUrl(const QString &url) {
    static const QRegularExpression pattern(
        QStringLiteral("^https://[^\\s]+/releases/tag/(v\\d{1,9}\\.\\d{1,9}\\.\\d{1,9})$"));
    if (url.size() > 256)
        return std::nullopt;
    const QRegularExpressionMatch match = pattern.match(url);
    if (!match.hasMatch())
        return std::nullopt;
    return match.captured(1);
}

UpdateDecision decideUpdate(const QString &installed, const QString &latestTag,
                            const QString &failedVersion) {
    if (!newerVersion(latestTag, installed))
        return UpdateDecision::UpToDate;
    if (!failedVersion.isEmpty() && number(latestTag) == number(failedVersion))
        return UpdateDecision::SkipFailed;
    return UpdateDecision::Install;
}

} // namespace glance
