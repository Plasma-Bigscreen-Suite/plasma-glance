// The overlay inside a film: while a film player has the whole display no window can be seen, so the
// same Overlay.qml is drawn into a picture that the player puts into the film. The presenter drives it
// like the window on the desktop. It takes no keys.
//
// There is one image, as there is one overlay on screen; the others wait in the engine's queue. Only
// pictures that differ from the last one are sent, and the card fades or slides in by moving the same
// picture, so a card that stands still costs nothing.
#pragma once

#include "displayclient.h"
#include "filmrenderer.h"
#include "overlaywindow.h"
#include "surface.h"

#include <QElapsedTimer>
#include <QImage>
#include <QTimer>

#include <memory>

class QQmlEngine;
class QQuickItem;

namespace glance {

// An image that is not renewed for this long is removed: a service that hangs leaves nothing behind.
inline constexpr int kFilmTtlMs = 15000;

class FilmWindow : public OverlayWindow, public SurfaceBackend {
    Q_OBJECT

public:
    // `engine`: the one of the desktop's window, with its image providers.
    FilmWindow(DisplayClient *display, QQmlEngine *engine, QObject *parent = nullptr, int ttlMs = kFilmTtlMs);
    ~FilmWindow() override;

    // A film has the display and takes Glance's images.
    bool available() const { return m_display->available() && m_renderer && m_renderer->valid(); }
    bool displayTaken() const { return m_display->taken(); }

    // OverlayWindow
    QWindow *window() override;
    QSize screenSize() const override;
    void setContent(ContentProvider *provider, const ShowSpec &spec, Presentation presentation, int motionMs,
                    double textScale) override;
    void clearContent() override;
    void show() override;
    void hide() override;

    // SurfaceBackend
    QString name() const override { return QStringLiteral("film"); }
    void attach(QWindow *) override {}
    void configure(QWindow *window, const Placement &placement, bool exclusiveKeyboard) override;

    // What was sent last, and where it goes in the film.
    const QImage &picture() const { return m_picture; }
    const QRect &rect() const { return m_rect; }

Q_SIGNALS:
    // available(), displayTaken() or the film's size changed.
    void displayChanged();

private:
    void prepare();
    // Draws as soon as the film takes another picture.
    void schedule();
    void draw();
    // Sends the newest picture, one at a time.
    void send();
    void answered(const QString &error);
    // The film no longer has the image. It is sent again at the next sign of life.
    void gone(const QString &why);
    // Places the picture on its way in.
    QJsonObject place() const;
    void step();
    void touch(const QJsonObject &params);
    void renew();
    // Milliseconds from one change of the image to the next.
    int interval() const;

    DisplayClient *m_display;
    QQmlEngine *m_engine;
    PresentationModel *m_model;
    int m_ttlMs;
    std::unique_ptr<FilmRenderer> m_renderer;
    std::unique_ptr<QQuickItem> m_root;
    // The greatest ratio the desktop had: icons are drawn for it, also without the desktop.
    double m_desktopRatio = 1.0;
    QRect m_rect;
    bool m_shown = false;
    QTimer m_frame;
    QElapsedTimer m_drawn;
    QTimer m_renew;
    // The way in: how long it takes, how far it slides (pixels) and how far it is, 0 to 1.
    QTimer m_step;
    QElapsedTimer m_entered;
    int m_enterMs = 0;
    int m_slide = 0;
    double m_progress = 1.0;
    QImage m_picture;
    // The film has the image, or is about to.
    bool m_inFilm = false;
    // `m_picture` was not sent yet.
    bool m_unsent = false;
    // A picture was sent and not answered yet.
    bool m_sending = false;
};

} // namespace glance
