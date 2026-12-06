// An incremental reader of multipart/x-mixed-replace streams (MJPEG). It returns the bytes of each
// part; decoding the pictures is the caller's job.
#pragma once

#include <QByteArray>
#include <QList>

namespace glance {

class MjpegParser {
public:
    // The boundary from a Content-Type header; empty when the type is not multipart/x-mixed-replace
    // or names no boundary.
    static QByteArray boundaryFrom(const QByteArray &contentType);

    explicit MjpegParser(const QByteArray &boundary, qsizetype maxPartBytes = 8 * 1024 * 1024);

    // Adds received bytes. False when the stream is malformed or a part is too large; the parser
    // then stays failed.
    bool feed(const QByteArray &data);
    // The parts completed so far, oldest first; they are removed from the parser.
    QList<QByteArray> takeParts();
    bool failed() const { return m_failed; }

private:
    bool step();

    QByteArray m_delimiter;
    qsizetype m_maxPartBytes;
    QByteArray m_buffer;
    QList<QByteArray> m_parts;
    bool m_failed = false;
};

} // namespace glance
