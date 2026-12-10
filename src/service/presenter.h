// Executes the steps of core/transition against the window, the surface backend, the bridge and the
// content providers, one transition at a time. Commands that arrive while it waits for the bridge
// are coalesced: when a transition ends it plans again from what is really on screen.
#pragma once

#include "overlaywindow.h"
#include "provider.h"
#include "surface.h"
#include "transition.h"

#include <QHash>
#include <QObject>
#include <QPointer>
#include <QStringList>

namespace glance {

class BridgeClient;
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
    void finish(const Visible &applied);
    void configure(const Overlay &overlay, Presentation presentation);
    // The placement of `spec` on the screen now, with the picture size its content reports.
    Placement placementOf(const ShowSpec &spec, Presentation presentation);
    // The camera's picture size became known or changed: the card takes its shape.
    void refit();
    void logSurface(bool exclusive) const;
    // Ends the interruptions at once: the surface has already given the keyboard back.
    void endNow(const QStringList &ids);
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
    QStringList m_held;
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
