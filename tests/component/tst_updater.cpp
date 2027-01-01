// The updater's decisions and calls with a fake process runner; no network, no installer.
#include "stubhome.h"
#include "update.h"
#include "updater.h"

#include <QDateTime>

using namespace testing;
using namespace glance::cli;

namespace {

QString contents(FILE *file) {
    std::rewind(file);
    QByteArray bytes;
    char buffer[4096];
    while (const size_t read = std::fread(buffer, 1, sizeof buffer, file))
        bytes.append(buffer, static_cast<qsizetype>(read));
    return QString::fromUtf8(bytes);
}

struct Call {
    QString program;
    QStringList arguments;
    QString pinned;
    QString report;
};

} // namespace

class UpdaterTest : public QObject {
    Q_OBJECT

private:
    QTemporaryDir dir;
    QList<Call> calls;
    QString latest =
        QStringLiteral("https://github.com/Plasma-Bigscreen-Suite/plasma-glance/releases/tag/v0.2.0");
    int curlExit = 0;
    int getExit = 0;
    // The installer writes failed-version, as install.sh does when it rolls back.
    bool rollBack = false;
    // What the installer writes into PLASMA_GLANCE_REPORT, and into the release it built here.
    QByteArray reported;
    QByteArray builtHere;
    FILE *out = nullptr;
    FILE *err = nullptr;

    ProcessRunner fake() {
        return [this](const QString &program, const QStringList &arguments, const QProcessEnvironment &env) {
            calls.append({program, arguments, env.value(QStringLiteral("PLASMA_GLANCE_VERSION")),
                          env.value(QStringLiteral("PLASMA_GLANCE_REPORT"))});
            if (program == QLatin1String("curl"))
                return ProcessResult{curlExit, latest};
            if (rollBack)
                writeFile(dir.path() + QStringLiteral("/failed-version"), "0.2.0\n");
            if (!reported.isEmpty())
                writeFile(calls.last().report, reported);
            if (!builtHere.isEmpty())
                writeFile(dir.path() + QStringLiteral("/releases/0.2.0/share/plasma-glance/BUILT_HERE"),
                          builtHere);
            return ProcessResult{getExit, QStringLiteral("installer output\n")};
        };
    }

    int update(const QString &installed = QStringLiteral("0.1.0")) {
        return runUpdate(installed, dir.path(), fake(), out, err);
    }

    glance::UpdateRecord record() const {
        return glance::parseUpdateRecord(readFile(dir.path() + QStringLiteral("/update-state.json")));
    }

    QString stagedInstaller() const {
        return dir.path() + QStringLiteral("/releases/0.2.0/share/plasma-glance/install.sh");
    }

    // A release an earlier run staged and could not switch to.
    void stage(const QString &tag) {
        glance::UpdateRecord waiting;
        waiting.staged = tag;
        waiting.reason = QStringLiteral("waiting until nothing is showing");
        writeFile(dir.path() + QStringLiteral("/update-state.json"), glance::updateRecordToJson(waiting));
        writeFile(stagedInstaller(), "true\n");
    }

private Q_SLOTS:
    void init() {
        calls.clear();
        latest =
            QStringLiteral("https://github.com/Plasma-Bigscreen-Suite/plasma-glance/releases/tag/v0.2.0");
        curlExit = 0;
        getExit = 0;
        rollBack = false;
        reported.clear();
        builtHere.clear();
        out = std::tmpfile();
        err = std::tmpfile();
        writeFile(dir.path() + QStringLiteral("/get.sh"), "true\n");
        QFile::remove(dir.path() + QStringLiteral("/failed-version"));
        QFile::remove(dir.path() + QStringLiteral("/build-failed"));
        QFile::remove(dir.path() + QStringLiteral("/update-state.json"));
        qunsetenv("SYSTEMD_EXEC_PID");
        qunsetenv("PLASMA_GLANCE_NIGHTLY");
        QDir(dir.path() + QStringLiteral("/releases")).removeRecursively();
    }

    void cleanup() {
        std::fclose(out);
        std::fclose(err);
    }

    void upToDateRunsNothing() {
        QCOMPARE(update(QStringLiteral("0.2.0")), 0);
        QCOMPARE(calls.size(), 1);
        QCOMPARE(calls.first().program, QStringLiteral("curl"));
        QVERIFY(calls.first().arguments.contains(QStringLiteral("%{url_effective}")));
        QVERIFY(calls.first().arguments.last().endsWith(QStringLiteral("/releases/latest")));
        QVERIFY(contents(out).contains(QStringLiteral("up to date")));
    }

    void neverDowngrades() {
        QCOMPARE(update(QStringLiteral("0.3.0")), 0);
        QCOMPARE(calls.size(), 1);
    }

    void skipsReleaseThatFailed() {
        writeFile(dir.path() + QStringLiteral("/failed-version"), "0.2.0\n");
        QCOMPARE(update(), 0);
        QCOMPARE(calls.size(), 1);
        QVERIFY(contents(out).contains(QStringLiteral("did not work here before")));
    }

    void runsGetWithPinnedVersionAndUpdateFlag() {
        QCOMPARE(update(), 0);
        QCOMPARE(calls.size(), 2);
        QCOMPARE(calls.last().program, QStringLiteral("sh"));
        QCOMPARE(calls.last().arguments,
                 (QStringList{dir.path() + QStringLiteral("/get.sh"), QStringLiteral("--update")}));
        QCOMPARE(calls.last().pinned, QStringLiteral("v0.2.0"));
        QVERIFY(contents(out).contains(QStringLiteral("installer output")));
    }

    void busyPasses75() {
        getExit = 75;
        QCOMPARE(update(), 75);
        QVERIFY(contents(out).contains(QStringLiteral("busy")));
    }

    void getFailureIs1() {
        getExit = 1;
        QCOMPARE(update(), 1);
        QVERIFY(contents(err).contains(QStringLiteral("the update to v0.2.0 failed")));
    }

    void missingGetSh() {
        QFile::remove(dir.path() + QStringLiteral("/get.sh"));
        QCOMPARE(update(), 1);
        QVERIFY(contents(err).contains(QStringLiteral("get.sh is missing")));
        QCOMPARE(calls.size(), 1);
    }

    void curlFailure() {
        curlExit = 6;
        QCOMPARE(update(), 1);
        QVERIFY(contents(err).contains(QStringLiteral("cannot reach GitHub")));
        curlExit = 0;
        latest = QStringLiteral("https://github.com/Plasma-Bigscreen-Suite/plasma-glance/releases/latest");
        QCOMPARE(update(), 1);
        QVERIFY(contents(err).contains(QStringLiteral("cannot tell which release")));
    }

    void busyRemembersTheStagedRelease() {
        getExit = 75;
        QCOMPARE(update(), 75);
        const glance::UpdateRecord record = this->record();
        QCOMPARE(record.staged, QStringLiteral("v0.2.0"));
        QCOMPARE(record.reason, QStringLiteral("waiting until nothing is showing"));
        QCOMPARE(record.result, QStringLiteral("Found v0.2.0, staged"));
        QVERIFY(QDateTime::fromString(record.checked, Qt::ISODate).isValid());
    }

    void recordsEveryResult() {
        QCOMPARE(update(QStringLiteral("0.2.0")), 0);
        QCOMPARE(record().result, QStringLiteral("Up to date (latest: v0.2.0)"));
        QCOMPARE(update(), 0);
        QCOMPARE(record().result, QStringLiteral("Updated to v0.2.0"));
        QVERIFY(record().staged.isEmpty());
        curlExit = 6;
        QCOMPARE(update(), 1);
        QCOMPARE(record().result, QStringLiteral("Could not reach GitHub"));
        curlExit = 0;
        writeFile(dir.path() + QStringLiteral("/failed-version"), "0.2.0\n");
        QCOMPARE(update(), 0);
        QCOMPARE(record().result, QStringLiteral("v0.2.0 did not work here before; staying on 0.1.0"));
        QFile::remove(dir.path() + QStringLiteral("/get.sh"));
        QFile::remove(dir.path() + QStringLiteral("/failed-version"));
        QCOMPARE(update(), 1);
        QVERIFY(record().result.contains(QStringLiteral("installer is missing")));
        getExit = 1;
        writeFile(dir.path() + QStringLiteral("/get.sh"), "true\n");
        QCOMPARE(update(), 1);
        QCOMPARE(record().result, QStringLiteral("The update to v0.2.0 failed"));
    }

    void recordsWhyAReleaseCannotBeInstalled() {
        getExit = 1;
        reported = "the released programs cannot be used (no), and cmake is needed\n";
        QCOMPARE(update(), 1);
        const QString why = QStringLiteral("v0.2.0 cannot be installed here: the released programs cannot be "
                                           "used (no), and cmake is needed");
        QCOMPARE(record().result, why);
        QVERIFY(contents(err).contains(why + QStringLiteral("; nothing was switched")));
        QVERIFY(!contents(err).contains(QStringLiteral("failed")));
        // The file is this run's own, and gone after it.
        QVERIFY(!calls.last().report.isEmpty());
        QVERIFY(!QFile::exists(calls.last().report));
        // A staged release that no longer fits says so too.
        stage(QStringLiteral("v0.2.0"));
        reported = "they do not fit this system: x\n";
        QCOMPARE(update(), 1);
        QCOMPARE(record().result,
                 QStringLiteral("v0.2.0 cannot be installed here: they do not fit this system: x"));
    }

    void recordsWhatASuccessLeavesOpen() {
        reported = "; it starts at the next login\n";
        QCOMPARE(update(), 0);
        QCOMPARE(record().result, QStringLiteral("Updated to v0.2.0; it starts at the next login"));
        reported.clear();
        builtHere = "they do not fit this system: x\n";
        QCOMPARE(update(), 0);
        QCOMPARE(record().result, QStringLiteral("Updated to v0.2.0; built here, because the released "
                                                 "programs cannot be used (they do not fit this system: x)"));
        getExit = 75;
        QFile::remove(dir.path() + QStringLiteral("/update-state.json"));
        QCOMPARE(update(), 75);
        QCOMPARE(record().result, QStringLiteral("Found v0.2.0, staged; built here, because the released "
                                                 "programs cannot be used (they do not fit this system: x)"));
    }

    void builtHereOutlivesTheNextCheck() {
        // Installed by an updater that did not know: the file is all there is.
        writeFile(dir.path() + QStringLiteral("/releases/0.2.0/share/plasma-glance/BUILT_HERE"),
                  "they do not fit this system: x\n");
        const QString why =
            QStringLiteral("Up to date (latest: v0.2.0); built here, because the released programs cannot be "
                           "used (they do not fit this system: x)");
        for (int night = 0; night < 2; ++night) {
            QCOMPARE(update(QStringLiteral("0.2.0")), 0);
            QCOMPARE(record().result, why);
        }
        QVERIFY(
            contents(out).contains(QStringLiteral("is up to date (latest: v0.2.0); built here, because")));
    }

    void aFailedBuildIsNotTriedEveryNight() {
        writeFile(dir.path() + QStringLiteral("/build-failed"), "0.2.0\nthe build failed\n");
        const QString why = QStringLiteral("v0.2.0 cannot be installed here: the build failed");
        const auto asNight = [this](const char *name, const QByteArray &value) {
            qputenv(name, value);
            calls.clear();
            const int status = update();
            qunsetenv(name);
            return status;
        };
        const QByteArray self = QByteArray::number(QCoreApplication::applicationPid());
        QCOMPARE(asNight("SYSTEMD_EXEC_PID", self), 0);
        QCOMPARE(calls.size(), 1);
        QCOMPARE(record().result, why);
        QVERIFY(contents(out).contains(QStringLiteral("Staying on Plasma Glance 0.1.0. ") + why));
        QCOMPARE(asNight("PLASMA_GLANCE_NIGHTLY", "1"), 0);
        QCOMPARE(calls.size(), 1);
        // A person, also in a terminal that something of systemd started; and a newer release.
        QCOMPARE(asNight("SYSTEMD_EXEC_PID", "1"), 0);
        QCOMPARE(calls.size(), 2);
        QCOMPARE(record().result, QStringLiteral("Updated to v0.2.0"));
        latest =
            QStringLiteral("https://github.com/Plasma-Bigscreen-Suite/plasma-glance/releases/tag/v0.2.1");
        QCOMPARE(asNight("SYSTEMD_EXEC_PID", self), 0);
        QCOMPARE(calls.size(), 2);
        QCOMPARE(calls.last().pinned, QStringLiteral("v0.2.1"));
    }

    void switchesToTheStagedReleaseWithoutTheNetwork() {
        stage(QStringLiteral("v0.2.0"));
        QCOMPARE(update(), 0);
        QCOMPARE(calls.size(), 1);
        QCOMPARE(calls.first().program, QStringLiteral("sh"));
        QCOMPARE(calls.first().arguments, (QStringList{stagedInstaller(), QStringLiteral("--update")}));
        QVERIFY(contents(out).contains(QStringLiteral("to the staged v0.2.0")));
        QVERIFY(record().staged.isEmpty());
        QVERIFY(record().reason.isEmpty());
        QCOMPARE(record().result, QStringLiteral("Updated to v0.2.0"));
    }

    void stagedAndStillBusy() {
        stage(QStringLiteral("v0.2.0"));
        getExit = 75;
        QCOMPARE(update(), 75);
        QCOMPARE(calls.size(), 1);
        QCOMPARE(record().staged, QStringLiteral("v0.2.0"));
    }

    void stagedThatFails() {
        stage(QStringLiteral("v0.2.0"));
        getExit = 1;
        // It did not switch, and was not rolled back: it waits on.
        QCOMPARE(update(), 1);
        QCOMPARE(record().staged, QStringLiteral("v0.2.0"));
        // It switched, did not come up and was rolled back: never again.
        rollBack = true;
        QCOMPARE(update(), 1);
        QVERIFY(record().staged.isEmpty());
        QVERIFY(record().reason.isEmpty());
        calls.clear();
        QCOMPARE(update(), 0);
        QCOMPARE(calls.size(), 1);
        QCOMPARE(calls.first().program, QStringLiteral("curl"));
    }

    void stagedButGoneOrInstalled() {
        // Its files are gone: downloaded again.
        stage(QStringLiteral("v0.2.0"));
        QFile::remove(stagedInstaller());
        QCOMPARE(update(), 0);
        QCOMPARE(calls.size(), 2);
        QCOMPARE(calls.last().pinned, QStringLiteral("v0.2.0"));
        // Installed since: forgotten.
        stage(QStringLiteral("v0.2.0"));
        calls.clear();
        latest = QStringLiteral("https://example.invalid/releases/latest");
        QCOMPARE(update(QStringLiteral("0.2.0")), 1);
        QCOMPARE(calls.size(), 1);
        QVERIFY(record().staged.isEmpty());
    }

    void unwritableRecord() {
        QVERIFY(QDir().mkpath(dir.path() + QStringLiteral("/update-state.json")));
        QCOMPARE(update(QStringLiteral("0.2.0")), 0);
        QVERIFY(contents(err).contains(QStringLiteral("cannot write")));
        QVERIFY(QDir(dir.path() + QStringLiteral("/update-state.json")).removeRecursively());
    }

    void installedFromBuildInfo() {
        QCOMPARE(installedVersion(dir.path(), QStringLiteral("0.0.0-dev")), QStringLiteral("0.0.0-dev"));
        writeFile(dir.path() + QStringLiteral("/current/share/plasma-glance/BUILD-INFO"),
                  "qt=6.8.0\nversion=0.1.5\n");
        QCOMPARE(installedVersion(dir.path(), QStringLiteral("0.0.0-dev")), QStringLiteral("0.1.5"));
        writeFile(dir.path() + QStringLiteral("/current/share/plasma-glance/BUILD-INFO"), "qt=6.8.0\n");
        QCOMPARE(installedVersion(dir.path(), QStringLiteral("0.0.0-dev")), QStringLiteral("0.0.0-dev"));
        QVERIFY(dataDirectory().endsWith(QStringLiteral("/plasma-glance")));
    }

    void realProcesses() {
        const ProcessRunner run = processRunner(2000);
        const ProcessResult done =
            run(QStringLiteral("sh"), {QStringLiteral("-c"), QStringLiteral("echo hi; exit 3")},
                QProcessEnvironment::systemEnvironment());
        QCOMPARE(done.exitCode, 3);
        QCOMPARE(done.out, QStringLiteral("hi\n"));
        QCOMPARE(processRunner(200)(QStringLiteral("sleep"), {QStringLiteral("5")},
                                    QProcessEnvironment::systemEnvironment())
                     .exitCode,
                 -1);
        QCOMPARE(run(QStringLiteral("/nonexistent/program"), {}, QProcessEnvironment::systemEnvironment())
                     .exitCode,
                 -1);
        // Killed by a signal.
        QCOMPARE(run(QStringLiteral("sh"), {QStringLiteral("-c"), QStringLiteral("kill -9 $$")},
                     QProcessEnvironment::systemEnvironment())
                     .exitCode,
                 -1);
    }
};

QTEST_GUILESS_MAIN(UpdaterTest)
#include "tst_updater.moc"
