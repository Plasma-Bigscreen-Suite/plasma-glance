// Draws a Qt Quick scene into a picture in memory: the same scene graph as in a window, without a window
// or an output. With OpenGL as the windows do, or with Qt Quick's software renderer where that one is set.
#pragma once

#include <QImage>
#include <QOffscreenSurface>
#include <QOpenGLContext>
#include <QQuickRenderControl>
#include <QQuickWindow>

#include <memory>

namespace glance {

class FilmRenderer {
public:
    FilmRenderer();
    ~FilmRenderer();

    // False when this system cannot draw that way.
    bool valid() const { return m_valid; }
    QQuickWindow *window() const { return m_window.get(); }
    QQuickRenderControl *control() { return &m_control; }

    // The scene's size, its size in pixels and the pixels for each unit.
    void resize(const QSize &size, const QSize &pixels, double ratio);
    // The scene as it is now: Format_RGBA8888_Premultiplied, the first row on top.
    QImage render();

private:
    void freeTarget();
    void draw();

    // In this order: what is drawn with outlives what draws.
    QOpenGLContext m_context;
    QOffscreenSurface m_surface;
    QQuickRenderControl m_control;
    std::unique_ptr<QQuickWindow> m_window;
    bool m_software = false;
    bool m_valid = false;
    QSize m_pixels;
    double m_ratio = 1.0;
    // OpenGL.
    unsigned m_texture = 0;
    unsigned m_framebuffer = 0;
    // Software: in the format that windows have, and in turns, so that each picture is drawn completely.
    QImage m_canvas[2];
    int m_turn = 0;
};

} // namespace glance
