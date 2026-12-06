// Two to six cameras in a grid, each with its own sources and fallback; always silent. One camera
// failing does not stop the others.
#pragma once

#include "provider.h"

namespace glance {

class CameraProvider;

class CamerasProvider : public ContentProvider {
    Q_OBJECT
    Q_PROPERTY(QList<QObject *> cameras READ cameras CONSTANT)
    Q_PROPERTY(int columns READ columns CONSTANT)

public:
    CamerasProvider(const QList<Camera> &cameras, const ProviderContext &context, QObject *parent = nullptr);

    QUrl view() const override;
    void start() override;
    void stop() override;

    QList<QObject *> cameras() const;
    // 2 -> 2x1, 3..4 -> 2x2, 5..6 -> 3x2.
    int columns() const;
    QList<CameraProvider *> children() const { return m_cameras; }

private:
    void update();

    QList<CameraProvider *> m_cameras;
};

} // namespace glance
