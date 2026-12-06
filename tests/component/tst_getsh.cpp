// packaging/get.sh in a StubHome: the stub curl serves a fake release from a directory; the
// release's install.sh is a script that only logs how it was called.
#include "stubhome.h"

#include <QCryptographicHash>

using namespace testing;

namespace {

QByteArray sha256(const QString &path) {
    return QCryptographicHash::hash(readFile(path), QCryptographicHash::Sha256).toHex();
}

} // namespace

class GetShTest : public QObject {
    Q_OBJECT

private:
    std::unique_ptr<StubHome> s;

    QString releases() const { return s->root() + QStringLiteral("/releases"); }
    QString getSh() const { return sourceDir() + QStringLiteral("/packaging/get.sh"); }

    // Release `number` in the releases directory: both tarballs and SHA256SUMS listing `listed`.
    void publish(const QString &number,
                 const QStringList &listed = {QStringLiteral("x86_64"), QStringLiteral("source")}) {
        const QString packing = s->root() + QStringLiteral("/packing");
        const QString prebuilt = QStringLiteral("plasma-glance-") + number + QStringLiteral("-x86_64");
        const QString source = QStringLiteral("plasma-glance-") + number;
        writeFile(packing + QLatin1Char('/') + prebuilt + QStringLiteral("/share/plasma-glance/install.sh"),
                  "echo \"install $*\" >>\"$STUB_LOG\"\n");
        writeFile(packing + QLatin1Char('/') + source + QStringLiteral("/packaging/install.sh"),
                  "echo \"source-install $*\" >>\"$STUB_LOG\"\n");
        QDir().mkpath(releases());
        const QString tar = QStandardPaths::findExecutable(QStringLiteral("tar"));
        const QString prebuiltTar = releases() + QLatin1Char('/') + prebuilt + QStringLiteral(".tar.gz");
        const QString sourceTar = releases() + QLatin1Char('/') + source + QStringLiteral("-source.tar.gz");
        runTool(tar, {QStringLiteral("-czf"), prebuiltTar, prebuilt}, packing);
        runTool(tar, {QStringLiteral("-czf"), sourceTar, source}, packing);
        QByteArray sums;
        if (listed.contains(QStringLiteral("x86_64")))
            sums += sha256(prebuiltTar) + "  " + QFileInfo(prebuiltTar).fileName().toUtf8() + "\n";
        if (listed.contains(QStringLiteral("source")))
            sums += sha256(sourceTar) + "  " + QFileInfo(sourceTar).fileName().toUtf8() + "\n";
        writeFile(releases() + QStringLiteral("/SHA256SUMS"), sums);
    }

    ScriptResult get(const QStringList &arguments = {}, const QProcessEnvironment &extra = {}) {
        s->env.insert(QStringLiteral("STUB_RELEASES_DIR"), releases());
        s->env.insert(
            QStringLiteral("PLASMA_GLANCE_RELEASES"),
            QStringLiteral("https://example.invalid/Plasma-Bigscreen-Suite/plasma-glance/releases"));
        return s->run(getSh(), arguments, extra);
    }

    // Left behind in TMPDIR: nothing.
    bool workRemoved() const {
        return QDir(s->root() + QStringLiteral("/tmp"))
            .entryList(QDir::AllEntries | QDir::NoDotAndDotDot)
            .isEmpty();
    }

private Q_SLOTS:
    void init() { s = std::make_unique<StubHome>(); }
    void cleanup() { s.reset(); }

    void latestFromRedirect() {
        publish(QStringLiteral("0.2.0"));
        s->env.insert(
            QStringLiteral("STUB_LATEST_URL"),
            QStringLiteral("https://github.com/Plasma-Bigscreen-Suite/plasma-glance/releases/tag/v0.2.0"));
        const ScriptResult result = get();
        QCOMPARE(result.exitCode, 0);
        QVERIFY(s->logged(
            QStringLiteral("curl -fsSL --max-time 20 -o /dev/null -w %{url_effective} "
                           "https://example.invalid/Plasma-Bigscreen-Suite/plasma-glance/releases/latest")));
        QVERIFY(s->logged(QStringLiteral("curl -fsSL --max-time 300 -o")));
        QVERIFY(s->log().join(QLatin1Char('\n')).contains(QStringLiteral("/download/v0.2.0/SHA256SUMS")));
        QVERIFY(s->logged(QStringLiteral("install --source-tarball ")));
        QVERIFY(
            s->log().join(QLatin1Char('\n')).contains(QStringLiteral("plasma-glance-0.2.0-source.tar.gz")));
        QVERIFY(workRemoved());
    }

    void pinnedVersion() {
        publish(QStringLiteral("0.1.0"));
        QProcessEnvironment env;
        env.insert(QStringLiteral("PLASMA_GLANCE_VERSION"), QStringLiteral("v0.1.0"));
        QCOMPARE(get({}, env).exitCode, 0);
        QVERIFY(!s->logged(QStringLiteral("curl -fsSL --max-time 20 -o /dev/null -w")));
        QVERIFY(s->logged(QStringLiteral("install --source-tarball ")));
    }

    void badVersion() {
        publish(QStringLiteral("0.1.0"));
        for (const QString &version :
             {QStringLiteral("latest"), QStringLiteral("v1.2"), QStringLiteral("v1.2.3/../x")}) {
            QProcessEnvironment env;
            env.insert(QStringLiteral("PLASMA_GLANCE_VERSION"), version);
            const ScriptResult result = get({}, env);
            QCOMPARE(result.exitCode, 1);
            QVERIFY(result.err.contains(QStringLiteral("Not a release version")));
        }
        QVERIFY(!s->logged(QStringLiteral("install")));
    }

    void offline() {
        QProcessEnvironment env;
        env.insert(QStringLiteral("STUB_CURL_FAIL"), QStringLiteral("1"));
        const ScriptResult result = get({}, env);
        QCOMPARE(result.exitCode, 1);
        QVERIFY(result.err.contains(QStringLiteral("Is this computer online?")));
        // A release that cannot be downloaded.
        env.insert(QStringLiteral("PLASMA_GLANCE_VERSION"), QStringLiteral("v9.9.9"));
        env.remove(QStringLiteral("STUB_CURL_FAIL"));
        const ScriptResult missing = get({}, env);
        QCOMPARE(missing.exitCode, 1);
        QVERIFY(missing.err.contains(QStringLiteral("Cannot download SHA256SUMS of Plasma Glance v9.9.9")));
        QVERIFY(workRemoved());
    }

    void checksumMismatchInstallsNothing() {
        publish(QStringLiteral("0.2.0"));
        // The tarball changed after the sums were made.
        writeFile(releases() + QStringLiteral("/plasma-glance-0.2.0-x86_64.tar.gz"),
                  "not what was published");
        QProcessEnvironment env;
        env.insert(QStringLiteral("PLASMA_GLANCE_VERSION"), QStringLiteral("v0.2.0"));
        const ScriptResult result = get({}, env);
        QCOMPARE(result.exitCode, 1);
        QVERIFY(result.err.contains(QStringLiteral("do not match SHA256SUMS")));
        QVERIFY(!s->logged(QStringLiteral("install")));
        QVERIFY(workRemoved());
    }

    void tarballMissingFromSums() {
        publish(QStringLiteral("0.2.0"), {QStringLiteral("source")});
        QProcessEnvironment env;
        env.insert(QStringLiteral("PLASMA_GLANCE_VERSION"), QStringLiteral("v0.2.0"));
        const ScriptResult result = get({}, env);
        QCOMPARE(result.exitCode, 1);
        QVERIFY(result.err.contains(
            QStringLiteral("plasma-glance-0.2.0-x86_64.tar.gz is not listed in SHA256SUMS")));
        QVERIFY(!s->logged(QStringLiteral("install")));
    }

    void missingTool() {
        s = std::make_unique<StubHome>(QStringList{}, QStringList{QStringLiteral("sha256sum")});
        const ScriptResult result = get();
        QCOMPARE(result.exitCode, 1);
        QVERIFY(result.err.contains(QStringLiteral("get.sh needs sha256sum")));
        QVERIFY(!s->logged(QStringLiteral("curl")));
    }

    void passesOptionsOn() {
        publish(QStringLiteral("0.2.0"));
        QProcessEnvironment env;
        env.insert(QStringLiteral("PLASMA_GLANCE_VERSION"), QStringLiteral("v0.2.0"));
        QCOMPARE(get({QStringLiteral("--no-start"), QStringLiteral("--update")}, env).exitCode, 0);
        bool found = false;
        for (const QString &line : s->log())
            found = found || (line.startsWith(QStringLiteral("install --source-tarball ")) &&
                              line.endsWith(QStringLiteral(" --no-start --update")));
        QVERIFY(found);
    }

    void otherArchitectureBuildsFromSource() {
        publish(QStringLiteral("0.2.0"), {QStringLiteral("source")});
        QProcessEnvironment env;
        env.insert(QStringLiteral("PLASMA_GLANCE_VERSION"), QStringLiteral("v0.2.0"));
        env.insert(QStringLiteral("STUB_ARCH"), QStringLiteral("aarch64"));
        QCOMPARE(get({QStringLiteral("--no-start")}, env).exitCode, 0);
        QVERIFY(s->logged(QStringLiteral("source-install --from-source --no-start")));
        QVERIFY(!s->log().join(QLatin1Char('\n')).contains(QStringLiteral("x86_64.tar.gz")));
    }

    void truncatedScriptRunsNothing() {
        // A download that stopped halfway defines part of main and runs nothing.
        const QByteArray whole = readFile(getSh());
        const QString half = s->root() + QStringLiteral("/half.sh");
        writeFile(half, whole.left(whole.size() / 2));
        publish(QStringLiteral("0.2.0"));
        s->env.insert(
            QStringLiteral("STUB_LATEST_URL"),
            QStringLiteral("https://github.com/Plasma-Bigscreen-Suite/plasma-glance/releases/tag/v0.2.0"));
        s->run(half);
        QVERIFY(!s->logged(QStringLiteral("curl")));
        QVERIFY(!s->logged(QStringLiteral("install")));
    }
};

QTEST_GUILESS_MAIN(GetShTest)
#include "tst_getsh.moc"
