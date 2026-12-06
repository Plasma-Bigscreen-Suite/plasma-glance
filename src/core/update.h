// Pure decisions of the self-update: which version is newer, which tag the latest release has, and
// whether to install it. The updater (cli/updater) does the I/O.
#pragma once

#include <QString>

#include <optional>

namespace glance {

// True when `candidate` (a release version, with or without a leading "v") is newer than
// `installed`. A development build ("0.0.0-dev") is older than every release; anything that is not
// a version is never newer.
bool newerVersion(const QString &candidate, const QString &installed);

// The tag at the end of the address the latest release redirects to
// (".../releases/tag/v1.2.3" -> "v1.2.3"); nothing for anything else.
std::optional<QString> tagFromReleaseUrl(const QString &url);

enum class UpdateDecision { UpToDate, SkipFailed, Install };

// `failedVersion`: the release that last failed its health check ("" when none); it is never tried
// again.
UpdateDecision decideUpdate(const QString &installed, const QString &latestTag, const QString &failedVersion);

// What the updater did last, kept in <data dir>/update-state.json for its next run and for the
// settings window. A release that was staged but could not be switched to is remembered here until
// it is switched to, a release at least as new is installed, or it fails.
inline constexpr auto kUpdateStateFile = "update-state.json";

struct UpdateRecord {
    // When the updater last ran (ISO 8601, UTC); empty: never.
    QString checked;
    // What it found or did, one line.
    QString result;
    // The release (tag, "v1.2.3") staged and waiting; empty: none.
    QString staged;
    // Why it waits.
    QString reason;
};

QByteArray updateRecordToJson(const UpdateRecord &record);
// Anything unreadable reads as an empty record; a staged value that is not a release is dropped.
UpdateRecord parseUpdateRecord(const QByteArray &json);

// The staged release still to be switched to: newer than `installed` and not the one that failed;
// empty otherwise.
QString waitingRelease(const UpdateRecord &record, const QString &installed, const QString &failedVersion);

// The name of a release's directory under <data dir>/releases: the version without its "v".
QString releaseDirectoryName(const QString &tag);

} // namespace glance
