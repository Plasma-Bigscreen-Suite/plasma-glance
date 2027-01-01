// A throw-away home for the installer scripts: a temporary HOME, and a PATH that holds only the
// stubs of tests/fixtures/stubs (curl, systemctl, busctl, cmake, ...) and links to the few real
// tools the scripts need. Every stub logs its arguments to $STUB_LOG; nothing reaches the real
// user session, systemd or the network.
#pragma once

#include <QDir>
#include <QFile>
#include <QProcess>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QTest>

namespace testing {

struct ScriptResult {
    int exitCode = -1;
    QString out;
    QString err;
};

inline QString sourceDir() {
    return qEnvironmentVariable("GLANCE_SOURCE_DIR");
}

inline bool writeFile(const QString &path, const QByteArray &content, bool executable = false) {
    QDir().mkpath(QFileInfo(path).path());
    QFile file(path);
    if (!file.open(QIODevice::WriteOnly | QIODevice::Truncate))
        return false;
    file.write(content);
    file.close();
    if (executable)
        file.setPermissions(file.permissions() | QFileDevice::ExeOwner | QFileDevice::ExeUser);
    return true;
}

inline QByteArray readFile(const QString &path) {
    QFile file(path);
    return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray();
}

// Runs a program to the end in `cwd` (tar for the fixtures).
inline int runTool(const QString &program, const QStringList &arguments, const QString &cwd = QString()) {
    QProcess process;
    process.setWorkingDirectory(cwd);
    process.start(program, arguments);
    process.waitForFinished(60000);
    return process.exitStatus() == QProcess::NormalExit ? process.exitCode() : -1;
}

// A release tree as the release workflow packs it: bin/ with both binaries (here scripts) and
// share/plasma-glance/ with the installer, its templates and BUILD-INFO.
// `selfCheckVariable`: the environment variable whose value the self-check exits with.
inline QString makeReleaseTree(const QString &dir, const QString &version, const QString &selfCheckVariable,
                               const QString &qt = QStringLiteral("6.8.0"),
                               const QString &layerShell = QStringLiteral("6.2.0"),
                               const QString &arch = QStringLiteral("x86_64")) {
    const QString share = dir + QStringLiteral("/share/plasma-glance");
    writeFile(dir + QStringLiteral("/bin/plasma-glance-service"),
              "#!/bin/sh\necho \"service " + version.toUtf8() + " $*\" >>\"$STUB_LOG\"\nexit \"${" +
                  selfCheckVariable.toUtf8() + ":-0}\"\n",
              true);
    writeFile(dir + QStringLiteral("/bin/plasma-glance"),
              "#!/bin/sh\necho \"cli " + version.toUtf8() +
                  " $*\" >>\"$STUB_LOG\"\n[ \"${STUB_STATE:-ok}\" = ok ] || exit 1\n"
                  "printf '{\"id\":\"x\",\"ok\":true,\"result\":{\"state\":\"idle\",\"version\":\"" +
                  version.toUtf8() + "\"}}\\n'\n",
              true);
    writeFile(share + QStringLiteral("/BUILD-INFO"), "version=" + version.toUtf8() + "\nqt=" + qt.toUtf8() +
                                                         "\nlayershellqt=" + layerShell.toUtf8() +
                                                         "\narch=" + arch.toUtf8() + "\n");
    for (const QString &file : {QStringLiteral("install.sh"), QStringLiteral("get.sh"),
                                QStringLiteral("fits.awk"), QStringLiteral("services.json.in"),
                                QStringLiteral("requirements.json"), QStringLiteral("capabilities.toml")})
        QFile::copy(sourceDir() + QStringLiteral("/packaging/") + file, share + QLatin1Char('/') + file);
    for (const QString &sub :
         {QStringLiteral("systemd"), QStringLiteral("dbus"), QStringLiteral("applications")}) {
        const QDir from(sourceDir() + QStringLiteral("/packaging/") + sub);
        QDir().mkpath(share + QLatin1Char('/') + sub);
        for (const QString &file : from.entryList(QDir::Files))
            QFile::copy(from.filePath(file), share + QLatin1Char('/') + sub + QLatin1Char('/') + file);
    }
    return share + QStringLiteral("/install.sh");
}

class StubHome {
public:
    // `withoutStubs`: stubs left out of PATH (a missing cmake); `withoutTools`: real tools left out.
    explicit StubHome(const QStringList &withoutStubs = {}, const QStringList &withoutTools = {}) {
        QDir().mkpath(home());
        QDir().mkpath(pathDir());
        QDir().mkpath(root() + QStringLiteral("/tmp"));
        static const QStringList tools{
            QStringLiteral("sh"),        QStringLiteral("cat"),      QStringLiteral("cp"),
            QStringLiteral("mv"),        QStringLiteral("ln"),       QStringLiteral("rm"),
            QStringLiteral("mkdir"),     QStringLiteral("readlink"), QStringLiteral("sed"),
            QStringLiteral("awk"),       QStringLiteral("tr"),       QStringLiteral("head"),
            QStringLiteral("grep"),      QStringLiteral("dirname"),  QStringLiteral("basename"),
            QStringLiteral("mktemp"),    QStringLiteral("tar"),      QStringLiteral("gzip"),
            QStringLiteral("sha256sum"), QStringLiteral("sleep"),    QStringLiteral("chmod"),
            QStringLiteral("nproc"),     QStringLiteral("env"),      QStringLiteral("ls"),
            QStringLiteral("od"),        QStringLiteral("rmdir"),    QStringLiteral("nice"),
            QStringLiteral("date")};
        for (const QString &tool : tools) {
            if (withoutTools.contains(tool))
                continue;
            const QString real = QStandardPaths::findExecutable(tool);
            if (!real.isEmpty())
                QFile::link(real, pathDir() + QLatin1Char('/') + tool);
        }
        const QDir stubs(sourceDir() + QStringLiteral("/tests/fixtures/stubs"));
        for (const QString &stub : stubs.entryList(QDir::Files)) {
            if (!withoutStubs.contains(stub))
                QFile::link(stubs.filePath(stub), pathDir() + QLatin1Char('/') + stub);
        }
        env.insert(QStringLiteral("HOME"), home());
        env.insert(QStringLiteral("PATH"), pathDir());
        env.insert(QStringLiteral("TMPDIR"), root() + QStringLiteral("/tmp"));
        env.insert(QStringLiteral("STUB_LOG"), logPath());
        env.insert(QStringLiteral("LC_ALL"), QStringLiteral("C"));
        // A glibc system: its loader's cache is there, and ldconfig (a stub) is asked what is in it.
        env.insert(QStringLiteral("GLANCE_ROOT"), root());
        writeFile(root() + QStringLiteral("/etc/ld.so.cache"), QByteArray());
        writeFile(logPath(), QByteArray());
    }

    QString root() const { return m_dir.path(); }
    QString home() const { return root() + QStringLiteral("/home"); }
    QString pathDir() const { return root() + QStringLiteral("/path"); }
    QString logPath() const { return root() + QStringLiteral("/stub.log"); }
    QString data() const { return home() + QStringLiteral("/.local/share/plasma-glance"); }
    QString units() const { return home() + QStringLiteral("/.config/systemd/user"); }

    QStringList log() const {
        return QString::fromUtf8(readFile(logPath())).split(QLatin1Char('\n'), Qt::SkipEmptyParts);
    }
    bool logged(const QString &prefix) const {
        for (const QString &line : log()) {
            if (line.startsWith(prefix))
                return true;
        }
        return false;
    }
    int count(const QString &prefix) const {
        int n = 0;
        for (const QString &line : log())
            n += line.startsWith(prefix) ? 1 : 0;
        return n;
    }
    void clearLog() { writeFile(logPath(), QByteArray()); }

    ScriptResult run(const QString &script, const QStringList &arguments = {},
                     const QProcessEnvironment &extra = {}) const {
        QProcessEnvironment environment = env;
        for (const QString &key : extra.keys())
            environment.insert(key, extra.value(key));
        QProcess process;
        process.setProcessEnvironment(environment);
        process.setWorkingDirectory(home());
        process.start(pathDir() + QStringLiteral("/sh"), QStringList{script} + arguments);
        ScriptResult result;
        if (!process.waitForFinished(120000)) {
            process.kill();
            process.waitForFinished();
            return result;
        }
        result.exitCode = process.exitStatus() == QProcess::NormalExit ? process.exitCode() : -1;
        result.out = QString::fromUtf8(process.readAllStandardOutput());
        result.err = QString::fromUtf8(process.readAllStandardError());
        return result;
    }

    // The runtime libraries ldconfig reports: libQt6Core.so.6 -> libQt6Core.so.6.11.1 and so on.
    void setRuntime(const QString &qt, const QString &layerShell) {
        const QString libs = root() + QStringLiteral("/libs");
        QDir(libs).removeRecursively();
        QDir().mkpath(libs);
        QByteArray listing = "2 libs found in cache `/etc/ld.so.cache'\n";
        const QList<QPair<QString, QString>> found{
            {QStringLiteral("libQt6Core.so.6"), qt},
            {QStringLiteral("libLayerShellQtInterface.so.6"), layerShell}};
        for (const auto &[name, version] : found) {
            const QString real = name + version.mid(1);
            writeFile(libs + QLatin1Char('/') + real, QByteArray());
            QFile::link(real, libs + QLatin1Char('/') + name);
            listing +=
                "\t" + name.toUtf8() + " (libc6,x86-64) => " + libs.toUtf8() + "/" + name.toUtf8() + "\n";
        }
        writeFile(root() + QStringLiteral("/ldconfig.txt"), listing);
        env.insert(QStringLiteral("STUB_LDCONFIG"), root() + QStringLiteral("/ldconfig.txt"));
    }

    QProcessEnvironment env;

private:
    QTemporaryDir m_dir;
};

} // namespace testing
