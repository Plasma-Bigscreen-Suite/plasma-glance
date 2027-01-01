// plasma-glance update: asks GitHub which release is the latest and, when it is newer than the
// installed one and has not failed here before, runs the installed get.sh for it. Run nightly by
// plasma-glance-update.timer. Exit status: 0 nothing to do or updated, 75 the television was busy
// (the release stays staged; systemd tries again later), 1 anything else. A release whose build failed
// here is left alone by the nightly runs; a person who runs this has it built again.
#pragma once

#include <QProcessEnvironment>
#include <QString>
#include <QStringList>

#include <cstdio>
#include <functional>

namespace glance::cli {

struct ProcessResult {
    // -1 when the program could not run or ran out of time.
    int exitCode = -1;
    QString out;
};

using ProcessRunner = std::function<ProcessResult(const QString &program, const QStringList &arguments,
                                                  const QProcessEnvironment &env)>;

// Runs programs with QProcess, at most `limitMs` each: a build at night uses few processors and takes
// its time.
ProcessRunner processRunner(int limitMs = 2 * 60 * 60 * 1000);

// ${XDG_DATA_HOME:-~/.local/share}/plasma-glance
QString dataDirectory();

// The version installed: BUILD-INFO of the current release, else `ownVersion`.
QString installedVersion(const QString &dataDir, const QString &ownVersion);

int runUpdate(const QString &installed, const QString &dataDir, const ProcessRunner &run, FILE *out,
              FILE *err);

} // namespace glance::cli
