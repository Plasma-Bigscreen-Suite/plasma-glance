// What install.sh leaves in the data directory about building a release on this computer.
#pragma once

#include <QString>

namespace glance {

// The first line of a file, trimmed; empty when it cannot be read.
QString firstLine(const QString &path);

// Why release `version` (with or without its "v") was built here instead of using the released
// programs; empty when it was not.
QString builtHereReason(const QString &dataDir, const QString &version);

// Why building release `version` failed here the last time; empty when it did not.
QString failedBuildReason(const QString &dataDir, const QString &version);
// The next update builds it again, also by night.
void forgetFailedBuild(const QString &dataDir);

// The answer to get_state as the command line prints it: with "built_here", the reason, when the
// release that runs was built here. The service's own answer has no such key.
QString withBuiltHere(const QString &answer, const QString &dataDir);

} // namespace glance
