#include "camerasprovider.h"

#include "cameraprovider.h"

namespace glance {

CamerasProvider::CamerasProvider(const QList<Camera> &cameras, const ProviderContext &context,
                                 QObject *parent)
    : ContentProvider(parent) {
    for (const Camera &camera : cameras) {
        auto *provider = new CameraProvider(camera, false, context, this);
        connect(provider, &ContentProvider::statusChanged, this, &CamerasProvider::update);
        connect(provider, &ContentProvider::sourcesExpired, this, &ContentProvider::sourcesExpired);
        m_cameras.append(provider);
    }
}

QUrl CamerasProvider::view() const {
    return viewUrl(QStringLiteral("CamerasView.qml"));
}

void CamerasProvider::start() {
    for (CameraProvider *camera : std::as_const(m_cameras)) {
        camera->setPresentation(Presentation::Passive);
        camera->start();
    }
}

void CamerasProvider::stop() {
    for (CameraProvider *camera : std::as_const(m_cameras))
        camera->stop();
}

QList<QObject *> CamerasProvider::cameras() const {
    return {m_cameras.cbegin(), m_cameras.cend()};
}

int CamerasProvider::columns() const {
    return m_cameras.size() <= 4 ? 2 : 3;
}

void CamerasProvider::update() {
    // Ready as soon as one camera shows something; an error only when every camera has one.
    bool allFailed = true;
    for (const CameraProvider *camera : std::as_const(m_cameras)) {
        if (camera->status() == QLatin1String("ready")) {
            setStatus(QStringLiteral("ready"));
            return;
        }
        allFailed = allFailed && camera->status() == QLatin1String("error");
    }
    if (allFailed)
        setStatus(QStringLiteral("error"), QStringLiteral("The cameras are not reachable"));
    else
        setStatus(QStringLiteral("loading"));
}

} // namespace glance
