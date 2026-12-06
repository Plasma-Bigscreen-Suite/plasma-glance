#include "sourceplan.h"

namespace glance {

int backoffMs(int round) {
    // 1, 2, 4, 8, 16 seconds, then 30 seconds.
    return round >= 5 ? kMaxRetryMs : kFirstRetryMs << round;
}

SourcePlan::SourcePlan(QList<CameraSource> sources) : m_sources(std::move(sources)) {}

const CameraSource *SourcePlan::current() const {
    return m_sources.isEmpty() ? nullptr : &m_sources.at(m_index);
}

int SourcePlan::failed() {
    if (m_sources.isEmpty())
        return backoffMs(m_round++);
    if (++m_index < m_sources.size())
        return 0;
    m_index = 0;
    return backoffMs(m_round++);
}

void SourcePlan::succeeded() {
    m_round = 0;
}

} // namespace glance
