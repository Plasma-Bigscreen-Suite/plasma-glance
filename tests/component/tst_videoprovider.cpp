#include "fakemedia.h"
#include "harness.h"
#include "providers/videoprovider.h"

#include <QVideoFrame>

using namespace testing;
using namespace glance;

class VideoProviderTest : public QObject {
    Q_OBJECT

private:
    std::unique_ptr<VideoProvider> video(bool wantsSound) {
        Content content;
        content.type = QStringLiteral("video");
        content.title = QStringLiteral("Clip");
        content.url = QUrl(QStringLiteral("http://127.0.0.1:1/clip.m3u8"));
        ProviderContext context;
        context.media = [this](QObject *parent) -> MediaBackend * {
            backend = new FakeMediaBackend(parent);
            return backend;
        };
        context.execute = [this](const QJsonObject &request) { executed.append(request); };
        return std::make_unique<VideoProvider>(content, wantsSound, context);
    }

    QPointer<FakeMediaBackend> backend;
    QList<QJsonObject> executed;

private Q_SLOTS:
    void init() {
        clearCalls();
        executed.clear();
    }

    void plays() {
        auto clip = video(false);
        QCOMPARE(clip->view().fileName(), QStringLiteral("VideoView.qml"));
        QCOMPARE(clip->title(), QStringLiteral("Clip"));
        QVideoSink view;
        clip->setSink(&view);
        clip->setSink(&view);
        QCOMPARE(clip->sink(), &view);
        clip->start();
        QCOMPARE(backend->url.path(), QStringLiteral("/clip.m3u8"));
        QCOMPARE(clip->status(), QStringLiteral("loading"));
        backend->deliver(QSize(32, 18));
        QCOMPARE(clip->status(), QStringLiteral("ready"));
        QCOMPARE(view.videoFrame().size(), QSize(32, 18));
        clip->stop();
        QVERIFY(!backend->playing);
    }

    void audioOnlyWhenNotMuted() {
        auto quiet = video(false);
        quiet->setPresentation(Presentation::Fullscreen);
        quiet->start();
        QVERIFY(backend->muted);
        auto loud = video(true);
        loud->setPresentation(Presentation::Fullscreen);
        loud->start();
        QVERIFY(!backend->muted);
        loud->setPresentation(Presentation::Passive);
        QVERIFY(backend->muted);
        QVERIFY(loud->muted());
    }

    void errorState() {
        auto clip = video(false);
        clip->stop(); // before start: nothing to stop
        clip->start();
        Q_EMIT backend->failed(QStringLiteral("decode"));
        QCOMPARE(clip->status(), QStringLiteral("error"));
        QCOMPARE(clip->errorText(), QStringLiteral("The video could not be played"));
    }

    void endDismisses() {
        auto clip = video(false);
        clip->start();
        Q_EMIT backend->ended();
        QCOMPARE(executed.size(), 1);
        QCOMPARE(executed.first().value(QStringLiteral("command")).toString(), QStringLiteral("dismiss"));
    }

    // Through the service: the video's own dismiss closes the overlay as a person's command.
    void endClosesTheOverlay() {
        Harness h(1500, "{\"trusted_origins\": [\"http://127.0.0.1:1\"]}");
        QPointer<FakeMediaBackend> player;
        h.providers = ProviderRegistry();
        h.providers.add(QStringLiteral("video"),
                        [&player](const ShowSpec &spec, const ProviderContext &context, QObject *parent) {
                            ProviderContext withFake = context;
                            withFake.media = [&player](QObject *owner) -> MediaBackend * {
                                player = new FakeMediaBackend(owner);
                                return player;
                            };
                            return new VideoProvider(spec.content, !spec.muted, withFake, parent);
                        });
        const QJsonObject request{
            {QStringLiteral("id"), QStringLiteral("v")},
            {QStringLiteral("command"), QStringLiteral("open")},
            {QStringLiteral("experience"), QStringLiteral("video")},
            {QStringLiteral("params"),
             QJsonObject{{QStringLiteral("url"), QStringLiteral("http://127.0.0.1:1/clip.m3u8")}}}};
        QVERIFY(h.run(request).value(QStringLiteral("ok")).toBool());
        QTRY_VERIFY(player);
        QCOMPARE(h.service->state(), QStringLiteral("fullscreen"));
        Q_EMIT player->ended();
        QTRY_COMPARE(h.service->state(), QStringLiteral("idle"));
    }
};

QTEST_MAIN(VideoProviderTest)
#include "tst_videoprovider.moc"
