// A still picture fetched again every `snapshot_interval` seconds. One failed fetch is
// tolerated; two in a row fail the source.
#pragma once

#include "framesource.h"

#include <QPointer>
#include <QStringList>
#include <QTimer>
#include <QUrl>

class QNetworkAccessManager;

namespace glance {

class HttpFetch;

class SnapshotSource : public FrameSource {
    Q_OBJECT

public:
    SnapshotSource(QNetworkAccessManager *network, const QUrl &url, const QStringList &trustedOrigins,
                   int intervalMs, QObject *parent = nullptr);

    void start(QVideoSink *sink) override;
    void stop() override;

private:
    void fetch();
    void onBody(const QByteArray &body);
    void onFailure(const QString &reason);

    HttpFetch *m_fetch;
    QUrl m_url;
    QStringList m_trusted;
    QPointer<QVideoSink> m_sink;
    QTimer m_next;
    int m_failures = 0;
};

} // namespace glance
