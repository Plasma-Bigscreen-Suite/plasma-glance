#include "mjpeg.h"

#include <QList>

namespace glance {

namespace {

constexpr qsizetype kMaxHeaderBytes = 4096;

} // namespace

QByteArray MjpegParser::boundaryFrom(const QByteArray &contentType)
{
    const QList<QByteArray> fields = contentType.split(';');
    if (fields.first().trimmed().toLower() != "multipart/x-mixed-replace")
        return {};
    for (qsizetype i = 1; i < fields.size(); ++i) {
        const QByteArray field = fields.at(i).trimmed();
        if (!field.toLower().startsWith("boundary="))
            continue;
        QByteArray value = field.mid(9).trimmed();
        if (value.size() >= 2 && value.startsWith('"') && value.endsWith('"'))
            value = value.mid(1, value.size() - 2);
        return value.size() <= 70 ? value : QByteArray();
    }
    return {};
}

MjpegParser::MjpegParser(const QByteArray &boundary, qsizetype maxPartBytes)
    : m_delimiter(boundary.startsWith("--") ? boundary : "--" + boundary), m_maxPartBytes(maxPartBytes)
{
}

bool MjpegParser::feed(const QByteArray &data)
{
    if (m_failed)
        return false;
    m_buffer.append(data);
    while (step()) {
    }
    return !m_failed;
}

QList<QByteArray> MjpegParser::takeParts()
{
    return std::exchange(m_parts, {});
}

// Takes one part off the front of the buffer. False when more bytes are needed or on failure.
bool MjpegParser::step()
{
    const qsizetype start = m_buffer.indexOf(m_delimiter);
    if (start < 0) {
        // Bytes before the first delimiter (a preamble) are dropped, but a delimiter may be split
        // across reads, so its possible beginning is kept.
        m_buffer = m_buffer.right(m_delimiter.size() - 1);
        return false;
    }
    qsizetype line = m_buffer.indexOf('\n', start);
    if (line < 0) {
        m_failed = m_buffer.size() - start > kMaxHeaderBytes;
        return false;
    }
    if (m_buffer.mid(start + m_delimiter.size(), 2) == "--") {
        // The closing delimiter: the stream is over.
        m_buffer.clear();
        return false;
    }

    qsizetype length = -1;
    qsizetype body = -1;
    for (qsizetype from = line + 1;;) {
        const qsizetype end = m_buffer.indexOf('\n', from);
        if (end < 0) {
            m_failed = m_buffer.size() - start > kMaxHeaderBytes;
            return false;
        }
        const QByteArray header = m_buffer.mid(from, end - from).trimmed();
        from = end + 1;
        if (header.isEmpty()) {
            body = from;
            break;
        }
        if (from - start > kMaxHeaderBytes) {
            m_failed = true;
            return false;
        }
        const qsizetype colon = header.indexOf(':');
        if (colon > 0 && header.left(colon).trimmed().toLower() == "content-length") {
            bool ok = false;
            length = header.mid(colon + 1).trimmed().toLongLong(&ok);
            if (!ok || length < 0 || length > m_maxPartBytes) {
                m_failed = true;
                return false;
            }
        }
    }

    QByteArray part;
    if (length >= 0) {
        if (m_buffer.size() < body + length)
            return false;
        part = m_buffer.mid(body, length);
        m_buffer.remove(0, body + length);
    } else {
        const qsizetype next = m_buffer.indexOf(m_delimiter, body);
        if (next < 0) {
            m_failed = m_buffer.size() - body > m_maxPartBytes;
            return false;
        }
        part = m_buffer.mid(body, next - body);
        if (part.endsWith("\r\n"))
            part.chop(2);
        else if (part.endsWith('\n'))
            part.chop(1);
        m_buffer.remove(0, next);
    }
    if (!part.isEmpty())
        m_parts.append(part);
    return true;
}

} // namespace glance
