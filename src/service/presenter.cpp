#include "presenter.h"

#include "bridgeclient.h"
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
    connect(m_deps.bridge, &BridgeClient::presentChanged, this, [this](bool present) {
        // A bridge that left the bus ended our interruptions itself.
        if (!present && !m_held.isEmpty()) {
            m_held.clear();
            Q_EMIT interruptionChanged();
        }
    });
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
        case Step::BeginInterruption:
            m_deps.bridge->begin(target.interruption,
                                 QStringLiteral("glance_") + presentationName(target.presentation),
                                 [this, steps, target, heldBefore](const QString &id) {
                                     if (!id.isEmpty()) {
                                         m_held.append(id);
                                         Q_EMIT interruptionChanged();
                                     }
                                     // Something else was asked for meanwhile: plan again from what
                                     // is on screen, without mapping the outdated target.
                                     if (visibleOf(*m_engine) != target) {
                                         finish(m_applied);
                                         return;
                                     }
                                     m_busy = false;
                                     run(steps, target, heldBefore);
                                 });
            return;
        case Step::LoadContent:
            m_provider = m_deps.providers->create(overlay->spec, m_deps.context, this);
            connect(m_provider, &ContentProvider::sourcesExpired, this,
                    [this, id = overlay->id] { Q_EMIT sourcesExpired(id); });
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
            m_deps.window->clearContent();
            if (m_provider) {
                m_provider->stop();
                m_provider->deleteLater();
            }
            m_provider = nullptr;
            break;
        case Step::EndInterruption:
            for (const QString &id : heldBefore)
                m_held.removeAll(id);
            endNow(heldBefore);
            break;
        }
    }
    finish(target);
}

void Presenter::finish(const Visible &applied) {
    m_applied = applied;
    m_busy = false;
    // Interruptions are held only while a surface has the keyboard.
    if (!m_applied.focused() && !m_held.isEmpty()) {
        endNow(std::exchange(m_held, {}));
    }
    reconcile();
}

void Presenter::configure(const Overlay &overlay, Presentation presentation) {
    QWindow *window = m_deps.window->window();
    if (!m_attached) {
        m_deps.surface->attach(window);
        m_attached = true;
    }
    const Settings &settings = m_deps.settings->settings();
    // Text that is larger needs a taller card where the card is as tall as its text.
    const Placement placement =
        place(m_deps.window->screenSize(), overlay.spec, presentation, settings.overscan,
              static_cast<int>(std::lround(m_provider->autoHeight() * settings.textScale)));
    const bool focused = presentation != Presentation::Passive;
    m_deps.surface->configure(window, placement, focused);
    m_provider->setScreen(m_deps.window->screenSize(), settings.overscan);
    m_provider->setPresentation(presentation);
    m_deps.window->setContent(m_provider, overlay.spec, presentation, motionDuration(settings.motion),
                              settings.textScale);
    if (m_mapped)
        logSurface(focused);
}

void Presenter::logSurface(bool exclusive) const {
    qCInfo(lcSurface) << (exclusive ? "surface exclusive" : "surface passive");
}

void Presenter::endNow(const QStringList &ids) {
    if (ids.isEmpty())
        return;
    Q_EMIT interruptionChanged();
    // Contracts, section 5: End as soon as no surface has the keyboard, so a player that paused on
    // focus loss is free again, and before any later Begin. Never deferred: a deferred End can
    // arrive after the next Begin, or be lost when the service stops.
    for (const QString &id : ids)
        m_deps.bridge->end(id);
}

void Presenter::onLost() {
    if (!m_applied.shown())
        return;
    qCInfo(lcSurface) << "surface lost; showing it again when an output is back";
    m_mapped = false;
    m_suspended = true;
    m_deps.window->clearContent();
    if (m_provider) {
        m_provider->stop();
        m_provider->deleteLater();
    }
    m_provider = nullptr;
    finish(Visible());
    QTimer::singleShot(m_deps.lostRetryMs, this, &Presenter::resume);
}

void Presenter::resume() {
    if (!m_suspended)
        return;
    m_suspended = false;
    reconcile();
}

} // namespace glance
