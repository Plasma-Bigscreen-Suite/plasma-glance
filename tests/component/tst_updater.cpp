// The updater's decisions and calls with a fake process runner; no network, no installer.
#include "stubhome.h"
#include "updater.h"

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
    FILE *out = nullptr;
    FILE *err = nullptr;

    ProcessRunner fake() {
        return [this](const QString &program, const QStringList &arguments, const QProcessEnvironment &env) {
            calls.append({program, arguments, env.value(QStringLiteral("PLASMA_GLANCE_VERSION"))});
            if (program == QLatin1String("curl"))
                return ProcessResult{curlExit, latest};
            return ProcessResult{getExit, QStringLiteral("installer output\n")};
        };
    }

    int update(const QString &installed = QStringLiteral("0.1.0")) {
        return runUpdate(installed, dir.path(), fake(), out, err);
    }

private Q_SLOTS:
    void init() {
        calls.clear();
        latest =
            QStringLiteral("https://github.com/Plasma-Bigscreen-Suite/plasma-glance/releases/tag/v0.2.0");
        curlExit = 0;
        getExit = 0;
        out = std::tmpfile();
        err = std::tmpfile();
        writeFile(dir.path() + QStringLiteral("/get.sh"), "true\n");
        QFile::remove(dir.path() + QStringLiteral("/failed-version"));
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
