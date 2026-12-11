// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <QList>
#include <QString>

// Turns the writing pane's text into HTML for the preview. Math and LaTeX
// blocks are left as placeholders ("\x01MATH:n\x01", "\x01BLOCK:n\x01") that
// the preview fills with rendered images.
struct RenderedText {
    struct Math {
        QString tex;
        bool display = false;
    };
    QString html;
    QList<Math> math;
    QList<QString> latexBlocks; // contents of ```latex fences
};

namespace MarkdownRenderer {

RenderedText render(const QString &markdown);
RenderedText renderPlain(const QString &text);

QString mathPlaceholder(int index);
QString blockPlaceholder(int index);

} // namespace MarkdownRenderer
