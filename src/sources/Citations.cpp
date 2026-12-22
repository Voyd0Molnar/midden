// SPDX-License-Identifier: MPL-2.0
#include "Citations.h"

#include <QRegularExpression>

namespace Citations {

namespace {
// A bracket holding at least one @key. Keys follow pandoc: letters, digits and _:.#$%&-+?<>~/
const QRegularExpression &bracketRe()
{
    static const QRegularExpression re(QStringLiteral("\\[([^\\[\\]]*?@[\\w][\\w:.#$%&+?<>~/-]*[^\\[\\]]*)\\]"),
                                       QRegularExpression::UseUnicodePropertiesOption);
    return re;
}
const QRegularExpression &itemRe()
{
    static const QRegularExpression re(QStringLiteral("^(.*?)-?@([\\w][\\w:.#$%&+?<>~/-]*?)[.:]?(?:,\\s*|\\s+|$)(.*)$"),
                                       QRegularExpression::UseUnicodePropertiesOption
                                           | QRegularExpression::DotMatchesEverythingOption);
    return re;
}
} // namespace

int pageFromLocator(const QString &locator)
{
    static const QRegularExpression time(QStringLiteral("^\\s*\\d{1,2}:\\d{2}"));
    if (time.match(locator).hasMatch())
        return -1; // a time stamp in an interview, not a page
    static const QRegularExpression page(QStringLiteral("(\\d+)"));
    const auto m = page.match(locator);
    return m.hasMatch() ? m.captured(1).toInt() : -1;
}

qint64 timeFromLocator(const QString &locator)
{
    static const QRegularExpression time(QStringLiteral("^\\s*(?:(\\d{1,2}):)?(\\d{1,2}):(\\d{2})(?:[.,](\\d))?"));
    const auto m = time.match(locator);
    if (!m.hasMatch())
        return -1;
    const qint64 h = m.captured(1).toLongLong(), min = m.captured(2).toLongLong(), s = m.captured(3).toLongLong();
    return ((h * 60 + min) * 60 + s) * 1000 + m.captured(4).toLongLong() * 100;
}

QList<Citation> parse(const QString &text)
{
    QList<Citation> out;
    auto it = bracketRe().globalMatch(text);
    while (it.hasNext()) {
        const auto m = it.next();
        // [text](url) is a link, not a citation; e-mail addresses are not keys.
        if (m.capturedEnd() < text.size() && text.at(m.capturedEnd()) == u'(')
            continue;
        Citation c;
        c.start = m.capturedStart();
        c.end = m.capturedEnd();
        for (const QString &part : m.captured(1).split(u';')) {
            const auto im = itemRe().match(part.trimmed());
            if (!im.hasMatch())
                continue;
            const QString prefix = im.captured(1).trimmed();
            if (!prefix.isEmpty() && prefix.back().isLetterOrNumber())
                continue; // name@example.org
            Item item;
            item.prefix = prefix;
            item.key = im.captured(2);
            item.locator = im.captured(3).trimmed();
            item.page = pageFromLocator(item.locator);
            item.time = timeFromLocator(item.locator);
            c.items << item;
        }
        if (!c.items.isEmpty())
            out << c;
    }
    return out;
}

bool citationAt(const QString &text, qsizetype pos, Citation *out)
{
    // Only the current paragraph needs scanning.
    qsizetype from = text.lastIndexOf(QLatin1String("\n\n"), qMax<qsizetype>(0, pos - 1));
    from = from < 0 ? 0 : from;
    qsizetype to = text.indexOf(QLatin1String("\n\n"), pos);
    to = to < 0 ? text.size() : to;
    const QString para = text.mid(from, to - from);
    for (Citation c : parse(para)) {
        c.start += from;
        c.end += from;
        if (pos >= c.start && pos < c.end) {
            if (out)
                *out = c;
            return true;
        }
    }
    return false;
}

QString quoteBefore(const QString &text, qsizetype pos, qsizetype *start)
{
    qsizetype p = pos;
    while (p > 0 && (text.at(p - 1).isSpace() || text.at(p - 1) == u',' || text.at(p - 1) == u'.'))
        --p;
    if (p <= 0)
        return {};
    static const QList<QPair<QChar, QList<QChar>>> pairs = {
        {QChar(0x201D), {QChar(0x201E), QChar(0x201C)}}, // „…” and “…”
        {QChar(0x00BB), {QChar(0x00AB)}},               // «…»
        {QChar(0x00AB), {QChar(0x00BB)}},               // »…«
        {QChar(0x201C), {QChar(0x201E)}},               // „…“ (German, Danish)
        {QChar(0x300D), {QChar(0x300C)}},               // 「…」
        {QChar(u'"'), {QChar(u'"')}},
    };
    const QChar close = text.at(p - 1);
    for (const auto &[closing, openings] : pairs) {
        if (close != closing)
            continue;
        const qsizetype limit = qMax<qsizetype>(0, p - 2000);
        for (qsizetype i = p - 2; i >= limit; --i) {
            if (openings.contains(text.at(i)) && start)
                *start = i;
            if (openings.contains(text.at(i)))
                return text.mid(i + 1, p - i - 2).simplified();
            if (text.at(i) == u'\n' && i > 0 && text.at(i - 1) == u'\n')
                break;
        }
    }
    return {};
}

QPair<QString, QString> quoteMarks(const QString &language)
{
    const QString l = language.left(2).toLower();
    if (l == QLatin1String("pl"))
        return {QStringLiteral("„"), QStringLiteral("”")};
    if (l == QLatin1String("ru"))
        return {QStringLiteral("«"), QStringLiteral("»")};
    if (l == QLatin1String("da"))
        return {QStringLiteral("»"), QStringLiteral("«")};
    if (l == QLatin1String("ja"))
        return {QStringLiteral("「"), QStringLiteral("」")};
    return {QStringLiteral("“"), QStringLiteral("”")};
}

QString pageLocator(const QString &lang, int page)
{
    const QString l = lang.left(2);
    if (l == QLatin1String("zh") || l == QLatin1String("ja"))
        return QString::number(page);
    if (l == QLatin1String("pl") || l == QLatin1String("da") || l == QLatin1String("de"))
        return QStringLiteral("s. %1").arg(page);
    if (l == QLatin1String("ru"))
        return QStringLiteral("с. %1").arg(page);
    return QStringLiteral("p. %1").arg(page);
}

QString gap(const QString &lang)
{
    const QString l = lang.left(2);
    return l == QLatin1String("zh") || l == QLatin1String("ja") ? QString() : QStringLiteral(" ");
}

} // namespace Citations
