// What install.sh leaves about building a release here: why, and why not.
#include "buildrecord.h"

#include <QDir>
#include <QFile>
#include <QJsonDocument>
#include <QJsonObject>
#include <QTemporaryDir>
#include <QTest>

using namespace glance;

class BuildRecordTest : public QObject {
    Q_OBJECT

private:
    QTemporaryDir dir;

    void write(const QString &name, const QByteArray &content) {
        const QString path = dir.filePath(name);
        QVERIFY(QDir().mkpath(QFileInfo(path).path()));
        QFile file(path);
        QVERIFY(file.open(QIODevice::WriteOnly));
        file.write(content);
    }

private Q_SLOTS:
    void builtHere() {
        QCOMPARE(builtHereReason(dir.path(), QStringLiteral("1.2.3")), QString());
        write(QStringLiteral("releases/1.2.3/share/plasma-glance/BUILT_HERE"), "they do not fit\n");
        QCOMPARE(builtHereReason(dir.path(), QStringLiteral("1.2.3")), QStringLiteral("they do not fit"));
        QCOMPARE(builtHereReason(dir.path(), QStringLiteral("v1.2.3")), QStringLiteral("they do not fit"));
        QCOMPARE(builtHereReason(dir.path(), QStringLiteral("1.2.4")), QString());
    }

    void failedBuild() {
        QCOMPARE(failedBuildReason(dir.path(), QStringLiteral("v1.2.3")), QString());
        write(QStringLiteral("build-failed"), "1.2.3\nno compiler\n");
        QCOMPARE(failedBuildReason(dir.path(), QStringLiteral("v1.2.3")), QStringLiteral("no compiler"));
        QCOMPARE(failedBuildReason(dir.path(), QStringLiteral("v1.2.4")), QString());
        // Cut off: it failed all the same.
        write(QStringLiteral("build-failed"), "1.2.3");
        QCOMPARE(failedBuildReason(dir.path(), QStringLiteral("v1.2.3")),
                 QStringLiteral("building it failed"));
        forgetFailedBuild(QString());
        QVERIFY(QFile::exists(dir.filePath(QStringLiteral("build-failed"))));
        forgetFailedBuild(dir.path());
        QVERIFY(!QFile::exists(dir.filePath(QStringLiteral("build-failed"))));
    }

    void stateSaysIt() {
        write(QStringLiteral("releases/1.2.3/share/plasma-glance/BUILT_HERE"), "they do not fit\n");
        const QString built =
            QStringLiteral(R"({"id":"x","ok":true,"result":{"state":"idle","version":"1.2.3"}})");
        const QString told = withBuiltHere(built, dir.path());
        // install.sh looks for the version and the state as the service writes them.
        QVERIFY(told.contains(QStringLiteral(R"("version":"1.2.3")")));
        QVERIFY(told.contains(QStringLiteral(R"("state":"idle")")));
        QCOMPARE(QJsonDocument::fromJson(told.toUtf8())
                     .object()
                     .value(QStringLiteral("result"))
                     .toObject()
                     .value(QStringLiteral("built_here"))
                     .toString(),
                 QStringLiteral("they do not fit"));
        // Everything else stays as the service said it.
        for (const QString &answer : {QStringLiteral(R"({"ok": true, "result": {"version": "1.2.4"}})"),
                                      QStringLiteral(R"({"ok": false, "error": {"code": "x"}})"),
                                      QStringLiteral("no json"), QString()})
            QCOMPARE(withBuiltHere(answer, dir.path()), answer);
    }
};

QTEST_GUILESS_MAIN(BuildRecordTest)
#include "tst_buildrecord.moc"
