// Executes the steps of core/transition against the window, the surface backend, the bridge and the
// content providers, one transition at a time. Commands that arrive while it waits for the bridge
// are coalesced: when a transition ends it plans again from what is really on screen.
#pragma once

#include "bridgeclient.h"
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
    bool holdsInterruption() const { return !m_held.isEmpty(); }
    // Whether the sound output is free for what is on screen: "free", "busy" or "unknown" while the
    // sound was taken, empty otherwise.
    QString sound() const;
    // The service quits: takes the surface off the screen and ends what is held. `done` is called once
    // the bridge answered every End (or did not in time).
    void shutdown(std::function<void()> done);
    const Visible &applied() const { return m_applied; }
    ContentProvider *provider() const { return m_provider; }

Q_SIGNALS:
    void interruptionChanged();
    // Back that the content did not consume.
    void backRequested();
    // The content of overlay `overlayId` needs new signed URLs.
    void sourcesExpired(const QString &overlayId);
    // The content of overlay `overlayId` gave up (a camera that is gone).
    void contentGaveUp(const QString &overlayId);

private:
    // `heldBefore`: the interruptions held when the transition began; EndInterruption ends these.
    void run(QList<Step> steps, const Visible &target, QStringList heldBefore);
    // The bridge answered, or did not in time: the rest of the transition, unless the plan is stale.
    void begun(const std::optional<Hold> &hold, QList<Step> steps, const Visible &from, const Visible &target,
               const QStringList &heldBefore);
    void finish(const Visible &applied);
    void unload();
    // Nothing is on screen any more: unloads the content, then ends what is held.
    void clear();
    void configure(const Overlay &overlay, Presentation presentation);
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
    Engine *m_engine = nullptr;
    Visible m_applied;
    bool m_busy = false;
    bool m_attached = false;
    bool m_mapped = false;
    // The window was lost with its output; nothing is shown until an output is back.
    bool m_suspended = false;
    // The ids held; `m_taken` is the one of them that took the sound output.
    QStringList m_held;
    std::optional<Hold> m_taken;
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
