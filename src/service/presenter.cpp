#include "presenter.h"

#include "logging.h"
#include "settingsstore.h"

#include <QGuiApplication>
#include <QTimer>

#include <cmath>

namespace glance {

Presenter::Presenter(PresenterDeps deps, QObject *parent) : QObject(parent), m_deps(std::move(deps)) {
    connect(m_deps.window, &OverlayWindow::backRequested, this, &Presenter::backRequested);
    connect(m_deps.window, &OverlayWindow::lost, this, &Presenter::onLost);
    connect(qGuiApp, &QGuiApplication::screenAdded, this, &Presenter::resume);
    connect(m_deps.bridge, &BridgeClient::ownerLost, this, [this] {
        // A bridge that left the bus forgot our interruptions.
        if (!m_held.isEmpty()) {
            m_held.clear();
            m_taken.reset();
            Q_EMIT interruptionChanged();
        }
    });
    connect(m_deps.bridge, &BridgeClient::reconcileNeeded, this,
            [this] { m_deps.bridge->reconcile(QSet<QString>(m_held.cbegin(), m_held.cend())); });
}

void Presenter::reconcile() {
    if (m_busy || m_suspended || !m_engine)
        return;
    const Visible target = visibleOf(*m_engine);
    const QList<Step> steps = transition(m_applied, target, m_deps.remapOnFocusChange);
    if (!steps.isEmpty())
        run(steps, target, m_held);
}

void Presenter::run(QList<Step> steps, const Visible &target, QStringList heldBefore) {
    m_busy = true;
    while (!steps.isEmpty()) {
        const Step step = steps.takeFirst();
        const Overlay *overlay = m_engine->active();
        switch (step) {
        case Step::BeginInterruption: {
            const QString reason = QStringLiteral("glance_") + presentationName(target.presentation);
            const auto done = [this, steps, from = m_applied, target,
                               heldBefore](const std::optional<Hold> &hold) {
                begun(hold, steps, from, target, heldBefore);
            };
            if (target.interruption == Interruption::Takeover)
                m_deps.bridge->take(reason, done);
            else
                m_deps.bridge->guard(reason, done);
            return;
        }
        case Step::LoadContent:
            m_provider = m_deps.providers->create(overlay->spec, m_deps.context, this);
            connect(m_provider, &ContentProvider::sourcesExpired, this,
                    [this, id = overlay->id] { Q_EMIT sourcesExpired(id); });
            connect(m_provider, &ContentProvider::gaveUp, this,
                    [this, id = overlay->id] { Q_EMIT contentGaveUp(id); });
            connect(m_provider, &ContentProvider::pictureSizeChanged, this, &Presenter::refit);
            m_provider->setPresentation(overlay->presentation);
            m_provider->start();
            break;
        case Step::Unmap:
            m_deps.window->hide();
            m_mapped = false;
            qCInfo(lcSurface) << "surface unmapped";
            break;
        case Step::Configure:
            configure(*overlay, target.presentation);
            break;
        case Step::Map:
            m_deps.window->show();
            m_mapped = true;
            logSurface(target.focused());
            break;
        case Step::UnloadContent:
            unload();
            break;
        case Step::EndInterruption:
            endHeld(heldBefore);
            break;
        }
    }
    finish(target);
}

void Presenter::begun(const std::optional<Hold> &hold, QList<Step> steps, const Visible &from,
                      const Visible &target, const QStringList &heldBefore) {
    m_busy = false;
    if (hold) {
        m_held.append(hold->id);
        if (target.interruption == Interruption::Takeover)
            m_taken = hold;
        Q_EMIT interruptionChanged();
    } else {
        // Nothing covers what was held before: a guard stays for as long as the surface has the
        // keyboard.
        steps.removeAll(Step::EndInterruption);
    }
    if (m_engine && m_applied == from && visibleOf(*m_engine) == target) {
        run(steps, target, heldBefore);
        return;
    }
    // Something else was asked for meanwhile, or the surface was lost: plan again from what is on
    // screen, without mapping the outdated target. What was begun counts, so it is not begun twice.
    m_applied.interruption = target.interruption;
    if (hold)
        endHeld(heldBefore);
    reconcile();
}

void Presenter::finish(const Visible &applied) {
    // A takeover goes on under a surface that only needs a guard.
    const bool taken = m_applied.interruption == Interruption::Takeover;
    m_applied = applied;
    if (taken && m_applied.interruption == Interruption::Guard)
        m_applied.interruption = Interruption::Takeover;
    m_busy = false;
    reconcile();
}

void Presenter::configure(const Overlay &overlay, Presentation presentation) {
    QWindow *window = m_deps.window->window();
    if (!m_attached) {
        m_deps.surface->attach(window);
        m_attached = true;
    }
    const Settings &settings = m_deps.settings->settings();
    const Placement placement = placementOf(overlay.spec, presentation);
    const bool focused = presentation != Presentation::Passive;
    m_deps.surface->configure(window, placement, focused);
    m_placedFor = m_provider;
    m_placedSpec = overlay.spec;
    m_placedPresentation = presentation;
    m_placement = placement;
    m_provider->setScreen(m_deps.window->screenSize(), settings.overscan);
    m_provider->setPresentation(presentation);
    m_deps.window->setContent(m_provider, overlay.spec, presentation, motionDuration(settings.motion),
                              settings.textScale);
    if (m_mapped)
        logSurface(focused);
}

Placement Presenter::placementOf(const ShowSpec &spec, Presentation presentation) {
    const Settings &settings = m_deps.settings->settings();
    const QString entity =
        spec.content.type == QLatin1String("camera") ? spec.content.cameras.value(0).entity : QString();
    QSize picture = m_provider->pictureSize();
    if (picture.isEmpty()) {
        picture = m_pictures.value(entity);
    } else if (!entity.isEmpty()) {
        if (m_pictures.size() >= kRememberedPictures && !m_pictures.contains(entity))
            m_pictures.clear();
        m_pictures.insert(entity, picture);
    }
    // Text that is larger needs a taller card where the card is as tall as its text.
    return place(m_deps.window->screenSize(), spec, presentation, settings.overscan,
                 static_cast<int>(std::lround(m_provider->autoHeight() * settings.textScale)), picture);
}

void Presenter::refit() {
    // Only once the surface was placed for this content; before that, configuring places it.
    if (sender() != m_provider || m_placedFor != m_provider)
        return;
    const Placement placement = placementOf(m_placedSpec, m_placedPresentation);
    if (placement == m_placement)
        return;
    m_placement = placement;
    qCInfo(lcSurface) << "surface takes the shape of the picture";
    m_deps.surface->configure(m_deps.window->window(), placement,
                              m_placedPresentation != Presentation::Passive);
}

void Presenter::logSurface(bool exclusive) const {
    qCInfo(lcSurface) << (exclusive ? "surface exclusive" : "surface passive");
}

QString Presenter::sound() const {
    if (!m_taken)
        return {};
    if (m_taken->output == Hold::Unknown)
        return QStringLiteral("unknown");
    return m_taken->output == Hold::Free ? QStringLiteral("free") : QStringLiteral("busy");
}

void Presenter::endHeld(const QStringList &ids) {
    // Contracts, section 5: End as soon as no surface has the keyboard, so a player that paused on
    // focus loss is free again, and before any later Begin. Never deferred: a deferred End can
    // arrive after the next Begin, or be lost when the service stops.
    for (const QString &id : ids) {
        // One that a bridge which left the bus forgot is not held any more.
        if (!m_held.removeOne(id))
            continue;
        if (m_taken && m_taken->id == id)
            m_taken.reset();
        Q_EMIT interruptionChanged();
        ++m_ending;
        m_deps.bridge->end(id, [this] {
            if (--m_ending == 0 && m_quit)
                m_quit();
        });
    }
}

void Presenter::unload() {
    m_deps.window->clearContent();
    if (m_provider) {
        m_provider->stop();
        m_provider->deleteLater();
    }
    m_provider = nullptr;
}

void Presenter::clear() {
    m_mapped = false;
    unload();
    m_applied = Visible();
    // A copy: endHeld() takes them out of the list.
    endHeld(QStringList(m_held));
}

void Presenter::onLost() {
    if (!m_applied.shown())
        return;
    qCInfo(lcSurface) << "surface lost; showing it again when an output is back";
    m_suspended = true;
    clear();
    QTimer::singleShot(m_deps.lostRetryMs, this, &Presenter::resume);
}

void Presenter::shutdown(std::function<void()> done) {
    m_engine = nullptr;
    if (m_applied.shown()) {
        m_deps.window->hide();
        qCInfo(lcSurface) << "surface unmapped";
    }
    clear();
    if (m_ending == 0)
        done();
    else
        m_quit = std::move(done);
}

void Presenter::resume() {
    if (!m_suspended)
        return;
    m_suspended = false;
    reconcile();
}

} // namespace glance
