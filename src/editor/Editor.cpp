// SPDX-License-Identifier: MPL-2.0
#include "Editor.h"

#include "ViMode.h"

#include <KSyntaxHighlighting/Definition>
#include <KSyntaxHighlighting/Repository>
#include <KSyntaxHighlighting/SyntaxHighlighter>
#include <KSyntaxHighlighting/Theme>

#include <QFontDatabase>
#include <QRegularExpression>

Editor::Editor(QWidget *parent)
    : QPlainTextEdit(parent)
    , m_repository(new KSyntaxHighlighting::Repository)
    , m_highlighter(new KSyntaxHighlighting::SyntaxHighlighter(document()))
    , m_vi(new ViMode(this, this))
{
    setFrameShape(QFrame::NoFrame);
    setBackgroundRole(QPalette::Base); // the centring margins share the page colour
    setAutoFillBackground(true);
    setLineWrapMode(QPlainTextEdit::WidgetWidth);
    setTabStopDistance(fontMetrics().horizontalAdvance(QLatin1Char(' ')) * 4);
    setMonospace(false);
    applyTheme();
    setMarkdown(true);
}

Editor::~Editor()
{
    // Removing the highlighter re-lays out the document; nobody should hear about it now.
    document()->blockSignals(true);
    delete m_highlighter;
    delete m_repository;
}

void Editor::setMarkdown(bool markdown)
{
    m_markdown = markdown;
    m_highlighter->setDefinition(markdown ? m_repository->definitionForName(QStringLiteral("Markdown"))
                                          : KSyntaxHighlighting::Definition());
    m_highlighter->rehighlight();
}

void Editor::setMonospace(bool mono)
{
    QFont f = mono ? QFontDatabase::systemFont(QFontDatabase::FixedFont) : QFontDatabase::systemFont(QFontDatabase::GeneralFont);
    if (f.pointSizeF() > 0)
        f.setPointSizeF(qMax(11.0, f.pointSizeF() * 1.15));
    setFont(f);
    setTabStopDistance(fontMetrics().horizontalAdvance(QLatin1Char(' ')) * 4);
    updateMargins();
}

int Editor::wordCount() const
{
    static const QRegularExpression word(QStringLiteral("[\\p{L}\\p{N}]+(?:['’-][\\p{L}\\p{N}]+)*"));
    int n = 0;
    auto it = word.globalMatch(toPlainText());
    while (it.hasNext()) {
        it.next();
        ++n;
    }
    return n;
}

void Editor::resizeEvent(QResizeEvent *event)
{
    QPlainTextEdit::resizeEvent(event);
    updateMargins();
}

void Editor::changeEvent(QEvent *event)
{
    QPlainTextEdit::changeEvent(event);
    if (event->type() == QEvent::PaletteChange)
        applyTheme();
    if (event->type() == QEvent::FontChange)
        updateMargins();
}

void Editor::updateMargins()
{
    const int column = fontMetrics().averageCharWidth() * m_columnChars;
    const int side = qMax(24, (width() - column) / 2);
    if (viewportMargins().left() != side)
        setViewportMargins(side, 16, side, 16);
}

void Editor::applyTheme()
{
    const auto theme = m_repository->themeForPalette(palette());
    m_highlighter->setTheme(theme);
    m_highlighter->rehighlight();
}
