#include "mediabackend.h"

#include "cards.h"
#include "logging.h"

#include <QAudioOutput>
#include <QMediaPlayer>
#include <QVideoFrame>
#include <QVideoSink>

namespace glance {

QtMediaBackend::QtMediaBackend(QObject *parent)
    : MediaBackend(parent), m_player(new QMediaPlayer(this)), m_audio(new QAudioOutput(this)) {
    m_player->setAudioOutput(m_audio);
    connect(m_player, &QMediaPlayer::errorOccurred, this, [this](QMediaPlayer::Error error) {
        qCInfo(lcMedia) << "player error" << error;
        stop();
        Q_EMIT failed(error == QMediaPlayer::NetworkError ? QStringLiteral("network")
                                                          : QStringLiteral("decode"));
    });
    connect(m_player, &QMediaPlayer::mediaStatusChanged, this, [this](QMediaPlayer::MediaStatus status) {
        if (status == QMediaPlayer::EndOfMedia && m_playing) {
            stop();
            Q_EMIT ended();
        }
    });
    connect(m_player, &QMediaPlayer::positionChanged, this,
            [this](qint64 position) { Q_EMIT progress(position, m_player->duration()); });
}

void QtMediaBackend::play(const QUrl &url, QVideoSink *sink, bool muted) {
    stop();
    m_playing = true;
    m_audio->setMuted(muted);
    m_player->setVideoSink(sink);
    // The first decoded picture.
    m_frames = connect(sink, &QVideoSink::videoFrameChanged, this, [this](const QVideoFrame &frame) {
        if (!frame.isValid())
            return;
        disconnect(m_frames);
        Q_EMIT firstFrame();
    });
    m_player->setSource(url);
    m_player->play();
}

void QtMediaBackend::setMuted(bool muted) {
    m_audio->setMuted(muted);
}

void QtMediaBackend::setPaused(bool paused) {
    if (!m_playing)
        return;
    if (paused)
        m_player->pause();
    else
        m_player->play();
}

void QtMediaBackend::seekBy(qint64 deltaMs) {
    if (!m_playing || !m_player->isSeekable())
        return;
    m_player->setPosition(seekTarget(m_player->position(), m_player->duration(), deltaMs));
}

void QtMediaBackend::stop() {
    m_playing = false;
    disconnect(m_frames);
    m_player->stop();
    m_player->setVideoSink(nullptr);
    m_player->setSource(QUrl());
}

} // namespace glance
