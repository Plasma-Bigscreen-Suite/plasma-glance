#include "layershellsurface.h"

#include <LayerShellQt/Window>

#include <QWindow>

namespace glance {

namespace {

LayerShellQt::Window::Anchors anchorsOf(Qt::Edges edges) {
    LayerShellQt::Window::Anchors anchors;
    anchors.setFlag(LayerShellQt::Window::AnchorTop, edges.testFlag(Qt::TopEdge));
    anchors.setFlag(LayerShellQt::Window::AnchorBottom, edges.testFlag(Qt::BottomEdge));
    anchors.setFlag(LayerShellQt::Window::AnchorLeft, edges.testFlag(Qt::LeftEdge));
    anchors.setFlag(LayerShellQt::Window::AnchorRight, edges.testFlag(Qt::RightEdge));
    return anchors;
}

} // namespace

void LayerShellSurface::attach(QWindow *window) {
    LayerShellQt::Window *layer = LayerShellQt::Window::get(window);
    layer->setLayer(LayerShellQt::Window::LayerOverlay);
    layer->setScope(QStringLiteral("plasma-glance"));
    // Never push other surfaces aside.
    layer->setExclusiveZone(-1);
    layer->setActivateOnShow(false);
    // When the output goes away (television off, input switched) the compositor dismisses the
    // surface; the window stays usable and the presenter maps it again.
    layer->setCloseOnDismissed(false);
}

std::unique_ptr<SurfaceBackend> makeSurfaceBackend(const QString &platformName) {
    if (platformName == QLatin1String("wayland"))
        return std::make_unique<LayerShellSurface>();
    return std::make_unique<PlainSurface>();
}

void LayerShellSurface::configure(QWindow *window, const Placement &placement, bool exclusiveKeyboard) {
    LayerShellQt::Window *layer = LayerShellQt::Window::get(window);
    layer->setAnchors(anchorsOf(placement.anchors));
    layer->setMargins(placement.margins);
    // Required: without a desired size the compositor rejects the surface ("width of 0").
    layer->setDesiredSize(placement.size);
    layer->setKeyboardInteractivity(exclusiveKeyboard ? LayerShellQt::Window::KeyboardInteractivityExclusive
                                                      : LayerShellQt::Window::KeyboardInteractivityNone);
    layer->setActivateOnShow(exclusiveKeyboard);
    // Passive overlays get an empty input region from Qt Wayland for this flag: clicks and touches
    // go to what is underneath.
    window->setFlag(Qt::WindowTransparentForInput, !exclusiveKeyboard);
    window->setFlag(Qt::WindowDoesNotAcceptFocus, !exclusiveKeyboard);
    window->resize(placement.size);
}

} // namespace glance
