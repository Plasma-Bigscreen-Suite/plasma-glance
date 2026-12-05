// packaging/install.sh in a StubHome: fake release trees whose binaries are scripts, stubs for
// systemctl, busctl, cmake, ldconfig and uname. Nothing touches the real session or systemd.
#include "stubhome.h"

#include <QFileInfo>

using namespace testing;

namespace {

const QString kVersion = QStringLiteral("0.2.0");

// A release tree as the release workflow packs it: bin/ with both binaries (here scripts) and
// share/plasma-glance/ with the installer, its templates and BUILD-INFO.
// `selfCheckVariable`: the environment variable whose value the self-check exits with.
QString makeTree(const QString &dir, const QString &version, const QString &selfCheckVariable,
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
                  "printf '{\"id\":\"x\",\"ok\":true,\"result\":{\"version\":\"" +
                  version.toUtf8() + "\"}}\\n'\n",
              true);
    writeFile(share + QStringLiteral("/BUILD-INFO"), "version=" + version.toUtf8() + "\nqt=" + qt.toUtf8() +
                                                         "\nlayershellqt=" + layerShell.toUtf8() +
                                                         "\narch=" + arch.toUtf8() + "\n");
    for (const QString &script : {QStringLiteral("install.sh"), QStringLiteral("get.sh")})
        QFile::copy(sourceDir() + QStringLiteral("/packaging/") + script, share + QLatin1Char('/') + script);
    for (const QString &sub :
         {QStringLiteral("systemd"), QStringLiteral("dbus"), QStringLiteral("applications")}) {
        const QDir from(sourceDir() + QStringLiteral("/packaging/") + sub);
        QDir().mkpath(share + QLatin1Char('/') + sub);
        for (const QString &file : from.entryList(QDir::Files))
            QFile::copy(from.filePath(file), share + QLatin1Char('/') + sub + QLatin1Char('/') + file);
    }
    return share + QStringLiteral("/install.sh");
}

} // namespace

class InstallerTest : public QObject {
    Q_OBJECT

private:
    std::unique_ptr<StubHome> s;
    // The version of the last release() made; its source tarball goes to install.sh.
    QString m_last;

    // The runtime libraries ldconfig reports: libQt6Core.so.6 -> libQt6Core.so.6.11.1 and so on.
    void setRuntime(const QString &qt, const QString &layerShell) {
        const QString libs = s->root() + QStringLiteral("/libs");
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
        writeFile(s->root() + QStringLiteral("/ldconfig.txt"), listing);
        s->env.insert(QStringLiteral("STUB_LDCONFIG"), s->root() + QStringLiteral("/ldconfig.txt"));
    }

    // A prebuilt release of `version`, the source tarball, and the tree a source build installs.
    QString release(const QString &version = kVersion, const QString &qt = QStringLiteral("6.8.0"),
                    const QString &layerShell = QStringLiteral("6.2.0"),
                    const QString &arch = QStringLiteral("x86_64")) {
        m_last = version;
        const QString base = s->root() + QStringLiteral("/release-") + version;
        const QString script =
            makeTree(base, version, QStringLiteral("STUB_PREBUILT_SELF_CHECK"), qt, layerShell, arch);
        makeTree(s->root() + QStringLiteral("/built-") + version, version,
                 QStringLiteral("STUB_BUILT_SELF_CHECK"));
        s->env.insert(QStringLiteral("STUB_BUILT_TREE"), s->root() + QStringLiteral("/built-") + version);
        const QString src = s->root() + QStringLiteral("/src/plasma-glance-") + version;
        writeFile(src + QStringLiteral("/VERSION"), version.toUtf8() + "\n");
        writeFile(src + QStringLiteral("/CMakeLists.txt"), "project(plasma-glance)\n");
        runTool(QStandardPaths::findExecutable(QStringLiteral("tar")),
                {QStringLiteral("-czf"), tarball(version), QStringLiteral("plasma-glance-") + version},
                s->root() + QStringLiteral("/src"));
        return script;
    }

    QString tarball(const QString &version = kVersion) const {
        return s->root() + QStringLiteral("/plasma-glance-") + version + QStringLiteral("-source.tar.gz");
    }

    ScriptResult install(const QString &script, QStringList arguments = {},
                         const QProcessEnvironment &extra = {}) {
        arguments.prepend(tarball(m_last));
        arguments.prepend(QStringLiteral("--source-tarball"));
        const ScriptResult result = s->run(script, arguments, extra);
        if (result.exitCode != 0)
            qDebug().noquote() << result.out << result.err;
        return result;
    }

    QString current() const { return QFileInfo(s->data() + QStringLiteral("/current")).symLinkTarget(); }

    bool builtFromSource() const { return s->logged(QStringLiteral("cmake --install")); }

private Q_SLOTS:
    void init() {
        s = std::make_unique<StubHome>();
        s->env.insert(QStringLiteral("PLASMA_GLANCE_HEALTH_TRIES"), QStringLiteral("2"));
        setRuntime(QStringLiteral("6.11.1"), QStringLiteral("6.8.2"));
    }

    void cleanup() {
        // Never sudo.
        QVERIFY2(!s->logged(QStringLiteral("SUDO")), "install.sh called sudo");
        s.reset();
    }

    void freshInstallUsesPrebuilt() {
        const ScriptResult result = install(release());
        QCOMPARE(result.exitCode, 0);
        QVERIFY(!builtFromSource());
        QCOMPARE(current(), s->data() + QStringLiteral("/releases/0.2.0"));
        QVERIFY(s->logged(QStringLiteral("service 0.2.0 --self-check")));
        QVERIFY(s->logged(QStringLiteral("systemctl --user enable plasma-glance.service")));
        QVERIFY(s->logged(QStringLiteral("systemctl --user restart plasma-glance.service")));
        QVERIFY(s->logged(QStringLiteral("systemctl --user enable --now plasma-glance-update.timer")));
        QVERIFY(s->logged(QStringLiteral("cli 0.2.0 state")));
        QVERIFY(s->logged(
            QStringLiteral("xdg-mime default plasma-glance-url.desktop x-scheme-handler/plasma-glance")));
        QVERIFY(result.out.contains(QStringLiteral("is installed and running")));
        QVERIFY(!QFile::exists(s->data() + QStringLiteral("/releases/0.2.0.new")));
    }

    void layoutAndRenderedFiles() {
        QCOMPARE(install(release()).exitCode, 0);
        const QString unit =
            QString::fromUtf8(readFile(s->units() + QStringLiteral("/plasma-glance.service")));
        QVERIFY(unit.contains(QStringLiteral("ExecStart=") + s->data() +
                              QStringLiteral("/current/bin/plasma-glance-service\n")));
        QVERIFY(!unit.contains(QLatin1Char('@')));
        QVERIFY(QString::fromUtf8(readFile(s->units() + QStringLiteral("/plasma-glance-update.service")))
                    .contains(QStringLiteral("ExecStart=") + s->data() +
                              QStringLiteral("/current/bin/plasma-glance update")));
        QVERIFY(QFile::exists(s->units() + QStringLiteral("/plasma-glance-update.timer")));
        QVERIFY(QString::fromUtf8(
                    readFile(s->home() +
                             QStringLiteral("/.local/share/dbus-1/services/org.bigscreen.Glance.service")))
                    .contains(QStringLiteral("SystemdService=plasma-glance.service")));
        QVERIFY(
            QString::fromUtf8(
                readFile(s->home() + QStringLiteral("/.local/share/applications/plasma-glance-url.desktop")))
                .contains(QStringLiteral("Exec=") + s->home() +
                          QStringLiteral("/.local/bin/plasma-glance %u")));
        QCOMPARE(QFileInfo(s->home() + QStringLiteral("/.local/bin/plasma-glance")).symLinkTarget(),
                 s->data() + QStringLiteral("/current/bin/plasma-glance"));
        QVERIFY(QFile::exists(s->data() + QStringLiteral("/get.sh")));
        QVERIFY(QFileInfo(s->data() + QStringLiteral("/current")).isSymLink());
    }

    void olderQtBuildsFromSource() {
        setRuntime(QStringLiteral("6.7.3"), QStringLiteral("6.8.2"));
        const ScriptResult result = install(release());
        QCOMPARE(result.exitCode, 0);
        QVERIFY(builtFromSource());
        QVERIFY(result.out.contains(QStringLiteral("they need Qt 6.8.0, this has 6.7.3")));
        QVERIFY(s->logged(QStringLiteral("cmake -S ")));
        QVERIFY(s->log().join(QLatin1Char('\n')).contains(QStringLiteral("-DBUILD_TESTING=OFF")));
        QCOMPARE(current(), s->data() + QStringLiteral("/releases/0.2.0"));
    }

    void olderLayerShellBuildsFromSource() {
        setRuntime(QStringLiteral("6.11.1"), QStringLiteral("6.1.9"));
        const ScriptResult result = install(release());
        QCOMPARE(result.exitCode, 0);
        QVERIFY(builtFromSource());
        QVERIFY(result.out.contains(QStringLiteral("LayerShellQt 6.2.0")));
    }

    void newerMinorIsEnough() {
        setRuntime(QStringLiteral("6.10.0"), QStringLiteral("6.2.0"));
        QCOMPARE(install(release(kVersion, QStringLiteral("6.9.12"))).exitCode, 0);
        QVERIFY(!builtFromSource());
    }

    void selfCheckFailureBuildsFromSource() {
        QProcessEnvironment env;
        env.insert(QStringLiteral("STUB_PREBUILT_SELF_CHECK"), QStringLiteral("1"));
        const ScriptResult result = install(release(), {}, env);
        QCOMPARE(result.exitCode, 0);
        QVERIFY(builtFromSource());
        QVERIFY(result.out.contains(QStringLiteral("they do not start here")));
    }

    void otherArchitectureBuildsFromSource() {
        QProcessEnvironment env;
        env.insert(QStringLiteral("STUB_ARCH"), QStringLiteral("aarch64"));
        QCOMPARE(install(release(), {}, env).exitCode, 0);
        QVERIFY(builtFromSource());
    }

    void fromSourceFlag() {
        QCOMPARE(install(release(), {QStringLiteral("--from-source")}).exitCode, 0);
        QVERIFY(builtFromSource());
    }

    void sourceTreeBuilds() {
        // packaging/install.sh in an unpacked source tarball (what get.sh runs on other machines).
        release();
        const QString tree = s->root() + QStringLiteral("/src/plasma-glance-0.2.0");
        QDir().mkpath(tree + QStringLiteral("/packaging"));
        QFile::copy(sourceDir() + QStringLiteral("/packaging/install.sh"),
                    tree + QStringLiteral("/packaging/install.sh"));
        const ScriptResult result =
            s->run(tree + QStringLiteral("/packaging/install.sh"), {QStringLiteral("--from-source")});
        QCOMPARE(result.exitCode, 0);
        QVERIFY(builtFromSource());
        QVERIFY(s->log().join(QLatin1Char('\n')).contains(QStringLiteral("cmake -S ") + tree));
        QCOMPARE(current(), s->data() + QStringLiteral("/releases/0.2.0"));
    }

    void noCmakeStopsAndLeavesInstall() {
        QCOMPARE(install(release(QStringLiteral("0.1.0"))).exitCode, 0);
        // No cmake on this television, and a Qt older than the release needs.
        QVERIFY(QFile::remove(s->pathDir() + QStringLiteral("/cmake")));
        setRuntime(QStringLiteral("6.5.0"), QStringLiteral("6.8.2"));
        s->clearLog();
        const ScriptResult result = install(release());
        QCOMPARE(result.exitCode, 1);
        QVERIFY(result.err.contains(QStringLiteral("sudo apt install cmake g++ qt6-base-dev")));
        QVERIFY(
            result.err.contains(QStringLiteral("Runtime Qt: 6.5.0; the release was built with Qt 6.8.0")));
        QCOMPARE(current(), s->data() + QStringLiteral("/releases/0.1.0"));
        QVERIFY(!QFile::exists(s->data() + QStringLiteral("/releases/0.2.0")));
        QVERIFY(!QFile::exists(s->data() + QStringLiteral("/releases/0.2.0.new")));
        QVERIFY(!s->logged(QStringLiteral("systemctl")));
    }

    void sourceBuildFailureLeavesInstall() {
        QCOMPARE(install(release(QStringLiteral("0.1.0"))).exitCode, 0);
        for (const QString &step :
             {QStringLiteral("configure"), QStringLiteral("build"), QStringLiteral("install")}) {
            s->clearLog();
            QProcessEnvironment env;
            env.insert(QStringLiteral("STUB_CMAKE_FAIL"), step);
            const ScriptResult result = install(release(), {QStringLiteral("--from-source")}, env);
            QCOMPARE(result.exitCode, 1);
            QVERIFY(
                result.err.contains(QStringLiteral("Nothing that was installed before has been changed")));
            QCOMPARE(current(), s->data() + QStringLiteral("/releases/0.1.0"));
            QVERIFY(!QFile::exists(s->data() + QStringLiteral("/releases/0.2.0.new")));
        }
        // The build installs binaries that do not start.
        QProcessEnvironment env;
        env.insert(QStringLiteral("STUB_BUILT_SELF_CHECK"), QStringLiteral("1"));
        QCOMPARE(install(release(), {QStringLiteral("--from-source")}, env).exitCode, 1);
        QCOMPARE(current(), s->data() + QStringLiteral("/releases/0.1.0"));
    }

    void noAutoUpdateDisablesTimer() {
        QCOMPARE(install(release(), {QStringLiteral("--no-auto-update")}).exitCode, 0);
        QVERIFY(s->logged(QStringLiteral("systemctl --user disable --now plasma-glance-update.timer")));
        QVERIFY(!s->logged(QStringLiteral("systemctl --user enable --now plasma-glance-update.timer")));
    }

    void noStartStartsNothing() {
        const ScriptResult result = install(release(), {QStringLiteral("--no-start")});
        QCOMPARE(result.exitCode, 0);
        QVERIFY(s->logged(QStringLiteral("systemctl --user daemon-reload")));
        QVERIFY(!s->logged(QStringLiteral("systemctl --user enable")));
        QVERIFY(!s->logged(QStringLiteral("systemctl --user restart")));
        QVERIFY(!s->logged(QStringLiteral("cli 0.2.0 state")));
        QCOMPARE(current(), s->data() + QStringLiteral("/releases/0.2.0"));
    }

    void updateWaitsWhenBusy() {
        QCOMPARE(install(release(QStringLiteral("0.1.0"))).exitCode, 0);
        QProcessEnvironment env;
        env.insert(QStringLiteral("STUB_GLANCE_STATE"), QStringLiteral("fullscreen"));
        const ScriptResult result = install(release(), {QStringLiteral("--update")}, env);
        QCOMPARE(result.exitCode, 75);
        QVERIFY(result.out.contains(QStringLiteral("busy")));
        QCOMPARE(current(), s->data() + QStringLiteral("/releases/0.1.0"));
        QVERIFY(QFile::exists(s->data() + QStringLiteral("/releases/0.2.0/bin/plasma-glance")));
        QVERIFY(s->logged(QStringLiteral("busctl --user --auto-start=no get-property org.bigscreen.Glance")));
        // Idle: it switches.
        env.insert(QStringLiteral("STUB_GLANCE_STATE"), QStringLiteral("idle"));
        QCOMPARE(install(release(), {QStringLiteral("--update")}, env).exitCode, 0);
        QCOMPARE(current(), s->data() + QStringLiteral("/releases/0.2.0"));
    }

    void updateWhenServiceAbsent() {
        QCOMPARE(install(release(), {QStringLiteral("--update")}).exitCode, 0);
        QCOMPARE(current(), s->data() + QStringLiteral("/releases/0.2.0"));
    }

    void healthCheckFailureRollsBack() {
        QCOMPARE(install(release(QStringLiteral("0.1.0"))).exitCode, 0);
        s->clearLog();
        QProcessEnvironment env;
        env.insert(QStringLiteral("STUB_STATE"), QStringLiteral("down"));
        const ScriptResult result = install(release(), {}, env);
        QCOMPARE(result.exitCode, 1);
        QVERIFY(result.err.contains(QStringLiteral("going back to 0.1.0")));
        QCOMPARE(current(), s->data() + QStringLiteral("/releases/0.1.0"));
        QCOMPARE(readFile(s->data() + QStringLiteral("/failed-version")), QByteArray("0.2.0\n"));
        QCOMPARE(s->count(QStringLiteral("systemctl --user restart plasma-glance.service")), 2);
        QCOMPARE(QFileInfo(s->home() + QStringLiteral("/.local/bin/plasma-glance")).symLinkTarget(),
                 s->data() + QStringLiteral("/current/bin/plasma-glance"));
        // A later good install clears the mark.
        QCOMPARE(install(release()).exitCode, 0);
        QVERIFY(!QFile::exists(s->data() + QStringLiteral("/failed-version")));
    }

    void firstInstallHealthFailure() {
        QProcessEnvironment env;
        env.insert(QStringLiteral("STUB_STATE"), QStringLiteral("down"));
        const ScriptResult result = install(release(), {}, env);
        QCOMPARE(result.exitCode, 1);
        QVERIFY(result.err.contains(QStringLiteral("journalctl --user -u plasma-glance.service")));
        QVERIFY(s->logged(QStringLiteral("systemctl --user disable --now plasma-glance.service")));
    }

    void successPrunesOldReleases() {
        for (const QString &version :
             {QStringLiteral("0.1.0"), QStringLiteral("0.1.5"), QStringLiteral("0.2.0")})
            QCOMPARE(install(release(version)).exitCode, 0);
        QCOMPARE(QDir(s->data() + QStringLiteral("/releases")).entryList(QDir::Dirs | QDir::NoDotAndDotDot),
                 (QStringList{QStringLiteral("0.1.5"), QStringLiteral("0.2.0")}));
    }

    void reinstallSameVersion() {
        QCOMPARE(install(release()).exitCode, 0);
        QCOMPARE(install(release()).exitCode, 0);
        QCOMPARE(current(), s->data() + QStringLiteral("/releases/0.2.0"));
        QCOMPARE(QDir(s->data() + QStringLiteral("/releases")).entryList(QDir::Dirs | QDir::NoDotAndDotDot),
                 QStringList{QStringLiteral("0.2.0")});
    }

    void uninstallRemovesEverythingButConfig() {
        QCOMPARE(install(release()).exitCode, 0);
        writeFile(s->home() + QStringLiteral("/.config/plasma-glance/settings.json"), "{}");
        const ScriptResult result =
            s->run(s->data() + QStringLiteral("/current/share/plasma-glance/install.sh"),
                   {QStringLiteral("--uninstall")});
        QCOMPARE(result.exitCode, 0);
        QVERIFY(s->logged(QStringLiteral(
            "systemctl --user disable --now plasma-glance-update.timer plasma-glance.service")));
        QVERIFY(!QFile::exists(s->data()));
        QVERIFY(!QFile::exists(s->units() + QStringLiteral("/plasma-glance.service")));
        QVERIFY(!QFile::exists(s->units() + QStringLiteral("/plasma-glance-update.timer")));
        QVERIFY(!QFileInfo::exists(s->home() + QStringLiteral("/.local/bin/plasma-glance")));
        QVERIFY(!QFile::exists(s->home() +
                               QStringLiteral("/.local/share/dbus-1/services/org.bigscreen.Glance.service")));
        QVERIFY(QFile::exists(s->home() + QStringLiteral("/.config/plasma-glance/settings.json")));
        QVERIFY(result.out.contains(QStringLiteral("were kept")));
    }

    void unknownOptionExit2() {
        const QString script = release();
        QCOMPARE(s->run(script, {QStringLiteral("--frobnicate")}).exitCode, 2);
        QCOMPARE(s->run(script, {QStringLiteral("--source-tarball")}).exitCode, 2);
        const ScriptResult help = s->run(script, {QStringLiteral("--help")});
        QCOMPARE(help.exitCode, 0);
        QVERIFY(help.out.contains(QStringLiteral("--no-auto-update")));
        QVERIFY(!QFile::exists(s->data()));
    }
};

QTEST_GUILESS_MAIN(InstallerTest)
#include "tst_installer.moc"
