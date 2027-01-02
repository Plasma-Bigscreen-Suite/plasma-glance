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

Presenter::Presenter(PresenterDeps deps, QObject *parent)
    : QObject(parent), m_deps(std::move(deps)), m_window(m_deps.window) {
    connect(m_deps.window, &OverlayWindow::backRequested, this, [this] {
        m_backed = true;
        Q_EMIT backRequested();
        m_backed = false;
    });
    connect(m_deps.window, &OverlayWindow::lost, this, &Presenter::onLost);
    connect(qGuiApp, &QGuiApplication::screenAdded, this, &Presenter::resume);
    if (m_deps.film)
        connect(m_deps.film, &FilmWindow::displayChanged, this, &Presenter::onDisplayChanged);
    connect(m_deps.bridge, &BridgeClient::ownerLost, this, [this] {
        // A bridge that left the bus forgot our interruptions, and another one was not asked yet.
        m_unmet.clear();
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
    // After the surface went. A call without an answer stands for as long as its overlay is shown or
    // waits, in whatever presentation; a refusal only until something else is asked of that overlay.
    for (qsizetype i = m_unmet.size() - 1; i >= 0; --i) {
        const Unmet entry = m_unmet.at(i);
        const Overlay *asker = overlayOf(entry.asker.overlayId);
        if (asker && (entry.call != 0 || (asker->presentation == entry.asker.presentation &&
                                          interruptionOf(*asker) == entry.asker.interruption)))
            continue;
        m_unmet.removeAt(i);
        m_deps.bridge->forget(entry.call);
    }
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
    const Place place = placeOf(target);
    if (place == Place::Nowhere) {
        takeOff(target);
        return;
    }
    if (!sameSurface(m_asked, target))
        m_asked = Visible();
    QList<Step> steps = plan(target);
    // The same overlay, but the display changed hands.
    if (steps.isEmpty() && m_applied.shown() && windowOf(place) != m_window)
        steps = {Step::Configure};
    if (steps.isEmpty())
        return;
    if (steps.first() == Step::BeginInterruption && stopped) {
        takeOff(target);
        steps = plan(target);
    }
    run(steps, target, m_held);
}

Presenter::Place Presenter::placeOf(const Visible &target) const {
    if (!m_deps.film || !target.shown())
        return Place::Window;
    const bool still = shownInFilm(m_engine->active()->spec.content);
    // Also one that wants the keyboard: it asked the bridge first, and when that left the film the
    // display, a card that can only be read is better than one behind the film.
    if (still && m_deps.film->available())
        return Place::Film;
    return still && !target.focused() && m_deps.film->displayTaken() ? Place::Nowhere : Place::Window;
}

OverlayWindow *Presenter::windowOf(Place place) const {
    return place == Place::Film ? m_deps.film : m_deps.window;
}

void Presenter::onDisplayChanged() {
    // An output that was lost went to the film player, or is back from it.
    m_suspended = false;
    const Overlay *active = m_engine ? m_engine->active() : nullptr;
    // Another film may have another size.
    if (m_applied.shown() && m_window == m_deps.film && m_deps.film->available() && active &&
        active->id == m_applied.overlayId)
        configure(*active, m_applied.presentation);
    reconcile();
    Q_EMIT displayChanged();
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

const Overlay *Presenter::overlayOf(const QString &id) const {
    if (!m_engine)
        return nullptr;
    const auto same = [&id](const Overlay &overlay) { return overlay.id == id; };
    const Overlay *active = m_engine->active();
    if (active && same(*active))
        return active;
    const QList<Overlay> &queue = m_engine->queue();
    const auto waiting = std::find_if(queue.cbegin(), queue.cend(), same);
    return waiting == queue.cend() ? nullptr : &*waiting;
}

bool Presenter::unmet(const Visible &target) const {
    return std::any_of(m_unmet.cbegin(), m_unmet.cend(), [&target](const Unmet &entry) {
        // A refusal is for one presentation; a call without an answer may still give the overlay what
        // it asked for, however it is shown by then.
        return entry.asker.overlayId == target.overlayId && entry.asker.interruption == target.interruption &&
               (entry.call != 0 || entry.asker.presentation == target.presentation);
    });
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
        (askedFor(m_asked, m_asked.interruption) || askedFor(m_applied, m_mappedWith) || unmet(target)))
        from.interruption = std::max(from.interruption, target.interruption);
    Visible to = target;
    to.interruption = needed(target);
    return transition(from, to, m_deps.remapOnFocusChange, handsOver(target));
}

bool Presenter::handsOver(const Visible &target) const {
    // A guard it asked for in vain is not asked for again: the takeover stays in its place.
    if (!m_taken || needed(target) != Interruption::Guard || unmet(target))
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

bool Presenter::waits() const {
    return waitsForBridge() || (m_engine && placeOf(visibleOf(*m_engine)) == Place::Nowhere);
}

void Presenter::takeOff(const Visible &target) {
    if (m_applied.shown()) {
        m_window->hide();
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
                    // Also where it waits below another overlay: the takeover is for that stack. Not
                    // once it opted out or shrank.
                    const Overlay *asker = overlayOf(target.overlayId);
                    return asker && interruptionOf(*asker) == Interruption::Takeover &&
                           (asker == m_engine->active() || asker->suspended);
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
            m_window->hide();
            m_mapped = false;
            qCInfo(lcSurface) << "surface unmapped";
            break;
        case Step::Configure:
            configure(*overlay, target.presentation);
            break;
        case Step::Map:
            m_window->show();
            m_mapped = true;
            logSurface(m_placedPresentation != Presentation::Passive);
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
    } else {
        // Without a clear answer the overlay goes on waiting for it; refused, it does not ask again.
        // A fallback that was not sent, or a bridge that is gone, is neither.
        if (m_deps.bridge->awaits(m_call))
            m_unmet.append({target, m_call});
        else if (m_deps.bridge->refused(m_call))
            m_unmet.append({target, 0});
        // Nothing covers what was held before: it stays for as long as the surface has the keyboard.
        steps.removeAll(Step::EndInterruption);
    }
    if (!m_engine) {
        // The service is quitting.
        endHeld(QStringList(m_held));
        giveUp();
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
    const auto waited = std::find_if(m_unmet.cbegin(), m_unmet.cend(),
                                     [call](const Unmet &entry) { return entry.call == call; });
    if (waited == m_unmet.cend()) {
        // What asked is gone.
        m_deps.bridge->end(hold.id, {});
        return;
    }
    const Visible asker = waited->asker;
    m_unmet.erase(waited);
    const Visible target = visibleOf(*m_engine);
    const Interruption need = neededBelow() ? Interruption::Takeover : target.interruption;
    bool adopt = false;
    if (asker.interruption == Interruption::Takeover) {
        // One takeover for the whole stack. Where a guard is all that is needed and there is none,
        // it stays in the guard's place, as after a guard that failed.
        adopt =
            !m_taken && (need == Interruption::Takeover || (need == Interruption::Guard && m_held.isEmpty()));
    } else {
        // A guard is for a surface that has the keyboard: all there is for whichever overlay that is,
        // also one that is about to leave the screen or one above the asker; else only for the asker
        // itself, and in place of a takeover only where it was to follow it. Below a passive overlay
        // it ends, as a guard that was held does.
        const bool wanted = asker.overlayId == target.overlayId;
        const bool own = wanted || asker.overlayId == m_applied.overlayId;
        adopt = (m_applied.focused() || target.focused()) &&
                (m_held.isEmpty() || (own && (!m_taken || (wanted && need == Interruption::Guard))));
    }
    if (!adopt) {
        m_deps.bridge->end(hold.id, {});
        return;
    }
    const QStringList heldBefore = m_held;
    keep(hold, asker);
    // As if it had come in time: a takeover replaces the guard, a guard the takeover it was to follow.
    endHeld(heldBefore);
    m_applied.interruption = held();
}

void Presenter::giveUp() {
    for (const Unmet &entry : std::exchange(m_unmet, {}))
        m_deps.bridge->forget(entry.call);
}

void Presenter::finish(const Visible &applied) {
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
    OverlayWindow *shownIn = windowOf(placeOf(visibleOf(*m_engine)));
    const bool moves = shownIn != m_window;
    if (moves) {
        if (m_mapped)
            m_window->hide();
        m_window->clearContent();
        m_window = shownIn;
    }
    const bool film = m_window == m_deps.film;
    // Inside a film every overlay is a card that is only read.
    if (film)
        presentation = Presentation::Passive;
    QWindow *window = m_window->window();
    if (!film && !m_attached) {
        m_deps.surface->attach(window);
        m_attached = true;
    }
    const Settings &settings = m_deps.settings->settings();
    const Placement placement = placementOf(overlay.spec, presentation);
    const bool focused = presentation != Presentation::Passive;
    surface()->configure(window, placement, focused);
    m_placedFor = m_provider;
    m_placedSpec = overlay.spec;
    m_placedPresentation = presentation;
    m_placement = placement;
    m_provider->setScreen(m_window->screenSize(), settings.overscan);
    m_provider->setPresentation(presentation);
    m_window->setContent(m_provider, overlay.spec, presentation, motionDuration(settings.motion),
                         settings.textScale);
    if (m_mapped && moves)
        m_window->show();
    if (m_mapped)
        logSurface(focused);
}

SurfaceBackend *Presenter::surface() const {
    return m_window == m_deps.film ? m_deps.film : m_deps.surface;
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
    return place(m_window->screenSize(), spec, presentation, settings.overscan,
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
    surface()->configure(m_window->window(), placement, m_placedPresentation != Presentation::Passive);
}

void Presenter::logSurface(bool exclusive) const {
    if (m_window == m_deps.film)
        qCInfo(lcSurface) << "surface in the film";
    else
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
    m_window->clearContent();
    if (m_provider) {
        m_provider->stop();
        m_provider->deleteLater();
    }
    m_provider = nullptr;
    // Nothing of what was shown is kept.
    m_placedFor = nullptr;
    m_placedSpec = ShowSpec();
}

void Presenter::clear() {
    m_mapped = false;
    unload();
    m_applied = Visible();
    m_asked = Visible();
    // A copy: endHeld() takes them out of the list.
    endHeld(QStringList(m_held));
    giveUp();
}

void Presenter::onLost() {
    if (!m_applied.shown() || m_window != m_deps.window)
        return;
    qCInfo(lcSurface) << "surface lost; showing it again when an output is back";
    m_suspended = true;
    clear();
    QTimer::singleShot(m_deps.lostRetryMs, this, &Presenter::resume);
}

void Presenter::shutdown(std::function<void()> done) {
    m_engine = nullptr;
    if (m_applied.shown()) {
        m_window->hide();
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
