// The order in which a camera's sources are tried, and how long to wait before the next try:
// each source in turn, ending with the snapshot; after the last one failed, the first again with a
// growing delay.
#pragma once

#include "request.h"

namespace glance {

inline constexpr int kFirstRetryMs = 1000;
inline constexpr int kMaxRetryMs = 30000;

// Delay before round `round` (0 = the first retry) of trying every source again.
int backoffMs(int round);

class SourcePlan {
public:
    explicit SourcePlan(QList<CameraSource> sources);

    // The source to try now; nullptr when there are none.
    const CameraSource *current() const;
    // The current source failed: moves to the next one. Returns the milliseconds to wait before
    // trying it (0 while sources are left in this round).
    int failed();
    // The current source delivered a picture: the next failure starts a fresh round.
    void succeeded();
    int index() const { return m_index; }
    int round() const { return m_round; }

private:
    QList<CameraSource> m_sources;
    int m_index = 0;
    int m_round = 0;
};

} // namespace glance
