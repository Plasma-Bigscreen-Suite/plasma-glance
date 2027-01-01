#include "overlaywindow.h"

#include "geometry.h"
#include "iconimages.h"
#include "provider.h"

#include <QGuiApplication>
#include <QKeyEvent>
#include <QQmlComponent>
#include <QQmlEngine>
#include <QQuickItem>
#include <QQuickView>
#include <QRegularExpression>
#include <QScreen>
#include <QtQml/QQmlExtensionPlugin>

Q_IMPORT_QML_PLUGIN(GlanceViewsPlugin)

namespace glance {

namespace {

QStringList texts(const QList<QQmlError> &errors) {
    QStringList texts;
    for (const QQmlError &error : errors)
        texts.append(error.toString());
    return texts;
}

} // namespace

int runSelfCheck(const QStringList &views, const QString &version, FILE *out, FILE *err) {
    QQmlEngine engine;
    QuickOverlayWindow window;
    QStringList errors = window.errors();
    // Qt Multimedia's QML module is a package of its own on many systems. Without it everything but
    // cameras, pictures and video works (packaging/requirements.json says the same).
    static const QRegularExpression absent(QStringLiteral("module \"QtMultimedia[^\"]*\" is not installed"));
    QStringList limited;
    for (const QString &view : views) {
        QQmlComponent component(&engine, viewUrl(view));
        const QStringList problems = texts(component.errors());
        if (problems.filter(absent).isEmpty())
            errors.append(problems);
        else
            limited.append(view);
    }
    if (!limited.isEmpty())
        std::fprintf(err, "Qt Multimedia's QML module is not installed; without it these do not show: %s\n",
                     qPrintable(limited.join(QLatin1String(", "))));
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
    // The quick menu is a rounded side panel in every presentation.
    m_radius = presentation == Presentation::Fullscreen && !sidePanel(spec.content) ? 0 : spec.radius;
    m_opacity = presentation == Presentation::Fullscreen ? 1.0 : spec.opacity;
    m_animation = spec.animation;
    m_motionMs = spec.animation == QLatin1String("none") ? 0 : motionMs;
    m_fullscreen = presentation == Presentation::Fullscreen;
    m_scale = scale;
    m_position = spec.position;
    m_textScale = textScale;
    Q_EMIT changed();
}

void PresentationModel::clearTitle() {
    m_title.clear();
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
    return texts(m_view->errors());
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
    m_model->clearTitle();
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
    const auto *press = static_cast<QKeyEvent *>(event);
    const int key = press->key();
    if (m_provider && (press->isAutoRepeat() ? m_provider->handleRepeat(key) : m_provider->handleKey(key)))
        return true;
    if (isBackKey(key)) {
        Q_EMIT backRequested();
        return true;
    }
    return false;
}

} // namespace glance
