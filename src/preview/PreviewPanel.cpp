// SPDX-License-Identifier: MPL-2.0
#include "PreviewPanel.h"

#include "claims/Claims.h"

#include "LatexBlocks.h"
#include "MarkdownRenderer.h"
#include "MathRenderer.h"

#include <QDesktopServices>
#include <QEvent>
#include <QFileInfo>
#include <QRegularExpression>
#include <QScrollBar>
#include <QUrl>
#include <QUrlQuery>

PreviewPanel::PreviewPanel(LatexBlocks *blocks, QWidget *parent)
    : QTextBrowser(parent)
    , m_blocks(blocks)
{
    setOpenLinks(false);
    setFrameShape(QFrame::NoFrame);
    document()->setDocumentMargin(28);
    connect(this, &QTextBrowser::anchorClicked, this, [this](const QUrl &url) {
        if (url.scheme() == QLatin1String("midden-cite")) {
            const QUrlQuery q(url);
            const QString time = q.queryItemValue(QStringLiteral("time"));
            emit citationClicked(url.path(), q.queryItemValue(QStringLiteral("page")).toInt(),
                                 q.queryItemValue(QStringLiteral("quote"), QUrl::FullyDecoded),
                                 time.isEmpty() ? -1 : time.toLongLong());
        } else if (url.scheme() == QLatin1String("midden-note")) {
            emit noteLinkClicked(url.path(QUrl::FullyDecoded));
        } else if (url.scheme() == QLatin1String("http") || url.scheme() == QLatin1String("https")) {
            QDesktopServices::openUrl(url);
        }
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

void PreviewPanel::setCitationLabels(std::function<QString(const Citations::Item &)> label,
                                     std::function<bool(const QString &)> known)
{
    m_citationLabel = std::move(label);
    m_citationKnown = std::move(known);
}

QString PreviewPanel::linkCitations(const QString &html) const
{
    const QList<Citations::Citation> citations = Citations::parse(html);
    if (citations.isEmpty())
        return html;
    static const QRegularExpression tag(QStringLiteral("<[^>]*>"));
    QString out = html;
    for (qsizetype n = citations.size() - 1; n >= 0; --n) {
        const Citations::Citation &c = citations.at(n);
        const QString before = html.left(c.start);
        // Leave citations inside code alone.
        if (before.lastIndexOf(QLatin1String("<code")) > before.lastIndexOf(QLatin1String("</code>"))
            || before.lastIndexOf(QLatin1String("<pre")) > before.lastIndexOf(QLatin1String("</pre>")))
            continue;
        QString plain = before.right(3000);
        plain.replace(tag, QString());
        plain.replace(QLatin1String("&quot;"), QLatin1String("\""));
        plain.replace(QLatin1String("&amp;"), QLatin1String("&"));
        const QString quote = Citations::quoteBefore(plain, plain.size());
        QStringList parts;
        for (const Citations::Item &item : c.items) {
            QString label = m_citationLabel ? m_citationLabel(item) : QString();
            if (label.isEmpty())
                label = item.locator.isEmpty() ? item.key : item.key + QStringLiteral(", ") + item.locator;
            if (!item.prefix.isEmpty())
                label = item.prefix + u' ' + label;
            const bool known = !m_citationKnown || m_citationKnown(item.key);
            if (!known) {
                parts << QStringLiteral("<span class=\"error\">%1</span>").arg(label);
                continue;
            }
            QUrl url;
            url.setScheme(QStringLiteral("midden-cite"));
            url.setPath(item.key);
            QUrlQuery q;
            if (item.page >= 0)
                q.addQueryItem(QStringLiteral("page"), QString::number(item.page));
            if (item.time >= 0)
                q.addQueryItem(QStringLiteral("time"), QString::number(item.time));
            if (!quote.isEmpty())
                q.addQueryItem(QStringLiteral("quote"), quote.left(300));
            url.setQuery(q);
            parts << QStringLiteral("<a href=\"%1\">%2</a>").arg(url.toString(QUrl::FullyEncoded).toHtmlEscaped(), label);
        }
        out.replace(c.start, c.end - c.start, QStringLiteral("(") + parts.join(QStringLiteral("; ")) + QStringLiteral(")"));
    }
    return out;
}

QString PreviewPanel::linkNotes(const QString &html) const
{
    if (!html.contains(QLatin1String("<x-wikilink")))
        return html;
    static const QRegularExpression re(QStringLiteral("<x-wikilink data-target=\"([^\"]*)\">(.*?)</x-wikilink>"),
                                       QRegularExpression::DotMatchesEverythingOption);
    QString out;
    qsizetype last = 0;
    auto it = re.globalMatch(html);
    while (it.hasNext()) {
        const auto m = it.next();
        out += html.mid(last, m.capturedStart() - last);
        QString target = m.captured(1);
        target.replace(QLatin1String("&quot;"), QLatin1String("\"")).replace(QLatin1String("&lt;"), QLatin1String("<"))
            .replace(QLatin1String("&gt;"), QLatin1String(">")).replace(QLatin1String("&amp;"), QLatin1String("&"));
        const QString name = target.section(u'#', 0, 0).trimmed();
        const QString claim = Claims::idFromTarget(name);
        if (!claim.isEmpty()) {
            // A conclusion: its label if one was written, else a small mark after the sentence.
            QUrl url;
            url.setScheme(QStringLiteral("midden-note"));
            url.setPath(name, QUrl::DecodedMode);
            const bool known = !m_claimExists || m_claimExists(claim);
            const bool labelled = m.captured(2).trimmed() != m.captured(1).trimmed();
            out += QStringLiteral("<a href=\"%1\" class=\"%2\">%3</a>")
                       .arg(url.toString(QUrl::FullyEncoded).toHtmlEscaped(),
                            known ? QStringLiteral("claim") : QStringLiteral("claim missing"),
                            labelled ? m.captured(2) : QStringLiteral("\u00a0◆"));
            last = m.capturedEnd();
            continue;
        }
        QUrl url;
        url.setScheme(QStringLiteral("midden-note"));
        url.setPath(target, QUrl::DecodedMode);
        const bool exists = !m_noteExists || name.isEmpty() || m_noteExists(name);
        out += QStringLiteral("<a href=\"%1\"%2>%3</a>")
                   .arg(url.toString(QUrl::FullyEncoded).toHtmlEscaped(),
                        exists ? QString() : QStringLiteral(" class=\"missing\""), m.captured(2));
        last = m.capturedEnd();
    }
    out += html.mid(last);
    return out;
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
        "a { text-decoration: none; }"
        "code { font-family: monospace; background-color: %2; }"
        "pre { font-family: monospace; background-color: %2; padding: 8px; }"
        ".error { color: #c0392b; }"
        "a.missing { color: %1; }"
        "a.claim { color: %3; font-weight: 600; }"
        ".note { color: %1; font-style: italic; }").arg(quiet, code, Claims::color(pal.color(QPalette::Link)).name()));
}

void PreviewPanel::changeEvent(QEvent *event)
{
    QTextBrowser::changeEvent(event);
    if (event->type() == QEvent::PaletteChange || event->type() == QEvent::FontChange) {
        applyStyle();
        rebuild();
    }
}

QVariant PreviewPanel::loadResource(int type, const QUrl &name)
{
    // Only ordinary files of a sensible size: a link to a device such as /dev/zero
    // would be read until the memory runs out.
    const QUrl url = name.isRelative() ? source().resolved(name) : name;
    const QFileInfo file(url.isLocalFile() ? url.toLocalFile() : url.toString());
    if (file.exists() && (!file.isFile() || file.size() > 100 * 1024 * 1024)) {
        // An empty picture, not nothing: Qt would then open the file by itself.
        QImage none(1, 1, QImage::Format_ARGB32_Premultiplied);
        none.fill(Qt::transparent);
        return none;
    }
    return QTextBrowser::loadResource(type, name);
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

    html = linkNotes(linkCitations(html));
    QScrollBar *bar = verticalScrollBar();
    const int value = bar->value();
    setHtml(html);
    bar->setValue(qMin(value, bar->maximum()));
    emit rendered();
}
