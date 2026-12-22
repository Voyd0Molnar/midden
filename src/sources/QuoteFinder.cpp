// SPDX-License-Identifier: MPL-2.0
#include "QuoteFinder.h"

#include "sources/PdfImport.h"

#include <QFile>
#include <QRegularExpression>

namespace QuoteFinder {
namespace {

QString longestPart(const QString &quote)
{
    static const QRegularExpression cut(QStringLiteral("\\[[^\\]]*\\]|\\(\\.\\.\\.\\)|\\(…\\)|…|\\.\\.\\."));
    QString longest;
    for (const QString &part : quote.split(cut, Qt::SkipEmptyParts))
        if (part.size() > longest.size())
            longest = part;
    return longest;
}

// Only letters and digits count: spaces, line breaks, hyphens, dashes and quotation marks
// differ between a printed page and a quotation of it. Ligatures (ﬁ) are taken apart.
QString lettersOf(const QString &text, QList<int> *origin)
{
    QString out;
    out.reserve(text.size());
    if (origin)
        origin->reserve(text.size());
    for (int i = 0; i < text.size(); ++i) {
        const QChar c = text.at(i);
        if (!c.isLetterOrNumber() && !c.isSurrogate() && !c.isMark())
            continue;
        const QString full = c.unicode() >= 0xfb00 && c.unicode() <= 0xfb06 ? c.decomposition() : QString(c.toLower());
        for (const QChar l : full) {
            out += l;
            if (origin)
                origin->append(i);
        }
    }
    return out;
}

bool enough(const QString &letters)
{
    if (letters.size() >= 8)
        return true;
    if (letters.size() < 4)
        return false;
    for (const QChar c : letters)
        if (c.script() != QChar::Script_Han && c.script() != QChar::Script_Hiragana && c.script() != QChar::Script_Katakana)
            return false;
    return true;
}

} // namespace

Library::Library(const QList<ProjectData::Source> &sources, const QString &root)
{
    for (const ProjectData::Source &s : sources) {
        const QString path = root + u'/' + s.textFile;
        QFile f(path);
        if (s.textFile.isEmpty() || !f.open(QIODevice::ReadOnly))
            continue;
        Text t;
        t.source = s;
        t.text = QString::fromUtf8(f.readAll());
        t.letters = lettersOf(t.text, &t.origin);
        if (t.letters.isEmpty())
            continue;
        if (s.isInterview()) {
            t.segments = Transcript::parse(t.text);
            t.words = Transcript::loadWords(Transcript::wordsPath(path));
        }
        m_texts << t;
    }
}

bool Library::isEnough(const QString &quote)
{
    return enough(lettersOf(longestPart(quote), nullptr));
}

bool Library::hasText(const QString &source) const
{
    for (const Text &t : m_texts)
        if (t.source.key == source)
            return true;
    return false;
}

Place Library::place(const Text &t, qsizetype from, qsizetype to) const
{
    Place p;
    p.source = t.source.key;
    p.start = t.origin.at(from);
    p.end = t.origin.at(to - 1) + 1;
    if (t.source.isInterview()) {
        p.time = Transcript::timeAt(t.text, t.segments, t.words, p.start, t.source.duration);
    } else {
        p.page = PdfImport::pageForOffset(t.text, p.start) + t.source.pageShift;
        p.lastPage = p.page + int(QStringView(t.text).mid(p.start, p.end - p.start).count(u'\f'));
    }
    return p;
}

QList<Place> Library::find(const QString &quote, int mostPerSource, const QString &source) const
{
    QList<Place> out;
    const QString whole = lettersOf(quote, nullptr), part = lettersOf(longestPart(quote), nullptr);
    if (!enough(part))
        return out;
    for (const Text &t : m_texts) {
        if (!source.isEmpty() && t.source.key != source)
            continue;
        int found = 0;
        for (const QString &words : part == whole ? QStringList{whole} : QStringList{whole, part}) {
            for (qsizetype at = t.letters.indexOf(words); at >= 0 && found < mostPerSource;
                 at = t.letters.indexOf(words, at + words.size())) {
                out << place(t, at, at + words.size());
                ++found;
            }
            if (found)
                break;
        }
        // Over a page break the page's number or running head stands between the words.
        constexpr int end = 16;
        if (found || part.size() < 3 * end)
            continue;
        const QString first = part.left(end), last = part.right(end);
        for (qsizetype at = t.letters.indexOf(first); at >= 0; at = t.letters.indexOf(first, at + end)) {
            const qsizetype close = t.letters.indexOf(last, at + end);
            if (close < 0)
                break;
            const qsizetype length = close + end - at;
            // Room for a header and a footer, no more: otherwise words were changed or left out.
            if (length >= part.size() && length <= part.size() + 200) {
                const Place p = place(t, at, close + end);
                if (p.lastPage > p.page || p.time >= 0) {
                    out << p;
                    break;
                }
            }
        }
    }
    return out;
}

QList<Place> find(const ProjectData *data, const QString &root, const QString &quote, int mostPerSource)
{
    return data ? Library(data->sources(), root).find(quote, mostPerSource) : QList<Place>();
}

} // namespace QuoteFinder
