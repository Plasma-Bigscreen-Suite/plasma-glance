#include "fakemedia.h"
#include "providers/cameraprovider.h"
#include "providers/camerasprovider.h"
#include "settingsstore.h"

#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>

using namespace testing;
using namespace glance;

class CamerasProviderTest : public QObject {
    Q_OBJECT

private:
    // Cameras with one HLS source each, played by fake backends.
    std::unique_ptr<CamerasProvider> grid(int count) {
        QList<Camera> cameras;
        for (int i = 0; i < count; ++i) {
            Camera camera;
            camera.entity = QStringLiteral("camera.c%1").arg(i);
            camera.sources = {
                {QStringLiteral("hls"), QUrl(QStringLiteral("http://127.0.0.1:1/%1.m3u8").arg(i))}};
            cameras.append(camera);
        }
        backends.clear();
        ProviderContext context;
        context.settings = settings.get();
        context.media = [this](QObject *parent) -> MediaBackend * {
            auto *backend = new FakeMediaBackend(parent);
            backends.append(backend);
            return backend;
        };
        return std::make_unique<CamerasProvider>(cameras, context);
    }

    QTemporaryDir dir;
    std::unique_ptr<SettingsStore> settings;
    QList<QPointer<FakeMediaBackend>> backends;

private Q_SLOTS:
    void initTestCase() { settings = std::make_unique<SettingsStore>(dir.path()); }

    void gridOfTwoToSix_data() {
        QTest::addColumn<int>("count");
        QTest::addColumn<int>("columns");
        QTest::newRow("2") << 2 << 2;
        QTest::newRow("4") << 4 << 2;
        QTest::newRow("5") << 5 << 3;
        QTest::newRow("6") << 6 << 3;
    }

    void gridOfTwoToSix() {
        QFETCH(int, count);
        QFETCH(int, columns);
        auto cameras = grid(count);
        QCOMPARE(cameras->view().fileName(), QStringLiteral("CamerasView.qml"));
        QCOMPARE(cameras->cameras().size(), count);
        QCOMPARE(cameras->columns(), columns);
        cameras->start();
        QCOMPARE(backends.size(), count);
        // Always silent, even fullscreen.
        cameras->setPresentation(Presentation::Fullscreen);
        for (const auto &backend : std::as_const(backends))
            QVERIFY(backend->muted);
        cameras->stop();
        for (const auto &backend : std::as_const(backends))
            QVERIFY(!backend->playing);
    }

    void readyWhenAnyIsReady() {
        auto cameras = grid(3);
        cameras->start();
        QCOMPARE(cameras->status(), QStringLiteral("loading"));
        backends.at(1)->deliver();
        QCOMPARE(cameras->status(), QStringLiteral("ready"));
    }

    void oneFailingCameraDoesNotStopOthers() {
        auto cameras = grid(2);
        cameras->start();
        for (CameraProvider *camera : cameras->children())
            camera->scaleDelay = [](int) { return 60000; };
        Q_EMIT backends.at(0)->failed(QStringLiteral("decode"));
        QCOMPARE(cameras->children().at(0)->status(), QStringLiteral("error"));
        QCOMPARE(cameras->status(), QStringLiteral("loading"));
        QVERIFY(backends.at(1)->playing);
        backends.at(1)->deliver();
        QCOMPARE(cameras->status(), QStringLiteral("ready"));
    }

    void errorWhenAllFail() {
        auto cameras = grid(2);
        cameras->start();
        for (CameraProvider *camera : cameras->children())
            camera->scaleDelay = [](int) { return 60000; };
        Q_EMIT backends.at(0)->failed(QStringLiteral("decode"));
        Q_EMIT backends.at(1)->failed(QStringLiteral("decode"));
        QCOMPARE(cameras->status(), QStringLiteral("error"));
        QCOMPARE(cameras->errorText(), QStringLiteral("The cameras are not reachable"));
    }
};

QTEST_MAIN(CamerasProviderTest)
#include "tst_camerasprovider.moc"
