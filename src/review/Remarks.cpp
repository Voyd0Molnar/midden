// SPDX-License-Identifier: MPL-2.0
#include "review/Remarks.h"

#include "Tools.h"

#include <QFileInfo>
#include <QHash>
#include <QJsonArray>
#include <QJsonObject>
#include <QProcess>

namespace {

constexpr int kContext = 80; // characters of plain text kept on each side

struct Walker {
    QString text; // the document as plain text, without inserted words
    QList<ProjectData::Remark> remarks;
    QHash<QString, int> openComments;   // comment id → index in remarks
    QHash<QString, qsizetype> commentStart;
    QList<QPair<int, qsizetype>> needAfter; // remark index, position where its "after" starts

    static QString attrValue(const QJsonArray &attr, const QString &name)
    {
        for (const QJsonValue &kv : attr.at(2).toArray())
            if (kv.toArray().at(0).toString() == name)
                return kv.toArray().at(1).toString();
        return {};
    }

    static QString plain(const QJsonValue &v)
    {
        Walker w;
        w.walk(v, false);
        return w.text.simplified();
    }

    QString tail() const { return text.right(kContext).simplified(); }

    void walk(const QJsonValue &v, bool inNote)
    {
        if (v.isArray()) {
            for (const QJsonValue &x : v.toArray())
                walk(x, inNote);
            return;
        }
        if (!v.isObject())
            return;
        const QJsonObject o = v.toObject();
        const QString t = o.value(QStringLiteral("t")).toString();
        const QJsonValue c = o.value(QStringLiteral("c"));
        if (t == QLatin1String("Str")) {
            text += c.toString();
        } else if (t == QLatin1String("Space") || t == QLatin1String("SoftBreak")) {
            text += u' ';
        } else if (t == QLatin1String("LineBreak")) {
            text += u'\n';
        } else if (t == QLatin1String("Code") || t == QLatin1String("Math") || t == QLatin1String("RawInline")) {
            text += c.toArray().at(1).toString();
        } else if (t == QLatin1String("Quoted")) {
            text += u'"';
            walk(c.toArray().at(1), inNote);
            text += u'"';
        } else if (t == QLatin1String("Note")) {
            // Footnotes stand apart from the running text; their remarks still count.
            Walker inner;
            inner.walk(c, true);
            inner.finish();
            for (ProjectData::Remark r : inner.remarks)
                remarks << r;
        } else if (t == QLatin1String("Span")) {
            span(c.toArray(), inNote);
        } else if (t == QLatin1String("Para") || t == QLatin1String("Plain") || t == QLatin1String("Header")) {
            walk(c, inNote);
            text += QStringLiteral("\n\n");
        } else {
            walk(c, inNote);
        }
    }

    void span(const QJsonArray &c, bool inNote)
    {
        const QJsonArray attr = c.at(0).toArray();
        const QJsonArray classes = attr.at(1).toArray();
        const QString cls = classes.isEmpty() ? QString() : classes.at(0).toString();
        ProjectData::Remark r;
        r.author = attrValue(attr, QStringLiteral("author"));
        r.date = attrValue(attr, QStringLiteral("date")).left(10);
        if (cls == QLatin1String("comment-start")) {
            r.kind = QStringLiteral("comment");
            r.body = plain(c.at(1));
            const QString id = attrValue(attr, QStringLiteral("id"));
            r.before = tail();
            openComments.insert(id, int(remarks.size()));
            commentStart.insert(id, text.size());
            remarks << r;
        } else if (cls == QLatin1String("comment-end")) {
            const QString id = attrValue(attr, QStringLiteral("id"));
            const int at = openComments.value(id, -1);
            if (at >= 0) {
                remarks[at].anchor = text.mid(commentStart.value(id)).simplified();
                needAfter << qMakePair(at, text.size());
                openComments.remove(id);
            }
        } else if (cls == QLatin1String("insertion")) {
            r.kind = QStringLiteral("insertion");
            r.body = plain(c.at(1));
            r.before = tail();
            if (!r.body.isEmpty()) {
                needAfter << qMakePair(int(remarks.size()), text.size());
                remarks << r;
            }
        } else if (cls == QLatin1String("deletion")) {
            r.kind = QStringLiteral("deletion");
            r.before = tail();
            const qsizetype start = text.size();
            walk(c.at(1), inNote); // the deleted words are still in the chapter
            r.anchor = text.mid(start).simplified();
            if (!r.anchor.isEmpty()) {
                needAfter << qMakePair(int(remarks.size()), text.size());
                remarks << r;
            }
        } else {
            walk(c.at(1), inNote);
        }
    }

    void finish()
    {
        for (const auto &[index, pos] : needAfter)
            if (index < remarks.size())
                remarks[index].after = text.mid(pos, kContext).simplified();
        // A comment that never closed covers nothing; it stays as a comment on the place.
    }
};

// Letters and digits only, lower case, with a map back to the original positions: robust to
// Markdown marks, quotation marks, spaces and the way citations are printed.
struct Folded {
    QString text;
    QList<int> pos;
};

Folded fold(const QString &s)
{
    Folded f;
    f.text.reserve(s.size());
    f.pos.reserve(s.size());
    for (int i = 0; i < s.size(); ++i) {
        const QChar c = s.at(i);
        if (c.isLetterOrNumber()) {
            f.text += c.toLower();
            f.pos << i;
        }
    }
    return f;
}

// Widens [s, e) so that emphasis and code marks inside it are not left half open: "nie *zawsze"
// becomes "nie *zawsze*", and marks wrapped right around it come along.
void balanceMarks(const QString &text, int &s, int &e)
{
    for (const QChar mark : {u'*', u'_', u'`'}) {
        int inside = 0;
        for (int i = s; i < e; ++i)
            inside += text.at(i) == mark;
        while (inside % 2 && e < text.size() && text.at(e) == mark)
            ++e, ++inside;
        while (inside % 2 && s > 0 && text.at(s - 1) == mark)
            --s, ++inside;
    }
    while (s > 0 && e < text.size() && text.at(s - 1) == text.at(e)
           && (text.at(e) == u'*' || text.at(e) == u'_' || text.at(e) == u'`'))
        --s, ++e;
}

int commonSuffix(const QString &a, const QString &b)
{
    int n = 0;
    while (n < a.size() && n < b.size() && a.at(a.size() - 1 - n) == b.at(b.size() - 1 - n))
        ++n;
    return n;
}

int commonPrefix(const QString &a, const QString &b)
{
    int n = 0;
    while (n < a.size() && n < b.size() && a.at(n) == b.at(n))
        ++n;
    return n;
}

} // namespace

namespace Remarks {

QList<ProjectData::Remark> fromPandocJson(const QJsonDocument &doc)
{
    Walker w;
    w.walk(doc.object().value(QStringLiteral("blocks")), false);
    w.finish();
    return w.remarks;
}

QList<ProjectData::Remark> readDocx(const QString &path, QString *error)
{
    const QString pandoc = Tools::pandoc();
    if (pandoc.isEmpty()) {
        if (error)
            *error = QCoreApplication::translate("Remarks", "Reading remarks from a DOCX needs pandoc, which is not installed.");
        return {};
    }
    QProcess p;
    p.start(pandoc, {QStringLiteral("--track-changes=all"), QStringLiteral("--from=docx"), QStringLiteral("--to=json"), path});
    if (!p.waitForFinished(60000) || p.exitCode() != 0) {
        if (error)
            *error = QCoreApplication::translate("Remarks", "pandoc could not read %1: %2")
                         .arg(QFileInfo(path).fileName(), QString::fromUtf8(p.readAllStandardError()).trimmed());
        return {};
    }
    QJsonParseError pe;
    const QJsonDocument doc = QJsonDocument::fromJson(p.readAllStandardOutput(), &pe);
    if (pe.error != QJsonParseError::NoError) {
        if (error)
            *error = pe.errorString();
        return {};
    }
    return fromPandocJson(doc);
}

Place locate(const ProjectData::Remark &remark, const QList<Chapter> &chapters)
{
    const QString anchor = fold(remark.anchor).text;
    const QString before = fold(remark.before).text;
    const QString after = fold(remark.after).text;
    Place best;
    int bestScore = -1;
    for (const Chapter &ch : chapters) {
        const Folded f = fold(ch.text);
        auto consider = [&](int at, int len) { // a candidate span in folded text
            const int score = commonSuffix(f.text.left(at), before) + commonPrefix(f.text.mid(at + len), after);
            if (score <= bestScore)
                return;
            bestScore = score;
            best.file = ch.file;
            if (len > 0) {
                best.start = f.pos.at(at);
                best.end = f.pos.at(at + len - 1) + 1;
            } else {
                // Between two words: right after the last letter before.
                best.start = best.end = at > 0 ? f.pos.at(at - 1) + 1 : (f.pos.isEmpty() ? 0 : f.pos.at(0));
            }
        };
        if (!anchor.isEmpty()) {
            for (int at = int(f.text.indexOf(anchor)); at >= 0; at = int(f.text.indexOf(anchor, at + 1)))
                consider(at, int(anchor.size()));
            continue;
        }
        // An insertion, or a comment on no words: the place between the words around it.
        // Shorter pieces of the context when the longer ones changed (another remark applied).
        for (const int len : {40, 24, 12}) {
            const QString b = before.right(len), a = after.left(len);
            if (!b.isEmpty() && !a.isEmpty())
                for (int at = int(f.text.indexOf(b + a)); at >= 0; at = int(f.text.indexOf(b + a, at + 1)))
                    consider(at + int(b.size()), 0);
            if (bestScore >= 0)
                break;
        }
        if (bestScore < 0)
            for (const int len : {40, 24, 12}) {
                const QString b = before.right(len), a = after.left(len);
                if (!b.isEmpty())
                    for (int at = int(f.text.indexOf(b)); at >= 0; at = int(f.text.indexOf(b, at + 1)))
                        consider(at + int(b.size()), 0);
                if (!a.isEmpty())
                    for (int at = int(f.text.indexOf(a)); at >= 0; at = int(f.text.indexOf(a, at + 1)))
                        consider(at, 0);
                if (bestScore >= 0)
                    break;
            }
    }
    // Between words: after the punctuation that closed the words before (an insertion after
    // "znaczy." goes after the full stop), stepping over closing emphasis marks.
    if (best.found() && anchor.isEmpty()) {
        const QString text = [&] {
            for (const Chapter &ch : chapters)
                if (ch.file == best.file)
                    return ch.text;
            return QString();
        }();
        const QString raw = remark.before.trimmed();
        qsizetype from = raw.size();
        while (from > 0 && !raw.at(from - 1).isLetterOrNumber())
            --from;
        int k = best.start;
        for (qsizetype i = from; i < raw.size(); ++i) {
            if (raw.at(i).isSpace())
                continue;
            while (k < text.size() && (text.at(k) == u'*' || text.at(k) == u'_' || text.at(k) == u'`'))
                ++k;
            if (k < text.size() && text.at(k) == raw.at(i))
                ++k;
            else
                break;
        }
        best.start = best.end = k;
    }
    // Punctuation at the ends of the anchor (", wtrącenie,") is part of it: folding left it out.
    if (best.found() && best.end > best.start) {
        const QString text = [&] {
            for (const Chapter &ch : chapters)
                if (ch.file == best.file)
                    return ch.text;
            return QString();
        }();
        const QString raw = remark.anchor.trimmed();
        qsizetype lead = 0, trail = raw.size();
        while (lead < raw.size() && !raw.at(lead).isLetterOrNumber())
            ++lead;
        while (trail > lead && !raw.at(trail - 1).isLetterOrNumber())
            --trail;
        int s = best.start;
        for (qsizetype i = lead - 1; i >= 0; --i) {
            if (raw.at(i).isSpace())
                continue;
            int k = s - 1;
            while (k >= 0 && text.at(k) == u' ')
                --k;
            if (k < 0 || text.at(k) != raw.at(i))
                break;
            s = k;
        }
        int e = best.end;
        for (qsizetype i = trail; i < raw.size(); ++i) {
            if (raw.at(i).isSpace())
                continue;
            int k = e;
            while (k < text.size() && text.at(k) == u' ')
                ++k;
            if (k >= text.size() || text.at(k) != raw.at(i))
                break;
            e = k + 1;
        }
        balanceMarks(text, s, e);
        best.start = s;
        best.end = e;
    }
    // A short anchor with no matching context anywhere is too uncertain to point at.
    if (best.found() && !anchor.isEmpty() && anchor.size() < 4 && bestScore < 4)
        return {};
    return best;
}

Edit editFor(const QString &text, const ProjectData::Remark &remark, const Place &place)
{
    Edit edit;
    if (!place.found() || place.end > text.size())
        return edit;
    if (remark.kind == QLatin1String("deletion")) {
        int s = place.start, e = place.end;
        balanceMarks(text, s, e); // emphasis or code marks around the deleted words go with them
        // "a  b" would be left when a whole word goes: take one of the spaces with it.
        if (e < text.size() && text.at(e) == u' ' && (s == 0 || text.at(s - 1).isSpace()))
            ++e;
        else if (s > 0 && text.at(s - 1) == u' ' && (e >= text.size() || !text.at(e).isLetterOrNumber()))
            --s;
        edit.position = s;
        edit.length = e - s;
    } else if (remark.kind == QLatin1String("insertion")) {
        QString words = remark.body;
        const int at = place.start;
        static const QString closers = QStringLiteral(".!?;:,)]*_`”»");
        if (at > 0 && (text.at(at - 1).isLetterOrNumber() || closers.contains(text.at(at - 1))) && !words.isEmpty()
            && words.at(0).isLetterOrNumber())
            words.prepend(u' ');
        if (at < text.size() && text.at(at).isLetterOrNumber() && !words.isEmpty() && words.back().isLetterOrNumber())
            words.append(u' ');
        edit.position = at;
        edit.text = words;
    }
    return edit;
}

} // namespace Remarks
