// The real service and the real command line, on the test's private bus, with the fake bridge
// and the fake screen saver in this process.
#include "fakebridge.h"
#include "fakescreensaver.h"
#include "serviceprocess.h"

#include <QJsonArray>

#include <memory>

using namespace testing;

namespace {

QJsonObject resultOf(const QJsonObject &reply) {
    return reply.value(QStringLiteral("result")).toObject();
}

QString codeOf(const QJsonObject &reply) {
    return reply.value(QStringLiteral("error")).toObject().value(QStringLiteral("code")).toString();
}

QString activeTitle() {
    return state().value(QStringLiteral("active")).toObject().value(QStringLiteral("title")).toString();
}

QJsonObject show(const QString &id, const QString &title, int priority, const QJsonObject &extra = {}) {
    QJsonObject request{
        {QStringLiteral("id"), id},
        {QStringLiteral("command"), QStringLiteral("show")},
        {QStringLiteral("priority"), priority},
        {QStringLiteral("content"), QJsonObject{{QStringLiteral("type"), QStringLiteral("notification")},
                                                {QStringLiteral("title"), title}}}};
    for (auto it = extra.begin(); it != extra.end(); ++it)
        request.insert(it.key(), it.value());
    return request;
}

QProcessEnvironment withoutBus() {
    // An address that cannot work; never unset it, so nothing falls back to a real session bus.
    QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
    env.insert(QStringLiteral("DBUS_SESSION_BUS_ADDRESS"),
               QStringLiteral("unix:path=/nonexistent/glance-test-bus"));
    return env;
}

} // namespace

class FlowTest : public QObject {
    Q_OBJECT

private Q_SLOTS:
    void init() { clearCalls(); }

    void showStateDismiss() {
        ServiceProcess service;
        QVERIFY(service.startReady());
        CliResult shown =
            runCli({QStringLiteral("show"), QStringLiteral("--notify"), QStringLiteral("Doorbell")});
        QCOMPARE(shown.exitCode, 0);
        QVERIFY(resultOf(shown.reply()).value(QStringLiteral("overlay_id")).isString());
        CliResult state = runCli({QStringLiteral("state")});
        QCOMPARE(state.exitCode, 0);
        QCOMPARE(resultOf(state.reply()).value(QStringLiteral("state")).toString(),
                 QStringLiteral("passive"));
        QCOMPARE(
            resultOf(state.reply()).value(QStringLiteral("active")).toObject().value(QStringLiteral("title")),
            QJsonValue(QStringLiteral("Doorbell")));
        QVERIFY(service.waitForLine(QStringLiteral("surface passive")));
        QCOMPARE(runCli({QStringLiteral("dismiss")}).exitCode, 0);
        QCOMPARE(resultOf(runCli({QStringLiteral("state")}).reply()).value(QStringLiteral("state")),
                 QJsonValue(QStringLiteral("idle")));
        QVERIFY(service.waitForLine(QStringLiteral("surface unmapped")));
        // Refused: nothing to expand.
        CliResult refused = runCli({QStringLiteral("expand")});
        QCOMPARE(refused.exitCode, 1);
        QVERIFY(refused.err.contains(QStringLiteral("not_found")));
        QCOMPARE(service.stop(), 0);
    }

    void expandBeginsBeforeKeyboard() {
        FakeBridge bridge;
        QVERIFY(bridge.start());
        ServiceProcess service;
        QVERIFY(service.startReady());
        QVERIFY(execute(show(QStringLiteral("a"), QStringLiteral("Film"), 50,
                             {{QStringLiteral("pause_media"), true}}))
                    .value(QStringLiteral("ok"))
                    .toBool());
        QVERIFY(service.waitForLine(QStringLiteral("surface passive")));
        bridge.holdBegin = true;
        QCOMPARE(codeOf(execute({{QStringLiteral("id"), QStringLiteral("b")},
                                 {QStringLiteral("command"), QStringLiteral("expand")}})),
                 QString());
        QTRY_COMPARE(bridge.pending(), 1);
        QTest::qWait(300);
        QCOMPARE(service.indexOf(QStringLiteral("surface exclusive")), -1);
        // State already says fullscreen while the keyboard is not taken yet.
        QCOMPARE(state().value(QStringLiteral("state")).toString(), QStringLiteral("fullscreen"));
        bridge.release();
        QVERIFY(service.waitForLine(QStringLiteral("surface exclusive")));
        QTRY_VERIFY(state().value(QStringLiteral("interruption")).toBool());
        QVERIFY(has(QStringLiteral("bridge.Begin")));
    }

    void dismissEndsAfterUnmap() {
        FakeBridge bridge;
        QVERIFY(bridge.start());
        ServiceProcess service;
        QVERIFY(service.startReady());
        execute(show(QStringLiteral("a"), QStringLiteral("Film"), 50,
                     {{QStringLiteral("presentation"), QStringLiteral("fullscreen")},
                      {QStringLiteral("pause_media"), true}}));
        QVERIFY(service.waitForLine(QStringLiteral("surface exclusive")));
        QTRY_VERIFY(state().value(QStringLiteral("interruption")).toBool());
        execute({{QStringLiteral("id"), QStringLiteral("d")},
                 {QStringLiteral("command"), QStringLiteral("dismiss")}});
        QTRY_COMPARE(bridge.ended, QStringList{QStringLiteral("i1")});
        // The End was sent after the surface was unmapped (the service logs before it sends).
        QVERIFY(service.indexOf(QStringLiteral("surface unmapped")) <
                service.indexOf(QStringLiteral("media interruption ended")));
    }

    void queueAndPriority() {
        ServiceProcess service;
        QVERIFY(service.startReady());
        execute(show(QStringLiteral("1"), QStringLiteral("low"), 10));
        execute(show(QStringLiteral("2"), QStringLiteral("mid"), 50));
        execute(show(QStringLiteral("3"), QStringLiteral("high"), 90));
        QCOMPARE(activeTitle(), QStringLiteral("high"));
        QCOMPARE(state().value(QStringLiteral("queued")).toInt(), 2);
        execute({{QStringLiteral("id"), QStringLiteral("d1")},
                 {QStringLiteral("command"), QStringLiteral("dismiss")}});
        QCOMPARE(activeTitle(), QStringLiteral("mid"));
        execute({{QStringLiteral("id"), QStringLiteral("d2")},
                 {QStringLiteral("command"), QStringLiteral("dismiss")}});
        QCOMPARE(activeTitle(), QStringLiteral("low"));
    }

    void lockRefusal() {
        FakeScreenSaver saver;
        QVERIFY(saver.start());
        ServiceProcess service;
        QVERIFY(service.startReady());
        execute(show(QStringLiteral("a"), QStringLiteral("Hello"), 50));
        QCOMPARE(state().value(QStringLiteral("state")).toString(), QStringLiteral("passive"));
        saver.setActive(true);
        QVERIFY(service.waitForLine(QStringLiteral("session locked")));
        QCOMPARE(state().value(QStringLiteral("state")).toString(), QStringLiteral("idle"));
        CliResult refused =
            runCli({QStringLiteral("show"), QStringLiteral("--notify"), QStringLiteral("Hi")});
        QCOMPARE(refused.exitCode, 1);
        QCOMPARE(codeOf(refused.reply()), QStringLiteral("locked"));
    }

    void idempotentRetry() {
        ServiceProcess service;
        QVERIFY(service.startReady());
        const QJsonObject request = show(QStringLiteral("same"), QStringLiteral("once"), 50);
        const QJsonObject first = execute(request);
        QCOMPARE(execute(request), first);
        QCOMPARE(state().value(QStringLiteral("queued")).toInt(), 0);
    }

    void malformedInputs_data() {
        QTest::addColumn<QByteArray>("request");
        QTest::addColumn<QString>("code");
        QTest::addColumn<QString>("id");
        QTest::newRow("not json") << QByteArray("{nope") << "invalid_request" << "";
        QTest::newRow("array") << QByteArray("[1,2]") << "invalid_request" << "";
        QTest::newRow("17 KiB") << QByteArray("{\"id\":\"big\",\"command\":\"get_state\",\"x\":\"") +
                                       QByteArray(17 * 1024, 'x') + QByteArray("\"}")
                                << "invalid_request" << "";
        QTest::newRow("unknown command")
            << QByteArray("{\"id\":\"u\",\"command\":\"explode\"}") << "unsupported"
            << "u";
        QTest::newRow("unknown field")
            << QByteArray("{\"id\":\"f\",\"command\":\"toggle\",\"x\":1}") << "invalid_request" << "f";
        QTest::newRow("wrong type") << QByteArray("{\"id\":\"t\",\"command\":\"show\",\"priority\":\"high\","
                                                  "\"content\":{\"type\":\"notification\",\"title\":\"a\"}}")
                                    << "invalid_request" << "t";
        QTest::newRow("long id") << QByteArray("{\"id\":\"") + QByteArray(129, 'a') +
                                        QByteArray("\",\"command\":\"get_state\"}")
                                 << "invalid_request" << "";
        QTest::newRow("deep") << QByteArray(2000, '[') + QByteArray(2000, ']') << "invalid_request" << "";
        QTest::newRow("bad utf-8") << QByteArray(
                                          "{\"id\":\"b\",\"command\":\"get_state\",\"x\":\"\xff\xfe\"}")
                                   << "invalid_request" << "";
        QTest::newRow("nul")
            << QByteArray("{\"id\":\"n\",\"command\":\"show\",\"content\":{\"type\":\"notification\","
                          "\"title\":\"a\\u0000b\"}}")
            << "invalid_request" << "n";
    }

    void malformedInputs() {
        QFETCH(QByteArray, request);
        QFETCH(QString, code);
        QFETCH(QString, id);
        // One service for every row.
        if (!m_shared) {
            m_shared = std::make_unique<ServiceProcess>();
            QVERIFY(m_shared->startReady());
        }
        const QJsonObject reply = QJsonDocument::fromJson(executeRaw(request).toUtf8()).object();
        QCOMPARE(reply.value(QStringLiteral("ok")).toBool(true), false);
        QCOMPARE(codeOf(reply), code);
        if (!id.isEmpty())
            QCOMPARE(reply.value(QStringLiteral("id")).toString(), id);
        QVERIFY(reply.contains(QStringLiteral("id")));
        // Still answering.
        QCOMPARE(state().value(QStringLiteral("ready")).toBool(), true);
    }

    void malformedInputsDone() { m_shared.reset(); }

    void entityOnlyForwarded() {
        FakeBridge bridge;
        QVERIFY(bridge.start());
        ServiceProcess service;
        QVERIFY(service.startReady());
        QTRY_VERIFY(service.indexOf(QStringLiteral("bridge interfaces")) >= 0);
        CliResult forwarded =
            runCli({QStringLiteral("show"), QStringLiteral("--camera"), QStringLiteral("camera.door")});
        QCOMPARE(forwarded.exitCode, 0);
        QCOMPARE(resultOf(forwarded.reply()).value(QStringLiteral("forwarded")).toBool(), true);
        QVERIFY(resultOf(forwarded.reply()).value(QStringLiteral("overlay_id")).isNull());
        QCOMPARE(bridge.requests.size(), 1);
        const QJsonObject payload = QJsonDocument::fromJson(bridge.requests.first().toUtf8()).object();
        QCOMPARE(payload.value(QStringLiteral("command")).toString(), QStringLiteral("show"));
        QCOMPARE(payload.value(QStringLiteral("arguments"))
                     .toObject()
                     .value(QStringLiteral("content"))
                     .toObject()
                     .value(QStringLiteral("entity"))
                     .toString(),
                 QStringLiteral("camera.door"));
    }

    void entityOnlyWithoutBridge() {
        ServiceProcess service;
        QVERIFY(service.startReady());
        CliResult refused =
            runCli({QStringLiteral("show"), QStringLiteral("--camera"), QStringLiteral("camera.door")});
        QCOMPARE(refused.exitCode, 1);
        QCOMPARE(codeOf(refused.reply()), QStringLiteral("unavailable"));
    }

    void linkIsThin() {
        ServiceProcess service;
        QVERIFY(service.startReady());
        CliResult shown = runCli({QStringLiteral("plasma-glance://show?notify=Hi&message=There")});
        QCOMPARE(shown.exitCode, 0);
        QCOMPARE(activeTitle(), QStringLiteral("Hi"));
        for (const QString &link :
             {QStringLiteral("plasma-glance://update"), QStringLiteral("plasma-glance:///etc/passwd"),
              QStringLiteral("plasma-glance://show?notify=a&notify=b")}) {
            const CliResult refused = runCli({link});
            QCOMPARE(refused.exitCode, 2);
            QVERIFY(refused.out.isEmpty());
        }
        QCOMPARE(activeTitle(), QStringLiteral("Hi"));
    }

    void cliExitCodes() {
        const CliResult help = runCli({QStringLiteral("help")});
        QCOMPARE(help.exitCode, 0);
        QVERIFY(help.out.startsWith(QStringLiteral("Usage: plasma-glance")));
        const CliResult version = runCli({QStringLiteral("version")});
        QCOMPARE(version.exitCode, 0);
        QVERIFY(version.out.startsWith(QStringLiteral("plasma-glance ")));
        const CliResult usage = runCli({QStringLiteral("show"), QStringLiteral("--bogus")});
        QCOMPARE(usage.exitCode, 2);
        QVERIFY(usage.err.contains(QStringLiteral("Usage:")));
        QCOMPARE(runCli({QStringLiteral("update")}).exitCode, 1);
        // No service on the bus and nothing to activate it.
        const CliResult absent = runCli({QStringLiteral("state")});
        QCOMPARE(absent.exitCode, 3);
        QVERIFY(absent.out.isEmpty());
        QVERIFY(absent.err.contains(QStringLiteral("not running")));
        QCOMPARE(runCli({QStringLiteral("state")}, withoutBus()).exitCode, 3);
    }

    void serviceArguments() {
        ServiceProcess version;
        version.start({QStringLiteral("--version")});
        QCOMPARE(version.finish(), 0);
        QVERIFY(version.output().startsWith(QStringLiteral("plasma-glance-service ")));
        ServiceProcess check;
        check.start({QStringLiteral("--self-check")});
        QCOMPARE(check.finish(), 0);
        QVERIFY(check.output().startsWith(QStringLiteral("ok ")));
        ServiceProcess bad;
        bad.start({QStringLiteral("--bogus")});
        QCOMPARE(bad.finish(), 2);
    }

    void secondServiceExits() {
        ServiceProcess first;
        QVERIFY(first.startReady());
        ServiceProcess second;
        second.start();
        QCOMPARE(second.finish(), 0);
        QVERIFY(second.output().contains(QStringLiteral("already running")));
        QCOMPARE(first.process.state(), QProcess::Running);
    }

    void noBusExits3() {
        ServiceProcess service(withoutBus());
        service.start();
        QCOMPARE(service.finish(), 3);
    }

    void sigtermQuitsCleanly() {
        ServiceProcess service;
        QVERIFY(service.startReady());
        QCOMPARE(service.stop(), 0);
        QCOMPARE(service.process.exitStatus(), QProcess::NormalExit);
    }

private:
    std::unique_ptr<ServiceProcess> m_shared;
};

QTEST_MAIN(FlowTest)
#include "tst_flow.moc"
