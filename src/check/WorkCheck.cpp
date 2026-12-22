// SPDX-License-Identifier: MPL-2.0
#include "WorkCheck.h"

#include "claims/Claims.h"
#include "interviews/Transcript.h"
#include "map/LinkGraph.h"
#include "sources/Citations.h"
#include "sources/QuoteFinder.h"

#include <QHash>
#include <QRegularExpression>

#include <algorithm>

namespace {

struct Quote {
    int start = 0; // with its marks
    int end = 0;
    bool block = false;
};

// Code blocks and code in a line, as spaces, so places stay where they are.
QString withoutCode(const QString &text)
{
    static const QRegularExpression code(QStringLiteral("^(`{3,}|~{3,})[^\\n]*\\n.*?(?:^\\1[`~]*[ \\t]*$|\\z)|(`+)[^`\\n]+\\2"),
                                         QRegularExpression::MultilineOption | QRegularExpression::DotMatchesEverythingOption);
    QString out = text;
    auto it = code.globalMatch(text);
    while (it.hasNext()) {
        const auto m = it.next();
        for (qsizetype i = m.capturedStart(); i < m.capturedEnd(); ++i)
            if (out.at(i) != u'\n')
                out[i] = u' ';
    }
    return out;
}

QList<Quote> quotesIn(const QString &text)
{
    QList<Quote> out;
    static const QRegularExpression marks(
        QStringLiteral("„((?:(?!\\n\\s*\\n)[^„”“])+)[”“]|“((?:(?!\\n\\s*\\n)[^“”])+)”|«((?:(?!\\n\\s*\\n)[^«»])+)»"
                       "|»((?:(?!\\n\\s*\\n)[^«»])+)«|「([^」\\n]+)」|(?<![\\p{L}\\p{N}])\"((?:(?!\\n\\s*\\n)[^\"])+)\""));
    auto it = marks.globalMatch(text);
    while (it.hasNext()) {
        const auto m = it.next();
        out << Quote{int(m.capturedStart()), int(m.capturedEnd()), false};
    }
    static const QRegularExpression block(QStringLiteral("^ {0,3}>[^\\n]*(?:\\n {0,3}>[^\\n]*)*"), QRegularExpression::MultilineOption);
    auto b = block.globalMatch(text);
    while (b.hasNext()) {
        const auto m = b.next();
        const Quote q{int(m.capturedStart()), int(m.capturedEnd()), true};
        out.removeIf([&](const Quote &x) { return x.start >= q.start && x.end <= q.end; });
        out << q;
    }
    return out;
}

// Five words or more; a word in quotation marks is a term or irony, not a quotation.
bool isLong(const QString &quote)
{
    int words = 0, wide = 0;
    bool in = false;
    for (const QChar c : quote) {
        const auto script = c.script();
        wide += script == QChar::Script_Han || script == QChar::Script_Hiragana || script == QChar::Script_Katakana;
        const bool letter = c.isLetterOrNumber();
        words += letter && !in;
        in = letter;
    }
    return words >= 5 || wide >= 10;
}

// "Of the Liberty of Thought and Discussion": capitals on nearly every longer word.
bool isTitle(const QString &quote)
{
    static const QRegularExpression word(QStringLiteral("\\p{L}{4,}"));
    int all = 0, capital = 0;
    for (auto it = word.globalMatch(quote); it.hasNext();) {
        ++all;
        capital += it.next().captured().at(0).isUpper();
    }
    return all > 0 && capital * 4 >= all * 3;
}

// True when the sentence around the quotation names a source: [@key], or @key by itself.
bool isCited(const QString &text, const Quote &q)
{
    static const QRegularExpression key(QStringLiteral("(?<![\\p{L}\\p{N}.])@[\\p{L}\\p{N}_]"));
    if (q.block && key.match(text.mid(q.start, q.end - q.start)).hasMatch())
        return true;
    qsizetype to = text.indexOf(QLatin1String("\n\n"), q.end);
    to = to < 0 ? text.size() : to;
    if (q.block) { // the paragraph right after the block, when it is only the citation
        while (to < text.size() && text.at(to).isSpace())
            ++to;
        return to + 1 < text.size() && text.at(to) == u'[' && key.match(text.mid(to, 200)).hasMatch()
            && text.mid(q.end, to - q.end).trimmed().isEmpty();
    }
    QString after = text.mid(q.end, to - q.end);
    static const QRegularExpression stop(QStringLiteral("[.!?…。！？][”\"»)\\]]*\\s+(?!\\[)"));
    const auto s = stop.match(after);
    if (s.hasMatch())
        after.truncate(s.capturedStart());
    if (key.match(after).hasMatch())
        return true;
    const qsizetype from = qMax<qsizetype>(0, text.lastIndexOf(QLatin1String("\n\n"), q.start));
    QString before = text.mid(from, q.start - from);
    // The dot of "[@key, p. 3]" ends no sentence.
    static const QRegularExpression bracket(QStringLiteral("\\[[^\\]\\n]*\\]"));
    for (auto b = bracket.globalMatch(QString(before)); b.hasNext();) {
        const auto m = b.next();
        for (qsizetype i = m.capturedStart(); i < m.capturedEnd(); ++i)
            if (before.at(i) == u'.')
                before[i] = u',';
    }
    qsizetype cut = 0;
    auto it = stop.globalMatch(before);
    while (it.hasNext())
        cut = it.next().capturedEnd();
    return key.match(before.mid(cut)).hasMatch();
}

QString placeText(const QString &language, const QuoteFinder::Place &p)
{
    return p.time >= 0 ? Transcript::formatShort(p.time) : Citations::pageLocator(language, p.page);
}

// "s. 7-9" covers a quotation on 8; "s. 7 n.", "7ff" the pages after it.
bool covers(const Citations::Item &item, const QuoteFinder::Place &p)
{
    if (p.time >= 0) // the moment may be the beginning of a longer answer
        return item.time >= 0 && qAbs(item.time - p.time) <= 60000;
    if (item.page < 0)
        return false;
    static const QRegularExpression range(QStringLiteral("(\\d+)\\s*[-–—]\\s*(\\d+)"));
    static const QRegularExpression on(QStringLiteral("\\d\\s*(?:ff?|nn?|н|и сл|og frem)\\b"));
    int last = item.page;
    const auto m = range.match(item.locator);
    if (m.hasMatch())
        last = m.captured(2).toInt() >= item.page ? m.captured(2).toInt() : item.page + 10; // "112-5"
    else if (on.match(item.locator).hasMatch())
        last = item.page + 10;
    return p.page <= last && p.lastPage >= item.page;
}

} // namespace

QString WorkCheck::title(Kind kind)
{
    switch (kind) {
    case UnknownKey:
        return tr("Citations that are not in the bibliography");
    case WrongPage:
        return tr("Quotations on another page than cited");
    case NoPage:
        return tr("Quotations cited without a page");
    case NoCitation:
        return tr("Quotations without a source");
    case MissingLink:
        return tr("Links that lead nowhere");
    case NotInSource:
        return tr("Words not found in the cited source (changed, or translated by you)");
    case KindCount:
        break;
    }
    return {};
}

int WorkCheck::locate(const Problem &problem, const QString &text)
{
    if (problem.passage.isEmpty())
        return -1;
    if (QStringView(text).mid(problem.start, problem.passage.size()) == problem.passage)
        return problem.start;
    const qsizetype after = text.indexOf(problem.passage, qMin<qsizetype>(problem.start, text.size()));
    const qsizetype before = text.lastIndexOf(problem.passage, qMin<qsizetype>(problem.start, text.size()));
    if (after < 0 || before < 0)
        return int(qMax(after, before));
    return int(after - problem.start < problem.start - before ? after : before);
}

QList<WorkCheck::Problem> WorkCheck::run(const Input &input)
{
    QList<Problem> out;
    const QuoteFinder::Library library(input.sources, input.root);
    QHash<QString, bool> links; // does the target exist
    QSet<QString> known = input.keys;
    for (const ProjectData::Source &s : input.sources)
        known.insert(s.key);

    for (const Text &t : input.texts) {
        const QString text = withoutCode(t.text);
        const auto add = [&](Kind kind, qsizetype start, qsizetype end, const QString &detail, bool fixable = false) {
            out << Problem{kind, t.file, int(start), int(end), t.text.mid(start, end - start), detail, fixable};
        };

        const QList<Quote> quotes = quotesIn(text);
        for (const Citations::Citation &c : Citations::parse(text)) {
            bool allTexts = true, anyKnown = false;
            for (const Citations::Item &item : c.items) {
                if (!known.contains(item.key))
                    add(UnknownKey, c.start, c.end, QStringLiteral("@") + item.key);
                else
                    anyKnown = true;
                allTexts = allTexts && library.hasText(item.key);
            }
            if (!anyKnown)
                continue;

            // The quotation this citation belongs to.
            qsizetype start = -1, end = c.start;
            QString quote = Citations::quoteBefore(text, c.start, &start);
            for (const Quote &q : quotes)
                if (q.block && c.start > q.start && c.end <= q.end) {
                    if (!text.mid(c.end, q.end - c.end).trimmed().isEmpty())
                        quote.clear(); // in the middle of the block: whose words are whose?
                    else if (quote.isEmpty()) {
                        start = q.start;
                        quote = text.mid(q.start, c.start - q.start);
                    }
                }
            if (quote.isEmpty() || start < 0 || !QuoteFinder::Library::isEnough(quote))
                continue;
            while (end > start && (text.at(end - 1).isSpace() || text.at(end - 1) == u'>'))
                --end;
            const bool beside = !text.mid(end, c.start - end).contains(u'\n');

            QList<QuoteFinder::Place> places;
            bool right = false, page = false, hasText = false;
            for (const Citations::Item &item : c.items) {
                page = page || !item.locator.isEmpty();
                hasText = hasText || library.hasText(item.key);
                for (const auto &p : library.find(quote, 20, item.key)) {
                    places << p;
                    right = right || covers(item, p);
                }
            }
            if (right)
                continue;
            const bool fixable = c.items.size() == 1 && beside && !places.isEmpty();
            if (!page) {
                add(NoPage, start, c.end,
                    places.isEmpty() ? QStringLiteral("@") + c.items.first().key
                                     : tr("found: @%1, %2").arg(places.first().source, placeText(input.language, places.first())),
                    fixable);
            } else if (!places.isEmpty()) {
                add(WrongPage, start, c.end,
                    tr("cited %1, found %2").arg(c.items.first().locator, placeText(input.language, places.first())), fixable);
            } else if (hasText && allTexts) {
                const auto elsewhere = library.find(quote, 1);
                add(NotInSource, start, c.end,
                    elsewhere.isEmpty() ? QStringLiteral("@") + c.items.first().key
                                        : tr("not in @%1; found: @%2, %3").arg(c.items.first().key, elsewhere.first().source,
                                                                              placeText(input.language, elsewhere.first())));
            }
        }

        for (const Quote &q : quotes) {
            const QString words = text.mid(q.start, q.end - q.start);
            if (!isLong(words) || (!q.block && isTitle(words)) || isCited(text, q))
                continue;
            const auto places = library.find(words, 1);
            add(NoCitation, q.start, q.end,
                places.isEmpty() ? QString()
                                 : tr("found: @%1, %2").arg(places.first().source, placeText(input.language, places.first())),
                !places.isEmpty());
        }

        for (const Links::WikiLink &link : Links::wikiLinks(t.text)) {
            if (link.target.isEmpty())
                continue; // a heading of the same text
            auto it = links.constFind(link.target);
            if (it == links.cend()) {
                const QString claim = Claims::idFromTarget(link.target);
                it = links.insert(link.target, claim.isEmpty() ? !LinkGraph::resolve(input.textDir, link.target).isEmpty()
                                                               : input.claims.contains(claim));
            }
            if (!*it)
                add(MissingLink, link.start, link.end, link.target);
        }
    }
    std::stable_sort(out.begin(), out.end(), [](const Problem &a, const Problem &b) { return a.kind < b.kind; });
    return out;
}
