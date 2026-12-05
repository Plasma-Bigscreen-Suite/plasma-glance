// How the overlay window is placed and how it takes the keyboard. The layer-shell calls live behind
// this interface so that everything else runs on any Qt platform; see layershellsurface.h.
#pragma once

#include "geometry.h"

#include <QString>

#include <memory>

class QWindow;

namespace glance {

class SurfaceBackend {
public:
    virtual ~SurfaceBackend() = default;
    // "layer-shell", "plain" or "fake"; logged once at start.
    virtual QString name() const = 0;
    // Called once, before the window is shown for the first time.
    virtual void attach(QWindow *window) = 0;
    // Places the window and sets its keyboard interactivity: none for passive overlays (and an
    // empty input region), exclusive for interactive and fullscreen ones.
    virtual void configure(QWindow *window, const Placement &placement, bool exclusiveKeyboard) = 0;
};

// For platforms without layer-shell (offscreen tests, X11): an ordinary frameless window that is
// moved and resized to the same rectangle.
class PlainSurface : public SurfaceBackend {
public:
    QString name() const override { return QStringLiteral("plain"); }
    void attach(QWindow *window) override;
    void configure(QWindow *window, const Placement &placement, bool exclusiveKeyboard) override;
};

// LayerShellSurface on Wayland, PlainSurface everywhere else.
std::unique_ptr<SurfaceBackend> makeSurfaceBackend(const QString &platformName);

} // namespace glance
