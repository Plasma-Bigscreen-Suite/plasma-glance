// What the timer, weather and video experiences show, computed without I/O: the countdown from an
// injected clock, weather condition ids as icons and words, and the remote's playback keys.
#pragma once

#include <QString>

namespace glance {

// "mm:ss" below an hour, "h:mm:ss" from an hour on; negative counts as 0.
QString clockText(qint64 seconds);

struct TimerFace {
    // The time left, or "Done".
    QString text;
    // 0 at the start, 1 at the end.
    double progress = 0;
    bool done = false;
    // Milliseconds until `text` changes; -1 when it never does again.
    qint64 msToNextChange = -1;

    bool operator==(const TimerFace &) const = default;
};

// A timer that ends at `endsAt` (UTC seconds) and runs `duration` seconds in all, at `nowMs`
// (milliseconds since the epoch). The seconds shown round up, so "00:01" shows until the end.
TimerFace timerFace(double endsAt, int duration, qint64 nowMs);

// The freedesktop icon for a Home Assistant weather condition id; an unknown id gets a generic one.
QString weatherIcon(const QString &condition);
inline constexpr auto kUnknownWeatherIcon = "weather-none-available";
// The condition in words; an unknown id is shown as it is, readable.
QString weatherLabel(const QString &condition);
// "21.5°C", "-3°C", "70 F": at most one decimal, the unit attached when it starts with a degree sign.
QString temperatureText(double value, const QString &unit);

// The remote on a focused video: OK pauses and plays, Left and Right seek.
enum class VideoKey { None, TogglePause, SeekBack, SeekForward };
VideoKey videoKey(int key);
inline constexpr qint64 kVideoSeekMs = 10000;
// Where a seek by `deltaMs` from `positionMs` lands: never before the start, never past the end
// when the length is known (`durationMs` > 0).
qint64 seekTarget(qint64 positionMs, qint64 durationMs, qint64 deltaMs);

} // namespace glance
