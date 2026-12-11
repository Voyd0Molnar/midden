// SPDX-License-Identifier: MPL-2.0
#include "PreviewPanel.h"

#include "LatexBlocks.h"
#include "MarkdownRenderer.h"
#include "MathRenderer.h"

#include <QDesktopServices>
#include <QEvent>
#include <QScrollBar>
#include <QUrl>

PreviewPanel::PreviewPanel(LatexBlocks *blocks, QWidget *parent)
    : QTextBrowser(parent)
    , m_blocks(blocks)
{
    setOpenLinks(false);
    setFrameShape(QFrame::NoFrame);
    document()->setDocumentMargin(28);
    connect(this, &QTextBrowser::anchorClicked, this, [](const QUrl &url) {
        if (url.scheme() == QLatin1String("http") || url.scheme() == QLatin1String("https"))
            QDesktopServices::openUrl(url);
    });
    m_refresh.setSingleShot(true);
    m_refresh.setInterval(60);
    connect(&m_refresh, &QTimer::timeout, this, &PreviewPanel::rebuild);
    connect(m_blocks, &LatexBlocks::blockFinished, this, [this] { m_refresh.start(); });
    applyStyle();
}

void PreviewPanel::setText(const QString &text, bool plain)
{
    if (text == m_text && plain == m_plain && !document()->isEmpty())
        return;
    m_text = text;
    m_plain = plain;
    rebuild();
}

bool PreviewPanel::isDark() const
{
    return palette().color(QPalette::Base).lightness() < 128;
}

void PreviewPanel::applyStyle()
{
    QFont f = font();
    f.setFamilies({QStringLiteral("Noto Serif"), QStringLiteral("Source Serif 4"), QStringLiteral("Georgia"),
                   QStringLiteral("Times New Roman"), QStringLiteral("serif")});
    f.setStyleHint(QFont::Serif);
    if (f.pointSizeF() > 0)
        f.setPointSizeF(qMax(12.0, f.pointSizeF() * 1.2));
    document()->setDefaultFont(f);

    const QPalette pal = palette();
    const QColor text = pal.color(QPalette::Text), base = pal.color(QPalette::Base);
    const QString quiet = QColor((text.red() * 2 + base.red()) / 3, (text.green() * 2 + base.green()) / 3,
                                 (text.blue() * 2 + base.blue()) / 3).name();
    QColor codeColor = pal.color(QPalette::AlternateBase);
    if (codeColor == base)
        codeColor = isDark() ? base.lighter(125) : base.darker(106);
    const QString code = codeColor.name();
    document()->setDefaultStyleSheet(QStringLiteral(
        "p, li { line-height: 145%; }"
        "h1 { font-size: 165%; font-weight: 600; margin-top: 18px; }"
        "h2 { font-size: 135%; font-weight: 600; margin-top: 16px; }"
        "h3 { font-size: 115%; font-weight: 600; margin-top: 14px; }"
        "blockquote { margin-left: 18px; color: %1; }"
        "code { font-family: monospace; background-color: %2; }"
        "pre { font-family: monospace; background-color: %2; padding: 8px; }"
        ".error { color: #c0392b; }"
        ".note { color: %1; font-style: italic; }").arg(quiet, code));
}

void PreviewPanel::changeEvent(QEvent *event)
{
    QTextBrowser::changeEvent(event);
    if (event->type() == QEvent::PaletteChange || event->type() == QEvent::FontChange) {
        applyStyle();
        rebuild();
    }
}

void PreviewPanel::rebuild()
{
    const RenderedText r = m_plain ? MarkdownRenderer::renderPlain(m_text) : MarkdownRenderer::render(m_text);
    QString html = r.html;
    QTextDocument *doc = document();
    const qreal dpr = devicePixelRatioF();
    const QFontInfo fi(doc->defaultFont());
    const qreal px = fi.pixelSize() > 0 ? fi.pixelSize() : 16;
    const QColor ink = palette().color(QPalette::Text);

    for (int i = 0; i < r.math.size(); ++i) {
        const auto &m = r.math.at(i);
        QString error;
        const QImage img = MathRenderer::instance().render(m.tex, m.display, px * (m.display ? 1.15 : 1.05), ink, dpr,
                                                           &error);
        QString replacement;
        if (img.isNull()) {
            const QString shown = (m.display ? QStringLiteral("$$%1$$") : QStringLiteral("$%1$")).arg(m.tex);
            replacement = QStringLiteral("<span class=\"error\">%1</span>").arg(shown.toHtmlEscaped());
        } else {
            const QString name = QStringLiteral("midden-math:%1").arg(i);
            doc->addResource(QTextDocument::ImageResource, QUrl(name), img);
            const QSizeF size = img.deviceIndependentSize();
            replacement = QStringLiteral("<img src=\"%1\" width=\"%2\" height=\"%3\" style=\"vertical-align: middle\"/>")
                              .arg(name).arg(qRound(size.width())).arg(qRound(size.height()));
        }
        html.replace(MarkdownRenderer::mathPlaceholder(i), replacement);
    }

    m_blocks->request(r.latexBlocks);
    m_pendingBlocks = 0;
    for (int i = 0; i < r.latexBlocks.size(); ++i) {
        const QString key = LatexBlocks::keyFor(r.latexBlocks.at(i));
        QString error;
        QString replacement;
        switch (m_blocks->state(key, &error)) {
        case LatexBlocks::State::Ready: {
            const QImage img = m_blocks->image(key, px / 10.0, dpr, isDark() ? ink : QColor());
            const QString name = QStringLiteral("midden-block:%1").arg(key);
            doc->addResource(QTextDocument::ImageResource, QUrl(name), img);
            const QSizeF size = img.deviceIndependentSize();
            replacement = QStringLiteral("<img src=\"%1\" width=\"%2\" height=\"%3\"/>")
                              .arg(name).arg(qRound(size.width())).arg(qRound(size.height()));
            break;
        }
        case LatexBlocks::State::Pending:
            ++m_pendingBlocks;
            replacement = QStringLiteral("<span class=\"note\">%1</span>").arg(tr("Typesetting LaTeX…"));
            break;
        case LatexBlocks::State::Failed:
            replacement = QStringLiteral("<span class=\"error\">%1</span><pre>%2</pre>")
                              .arg(tr("LaTeX error: %1").arg(error).toHtmlEscaped(),
                                   r.latexBlocks.at(i).toHtmlEscaped());
            break;
        case LatexBlocks::State::NoEngine:
            replacement = QStringLiteral("<span class=\"note\">%1</span><pre>%2</pre>")
                              .arg(tr("LaTeX blocks need tectonic or pdflatex installed.").toHtmlEscaped(),
                                   r.latexBlocks.at(i).toHtmlEscaped());
            break;
        }
        html.replace(MarkdownRenderer::blockPlaceholder(i), replacement);
    }

    QScrollBar *bar = verticalScrollBar();
    const int value = bar->value();
    setHtml(html);
    bar->setValue(qMin(value, bar->maximum()));
    emit rendered();
}
