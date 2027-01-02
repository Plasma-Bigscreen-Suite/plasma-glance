#include "filmwindow.h"

#include "iconimages.h"
#include "logging.h"
#include "provider.h"

#include <QEasingCurve>
#include <QGuiApplication>
#include <QQmlComponent>
#include <QQmlEngine>
#include <QQuickItem>

#include <cmath>

namespace glance {

namespace {

const QString kImage = QStringLiteral("card");
// As far as Overlay.qml slides a card, at the 1080p reference.
constexpr int kSlide = 64;

} // namespace

FilmWindow::FilmWindow(DisplayClient *display, QQmlEngine *engine, QObject *parent, int ttlMs)
    : OverlayWindow(parent), m_display(display), m_engine(engine), m_model(new PresentationModel(this)),
      m_ttlMs(ttlMs), m_desktopRatio(qApp->devicePixelRatio()) {
    m_frame.setSingleShot(true);
    m_frame.setTimerType(Qt::PreciseTimer);
    m_step.setTimerType(Qt::PreciseTimer);
    m_renew.setInterval(ttlMs / 3);
    connect(&m_frame, &QTimer::timeout, this, &FilmWindow::draw);
    connect(&m_step, &QTimer::timeout, this, &FilmWindow::step);
    connect(&m_renew, &QTimer::timeout, this, &FilmWindow::renew);
    connect(m_display, &DisplayClient::changed, this, [this] {
        prepare();
        Q_EMIT displayChanged();
    });
    connect(m_display, &DisplayClient::dropped, this, [this](const QString &id, const QString &reason) {
        if (id == kImage && m_inFilm)
            gone(reason);
    });
}

FilmWindow::~FilmWindow() {
    // Taking the scene apart changes it: nothing is drawn for that any more.
    m_shown = false;
    m_root.reset();
    m_renderer.reset();
}

// Once the service is seen, which is while the desktop still has the display or at Glance's start:
// without that service none of this is ever made.
void FilmWindow::prepare() {
    m_desktopRatio = qMax(m_desktopRatio, qApp->devicePixelRatio());
    if (m_renderer || !m_display->present())
        return;
    m_renderer = std::make_unique<FilmRenderer>();
    qCInfo(lcSurface) << "cards in films can" << (m_renderer->valid() ? "be drawn" : "not be drawn here");
    QQmlComponent component(m_engine, viewUrl(QStringLiteral("Overlay.qml")));
    m_root.reset(qobject_cast<QQuickItem *>(component.createWithInitialProperties(
        {{QStringLiteral("model"), QVariant::fromValue<QObject *>(m_model)}})));
    m_root->setParentItem(m_renderer->window()->contentItem());
    connect(m_renderer->control(), &QQuickRenderControl::sceneChanged, this, &FilmWindow::schedule);
    connect(m_renderer->control(), &QQuickRenderControl::renderRequested, this, &FilmWindow::schedule);
}

QWindow *FilmWindow::window() {
    return m_renderer->window();
}

QSize FilmWindow::screenSize() const {
    return m_display->info().screen();
}

void FilmWindow::configure(QWindow *, const Placement &placement, bool) {
    const FilmInfo &info = m_display->info();
    const QRect rect = filmRect(placement, info);
    const QSize size = fitFilm(placement.size, info);
    m_renderer->resize(size, rect.size(), info.scale);
    m_root->setSize(size);
    // The same image in another size or place is a new one.
    if (rect != m_rect)
        m_inFilm = false;
    m_rect = rect;
    schedule();
}

void FilmWindow::setContent(ContentProvider *provider, const ShowSpec &spec, Presentation presentation,
                            int motionMs, double textScale) {
    const double unit = referenceScale(screenSize());
    IconImages::setRatio(qMax(m_desktopRatio, m_display->info().scale));
    // The card stands still in its picture; the picture moves (step()).
    m_model->set(spec, presentation, 0, unit, textScale);
    m_root->setProperty("provider", QVariant::fromValue<QObject *>(provider));
    m_enterMs = spec.animation == QLatin1String("none") ? 0 : filmMotion(motionMs, m_display->info());
    const int way = spec.position.endsWith(QLatin1String("left")) ? -1 : 1;
    m_slide = spec.animation == QLatin1String("slide")
                  ? static_cast<int>(std::lround(way * kSlide * unit * m_display->info().scale))
                  : 0;
}

void FilmWindow::clearContent() {
    m_root->setProperty("provider", QVariant::fromValue<QObject *>(nullptr));
    m_model->clearTitle();
    IconImages::setRatio(0);
}

void FilmWindow::show() {
    m_shown = true;
    m_inFilm = false;
    m_entered.invalidate();
    m_progress = m_enterMs > 0 ? 0 : 1;
    m_renew.start();
    schedule();
}

void FilmWindow::hide() {
    m_shown = m_unsent = false;
    m_frame.stop();
    m_step.stop();
    m_renew.stop();
    m_inFilm = false;
    m_picture = QImage();
    // Also where the newest picture had not been sent yet: an older one may be there.
    if (m_display->available())
        m_display->clear(kImage);
}

int FilmWindow::interval() const {
    // After the display went back there is no rate any more; nothing is sent then.
    return static_cast<int>(std::ceil(1000.0 / qMax(1.0, m_display->info().updateHz)));
}

void FilmWindow::schedule() {
    if (!m_shown || m_frame.isActive())
        return;
    const qint64 since = m_drawn.isValid() ? m_drawn.elapsed() : interval();
    m_frame.start(static_cast<int>(qMax<qint64>(0, interval() - since)));
}

void FilmWindow::draw() {
    if (!available())
        return;
    m_drawn.start();
    const QImage picture = m_renderer->render();
    if (m_inFilm && picture == m_picture)
        return;
    m_picture = picture;
    m_unsent = true;
    send();
}

QJsonObject FilmWindow::place() const {
    return {{QStringLiteral("x"), m_rect.x() + static_cast<int>(std::lround(m_slide * (1 - m_progress)))},
            {QStringLiteral("y"), m_rect.y()},
            {QStringLiteral("opacity"), m_progress}};
}

void FilmWindow::send() {
    if (!m_unsent || m_sending)
        return;
    m_unsent = false;
    m_sending = true;
    const auto answer = [self = QPointer(this)](const QString &error) {
        if (self) {
            self->m_sending = false;
            self->answered(error);
            self->send();
        }
    };
    QJsonObject params{{QStringLiteral("ttl_ms"), m_ttlMs}};
    if (m_inFilm) {
        m_display->update(kImage, m_picture, params, answer);
        return;
    }
    const QJsonObject placed = place();
    for (auto it = placed.begin(); it != placed.end(); ++it)
        params.insert(it.key(), it.value());
    params.insert(QStringLiteral("width"), m_rect.width());
    params.insert(QStringLiteral("height"), m_rect.height());
    m_inFilm = true;
    m_display->submit(kImage, m_picture, params, answer);
}

void FilmWindow::answered(const QString &error) {
    // Hidden meanwhile, or its place changed: that says nothing about what comes next.
    if (!m_inFilm)
        return;
    if (!error.isEmpty()) {
        gone(error);
    } else if (m_progress < 1 && !m_entered.isValid()) {
        // The way in begins when the film has the card.
        m_entered.start();
        m_step.start(interval());
    }
}

void FilmWindow::gone(const QString &why) {
    m_inFilm = false;
    qCInfo(lcSurface) << "the film has no card any more:" << why;
    // Expired: Glance was too slow, and the card is still wanted. Anything else waits for the next
    // picture or renew(), so that a player that refuses it is not asked all the time.
    m_unsent = m_shown && (why == QLatin1String("NotFound") || why == QLatin1String("expired"));
    send();
}

void FilmWindow::step() {
    static const QEasingCurve curve(QEasingCurve::OutCubic);
    m_progress = curve.valueForProgress(qMin(1.0, static_cast<double>(m_entered.elapsed()) / m_enterMs));
    if (m_progress >= 1)
        m_step.stop();
    if (m_inFilm)
        touch(place());
}

void FilmWindow::touch(const QJsonObject &params) {
    m_display->touch(kImage, params, [self = QPointer(this)](const QString &error) {
        if (self)
            self->answered(error);
    });
}

void FilmWindow::renew() {
    if (m_inFilm)
        touch({{QStringLiteral("ttl_ms"), m_ttlMs}});
    else
        schedule();
}

} // namespace glance
