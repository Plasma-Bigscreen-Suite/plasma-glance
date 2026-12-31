// The one overlay window. OverlayWindow is the seam the presenter drives (faked in tests);
// QuickOverlayWindow is the real QQuickView that loads Overlay.qml.
#pragma once

#include <cstdio>

#include "engine.h"

#include <QObject>
#include <QPointer>
#include <QSize>

class QQuickView;
class QWindow;

namespace glance {

class ContentProvider;

class OverlayWindow : public QObject {
    Q_OBJECT

public:
    using QObject::QObject;
    virtual QWindow *window() = 0;
    virtual QSize screenSize() const = 0;
    // `textScale`: the text_scale setting, a factor on the text of the view.
    virtual void setContent(ContentProvider *provider, const ShowSpec &spec, Presentation presentation,
                            int motionMs, double textScale) = 0;
    virtual void clearContent() = 0;
    virtual void show() = 0;
    virtual void hide() = 0;

Q_SIGNALS:
    // Back, Escape or BrowserBack that the content did not consume.
    void backRequested();
    // The window was hidden without hide() (the output went away).
    void lost();
};

// What Overlay.qml shows around the content: the card and its animation.
class PresentationModel : public QObject {
    Q_OBJECT
    Q_PROPERTY(QString title READ title NOTIFY changed)
    Q_PROPERTY(int radius READ radius NOTIFY changed)
    Q_PROPERTY(double opacity READ opacity NOTIFY changed)
    Q_PROPERTY(QString animation READ animation NOTIFY changed)
    Q_PROPERTY(int motionMs READ motionMs NOTIFY changed)
    Q_PROPERTY(bool fullscreen READ fullscreen NOTIFY changed)
    Q_PROPERTY(double scale READ scale NOTIFY changed)
    Q_PROPERTY(QString position READ position NOTIFY changed)
    Q_PROPERTY(double textScale READ textScale NOTIFY changed)

public:
    using QObject::QObject;
    void set(const ShowSpec &spec, Presentation presentation, int motionMs, double scale, double textScale);
    // The content is gone, and its title with it.
    void clearTitle();

    QString title() const { return m_title; }
    int radius() const { return m_radius; }
    double opacity() const { return m_opacity; }
    QString animation() const { return m_animation; }
    int motionMs() const { return m_motionMs; }
    bool fullscreen() const { return m_fullscreen; }
    double scale() const { return m_scale; }
    QString position() const { return m_position; }
    double textScale() const { return m_textScale; }

Q_SIGNALS:
    void changed();

private:
    QString m_title;
    int m_radius = 24;
    double m_opacity = 1.0;
    QString m_animation = QStringLiteral("fade");
    int m_motionMs = 0;
    bool m_fullscreen = false;
    double m_scale = 1.0;
    QString m_position = QStringLiteral("top_right");
    double m_textScale = 1.0;
};

class QuickOverlayWindow : public OverlayWindow {
    Q_OBJECT

public:
    explicit QuickOverlayWindow(QObject *parent = nullptr);
    ~QuickOverlayWindow() override;

    QWindow *window() override;
    QSize screenSize() const override;
    void setContent(ContentProvider *provider, const ShowSpec &spec, Presentation presentation, int motionMs,
                    double textScale) override;
    void clearContent() override;
    void show() override;
    void hide() override;

    QQuickView *view() const { return m_view; }
    PresentationModel *model() const { return m_model; }
    // The errors of loading Overlay.qml; empty when it loaded.
    QStringList errors() const;

protected:
    bool eventFilter(QObject *watched, QEvent *event) override;

private:
    QQuickView *m_view;
    PresentationModel *m_model;
    QPointer<ContentProvider> m_provider;
    bool m_hiding = false;
};

// Whether a key goes one step back.
bool isBackKey(int key);

// --self-check: loads the overlay window and each view (files under the module's qrc path), which
// proves the binary, its Qt and its QML imports work on this machine. Prints "ok <version> qt <qt>"
// to `out` and returns 0, or prints the errors to `err` and returns 1.
int runSelfCheck(const QStringList &views, const QString &version, FILE *out, FILE *err);

} // namespace glance
