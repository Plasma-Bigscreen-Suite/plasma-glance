// The only place that calls LayerShellQt: overlays live on the layer-shell `overlay` layer, the one
// layer KWin draws above fullscreen windows (architecture, decision 4).
#pragma once

#include "surface.h"

namespace glance {

class LayerShellSurface : public SurfaceBackend {
public:
    QString name() const override { return QStringLiteral("layer-shell"); }
    void attach(QWindow *window) override;
    void configure(QWindow *window, const Placement &placement, bool exclusiveKeyboard) override;
};

} // namespace glance
