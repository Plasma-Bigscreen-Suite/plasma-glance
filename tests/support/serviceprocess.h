// The real binaries, run as child processes on the test's private bus (the test runs under
// dbus-run-session) with the offscreen platform. Waiting never blocks the test's event loop, so
// fakes living in the test process (bridge, screen saver) keep answering.
#pragma once

#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusPendingCall>
#include <QJsonDocument>
#include <QJsonObject>
#include <QProcess>
#include <QTest>
#include <QUuid>

namespace testing {

inline QString binary(const QString &name) {
    return qEnvironmentVariable("GLANCE_BINARY_DIR") + QStringLiteral("/bin/") + name;
}

inline bool waitFor(QProcess &process, int ms = 20000) {
    return QTest::qWaitFor([&] { return process.state() == QProcess::NotRunning; }, ms);
}

class ServiceProcess {
public:
    explicit ServiceProcess(const QProcessEnvironment &env = QProcessEnvironment::systemEnvironment()) {
        process.setProcessEnvironment(env);
        QObject::connect(&process, &QProcess::readyReadStandardError, [this] {
            buffer += QString::fromUtf8(process.readAllStandardError());
            qsizetype end;
            while ((end = buffer.indexOf(QLatin1Char('\n'))) >= 0) {
                lines.append(buffer.left(end));
                buffer.remove(0, end + 1);
            }
        });
    }
    ~ServiceProcess() { stop(); }

    void start(const QStringList &arguments = {}) {
        process.start(binary(QStringLiteral("plasma-glance-service")), arguments);
    }
    // Starts and waits for the ready line.
    bool startReady() {
        start();
        return waitForLine(QStringLiteral(" ready"));
    }
    bool waitForLine(const QString &needle, int ms = 20000) {
        return QTest::qWaitFor([&] { return indexOf(needle) >= 0; }, ms);
    }
    qsizetype indexOf(const QString &needle) const {
        for (qsizetype i = 0; i < lines.size(); ++i) {
            if (lines.at(i).contains(needle))
                return i;
        }
        return -1;
    }
    // SIGTERM and wait, so the service quits through its event loop and writes its coverage data.
    int stop() {
        if (process.state() != QProcess::NotRunning) {
            process.terminate();
            if (!waitFor(process))
                process.kill();
        }
        return process.exitStatus() == QProcess::NormalExit ? process.exitCode() : -1;
    }
    // Runs to the end (for --version and similar).
    int finish() {
        waitFor(process);
        return process.exitCode();
    }
    QString output() { return QString::fromUtf8(process.readAllStandardOutput()); }

    QProcess process;
    QStringList lines;
    QString buffer;
};

struct CliResult {
    int exitCode = -1;
    QString out;
    QString err;
    QJsonObject reply() const { return QJsonDocument::fromJson(out.toUtf8()).object(); }
};

inline CliResult runCli(const QStringList &arguments,
                        const QProcessEnvironment &env = QProcessEnvironment::systemEnvironment()) {
    QProcess process;
    process.setProcessEnvironment(env);
    process.start(binary(QStringLiteral("plasma-glance")), arguments);
    CliResult result;
    if (!waitFor(process))
        return result;
    result.exitCode = process.exitStatus() == QProcess::NormalExit ? process.exitCode() : -1;
    result.out = QString::fromUtf8(process.readAllStandardOutput());
    result.err = QString::fromUtf8(process.readAllStandardError());
    return result;
}

// A raw Execute from the test's own connection; the answer is waited for without blocking.
inline QString executeRaw(const QByteArray &request) {
    QDBusMessage message = QDBusMessage::createMethodCall(
        QStringLiteral("org.bigscreen.Glance"), QStringLiteral("/org/bigscreen/Glance"),
        QStringLiteral("org.bigscreen.Glance"), QStringLiteral("Execute"));
    message << QString::fromUtf8(request);
    QDBusPendingCall call = QDBusConnection::sessionBus().asyncCall(message, 10000);
    if (!QTest::qWaitFor([&] { return call.isFinished(); }, 15000))
        return QString();
    return call.reply().arguments().value(0).toString();
}

inline QJsonObject execute(const QJsonObject &request) {
    return QJsonDocument::fromJson(executeRaw(QJsonDocument(request).toJson(QJsonDocument::Compact)).toUtf8())
        .object();
}

inline QJsonObject state() {
    return execute({{QStringLiteral("id"), QUuid::createUuid().toString(QUuid::WithoutBraces)},
                    {QStringLiteral("command"), QStringLiteral("get_state")}})
        .value(QStringLiteral("result"))
        .toObject();
}

} // namespace testing
