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

} // namespace glance
