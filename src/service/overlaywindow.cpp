#include "overlaywindow.h"

#include "geometry.h"
#include "provider.h"

#include <QGuiApplication>
#include <QIcon>
#include <QKeyEvent>
#include <QQmlComponent>
#include <QQmlEngine>
#include <QQuickImageProvider>
#include <QQuickItem>
#include <QQuickView>
#include <QScreen>
#include <QtQml/QQmlExtensionPlugin>

Q_IMPORT_QML_PLUGIN(GlanceViewsPlugin)

namespace glance {

namespace {

// image://icon/<name>: a freedesktop icon from the current theme.
class IconImages : public QQuickImageProvider {
public:
    IconImages() : QQuickImageProvider(QQuickImageProvider::Pixmap) {}

    QPixmap requestPixmap(const QString &id, QSize *size, const QSize &requestedSize) override {
        const int side = requestedSize.isValid() ? qMax(requestedSize.width(), requestedSize.height()) : 64;
        const QPixmap pixmap = QIcon::fromTheme(id).pixmap(side, side);
        *size = pixmap.size();
        return pixmap;
    }
};

} // namespace

int runSelfCheck(const QStringList &views, const QString &version, FILE *out, FILE *err) {
    QQmlEngine engine;
    QuickOverlayWindow window;
    QStringList errors = window.errors();
    for (const QString &view : views) {
        QQmlComponent component(&engine, viewUrl(view));
        for (const QQmlError &error : component.errors())
            errors.append(error.toString());
    }
    if (!errors.isEmpty()) {
        std::fprintf(err, "self-check failed:\n%s\n", qPrintable(errors.join(QLatin1Char('\n'))));
        return 1;
    }
    std::fprintf(out, "ok %s qt %s\n", qPrintable(version), qVersion());
    return 0;
}

bool isBackKey(int key) {
    return key == Qt::Key_Escape || key == Qt::Key_Back;
}

void PresentationModel::set(const ShowSpec &spec, Presentation presentation, int motionMs, double scale,
                            double textScale) {
    m_title = spec.content.title;
    m_radius = presentation == Presentation::Fullscreen ? 0 : spec.radius;
    m_opacity = presentation == Presentation::Fullscreen ? 1.0 : spec.opacity;
    m_animation = spec.animation;
    m_motionMs = spec.animation == QLatin1String("none") ? 0 : motionMs;
    m_fullscreen = presentation == Presentation::Fullscreen;
    m_scale = scale;
    m_position = spec.position;
    m_textScale = textScale;
    Q_EMIT changed();
}

QuickOverlayWindow::QuickOverlayWindow(QObject *parent)
    : OverlayWindow(parent), m_view(new QQuickView), m_model(new PresentationModel(this)) {
    m_view->setColor(Qt::transparent);
    m_view->setResizeMode(QQuickView::SizeRootObjectToView);
    m_view->setTitle(QStringLiteral("Plasma Glance"));
    m_view->engine()->addImageProvider(QStringLiteral("icon"), new IconImages);
    m_view->setInitialProperties({{QStringLiteral("model"), QVariant::fromValue<QObject *>(m_model)}});
    m_view->setSource(viewUrl(QStringLiteral("Overlay.qml")));
    m_view->installEventFilter(this);
    connect(m_view, &QWindow::visibleChanged, this, [this](bool visible) {
        if (!visible && !m_hiding)
            Q_EMIT lost();
    });
}

QuickOverlayWindow::~QuickOverlayWindow() {
    delete m_view;
}

QStringList QuickOverlayWindow::errors() const {
    QStringList errors;
    for (const QQmlError &error : m_view->errors())
        errors.append(error.toString());
    return errors;
}

QWindow *QuickOverlayWindow::window() {
    return m_view;
}

QSize QuickOverlayWindow::screenSize() const {
    return m_view->screen()->size();
}

void QuickOverlayWindow::setContent(ContentProvider *provider, const ShowSpec &spec,
                                    Presentation presentation, int motionMs, double textScale) {
    m_provider = provider;
    m_model->set(spec, presentation, motionMs, referenceScale(screenSize()), textScale);
    m_view->rootObject()->setProperty("provider", QVariant::fromValue<QObject *>(provider));
}

void QuickOverlayWindow::clearContent() {
    m_provider = nullptr;
    m_view->rootObject()->setProperty("provider", QVariant::fromValue<QObject *>(nullptr));
}

void QuickOverlayWindow::show() {
    m_view->show();
}

void QuickOverlayWindow::hide() {
    m_hiding = true;
    m_view->hide();
    m_hiding = false;
}

bool QuickOverlayWindow::eventFilter(QObject *watched, QEvent *event) {
    if (event->type() != QEvent::KeyPress)
        return OverlayWindow::eventFilter(watched, event);
    const int key = static_cast<QKeyEvent *>(event)->key();
    if (m_provider && m_provider->handleKey(key))
        return true;
    if (isBackKey(key)) {
        Q_EMIT backRequested();
        return true;
    }
    return false;
}

} // namespace glance
