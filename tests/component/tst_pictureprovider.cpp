#include "fakehttpserver.h"
#include "providers/pictureprovider.h"
#include "settingsstore.h"

#include <QBuffer>
#include <QFile>
#include <QNetworkAccessManager>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>
#include <QVideoFrame>

using namespace testing;
using glance::PictureProvider;

namespace {

QByteArray png(const QSize &size) {
    QImage image(size, QImage::Format_RGB32);
    image.fill(Qt::darkCyan);
    QByteArray bytes;
    QBuffer buffer(&bytes);
    buffer.open(QIODevice::WriteOnly);
    image.save(&buffer, "PNG");
    return bytes;
}

} // namespace

class PictureProviderTest : public QObject {
    Q_OBJECT

private:
    std::unique_ptr<PictureProvider> provider(const QString &path) {
        glance::Content content;
        content.type = QStringLiteral("image");
        content.url = server.url(path);
        return std::make_unique<PictureProvider>(content, &network, settings.get());
    }

    QTemporaryDir dir;
    QNetworkAccessManager network;
    FakeHttpServer server;
    std::unique_ptr<glance::SettingsStore> settings;

private Q_SLOTS:
    void initTestCase() {
        QFile file(dir.path() + QStringLiteral("/settings.json"));
        QVERIFY(file.open(QIODevice::WriteOnly));
        file.write("{\"trusted_origins\": [\"" + server.origin().toUtf8() + "\"]}");
        file.close();
        settings = std::make_unique<glance::SettingsStore>(dir.path());
        QCOMPARE(settings->settings().trustedOrigins.size(), 1);
    }

    void loadsAndPushesFrame() {
        server.route(QStringLiteral("/a.png"), body(png(QSize(64, 36)), "image/png"));
        auto picture = provider(QStringLiteral("/a.png"));
        QCOMPARE(picture->view().fileName(), QStringLiteral("PictureView.qml"));
        QVideoSink early;
        picture->setSink(&early);
        picture->setSink(&early);
        picture->start();
        QTRY_COMPARE(picture->status(), QStringLiteral("ready"));
        QCOMPARE(early.videoFrame().size(), QSize(64, 36));
        // A sink that comes later (the view loads after start) gets the picture at once.
        QVideoSink late;
        QSignalSpy changed(picture.get(), &PictureProvider::sinkChanged);
        picture->setSink(&late);
        QCOMPARE(changed.size(), 1);
        QCOMPARE(picture->sink(), &late);
        QCOMPARE(late.videoFrame().size(), QSize(64, 36));
        QCOMPARE(picture->image().size(), QSize(64, 36));
        picture->stop();
    }

    void errorStates_data() {
        QTest::addColumn<QString>("path");
        QTest::newRow("404") << QStringLiteral("/missing.png");
        QTest::newRow("not an image") << QStringLiteral("/text");
    }

    void errorStates() {
        QFETCH(QString, path);
        server.route(QStringLiteral("/text"), body("hello", "text/plain"));
        auto picture = provider(path);
        picture->start();
        QTRY_COMPARE(picture->status(), QStringLiteral("error"));
        QCOMPARE(picture->errorText(), QStringLiteral("The picture could not be loaded"));
    }

    void stopAborts() {
        HttpResponse hang;
        hang.hang = true;
        server.route(QStringLiteral("/hang"), hang);
        auto picture = provider(QStringLiteral("/hang"));
        picture->start();
        QTRY_VERIFY(server.requested.contains(QStringLiteral("/hang")));
        picture->stop();
        QTRY_COMPARE(server.open(), 0);
        QCOMPARE(picture->status(), QStringLiteral("loading"));
    }
};

QTEST_MAIN(PictureProviderTest)
#include "tst_pictureprovider.moc"
