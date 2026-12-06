// A process-wide record of calls made to fakes, in order, so tests can assert sequences across
// several fakes (for example: the bridge's Begin before the surface's exclusive configure).
#pragma once

#include <QStringList>

namespace testing {

inline QStringList &calls() {
    static QStringList list;
    return list;
}

inline void record(const QString &call) {
    calls().append(call);
}

inline void clearCalls() {
    calls().clear();
}

// Index of the first call that starts with `prefix`, or -1.
inline qsizetype indexOf(const QString &prefix) {
    const QStringList &list = calls();
    for (qsizetype i = 0; i < list.size(); ++i) {
        if (list.at(i).startsWith(prefix))
            return i;
    }
    return -1;
}

inline bool has(const QString &prefix) {
    return indexOf(prefix) >= 0;
}

} // namespace testing
