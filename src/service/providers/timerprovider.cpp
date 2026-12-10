#include "timerprovider.h"

namespace glance {

TimerProvider::TimerProvider(const Content &content, const ProviderContext &context, QObject *parent)
    : ContentProvider(parent), m_content(content), m_clock(context.clock) {
    m_tick.setSingleShot(true);
    m_tick.setTimerType(Qt::PreciseTimer);
    connect(&m_tick, &QTimer::timeout, this, &TimerProvider::tick);
}

QUrl TimerProvider::view() const {
    return viewUrl(QStringLiteral("TimerView.qml"));
}

QString TimerProvider::title() const {
    return m_content.title.isEmpty() ? QStringLiteral("Timer") : m_content.title;
}

void TimerProvider::start() {
    tick();
    setStatus(QStringLiteral("ready"));
}

void TimerProvider::stop() {
    m_tick.stop();
}

void TimerProvider::tick() {
    m_face = timerFace(m_content.endsAt, m_content.timerDuration, m_clock());
    Q_EMIT changed();
    // Wakes up when the seconds shown change, not more often.
    if (!m_face.done)
        m_tick.start(static_cast<int>(m_face.msToNextChange));
}

} // namespace glance
