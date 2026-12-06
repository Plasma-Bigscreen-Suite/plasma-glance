// Logging categories. Logs go to the journal; URLs pass through redactUrl() first, and tokens,
// signed URLs and entity ids are never logged at info level.
#pragma once

#include <QLoggingCategory>

namespace glance {

Q_DECLARE_LOGGING_CATEGORY(lcService)
Q_DECLARE_LOGGING_CATEGORY(lcSurface)
Q_DECLARE_LOGGING_CATEGORY(lcBridge)
Q_DECLARE_LOGGING_CATEGORY(lcMedia)
Q_DECLARE_LOGGING_CATEGORY(lcControls)

} // namespace glance
