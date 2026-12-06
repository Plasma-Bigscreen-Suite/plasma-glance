// Fakes of the service's seams: the surface backend and the overlay window.
#pragma once

#include "overlaywindow.h"
#include "provider.h"
#include "seq.h"
#include "surface.h"

#include <QWindow>

namespace testing {

class FakeSurface : public glance::SurfaceBackend {
public:
    QString name() const override { return QStringLiteral("fake"); }
    void attach(QWindow *) override { record(QStringLiteral("surface.attach")); }
    void configure(QWindow *, const glance::Placement &placement, bool exclusive) override {
        last = placement;
        record(QStringLiteral("surface.configure ") +
               (exclusive ? QStringLiteral("exclusive") : QStringLiteral("passive")));
    }
    glance::Placement last;
};

class FakeWindow : public glance::OverlayWindow {
    Q_OBJECT

public:
    QWindow *window() override { return &m_window; }
    QSize screenSize() const override { return QSize(1920, 1080); }
    void setContent(glance::ContentProvider *provider, const glance::ShowSpec &spec,
                    glance::Presentation presentation, int motionMs, double textScale) override {
        this->textScale = textScale;
        this->provider = provider;
        this->spec = spec;
        this->presentation = presentation;
        this->motionMs = motionMs;
        record(QStringLiteral("window.content ") + spec.content.type);
    }
    void clearContent() override {
        provider = nullptr;
        record(QStringLiteral("window.clear"));
    }
    void show() override {
        shown = true;
        record(QStringLiteral("window.show"));
    }
    void hide() override {
        shown = false;
        record(QStringLiteral("window.hide"));
    }
    void pressBack() { Q_EMIT backRequested(); }
    void lose() {
        shown = false;
        Q_EMIT lost();
    }

    bool shown = false;
    glance::ContentProvider *provider = nullptr;
    glance::ShowSpec spec;
    glance::Presentation presentation = glance::Presentation::Passive;
    int motionMs = -1;
    double textScale = 0;

private:
    QWindow m_window;
};

} // namespace testing
