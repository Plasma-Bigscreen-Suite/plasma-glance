// Glance inside a film that has the whole display (org.bigscreen.ExclusiveDisplay): what the service
// says about the picture, and where a card goes in it. Pure; filmwindow.h draws.
#pragma once

#include "geometry.h"

#include <QRect>
#include <QSize>
#include <QString>

namespace glance {

// `Info` of org.bigscreen.ExclusiveDisplay.Overlays, as far as Glance needs it.
struct FilmInfo {
    // The part of the picture that is seen, in the picture's pixels.
    QRect safe;
    // The desktop's scale on this display: pixels for each logical unit.
    double scale = 1.0;
    // How often one image may change, in a second.
    double updateHz = 10.0;
    // "full", "reduced" or "none".
    QString motion;
    // How many pixels all of Glance's images may have together.
    int pixels = 0;

    bool operator==(const FilmInfo &) const = default;
    bool valid() const { return !safe.isEmpty(); }
    // The size the desktop has on this display: what cards are laid out on.
    QSize screen() const;
};

// Not valid for anything that no image can be made for.
FilmInfo parseFilmInfo(const QString &json);

// Whether this content is shown inside a film: everything that stands still and is only read. Not
// cameras and videos, and not the quick menu, which is nothing without the remote.
bool shownInFilm(const Content &content);

// `size` (logical) as it is, or smaller in the same shape where its pixels are more than the film takes.
QSize fitFilm(const QSize &size, const FilmInfo &info);

// The pixels of the picture a card of this placement covers, always inside the part that is seen.
QRect filmRect(const Placement &placement, const FilmInfo &info);

// How long a card takes to appear: the setting's time, or less where the film leaves less room.
int filmMotion(int motionMs, const FilmInfo &info);

} // namespace glance
