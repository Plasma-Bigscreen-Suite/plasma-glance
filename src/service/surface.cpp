#include "surface.h"

#include <QScreen>
#include <QWindow>

namespace glance {

void PlainSurface::attach(QWindow *window) {
    window->setFlag(Qt::FramelessWindowHint);
    window->setFlag(Qt::WindowStaysOnTopHint);
}

void PlainSurface::configure(QWindow *window, const Placement &placement, bool exclusiveKeyboard) {
    window->setFlag(Qt::WindowTransparentForInput, !exclusiveKeyboard);
    window->setFlag(Qt::WindowDoesNotAcceptFocus, !exclusiveKeyboard);
    window->setGeometry(rectOf(window->screen()->size(), placement));
}

} // namespace glance
