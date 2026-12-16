// SPDX-License-Identifier: MPL-2.0
#include "MarkdownRenderer.h"

#include <QRegularExpression>

#include <md4c-html.h>

namespace {

QString unescapeHtml(QString s)
{
    s.replace(QLatin1String("&lt;"), QLatin1String("<"));
    s.replace(QLatin1String("&gt;"), QLatin1String(">"));
    s.replace(QLatin1String("&quot;"), QLatin1String("\""));
    s.replace(QLatin1String("&#39;"), QLatin1String("'"));
    s.replace(QLatin1String("&amp;"), QLatin1String("&"));
    return s;
}

void appendOutput(const MD_CHAR *text, MD_SIZE size, void *userdata)
{
    static_cast<QByteArray *>(userdata)->append(text, qsizetype(size));
}

} // namespace

namespace MarkdownRenderer {

QString mathPlaceholder(int index) { return QStringLiteral("\x01MATH:%1\x01").arg(index); }
QString blockPlaceholder(int index) { return QStringLiteral("\x01BLOCK:%1\x01").arg(index); }

RenderedText render(const QString &markdown)
{
    RenderedText out;
    const QByteArray input = markdown.toUtf8();
    QByteArray html;
    const unsigned flags = MD_DIALECT_GITHUB | MD_FLAG_LATEXMATHSPANS | MD_FLAG_WIKILINKS;
    md_html(input.constData(), MD_SIZE(input.size()), appendOutput, &html, flags, 0);
    QString s = QString::fromUtf8(html);

    // ```latex fenced blocks
    static const QRegularExpression blockRe(
        QStringLiteral("<pre><code class=\"language-(?:latex|tex)\">(.*?)</code></pre>"),
        QRegularExpression::DotMatchesEverythingOption);
    QString withBlocks;
    qsizetype last = 0;
    auto it = blockRe.globalMatch(s);
    while (it.hasNext()) {
        const auto m = it.next();
        withBlocks += s.mid(last, m.capturedStart() - last);
        out.latexBlocks << unescapeHtml(m.captured(1));
        withBlocks += QStringLiteral("<p align=\"center\">%1</p>").arg(blockPlaceholder(out.latexBlocks.size() - 1));
        last = m.capturedEnd();
    }
    withBlocks += s.mid(last);
    s = withBlocks;

    // A paragraph holding only display math is centred as a whole.
    static const QRegularExpression soloDisplay(
        QStringLiteral("<p>\\s*<x-equation type=\"display\">(.*?)</x-equation>\\s*</p>"),
        QRegularExpression::DotMatchesEverythingOption);
    static const QRegularExpression anyMath(
        QStringLiteral("<x-equation( type=\"display\")?>(.*?)</x-equation>"),
        QRegularExpression::DotMatchesEverythingOption);

    QString result;
    last = 0;
    it = soloDisplay.globalMatch(s);
    while (it.hasNext()) {
        const auto m = it.next();
        result += s.mid(last, m.capturedStart() - last);
        out.math.append({unescapeHtml(m.captured(1)).trimmed(), true});
        result += QStringLiteral("<p align=\"center\">%1</p>").arg(mathPlaceholder(out.math.size() - 1));
        last = m.capturedEnd();
    }
    result += s.mid(last);
    s = result;

    result.clear();
    last = 0;
    it = anyMath.globalMatch(s);
    while (it.hasNext()) {
        const auto m = it.next();
        result += s.mid(last, m.capturedStart() - last);
        const bool display = !m.captured(1).isEmpty();
        out.math.append({unescapeHtml(m.captured(2)).trimmed(), display});
        result += display ? QStringLiteral("<br/>%1<br/>").arg(mathPlaceholder(out.math.size() - 1))
                          : mathPlaceholder(out.math.size() - 1);
        last = m.capturedEnd();
    }
    result += s.mid(last);
    out.html = result;
    return out;
}

RenderedText renderPlain(const QString &text)
{
    RenderedText out;
    QString html;
    const QStringList paragraphs = text.split(QRegularExpression(QStringLiteral("\\n\\s*\\n")));
    for (const QString &p : paragraphs) {
        if (p.trimmed().isEmpty())
            continue;
        QString escaped = p.toHtmlEscaped();
        escaped.replace(u'\n', QLatin1String("<br/>"));
        html += QStringLiteral("<p>%1</p>\n").arg(escaped);
    }
    out.html = html;
    return out;
}

} // namespace MarkdownRenderer
