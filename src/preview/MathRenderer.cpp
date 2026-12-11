// SPDX-License-Identifier: MPL-2.0
#include "MathRenderer.h"

#include "Tools.h"

#include <QPainter>
#include <QtMath>

#include <exception>
#include <memory>

#include "latex.h"
#include "platform/qt/graphic_qt.h"

MathRenderer &MathRenderer::instance()
{
    static MathRenderer r;
    return r;
}

MathRenderer::MathRenderer()
{
    const QString res = Tools::microtexResources();
    if (res.isEmpty())
        return;
    try {
        tex::LaTeX::init(res.toStdString());
        m_ready = true;
    } catch (const std::exception &) {
        m_ready = false;
    }
}

QImage MathRenderer::render(const QString &tex, bool display, qreal pixelSize, const QColor &color, qreal dpr,
                            QString *error)
{
    if (!m_ready) {
        if (error)
            *error = QStringLiteral("MicroTeX resources not found");
        return {};
    }
    const QString key = QStringLiteral("%1|%2|%3|%4|%5").arg(display).arg(pixelSize).arg(color.rgba()).arg(dpr).arg(tex);
    if (auto it = m_cache.constFind(key); it != m_cache.constEnd())
        return *it;
    if (auto it = m_errors.constFind(key); it != m_errors.constEnd()) {
        if (error)
            *error = *it;
        return {};
    }

    const QString source = display ? QStringLiteral("\\displaystyle %1").arg(tex) : tex;
    std::unique_ptr<tex::TeXRender> r;
    try {
        r.reset(tex::LaTeX::parse(source.toStdWString(), 100000, float(pixelSize), float(pixelSize) / 3.f,
                                  tex::color(color.rgba())));
    } catch (const std::exception &e) {
        const QString msg = QString::fromLocal8Bit(e.what());
        m_errors.insert(key, msg);
        if (error)
            *error = msg;
        return {};
    } catch (...) {
        m_errors.insert(key, QStringLiteral("parse error"));
        if (error)
            *error = QStringLiteral("parse error");
        return {};
    }
    if (!r)
        return {};

    const int pad = qCeil(pixelSize * 0.2);
    const int w = r->getWidth() + 2 * pad;
    const int h = r->getHeight() + 2 * pad;
    QImage img(QSize(qMax(1, qCeil(w * dpr)), qMax(1, qCeil(h * dpr))), QImage::Format_ARGB32_Premultiplied);
    img.fill(Qt::transparent);
    {
        QPainter p(&img);
        p.setRenderHint(QPainter::Antialiasing, true);
        p.setRenderHint(QPainter::TextAntialiasing, true);
        p.scale(dpr, dpr);
        tex::Graphics2D_qt g2(&p);
        r->draw(g2, pad, pad);
    }
    img.setDevicePixelRatio(dpr);
    m_cache.insert(key, img);
    return img;
}
