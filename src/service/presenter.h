// Executes the steps of core/transition against the window, the surface backend, the bridge and the
// content providers, one transition at a time. Commands that arrive while it waits for the bridge
// are coalesced: when a transition ends it plans again from what is really on screen. An overlay that
// another one interrupts stays on screen until the other can be mapped; one that is closed,
// dismissed or out of time leaves at once.
#pragma once

#include "bridgeclient.h"
#include "filmwindow.h"
#include "overlaywindow.h"
#include "provider.h"
#include "surface.h"
#include "transition.h"

#include <QHash>
#include <QObject>
#include <QPointer>
#include <QStringList>

#include <functional>

namespace glance {

class SettingsStore;

// Picture sizes of this many cameras are remembered (in memory only), so a camera's next overlay
// opens in its shape at once.
inline constexpr int kRememberedPictures = 32;

// Flip to false once applying keyboard interactivity to a mapped surface has been measured on the
// television; until then a change between passive and focused unmaps and maps again.
inline constexpr bool kRemapOnFocusChange = true;

struct PresenterDeps {
    SurfaceBackend *surface = nullptr;
    OverlayWindow *window = nullptr;
    // Where cards are shown while a film player has the whole display. Without it, or without such a
    // player, everything is shown in `window`.
    FilmWindow *film = nullptr;
    BridgeClient *bridge = nullptr;
    const ProviderRegistry *providers = nullptr;
    const SettingsStore *settings = nullptr;
    ProviderContext context;
    bool remapOnFocusChange = kRemapOnFocusChange;
    // How long to wait for an output after the window was lost.
    int lostRetryMs = 2000;
};

class Presenter : public QObject {
    Q_OBJECT

public:
    explicit Presenter(PresenterDeps deps, QObject *parent = nullptr);

    void setEngine(Engine *engine) { m_engine = engine; }
    // Call after anything that may have changed the engine.
    void reconcile();
    // Whether the engine's visible overlay is not on screen yet, because the bridge has to answer
    // first.
    bool waitsForBridge() const;
    // Whether the engine's visible overlay is not on screen yet: for that reason, or because a film
    // player has the display and takes no images now.
    bool waits() const;
    bool holdsInterruption() const { return !m_held.isEmpty(); }
    // Whether the sound output is free for what is on screen: "free", "busy" or "unknown" while the
    // sound was taken, empty otherwise.
    QString sound() const;
    // The service quits: takes the surface off the screen and ends what is held. `done` is called once
    // the bridge answered every End (or did not in time).
    void shutdown(std::function<void()> done);
    const Visible &applied() const { return m_applied; }
    ContentProvider *provider() const { return m_provider; }
    // The request the surface was last placed for; empty once its content is unloaded.
    const ShowSpec &placed() const { return m_placedSpec; }

Q_SIGNALS:
    void interruptionChanged();
    // The bridge answered (or did not in time), and what waited for it was carried out.
    void bridgeAnswered();
    // A film player took the display or gave it back, and what is shown follows it.
    void displayChanged();
    // Back that the content did not consume.
    void backRequested();
    // The content of overlay `overlayId` needs new signed URLs.
    void sourcesExpired(const QString &overlayId);
    // The content of overlay `overlayId` gave up (a camera that is gone).
    void contentGaveUp(const QString &overlayId);

private:
    // Where an overlay is shown: in the window on the desktop, inside the film, or nowhere for now.
    enum class Place { Window, Film, Nowhere };
    Place placeOf(const Visible &target) const;
    OverlayWindow *windowOf(Place place) const;
    void onDisplayChanged();

    // The steps from what is on screen and held to `target`.
    QList<Step> plan(const Visible &target) const;
    // Whether an overlay suspended below the visible one needs a takeover.
    bool neededBelow() const;
    // The overlay with this id, shown or waiting; nothing when it closed.
    const Overlay *overlayOf(const QString &id) const;
    // Whether `target` asked for what it needs and was not given it (see m_unmet).
    bool unmet(const Visible &target) const;
    // What has to be held for `target`: a takeover is kept for as long as the stack needs it.
    Interruption needed(const Visible &target) const;
    // Whether a guard replaces the takeover held: `target` needs one, and nothing below it more.
    bool handsOver(const Visible &target) const;
    // Whether what is on screen goes on waiting below another overlay, so it may stay there until
    // that one is ready. Not after Back on it.
    bool interrupted() const;
    // Takes another overlay than `target` off the screen without waiting for the bridge. What is held
    // stays only for a target that needs the keyboard, or an overlay below it that needs the takeover.
    void takeOff(const Visible &target);
    // `heldBefore`: the interruptions held when the transition began; EndInterruption ends these.
    void run(QList<Step> steps, const Visible &target, QStringList heldBefore);
    // The bridge answered, or did not in time: the rest of the transition, unless the plan is stale.
    void begun(const std::optional<Hold> &hold, QList<Step> steps, const Visible &from,
               const Visible &target);
    void finish(const Visible &applied);
    // Remembers what the bridge began for `asked`.
    void keep(const Hold &hold, const Visible &asked);
    // The interruption that is held.
    Interruption held() const;
    // The bridge answered a call after its time: a hold, if the overlay that asked is still there and
    // the stack needs it, else ended.
    void onAnsweredLate(quint64 call, const Hold &hold);
    // Nothing is shown any more: forgets what was not given, and has the bridge asked what it began.
    void giveUp();
    // One step of reconcile(): from what is on screen towards what the engine wants.
    void advance();
    void unload();
    // Nothing is on screen any more: unloads the content, then ends what is held.
    void clear();
    void configure(const Overlay &overlay, Presentation presentation);
    // How the window that shows what is applied is placed.
    SurfaceBackend *surface() const;
    // The placement of `spec` on the screen now, with the picture size its content reports.
    Placement placementOf(const ShowSpec &spec, Presentation presentation);
    // The camera's picture size became known or changed: the card takes its shape.
    void refit();
    void logSurface(bool exclusive) const;
    // Ends those of `ids` that are held, at once: the surface has already given the keyboard back, or
    // another interruption covers it.
    void endHeld(const QStringList &ids);
    void onLost();
    void resume();

    PresenterDeps m_deps;
    // The window that shows what is applied: the desktop's or the film's.
    OverlayWindow *m_window;
    Engine *m_engine = nullptr;
    Visible m_applied;
    bool m_busy = false;
    // A Begin or Guard is on its way.
    bool m_waiting = false;
    bool m_attached = false;
    bool m_mapped = false;
    // The window was lost with its output; nothing is shown until an output is back.
    bool m_suspended = false;
    // The ids held; `m_taken` is the one of them that took the sound output.
    QStringList m_held;
    std::optional<Hold> m_taken;
    // What an interruption was last asked for. It is not asked for again, also when it failed, until
    // another overlay or presentation is wanted.
    Visible m_asked;
    // What the overlay on screen needed when it was mapped or changed last. The same goes for it.
    Interruption m_mappedWith = Interruption::None;
    // What was on screen at the end of the last reconcile() that did not wait for the bridge.
    Visible m_settledOn;
    // Back on what is on screen is being carried out.
    bool m_backed = false;
    // The last Begin or Guard sent.
    quint64 m_call = 0;
    // A Begin or Guard that gave its overlay nothing.
    struct Unmet {
        // The overlay, its presentation and what it asked for.
        Visible asker;
        // The call while it has no clear answer; 0 once the bridge refused it.
        quint64 call = 0;
    };
    // None of these is sent again. One without a clear answer stands while its overlay is shown or
    // waits, whatever covers it, however it is shown and whatever it needs meanwhile: its late answer
    // is still used, and nothing is looked up before the overlay is gone. A refusal stands until a
    // request changes what the overlay needs (expanded again, or replaced with another `pause_media`).
    // A bridge that leaves the bus takes them all with it.
    QList<Unmet> m_unmet;
    // Ends the bridge has not answered, and who waits for them.
    int m_ending = 0;
    std::function<void()> m_quit;
    QPointer<ContentProvider> m_provider;
    // What the surface was last configured for.
    QPointer<ContentProvider> m_placedFor;
    ShowSpec m_placedSpec;
    Presentation m_placedPresentation = Presentation::Passive;
    Placement m_placement;
    // Picture sizes by camera entity.
    QHash<QString, QSize> m_pictures;
};

} // namespace glance
