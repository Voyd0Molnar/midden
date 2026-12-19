// SPDX-License-Identifier: MPL-2.0
#include "Anchors.h"

#include <QList>
#include <QRegularExpression>

namespace Anchors {

namespace {
// Chinese and Japanese are written without spaces: a line break between two such
// characters joins them instead of becoming a space.
bool closeSet(QChar c)
{
    const char32_t u = c.unicode();
    return (u >= 0x2E80 && u <= 0x9FFF)    // radicals, CJK punctuation, kana, Han
           || (u >= 0xF900 && u <= 0xFAFF) // compatibility ideographs
           || (u >= 0xFE30 && u <= 0xFE4F) // vertical forms
           || (u >= 0xFF00 && u <= 0xFFEF) // full-width forms
           || c.isSurrogate();             // Han extensions beyond the BMP
}

// The text as the quote sees it, and for each of its characters the offset in the original.
struct Normalised {
    QString text;
    QList<int> origin;
};
Normalised normalise(const QString &text, int from, int to, bool transcript)
{
    static const QRegularExpression stamp(QStringLiteral(
        "^\\[(?:\\d{1,2}:)?\\d{1,2}:\\d{2}(?:[.,]\\d{1,3})?(?:[ \\t]+[^\\]\\n]{0,40}?)?[ \\t]*\\][ \\t]?"),
        QRegularExpression::MultilineOption);
    Normalised n;
    n.text.reserve(to - from);
    n.origin.reserve(to - from);
    bool space = true; // swallow leading spaces
    for (int i = from; i < to; ++i) {
        if (transcript && (i == 0 || text.at(i - 1) == u'\n') && text.at(i) == u'[') {
            const auto m = stamp.match(text, i, QRegularExpression::NormalMatch,
                                       QRegularExpression::AnchorAtOffsetMatchOption);
            if (m.hasMatch()) {
                i = int(m.capturedEnd()) - 1;
                if (!space) {
                    n.text += u' ';
                    n.origin << i;
                    space = true;
                }
                continue;
            }
        }
        const QChar c = text.at(i);
        if (c.isSpace() || c == u'\f') {
            if (!space) {
                n.text += u' ';
                n.origin << i;
                space = true;
            }
            continue;
        }
        if (space && n.text.size() >= 2 && n.text.endsWith(u' ') && closeSet(c) && closeSet(n.text.at(n.text.size() - 2))) {
            n.text.chop(1);
            n.origin.removeLast();
        }
        n.text += c;
        n.origin << i;
        space = false;
    }
    while (n.text.endsWith(u' ')) {
        n.text.chop(1);
        n.origin.removeLast();
    }
    return n;
}
} // namespace

QString quoteOf(const QString &text, int start, int end, bool transcript)
{
    start = qBound(0, start, int(text.size()));
    end = qBound(start, end, int(text.size()));
    // A selection that starts inside a stamp starts after it.
    return normalise(text, start, end, transcript).text;
}

QPair<int, int> locate(const QString &text, const QString &quote, int oldStart, bool transcript)
{
    return Finder(text, transcript).locate(quote, oldStart);
}

Finder::Finder(const QString &text, bool transcript)
    : m_text(text)
    , m_transcript(transcript)
{
}

QPair<int, int> Finder::locate(const QString &quote, int oldStart)
{
    const QString q = normalise(quote, 0, int(quote.size()), false).text;
    if (q.isEmpty())
        return {-1, -1};
    if (oldStart >= 0 && oldStart < m_text.size() && QStringView(m_text).mid(oldStart, q.size()) == q)
        return {oldStart, oldStart + int(q.size())};
    auto nearest = [oldStart](const QString &hay, const QString &needle, auto originOf) {
        int best = -1, bestDistance = INT_MAX;
        for (qsizetype at = hay.indexOf(needle); at >= 0; at = hay.indexOf(needle, at + 1)) {
            const int d = qAbs(originOf(int(at)) - oldStart);
            if (d < bestDistance) {
                best = int(at);
                bestDistance = d;
            }
        }
        return best;
    };
    // Usually the passage is unchanged, only moved.
    const int raw = nearest(m_text, q, [](int at) { return at; });
    if (raw >= 0)
        return {raw, raw + int(q.size())};
    // Otherwise across line breaks and stamps.
    if (!m_prepared) {
        Normalised n = normalise(m_text, 0, int(m_text.size()), m_transcript);
        m_norm = std::move(n.text);
        m_origin = std::move(n.origin);
        m_prepared = true;
    }
    const int best = nearest(m_norm, q, [this](int at) { return m_origin.at(at); });
    if (best < 0)
        return {-1, -1};
    return {m_origin.at(best), m_origin.at(best + q.size() - 1) + 1};
}

} // namespace Anchors
