#include "filmrenderer.h"

#include <QOpenGLFunctions>
#include <QQuickGraphicsDevice>
#include <QQuickItem>
#include <QQuickRenderTarget>
#include <QSGRendererInterface>

namespace glance {

FilmRenderer::FilmRenderer() : m_window(new QQuickWindow(&m_control)) {
    m_window->setColor(Qt::transparent);
    m_software = m_window->rendererInterface()->graphicsApi() == QSGRendererInterface::Software;
    if (m_software) {
        m_valid = true;
        return;
    }
    m_context.create();
    m_surface.setFormat(m_context.format());
    m_surface.create();
    if (m_context.makeCurrent(&m_surface)) {
        m_window->setGraphicsDevice(QQuickGraphicsDevice::fromOpenGLContext(&m_context));
        m_valid = m_control.initialize();
    }
}

FilmRenderer::~FilmRenderer() {
    if (!m_software)
        m_context.makeCurrent(&m_surface);
    m_window.reset();
    freeTarget();
}

void FilmRenderer::freeTarget() {
    if (m_texture == 0)
        return;
    QOpenGLFunctions *gl = m_context.functions();
    gl->glDeleteFramebuffers(1, &m_framebuffer);
    gl->glDeleteTextures(1, &m_texture);
    m_texture = m_framebuffer = 0;
}

void FilmRenderer::resize(const QSize &size, const QSize &pixels, double ratio) {
    m_window->resize(size);
    m_window->contentItem()->setSize(size);
    if (pixels == m_pixels && qFuzzyCompare(ratio, m_ratio))
        return;
    m_pixels = pixels;
    m_ratio = ratio;
    if (m_software) {
        for (QImage &canvas : m_canvas)
            canvas = QImage(pixels, QImage::Format_ARGB32_Premultiplied);
        return;
    }
    m_context.makeCurrent(&m_surface);
    freeTarget();
    QOpenGLFunctions *gl = m_context.functions();
    gl->glGenTextures(1, &m_texture);
    gl->glBindTexture(GL_TEXTURE_2D, m_texture);
    gl->glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    gl->glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    gl->glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, pixels.width(), pixels.height(), 0, GL_RGBA, GL_UNSIGNED_BYTE,
                     nullptr);
    gl->glBindTexture(GL_TEXTURE_2D, 0);
    gl->glGenFramebuffers(1, &m_framebuffer);
    gl->glBindFramebuffer(GL_FRAMEBUFFER, m_framebuffer);
    gl->glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, m_texture, 0);
    QQuickRenderTarget target = QQuickRenderTarget::fromOpenGLTexture(m_texture, pixels);
    target.setDevicePixelRatio(ratio);
    // OpenGL's first row is the lowest one.
    target.setMirrorVertically(true);
    m_window->setRenderTarget(target);
}

void FilmRenderer::draw() {
    m_control.sync();
    m_control.render();
}

QImage FilmRenderer::render() {
    if (m_software) {
        QImage &canvas = m_canvas[m_turn ^= 1];
        canvas.setDevicePixelRatio(m_ratio);
        canvas.fill(Qt::transparent);
        QQuickRenderTarget target = QQuickRenderTarget::fromPaintDevice(&canvas);
        target.setDevicePixelRatio(m_ratio);
        m_window->setRenderTarget(target);
        m_control.polishItems();
        draw();
        QImage picture = canvas.convertToFormat(QImage::Format_RGBA8888_Premultiplied);
        picture.setDevicePixelRatio(1);
        return picture;
    }
    m_context.makeCurrent(&m_surface);
    m_control.polishItems();
    m_control.beginFrame();
    draw();
    m_control.endFrame();
    QImage picture(m_pixels, QImage::Format_RGBA8888_Premultiplied);
    QOpenGLFunctions *gl = m_context.functions();
    gl->glBindFramebuffer(GL_FRAMEBUFFER, m_framebuffer);
    gl->glPixelStorei(GL_PACK_ALIGNMENT, 4);
    gl->glReadPixels(0, 0, m_pixels.width(), m_pixels.height(), GL_RGBA, GL_UNSIGNED_BYTE, picture.bits());
    return picture;
}

} // namespace glance
