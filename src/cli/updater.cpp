#include "updater.h"

#include "update.h"

#include <QDir>
#include <QFile>
#include <QProcess>
#include <QStandardPaths>

namespace glance::cli {

namespace {

QString firstLine(const QString &path) {
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly))
        return QString();
    return QString::fromUtf8(file.readLine()).trimmed();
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

int runUpdate(const QString &installed, const QString &dataDir, const ProcessRunner &run, FILE *out,
              FILE *err) {
    const QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
    const QString releases =
        env.value(QStringLiteral("PLASMA_GLANCE_RELEASES"),
                  QStringLiteral("https://github.com/Plasma-Bigscreen-Suite/plasma-glance/releases"));
    const ProcessResult latest =
        run(QStringLiteral("curl"),
            {QStringLiteral("-fsSL"), QStringLiteral("--max-time"), QStringLiteral("20"),
             QStringLiteral("-o"), QStringLiteral("/dev/null"), QStringLiteral("-w"),
             QStringLiteral("%{url_effective}"), releases + QStringLiteral("/latest")},
            env);
    if (latest.exitCode != 0) {
        print(err, QStringLiteral("plasma-glance: cannot reach GitHub to look for a newer release"));
        return 1;
    }
    const auto tag = tagFromReleaseUrl(latest.out.trimmed());
    if (!tag) {
        print(err, QStringLiteral("plasma-glance: cannot tell which release is the latest"));
        return 1;
    }
    switch (decideUpdate(installed, *tag, firstLine(dataDir + QStringLiteral("/failed-version")))) {
    case UpdateDecision::UpToDate:
        print(out, QStringLiteral("Plasma Glance %1 is up to date (latest: %2).").arg(installed, *tag));
        return 0;
    case UpdateDecision::SkipFailed:
        print(
            out,
            QStringLiteral("Plasma Glance %1 did not work here before; staying on %2.").arg(*tag, installed));
        return 0;
    case UpdateDecision::Install:
        break;
    }
    const QString getSh = dataDir + QStringLiteral("/get.sh");
    if (!QFile::exists(getSh)) {
        print(err, QStringLiteral("plasma-glance: %1 is missing; install Plasma Glance again").arg(getSh));
        return 1;
    }
    print(out, QStringLiteral("Updating Plasma Glance %1 to %2.").arg(installed, *tag));
    QProcessEnvironment getEnv = env;
    getEnv.insert(QStringLiteral("PLASMA_GLANCE_VERSION"), *tag);
    const ProcessResult result = run(QStringLiteral("sh"), {getSh, QStringLiteral("--update")}, getEnv);
    std::fputs(qPrintable(result.out), out);
    if (result.exitCode == 0)
        return 0;
    if (result.exitCode == 75) {
        print(out, QStringLiteral("The television is busy; the update is installed later."));
        return 75;
    }
    print(err, QStringLiteral("plasma-glance: the update to %1 failed").arg(*tag));
    return 1;
}

} // namespace glance::cli
