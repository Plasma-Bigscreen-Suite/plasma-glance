// The real "plasma-glance update" with the real get.sh and install.sh in a StubHome: stub curl
// serves a fake release from a directory; systemctl, busctl and ldconfig are stubs too.
#include "serviceprocess.h"
#include "stubhome.h"

#include <QCryptographicHash>
#include <QJsonDocument>
#include <QJsonObject>

using namespace testing;

class UpdateFlowTest : public QObject {
    Q_OBJECT

private:
    std::unique_ptr<StubHome> s;

    QString releases() const { return s->root() + QStringLiteral("/releases"); }

    // Packs release `number` as the release workflow does and lists it in SHA256SUMS.
    void publish(const QString &number) {
        const QString packing = s->root() + QStringLiteral("/packing");
        const QString prebuilt = QStringLiteral("plasma-glance-") + number + QStringLiteral("-x86_64");
        makeReleaseTree(packing + QLatin1Char('/') + prebuilt, number, QStringLiteral("STUB_SELF_CHECK"));
        writeFile(packing + QStringLiteral("/plasma-glance-") + number + QStringLiteral("/VERSION"),
                  number.toUtf8() + "\n");
        QDir().mkpath(releases());
        const QString tar = QStandardPaths::findExecutable(QStringLiteral("tar"));
        QByteArray sums;
        for (const auto &[name, dir] :
             {QPair<QString, QString>{prebuilt + QStringLiteral(".tar.gz"), prebuilt},
              QPair<QString, QString>{QStringLiteral("plasma-glance-") + number +
                                          QStringLiteral("-source.tar.gz"),
                                      QStringLiteral("plasma-glance-") + number}}) {
            runTool(tar, {QStringLiteral("-czf"), releases() + QLatin1Char('/') + name, dir}, packing);
            sums += QCryptographicHash::hash(readFile(releases() + QLatin1Char('/') + name),
                                             QCryptographicHash::Sha256)
                        .toHex() +
                    "  " + name.toUtf8() + "\n";
        }
        writeFile(releases() + QStringLiteral("/SHA256SUMS"), sums);
    }

    ScriptResult update(const QString &latest) {
        QProcessEnvironment env = s->env;
        env.insert(QStringLiteral("STUB_LATEST_URL"),
                   QStringLiteral("https://github.com/Plasma-Bigscreen-Suite/plasma-glance/releases/tag/") +
                       latest);
        QProcess process;
        process.setProcessEnvironment(env);
        process.start(binary(QStringLiteral("plasma-glance")), {QStringLiteral("update")});
        ScriptResult result;
        if (!waitFor(process, 120000))
            return result;
        result.exitCode = process.exitCode();
        result.out = QString::fromUtf8(process.readAllStandardOutput());
        result.err = QString::fromUtf8(process.readAllStandardError());
        if (result.exitCode != 0)
            qDebug().noquote() << result.out << result.err;
        return result;
    }

    QString result() const {
        return QJsonDocument::fromJson(readFile(s->data() + QStringLiteral("/update-state.json")))
            .object()
            .value(QStringLiteral("result"))
            .toString();
    }

    QString current() const { return QFileInfo(s->data() + QStringLiteral("/current")).symLinkTarget(); }

private Q_SLOTS:
    void init() {
        s = std::make_unique<StubHome>();
        s->setRuntime(QStringLiteral("6.11.1"), QStringLiteral("6.8.2"));
        s->env.insert(QStringLiteral("PLASMA_GLANCE_HEALTH_TRIES"), QStringLiteral("2"));
        s->env.insert(QStringLiteral("STUB_RELEASES_DIR"), releases());
        s->env.insert(
            QStringLiteral("PLASMA_GLANCE_RELEASES"),
            QStringLiteral("https://example.invalid/Plasma-Bigscreen-Suite/plasma-glance/releases"));
        // Installed: 0.1.0, through its own installer.
        publish(QStringLiteral("0.1.0"));
        const QString tree = s->root() + QStringLiteral("/packing/plasma-glance-0.1.0-x86_64");
        QCOMPARE(s->run(tree + QStringLiteral("/share/plasma-glance/install.sh")).exitCode, 0);
        QCOMPARE(current(), s->data() + QStringLiteral("/releases/0.1.0"));
    }

    void cleanup() {
        QVERIFY(!s->logged(QStringLiteral("SUDO")));
        s.reset();
    }

    void updatesToNewerRelease() {
        publish(QStringLiteral("0.2.0"));
        s->clearLog();
        const ScriptResult result = update(QStringLiteral("v0.2.0"));
        QCOMPARE(result.exitCode, 0);
        QVERIFY(result.out.contains(QStringLiteral("Updating Plasma Glance 0.1.0 to v0.2.0")));
        QCOMPARE(current(), s->data() + QStringLiteral("/releases/0.2.0"));
        QVERIFY(s->logged(QStringLiteral("busctl --user --auto-start=no get-property")));
        QVERIFY(s->logged(QStringLiteral("systemctl --user restart plasma-glance.service")));
    }

    void staysWhenLatest() {
        s->clearLog();
        const ScriptResult result = update(QStringLiteral("v0.1.0"));
        QCOMPARE(result.exitCode, 0);
        QVERIFY(result.out.contains(QStringLiteral("up to date")));
        QCOMPARE(current(), s->data() + QStringLiteral("/releases/0.1.0"));
        QCOMPARE(s->count(QStringLiteral("curl")), 1);
    }

    void waitsWhileBusy() {
        publish(QStringLiteral("0.2.0"));
        s->env.insert(QStringLiteral("STUB_GLANCE_STATE"), QStringLiteral("fullscreen"));
        QCOMPARE(update(QStringLiteral("v0.2.0")).exitCode, 75);
        QCOMPARE(current(), s->data() + QStringLiteral("/releases/0.1.0"));
    }

    void staysStagedAndSwitchesLaterWithoutTheNetwork() {
        publish(QStringLiteral("0.2.0"));
        s->env.insert(QStringLiteral("STUB_GLANCE_STATE"), QStringLiteral("passive"));
        QCOMPARE(update(QStringLiteral("v0.2.0")).exitCode, 75);
        const QJsonObject staged =
            QJsonDocument::fromJson(readFile(s->data() + QStringLiteral("/update-state.json"))).object();
        QCOMPARE(staged.value(QStringLiteral("staged")).toString(), QStringLiteral("v0.2.0"));
        QCOMPARE(staged.value(QStringLiteral("reason")).toString(),
                 QStringLiteral("waiting until nothing is showing"));
        // Later (wake, idle, the next session), offline: the staged copy is switched to.
        s->env.insert(QStringLiteral("STUB_GLANCE_STATE"), QStringLiteral("idle"));
        QVERIFY(QDir(releases()).removeRecursively());
        s->clearLog();
        const ScriptResult result = update(QStringLiteral("v0.2.0"));
        QCOMPARE(result.exitCode, 0);
        QVERIFY(result.out.contains(QStringLiteral("to the staged v0.2.0")));
        QCOMPARE(current(), s->data() + QStringLiteral("/releases/0.2.0"));
        QCOMPARE(s->count(QStringLiteral("curl")), 0);
        QVERIFY(s->logged(QStringLiteral("systemctl --user restart plasma-glance.service")));
        const QJsonObject done =
            QJsonDocument::fromJson(readFile(s->data() + QStringLiteral("/update-state.json"))).object();
        QCOMPARE(done.value(QStringLiteral("staged")).toString(), QString());
        QCOMPARE(done.value(QStringLiteral("result")).toString(), QStringLiteral("Updated to v0.2.0"));
    }

    void saysWhyItCannotBeInstalled() {
        publish(QStringLiteral("0.2.0"));
        // An older Qt than the release needs, and nothing to build it with.
        s->setRuntime(QStringLiteral("6.5.0"), QStringLiteral("6.8.2"));
        QVERIFY(QFile::remove(s->pathDir() + QStringLiteral("/cmake")));
        QVERIFY(writeFile(s->pathDir() + QStringLiteral("/dnf"), "#!/bin/sh\n", true));
        s->clearLog();
        const ScriptResult update = this->update(QStringLiteral("v0.2.0"));
        QCOMPARE(update.exitCode, 1);
        QVERIFY(update.err.contains(QStringLiteral("sudo dnf install cmake gcc-c++ make qt6-qtbase-devel")));
        QVERIFY(result().startsWith(
            QStringLiteral("v0.2.0 cannot be installed here: the released programs cannot be used (they need "
                           "Qt 6.8.0, this has 6.5.0), and cmake and a C++ compiler are needed")));
        QVERIFY(result().contains(QStringLiteral("sudo dnf install cmake")));
        QCOMPARE(current(), s->data() + QStringLiteral("/releases/0.1.0"));
        QVERIFY(!s->logged(QStringLiteral("systemctl")));
    }

    void withoutSystemdTheSuiteRestartsIt() {
        for (const QString &tool : {QStringLiteral("systemctl"), QStringLiteral("busctl")})
            QVERIFY(QFile::remove(s->pathDir() + QLatin1Char('/') + tool));
        QVERIFY(QDir(s->home()).removeRecursively());
        QVERIFY(writeFile(s->home() + QStringLiteral("/.local/bin/bigscreen-suite"),
                          "#!/bin/sh\necho \"suite $*\" >>\"$STUB_LOG\"\n"
                          "[ \"$2\" != status ] || echo '{\"load\": \"loaded\", \"active\": \"active\"}'\n",
                          true));
        const QString tree = s->root() + QStringLiteral("/packing/plasma-glance-0.1.0-x86_64");
        QCOMPARE(s->run(tree + QStringLiteral("/share/plasma-glance/install.sh")).exitCode, 0);
        QVERIFY(QFile::exists(s->data() + QStringLiteral("/services.json")));
        QVERIFY(!QDir(s->units()).exists());
        publish(QStringLiteral("0.2.0"));
        s->clearLog();
        QCOMPARE(update(QStringLiteral("v0.2.0")).exitCode, 0);
        QCOMPARE(current(), s->data() + QStringLiteral("/releases/0.2.0"));
        QCOMPARE(result(), QStringLiteral("Updated to v0.2.0"));
        QCOMPARE(s->count(QStringLiteral("suite service restart plasma-glance.service")), 1);
    }
};

QTEST_GUILESS_MAIN(UpdateFlowTest)
#include "tst_update_flow.moc"
