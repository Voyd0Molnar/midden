// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <QColor>
#include <QHash>
#include <QImage>
#include <QString>

// Renders LaTeX math natively through MicroTeX, with a cache. GUI thread only.
class MathRenderer
{
public:
    static MathRenderer &instance();

    bool isAvailable() const { return m_ready; }

    // Returns a null image and sets `error` when the formula cannot be parsed.
    QImage render(const QString &tex, bool display, qreal pixelSize, const QColor &color, qreal dpr,
                  QString *error = nullptr);

private:
    MathRenderer();
    bool m_ready = false;
    QHash<QString, QImage> m_cache;
    QHash<QString, QString> m_errors;
};
