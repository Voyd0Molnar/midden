// SPDX-License-Identifier: MPL-2.0
#include "Diff.h"

#include <QRegularExpression>
#include <QSet>

#include <vector>

namespace {

// Longest common subsequence of two sequences: pairs of matching indexes.
template<typename Equal>
QList<QPair<qsizetype, qsizetype>> lcs(qsizetype n, qsizetype m, Equal equal)
{
    QList<QPair<qsizetype, qsizetype>> out;
    // Common start and end first: most versions differ in a few places.
    qsizetype head = 0;
    while (head < n && head < m && equal(head, head))
        ++head;
    qsizetype tail = 0;
    while (tail < n - head && tail < m - head && equal(n - 1 - tail, m - 1 - tail))
        ++tail;
    for (qsizetype i = 0; i < head; ++i)
        out.append({i, i});
    const qsizetype a = n - head - tail, b = m - head - tail;
    if (a > 0 && b > 0 && a * b <= 16'000'000) {
        std::vector<std::vector<int>> t(size_t(a + 1), std::vector<int>(size_t(b + 1), 0));
        for (qsizetype i = a - 1; i >= 0; --i)
            for (qsizetype j = b - 1; j >= 0; --j)
                t[i][j] = equal(head + i, head + j) ? t[i + 1][j + 1] + 1 : std::max(t[i + 1][j], t[i][j + 1]);
        qsizetype i = 0, j = 0;
        while (i < a && j < b) {
            if (equal(head + i, head + j)) {
                out.append({head + i, head + j});
                ++i;
                ++j;
            } else if (t[i + 1][j] >= t[i][j + 1]) {
                ++i;
            } else {
                ++j;
            }
        }
    }
    for (qsizetype k = tail; k > 0; --k)
        out.append({n - k, m - k});
    return out;
}

QStringList tokens(const QString &text)
{
    static const QRegularExpression re(QStringLiteral("\\w+|\\s+|[^\\w\\s]"),
                                       QRegularExpression::UseUnicodePropertiesOption);
    QStringList out;
    auto it = re.globalMatch(text);
    while (it.hasNext())
        out.append(it.next().captured());
    return out;
}

struct Para {
    qsizetype start, end;
};

QList<Para> split(const QString &text)
{
    QList<Para> out;
    static const QRegularExpression gap(QStringLiteral("\\n[ \\t]*\\n\\s*"));
    qsizetype pos = 0;
    auto add = [&](qsizetype s, qsizetype e) {
        while (s < e && text.at(s).isSpace())
            ++s;
        while (e > s && text.at(e - 1).isSpace())
            --e;
        if (e > s)
            out.append({s, e});
    };
    auto it = gap.globalMatch(text);
    while (it.hasNext()) {
        const auto m = it.next();
        add(pos, m.capturedStart());
        pos = m.capturedEnd();
    }
    add(pos, text.size());
    return out;
}

double similarity(const QString &a, const QString &b)
{
    auto set = [](const QString &s) {
        QSet<QString> out;
        for (const QString &t : tokens(s.toLower()))
            if (!t.at(0).isSpace())
                out.insert(t);
        return out;
    };
    const QSet<QString> x = set(a), y = set(b);
    if (x.isEmpty() && y.isEmpty())
        return 1;
    return double(QSet<QString>(x).intersect(y).size()) / double(QSet<QString>(x).unite(y).size());
}

} // namespace

QList<Diff::Piece> Diff::words(const QString &a, const QString &b)
{
    const QStringList x = tokens(a), y = tokens(b);
    const auto pairs = lcs(x.size(), y.size(), [&](qsizetype i, qsizetype j) { return x.at(i) == y.at(j); });
    QList<Piece> out;
    auto push = [&](Piece::Kind kind, const QString &text) {
        if (text.isEmpty())
            return;
        if (!out.isEmpty() && out.last().kind == kind)
            out.last().text += text;
        else
            out.append({kind, text});
    };
    qsizetype i = 0, j = 0;
    auto flush = [&](qsizetype toI, qsizetype toJ) {
        QString removed, added;
        for (; i < toI; ++i)
            removed += x.at(i);
        for (; j < toJ; ++j)
            added += y.at(j);
        push(Piece::Removed, removed);
        push(Piece::Added, added);
    };
    for (const auto &[pi, pj] : pairs) {
        flush(pi, pj);
        push(Piece::Same, x.at(pi));
        i = pi + 1;
        j = pj + 1;
    }
    flush(x.size(), y.size());

    // Changes separated only by spaces read as one: "przede wszystkim utratą" struck
    // out and "utratą czegoś więcej niż" added, not the words interleaved.
    QList<Piece> merged;
    for (qsizetype k = 0; k < out.size();) {
        if (out.at(k).kind == Piece::Same) {
            merged.append(out.at(k++));
            continue;
        }
        QString removed, added;
        qsizetype end = k;
        for (qsizetype t = k; t < out.size(); ++t) {
            const Piece &p = out.at(t);
            if (p.kind == Piece::Same && !p.text.trimmed().isEmpty())
                break;
            if (p.kind != Piece::Same)
                end = t + 1;
        }
        for (qsizetype t = k; t < end; ++t) {
            const Piece &p = out.at(t);
            if (p.kind != Piece::Added)
                removed += p.text;
            if (p.kind != Piece::Removed)
                added += p.text;
        }
        if (!removed.isEmpty())
            merged.append({Piece::Removed, removed});
        if (!added.isEmpty())
            merged.append({Piece::Added, added});
        k = end;
    }
    return merged;
}

QList<Diff::Block> Diff::paragraphs(const QString &oldText, const QString &newText)
{
    const QList<Para> a = split(oldText), b = split(newText);
    auto text = [](const QString &t, const Para &p) { return QStringView(t).mid(p.start, p.end - p.start); };
    const auto pairs = lcs(a.size(), b.size(), [&](qsizetype i, qsizetype j) {
        return text(oldText, a.at(i)) == text(newText, b.at(j));
    });
    QList<Block> out;
    qsizetype i = 0, j = 0;
    // Where a paragraph missing from the new text would go back: after the last
    // paragraph placed so far.
    auto insertionPoint = [&](qsizetype nextNew) { return nextNew > 0 ? b.at(nextNew - 1).end : 0; };
    auto gap = [&](qsizetype toI, qsizetype toJ) {
        // Pair the unmatched paragraphs in order when they are alike enough.
        while (i < toI || j < toJ) {
            if (i < toI && j < toJ) {
                // The best partner of a[i] among the remaining new ones, in order.
                qsizetype best = -1;
                double bestScore = 0.3;
                for (qsizetype k = j; k < toJ; ++k) {
                    const double s = similarity(text(oldText, a.at(i)).toString(), text(newText, b.at(k)).toString());
                    if (s >= bestScore) {
                        bestScore = s;
                        best = k;
                    }
                }
                if (best >= 0) {
                    for (; j < best; ++j)
                        out.append({Block::Added, a.at(i).start, a.at(i).start, b.at(j).start, b.at(j).end});
                    out.append({Block::Changed, a.at(i).start, a.at(i).end, b.at(j).start, b.at(j).end});
                    ++i;
                    ++j;
                    continue;
                }
                const qsizetype at = insertionPoint(j);
                out.append({Block::Removed, a.at(i).start, a.at(i).end, at, at});
                ++i;
            } else if (i < toI) {
                const qsizetype at = insertionPoint(j);
                out.append({Block::Removed, a.at(i).start, a.at(i).end, at, at});
                ++i;
            } else {
                const qsizetype at = i < a.size() ? a.at(i).start : oldText.size();
                out.append({Block::Added, at, at, b.at(j).start, b.at(j).end});
                ++j;
            }
        }
    };
    for (const auto &[pi, pj] : pairs) {
        gap(pi, pj);
        out.append({Block::Same, a.at(pi).start, a.at(pi).end, b.at(pj).start, b.at(pj).end});
        i = pi + 1;
        j = pj + 1;
    }
    gap(a.size(), b.size());
    return out;
}

Diff::Edit Diff::restore(const QString &oldText, const QString &newText, const Block &block)
{
    Edit e;
    const QString old = oldText.mid(block.oldStart, block.oldEnd - block.oldStart);
    switch (block.kind) {
    case Block::Same:
        e.position = block.newStart;
        break;
    case Block::Changed:
        e.position = block.newStart;
        e.length = block.newEnd - block.newStart;
        e.text = old;
        break;
    case Block::Removed:
        // Back in, separated by a blank line from its neighbour.
        e.position = block.newStart;
        if (block.newStart == 0)
            e.text = newText.trimmed().isEmpty() ? old : old + QStringLiteral("\n\n");
        else
            e.text = QStringLiteral("\n\n") + old;
        break;
    case Block::Added: {
        // Out, with the blank lines before it (or after it, at the start).
        qsizetype s = block.newStart, t = block.newEnd;
        if (s > 0) {
            while (s > 0 && newText.at(s - 1).isSpace())
                --s;
        } else {
            while (t < newText.size() && newText.at(t).isSpace())
                ++t;
        }
        e.position = s;
        e.length = t - s;
        break;
    }
    }
    return e;
}
