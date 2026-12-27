#include "presenter.h"

#include "logging.h"
#include "settingsstore.h"

#include <QGuiApplication>
#include <QTimer>

#include <algorithm>
#include <cmath>
#include <utility>

namespace glance {

namespace {

// The same overlay in the same presentation, whatever its content.
bool sameSurface(const Visible &a, const Visible &b) {
    return a.overlayId == b.overlayId && a.presentation == b.presentation;
}

} // namespace

Presenter::Presenter(PresenterDeps deps, QObject *parent) : QObject(parent), m_deps(std::move(deps)) {
    connect(m_deps.window, &OverlayWindow::backRequested, this, [this] {
        m_backed = true;
        Q_EMIT backRequested();
        m_backed = false;
    });
    connect(m_deps.window, &OverlayWindow::lost, this, &Presenter::onLost);
    connect(qGuiApp, &QGuiApplication::screenAdded, this, &Presenter::resume);
    connect(m_deps.bridge, &BridgeClient::ownerLost, this, [this] {
        // A bridge that left the bus forgot our interruptions.
        m_lateCall = 0;
        if (!m_held.isEmpty()) {
            m_held.clear();
            m_taken.reset();
            Q_EMIT interruptionChanged();
        }
    });
    connect(m_deps.bridge, &BridgeClient::answeredLate, this, &Presenter::onAnsweredLate);
    connect(m_deps.bridge, &BridgeClient::reconcileNeeded, this, [this] {
        if (m_held.isEmpty() && (m_applied.focused() || neededBelow()))
            m_deps.bridge->postponeReconcile();
        else
            m_deps.bridge->reconcile(QSet<QString>(m_held.cbegin(), m_held.cend()));
    });
}

void Presenter::reconcile() {
    advance();
    // After the surface went.
    if (m_lateCall != 0 && isOver(m_lateFor))
        forgetLate();
    if (isOver(m_refused))
        m_refused = Visible();
    if (m_waiting)
        return;
    const Visible before = std::exchange(m_settledOn, m_applied);
    if (before.shown() && !sameSurface(before, m_applied) && !m_applied.focused() && !neededBelow())
        m_deps.bridge->retryReconcile();
}

void Presenter::advance() {
    if (m_busy || m_suspended || !m_engine)
        return;
    const Visible target = visibleOf(*m_engine);
    const bool stopped = m_applied.overlayId != target.overlayId && !interrupted();
    if (m_waiting) {
        if (stopped || !target.shown())
            takeOff(target);
        return;
    }
    if (!sameSurface(m_asked, target))
        m_asked = Visible();
    QList<Step> steps = plan(target);
    if (steps.isEmpty())
        return;
    if (steps.first() == Step::BeginInterruption && stopped) {
        takeOff(target);
        steps = plan(target);
    }
    run(steps, target, m_held);
}

bool Presenter::interrupted() const {
    const QList<Overlay> &queue = m_engine->queue();
    return !m_backed && std::any_of(queue.cbegin(), queue.cend(), [this](const Overlay &overlay) {
        return overlay.id == m_applied.overlayId;
    });
}

bool Presenter::neededBelow() const {
    if (!m_engine)
        return false;
    const QList<Overlay> &queue = m_engine->queue();
    return std::any_of(queue.cbegin(), queue.cend(), [](const Overlay &overlay) {
        return overlay.suspended && interruptionOf(overlay) == Interruption::Takeover;
    });
}

bool Presenter::isOver(const Visible &asker) const {
    if (!m_engine || sameSurface(m_applied, asker))
        return false;
    const Visible target = visibleOf(*m_engine);
    const QList<Overlay> &queue = m_engine->queue();
    // Below a passive overlay it still counts: that one asks for nothing itself.
    const bool waits =
        !target.focused() && std::any_of(queue.cbegin(), queue.cend(), [&asker](const Overlay &overlay) {
            return overlay.suspended && overlay.id == asker.overlayId &&
                   interruptionOf(overlay) == asker.interruption;
        });
    return !waits && !sameSurface(target, asker);
}

Interruption Presenter::needed(const Visible &target) const {
    return m_taken && neededBelow() ? Interruption::Takeover : target.interruption;
}

QList<Step> Presenter::plan(const Visible &target) const {
    Visible from = m_applied;
    from.interruption = held();
    const auto askedFor = [&target](const Visible &surface, Interruption asked) {
        return sameSurface(surface, target) && asked == target.interruption;
    };
    if (!m_taken && target.shown() &&
        (askedFor(m_asked, m_asked.interruption) || askedFor(m_applied, m_mappedWith) ||
         askedFor(m_refused, m_refused.interruption) ||
         (m_lateCall != 0 && askedFor(m_lateFor, m_lateFor.interruption))))
        from.interruption = std::max(from.interruption, target.interruption);
    Visible to = target;
    to.interruption = needed(target);
    return transition(from, to, m_deps.remapOnFocusChange, handsOver(target));
}

bool Presenter::handsOver(const Visible &target) const {
    if (!m_taken || needed(target) != Interruption::Guard || target.overlayId == m_unguarded)
        return false;
    // The same overlay with other content or in another size is on screen first: the takeover covers it.
    return m_applied.overlayId != target.overlayId ||
           (m_applied.presentation == target.presentation && m_applied.revision == target.revision);
}

bool Presenter::waitsForBridge() const {
    if (m_suspended || !m_engine)
        return false;
    const Visible target = visibleOf(*m_engine);
    if (sameSurface(m_applied, target) && m_applied.revision == target.revision)
        return false;
    return m_waiting || plan(target).startsWith(Step::BeginInterruption);
}

void Presenter::takeOff(const Visible &target) {
    if (m_applied.shown()) {
        m_deps.window->hide();
        m_mapped = false;
        qCInfo(lcSurface) << "surface unmapped";
        unload();
        m_applied = Visible();
    }
    // Contracts, section 5: nothing has the keyboard any more, nothing is about to, and nothing that
    // waits needs what is held.
    if (needed(target) == Interruption::None)
        endHeld(QStringList(m_held));
}

void Presenter::run(QList<Step> steps, const Visible &target, QStringList heldBefore) {
    m_busy = true;
    while (!steps.isEmpty()) {
        const Step step = steps.takeFirst();
        const Overlay *overlay = m_engine->active();
        switch (step) {
        case Step::BeginInterruption: {
            const QString reason = QStringLiteral("glance_") + presentationName(target.presentation);
            const auto done = [this, steps, from = m_applied, target](const std::optional<Hold> &hold) {
                begun(hold, steps, from, target);
            };
            if (target.interruption == Interruption::Takeover)
                m_call = m_deps.bridge->take(reason, done, [this, target] {
                    return m_engine && sameSurface(visibleOf(*m_engine), target);
                });
            else
                m_call = m_deps.bridge->guard(reason, done);
            m_busy = false;
            m_waiting = true;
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
                      const Visible &target) {
    m_waiting = false;
    m_asked = target;
    const Visible wanted = m_engine ? visibleOf(*m_engine) : Visible();
    // Also one that the overlay on screen was given meanwhile.
    const QStringList heldBefore = m_held;
    if (hold) {
        keep(*hold, target);
        // This covers what the same surface asked for before; a guard does not cover a takeover.
        if (sameSurface(m_lateFor, target) && m_lateFor.interruption <= target.interruption)
            forgetLate();
    } else {
        if (m_deps.bridge->awaits(m_call)) {
            quint64 over = m_call;
            // An overlay that stays on screen goes on waiting for its own answer, and for that of a
            // takeover, which it may need again.
            if (m_lateCall == 0 ||
                (sameSurface(m_lateFor, target) ? m_lateFor.interruption <= target.interruption
                                                : !sameSurface(m_lateFor, wanted))) {
                over = std::exchange(m_lateCall, m_call);
                m_lateFor = target;
            }
            m_deps.bridge->forget(over);
        } else {
            m_refused = target;
        }
        // Nothing covers what was held before: it stays for as long as the surface has the keyboard.
        steps.removeAll(Step::EndInterruption);
        if (m_taken && target.interruption == Interruption::Guard)
            m_unguarded = target.overlayId;
    }
    if (!m_engine) {
        // The service is quitting.
        endHeld(QStringList(m_held));
        forgetLate();
        return;
    }
    // Follows the stack: an overlay that was suspended meanwhile may need the takeover.
    const Interruption need = needed(wanted);
    if (m_applied == from && wanted == target && (!hold || need == target.interruption)) {
        run(steps, target, heldBefore);
    } else {
        // Something else was asked for meanwhile, or the surface went: plan again from what is on
        // screen, without mapping the outdated target. Of two interruptions the one that is still
        // needed stays.
        if (hold && need == target.interruption)
            endHeld(heldBefore);
        else if (hold && m_held.size() > 1)
            endHeld({hold->id});
        reconcile();
    }
    Q_EMIT bridgeAnswered();
}

void Presenter::keep(const Hold &hold, const Visible &asked) {
    m_held.append(hold.id);
    if (asked.interruption == Interruption::Takeover)
        m_taken = hold;
    Q_EMIT interruptionChanged();
}

Interruption Presenter::held() const {
    if (m_taken)
        return Interruption::Takeover;
    return m_held.isEmpty() ? Interruption::None : Interruption::Guard;
}

void Presenter::onAnsweredLate(quint64 call, const Hold &hold) {
    if (call != m_lateCall) {
        m_deps.bridge->end(hold.id, {});
        return;
    }
    m_lateCall = 0;
    const Interruption need = neededBelow() ? Interruption::Takeover : visibleOf(*m_engine).interruption;
    // The overlay opted out meanwhile (while its guard is on its way, that settles it), or a takeover
    // is held that is needed again.
    if ((m_lateFor.interruption > need && !m_waiting) || (m_taken && m_lateFor.interruption < need)) {
        m_deps.bridge->end(hold.id, {});
        return;
    }
    const QStringList heldBefore = m_held;
    keep(hold, m_lateFor);
    // As if it had come in time: a takeover replaces the guard, a guard the takeover it was to follow.
    endHeld(heldBefore);
    m_applied.interruption = held();
}

void Presenter::forgetLate() {
    const quint64 call = std::exchange(m_lateCall, 0);
    if (call != 0)
        m_deps.bridge->forget(call);
}

void Presenter::finish(const Visible &applied) {
    if (applied.interruption == Interruption::Takeover)
        m_unguarded.clear();
    if (!sameSurface(m_asked, applied))
        m_asked = applied;
    m_mappedWith = applied.interruption;
    m_applied = applied;
    // What is held: a takeover goes on under a surface that only needs a guard.
    m_applied.interruption = held();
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
        m_held.removeOne(id);
        if (m_taken && m_taken->id == id)
            m_taken.reset();
        Q_EMIT interruptionChanged();
        ++m_ending;
        m_deps.bridge->end(id, [this] {
            if (--m_ending == 0 && m_quit)
                std::exchange(m_quit, {})();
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
    m_asked = Visible();
    m_refused = Visible();
    // A copy: endHeld() takes them out of the list.
    endHeld(QStringList(m_held));
    forgetLate();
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
