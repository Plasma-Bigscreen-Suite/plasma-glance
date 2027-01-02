// The service assembled from its real parts around the fakes, on the test's private bus.
#pragma once

#include "bridgeclient.h"
#include "controlsbackend.h"
#include "fakes.h"
#include "glanceservice.h"
#include "lockmonitor.h"
#include "presenter.h"
#include "provider.h"
#include "settingsstore.h"

#include <QDBusConnection>
#include <QFile>
#include <QJsonDocument>
#include <QNetworkAccessManager>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>

#include <memory>

namespace testing {

struct Harness {
    explicit Harness(int bridgeTimeoutMs = 1500, const QByteArray &settingsJson = QByteArray(),
                     int forwardGiveUpMs = glance::kForwardGiveUpMs,
                     int takeTimeoutMs = glance::kTakeTimeoutMs, glance::OverlayWindow *realWindow = nullptr,
                     glance::FilmWindow *film = nullptr) {
        if (!settingsJson.isEmpty())
            writeSettings(settingsJson);
        settings = std::make_unique<glance::SettingsStore>(dir.path());
        lock = std::make_unique<glance::LockMonitor>(QDBusConnection::sessionBus());
        bridge = std::make_unique<glance::BridgeClient>(QDBusConnection::sessionBus(), bridgeTimeoutMs,
                                                        takeTimeoutMs);
        controls = std::make_unique<glance::ControlsBackend>(QDBusConnection::sessionBus(), bridge.get(),
                                                             settings.get(), bridgeTimeoutMs);
        glance::registerBuiltinProviders(providers, false);
        glance::PresenterDeps deps;
        deps.surface = &surface;
        deps.window = realWindow ? realWindow : &window;
        deps.film = film;
        deps.bridge = bridge.get();
        deps.providers = &providers;
        deps.settings = settings.get();
        deps.context.settings = settings.get();
        deps.context.network = &network;
        deps.context.execute = [this](const QJsonObject &request) { service->runOwn(request); };
        deps.context.bridge = bridge.get();
        deps.context.controls = controls.get();
        deps.context.clock = [this] { return now; };
        deps.context.cards = cards;
        deps.lostRetryMs = 50;
        presenter = std::make_unique<glance::Presenter>(deps);
        service = std::make_unique<glance::GlanceService>(glance::ServiceDeps{
            [this] { return now; }, settings.get(), lock.get(), bridge.get(), presenter.get(), false,
            QStringLiteral("1.2.3"), QStringLiteral("t"), forwardGiveUpMs, cards});
    }

    void writeSettings(const QByteArray &json) {
        QFile file(dir.path() + QStringLiteral("/settings.json"));
        QVERIFY(file.open(QIODevice::WriteOnly | QIODevice::Truncate));
        file.write(json);
    }

    // Waits until the bridge was seen and what it held at start-up was looked up, then forgets the
    // recorded calls. The bridge answers in order, so the answer to Status follows the one to List.
    bool meetBridge() {
        if (!QTest::qWaitFor([this] { return bridge->present(); }, 10000))
            return false;
        bool answered = false;
        bridge->status([&](std::optional<QJsonObject>) { answered = true; });
        const bool met = QTest::qWaitFor([&] { return answered; }, 10000);
        clearCalls();
        return met;
    }

    // Executes and waits for the reply (forwarded requests answer later).
    QJsonObject run(const QByteArray &request, const QString &sender = QStringLiteral(":1.999")) {
        QJsonObject result;
        bool answered = false;
        service->execute(request, sender, [&](const QString &reply) {
            result = QJsonDocument::fromJson(reply.toUtf8()).object();
            answered = true;
        });
        if (!answered && !QTest::qWaitFor([&] { return answered; }, 10000))
            qWarning("no reply within 10 s");
        return result;
    }

    QJsonObject run(const QJsonObject &request, const QString &sender = QStringLiteral(":1.999")) {
        return run(QJsonDocument(request).toJson(QJsonDocument::Compact), sender);
    }

    qint64 now = 1'700'000'000'000;
    QTemporaryDir dir;
    std::shared_ptr<glance::CardDesk> cards = std::make_shared<glance::CardDesk>();
    FakeSurface surface;
    FakeWindow window;
    glance::ProviderRegistry providers;
    QNetworkAccessManager network;
    std::unique_ptr<glance::SettingsStore> settings;
    std::unique_ptr<glance::LockMonitor> lock;
    std::unique_ptr<glance::BridgeClient> bridge;
    std::unique_ptr<glance::ControlsBackend> controls;
    std::unique_ptr<glance::Presenter> presenter;
    std::unique_ptr<glance::GlanceService> service;
};

inline QJsonObject notify(const QString &id, const QJsonObject &extra = {}) {
    QJsonObject request{
        {QStringLiteral("id"), id},
        {QStringLiteral("command"), QStringLiteral("show")},
        {QStringLiteral("content"), QJsonObject{{QStringLiteral("type"), QStringLiteral("notification")},
                                                {QStringLiteral("title"), QStringLiteral("Hello")}}}};
    for (auto it = extra.begin(); it != extra.end(); ++it)
        request.insert(it.key(), it.value());
    return request;
}

inline QJsonObject command(const QString &id, const QString &name, const QJsonObject &extra = {}) {
    QJsonObject request{{QStringLiteral("id"), id}, {QStringLiteral("command"), name}};
    for (auto it = extra.begin(); it != extra.end(); ++it)
        request.insert(it.key(), it.value());
    return request;
}

inline QJsonObject resultOf(const QJsonObject &reply) {
    return reply.value(QStringLiteral("result")).toObject();
}

inline QString codeOf(const QJsonObject &reply) {
    return reply.value(QStringLiteral("error")).toObject().value(QStringLiteral("code")).toString();
}

} // namespace testing
