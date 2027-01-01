#include "updater.h"

#include "buildrecord.h"
#include "update.h"

#include <QCoreApplication>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QProcess>
#include <QSaveFile>
#include <QStandardPaths>
#include <QTemporaryDir>

namespace glance::cli {

namespace {

QByteArray readAll(const QString &path) {
    QFile file(path);
    return file.open(QIODevice::ReadOnly) ? file.read(64 * 1024) : QByteArray();
}

void print(FILE *stream, const QString &text) {
    std::fprintf(stream, "%s\n", qPrintable(text));
}

} // namespace

ProcessRunner processRunner(int limitMs) {
    return [limitMs](const QString &program, const QStringList &arguments, const QProcessEnvironment &env) {
        QProcess process;
        process.setProcessEnvironment(env);
        process.setProcessChannelMode(QProcess::ForwardedErrorChannel);
        process.start(program, arguments);
        ProcessResult result;
        if (!process.waitForFinished(limitMs)) {
            process.kill();
            process.waitForFinished();
            return result;
        }
        if (process.exitStatus() == QProcess::NormalExit)
            result.exitCode = process.exitCode();
        result.out = QString::fromUtf8(process.readAllStandardOutput());
        return result;
    };
}

QString dataDirectory() {
    return QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation) +
           QStringLiteral("/plasma-glance");
}

QString installedVersion(const QString &dataDir, const QString &ownVersion) {
    QFile info(dataDir + QStringLiteral("/current/share/plasma-glance/BUILD-INFO"));
    if (info.open(QIODevice::ReadOnly)) {
        while (!info.atEnd()) {
            const QString line = QString::fromUtf8(info.readLine()).trimmed();
            if (line.startsWith(QLatin1String("version=")))
                return line.mid(8);
        }
    }
    return ownVersion;
}

namespace {

const QString kWaitReason = QStringLiteral("waiting until nothing is showing");

QString statePath(const QString &dataDir) {
    return dataDir + QLatin1Char('/') + QLatin1String(kUpdateStateFile);
}

void saveRecord(const QString &dataDir, const UpdateRecord &record, FILE *err) {
    QSaveFile file(statePath(dataDir));
    if (!file.open(QIODevice::WriteOnly) || file.write(updateRecordToJson(record)) < 0 || !file.commit())
        print(err, QStringLiteral("plasma-glance: cannot write %1").arg(statePath(dataDir)));
}

// Where an installer writes what belongs into the record, its one line (PLASMA_GLANCE_REPORT).
class Report {
public:
    QProcessEnvironment in(QProcessEnvironment env) const {
        env.insert(QStringLiteral("PLASMA_GLANCE_REPORT"), path());
        return env;
    }
    QString text() const { return firstLine(path()); }

private:
    QString path() const { return m_dir.filePath(QStringLiteral("report")); }
    QTemporaryDir m_dir;
};

// That release `tag` was built here instead of using the released programs, and why; empty when not.
QString builtHere(const QString &dataDir, const QString &tag) {
    const QString why = builtHereReason(dataDir, tag);
    return why.isEmpty()
               ? QString()
               : QStringLiteral("; built here, because the released programs cannot be used (%1)").arg(why);
}

// The nightly update runs this, not a person: systemd names the process it started, which then is this
// one, and the suite's job says it itself (services.json). install.sh asks the same.
bool nightly(const QProcessEnvironment &env) {
    return env.contains(QStringLiteral("PLASMA_GLANCE_NIGHTLY")) ||
           env.value(QStringLiteral("SYSTEMD_EXEC_PID")) ==
               QString::number(QCoreApplication::applicationPid());
}

// After an installer for `tag` ran: what it means, written down, and the exit status.
int finish(const ProcessResult &result, const QString &tag, const QString &dataDir, const Report &report,
           UpdateRecord record, FILE *out, FILE *err) {
    std::fputs(qPrintable(result.out), out);
    const QString reported = report.text();
    int status = 1;
    if (result.exitCode == 0) {
        record.result = QStringLiteral("Updated to %1").arg(tag) + reported + builtHere(dataDir, tag);
        record.staged.clear();
        status = 0;
    } else if (result.exitCode == 75) {
        print(out, QStringLiteral("The television is busy; %1 is staged and is switched to later.").arg(tag));
        record.result = QStringLiteral("Found %1, staged").arg(tag) + builtHere(dataDir, tag);
        record.staged = tag;
        status = 75;
    } else {
        record.result = reported.isEmpty()
                            ? QStringLiteral("The update to %1 failed").arg(tag)
                            : QStringLiteral("%1 cannot be installed here: %2").arg(tag, reported);
        print(err, reported.isEmpty()
                       ? QStringLiteral("plasma-glance: the update to %1 failed").arg(tag)
                       : QStringLiteral("plasma-glance: %1; nothing was switched").arg(record.result));
        // A release that failed its health check is never tried again; one still staged waits on.
        if (record.staged == tag &&
            firstLine(dataDir + QStringLiteral("/failed-version")) == releaseDirectoryName(tag))
            record.staged.clear();
    }
    if (record.staged.isEmpty())
        record.reason.clear();
    else
        record.reason = kWaitReason;
    saveRecord(dataDir, record, err);
    return status;
}

} // namespace

int runUpdate(const QString &installed, const QString &dataDir, const ProcessRunner &run, FILE *out,
              FILE *err) {
    const QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
    UpdateRecord record = parseUpdateRecord(readAll(statePath(dataDir)));
    record.checked = QDateTime::currentDateTimeUtc().toString(Qt::ISODate);
    const Report report;
    const QString failed = firstLine(dataDir + QStringLiteral("/failed-version"));

    // A release staged by an earlier run that had to wait: switched to as it is, without the network.
    const QString waiting = waitingRelease(record, installed, failed);
    const QString stagedInstaller = dataDir + QStringLiteral("/releases/") + releaseDirectoryName(waiting) +
                                    QStringLiteral("/share/plasma-glance/install.sh");
    if (!waiting.isEmpty() && QFile::exists(stagedInstaller)) {
        print(out, QStringLiteral("Switching Plasma Glance %1 to the staged %2.").arg(installed, waiting));
        return finish(
            run(QStringLiteral("sh"), {stagedInstaller, QStringLiteral("--update")}, report.in(env)), waiting,
            dataDir, report, record, out, err);
    }
    // Installed since, failed, or its files are gone: the release is looked for again below.
    if (waiting.isEmpty())
        record.staged.clear();

    const QString releases =
        env.value(QStringLiteral("PLASMA_GLANCE_RELEASES"),
                  QStringLiteral("https://github.com/Plasma-Bigscreen-Suite/plasma-glance/releases"));
    const ProcessResult latest =
        run(QStringLiteral("curl"),
            {QStringLiteral("-fsSL"), QStringLiteral("--max-time"), QStringLiteral("20"),
             QStringLiteral("-o"), QStringLiteral("/dev/null"), QStringLiteral("-w"),
             QStringLiteral("%{url_effective}"), releases + QStringLiteral("/latest")},
            env);
    const auto stop = [&](const QString &problem, const QString &result) {
        print(err, problem);
        record.result = result;
        saveRecord(dataDir, record, err);
        return 1;
    };
    if (latest.exitCode != 0)
        return stop(QStringLiteral("plasma-glance: cannot reach GitHub to look for a newer release"),
                    QStringLiteral("Could not reach GitHub"));
    const auto tag = tagFromReleaseUrl(latest.out.trimmed());
    if (!tag)
        return stop(QStringLiteral("plasma-glance: cannot tell which release is the latest"),
                    QStringLiteral("Could not tell which release is the latest"));
    switch (decideUpdate(installed, *tag, failed)) {
    case UpdateDecision::UpToDate:
        // That it was built here is said as long as it is installed, also when an older release's updater
        // installed it and did not know.
        print(out, QStringLiteral("Plasma Glance %1 is up to date (latest: %2)").arg(installed, *tag) +
                       builtHere(dataDir, installed) + QLatin1Char('.'));
        record.result = QStringLiteral("Up to date (latest: %1)").arg(*tag) + builtHere(dataDir, installed);
        record.staged.clear();
        record.reason.clear();
        saveRecord(dataDir, record, err);
        return 0;
    case UpdateDecision::SkipFailed:
        print(
            out,
            QStringLiteral("Plasma Glance %1 did not work here before; staying on %2.").arg(*tag, installed));
        record.result = QStringLiteral("%1 did not work here before; staying on %2").arg(*tag, installed);
        record.staged.clear();
        record.reason.clear();
        saveRecord(dataDir, record, err);
        return 0;
    case UpdateDecision::Install:
        break;
    }
    // Building it failed: not again every night, and no failure of this run.
    const QString unbuildable = failedBuildReason(dataDir, *tag);
    if (!unbuildable.isEmpty() && nightly(env)) {
        record.result = QStringLiteral("%1 cannot be installed here: %2").arg(*tag, unbuildable);
        print(out, QStringLiteral("Staying on Plasma Glance %1. %2").arg(installed, record.result));
        saveRecord(dataDir, record, err);
        return 0;
    }
    const QString getSh = dataDir + QStringLiteral("/get.sh");
    if (!QFile::exists(getSh))
        return stop(QStringLiteral("plasma-glance: %1 is missing; install Plasma Glance again").arg(getSh),
                    QStringLiteral("The installer is missing; install Plasma Glance again"));
    print(out, QStringLiteral("Updating Plasma Glance %1 to %2.").arg(installed, *tag));
    QProcessEnvironment getEnv = report.in(env);
    getEnv.insert(QStringLiteral("PLASMA_GLANCE_VERSION"), *tag);
    return finish(run(QStringLiteral("sh"), {getSh, QStringLiteral("--update")}, getEnv), *tag, dataDir,
                  report, record, out, err);
}

} // namespace glance::cli
