// SPDX-License-Identifier: MPL-2.0
#include "Transcript.h"

#include <QTextCharFormat>
#include <functional>

#include <QCoreApplication>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>
#include <QSaveFile>

#include <algorithm>

namespace Transcript {

namespace {
const QRegularExpression &stampRe()
{
    // [hh:mm:ss(.d)] or [mm:ss(.d)], with the speaker inside the brackets: [00:12:34.5 Anna]
    static const QRegularExpression re(QStringLiteral(
        "^\\[(?:(\\d{1,2}):)?(\\d{1,2}):(\\d{2})(?:[.,](\\d{1,3}))?(?:[ \\t]+([^\\]\\n]{0,40}?))?[ \\t]*\\][ \\t]?"),
        QRegularExpression::MultilineOption);
    return re;
}

qint64 toMs(const QString &h, const QString &m, const QString &s, const QString &frac)
{
    qint64 ms = ((h.toLongLong() * 60 + m.toLongLong()) * 60 + s.toLongLong()) * 1000;
    if (!frac.isEmpty())
        ms += QString(frac + QStringLiteral("00")).left(3).toLongLong();
    return ms;
}

QString norm(QString w)
{
    w = w.toLower();
    w.remove(QRegularExpression(QStringLiteral("[^\\w]")));
    return w;
}

struct Tok {
    qsizetype start;
    qsizetype end;
    QString norm;
};
QList<Tok> tokens(const QString &text, qsizetype from, qsizetype to)
{
    QList<Tok> out;
    static const QRegularExpression word(QStringLiteral("[\\w][\\w'’-]*"));
    auto it = word.globalMatch(text.mid(from, to - from));
    while (it.hasNext()) {
        const auto m = it.next();
        out << Tok{from + m.capturedStart(), from + m.capturedEnd(), norm(m.captured())};
    }
    return out;
}
} // namespace

QList<Segment> parse(const QString &text)
{
    QList<Segment> out;
    auto it = stampRe().globalMatch(text);
    QString speaker;
    while (it.hasNext()) {
        const auto m = it.next();
        Segment s;
        s.lineStart = m.capturedStart();
        s.textStart = m.capturedEnd();
        s.time = toMs(m.captured(1), m.captured(2), m.captured(3), m.captured(4));
        if (m.capturedLength(5) > 0) {
            speaker = m.captured(5).trimmed();
            s.speakerWritten = true;
            s.speakerStart = m.capturedStart(5);
        }
        s.speaker = speaker;
        if (!out.isEmpty())
            out.last().end = s.lineStart;
        out << s;
    }
    if (!out.isEmpty())
        out.last().end = text.size();
    // A segment's text stops before the newline that ends it.
    for (Segment &s : out)
        while (s.end > s.textStart && (text.at(s.end - 1) == u'\n' || text.at(s.end - 1) == u'\r'))
            --s.end;
    return out;
}

QString formatStamp(qint64 ms)
{
    ms = qMax<qint64>(0, ms);
    const qint64 t = ms / 100;
    return QStringLiteral("%1:%2:%3.%4")
        .arg(t / 36000, 2, 10, QLatin1Char('0'))
        .arg(t / 600 % 60, 2, 10, QLatin1Char('0'))
        .arg(t / 10 % 60, 2, 10, QLatin1Char('0'))
        .arg(t % 10);
}

QString formatShort(qint64 ms)
{
    const qint64 s = qMax<qint64>(0, ms) / 1000;
    if (s >= 3600)
        return QStringLiteral("%1:%2:%3").arg(s / 3600).arg(s / 60 % 60, 2, 10, QLatin1Char('0')).arg(s % 60, 2, 10, QLatin1Char('0'));
    return QStringLiteral("%1:%2").arg(s / 60).arg(s % 60, 2, 10, QLatin1Char('0'));
}

qint64 parseTime(const QString &str)
{
    static const QRegularExpression re(QStringLiteral("^\\s*\\[?(?:(\\d{1,2}):)?(\\d{1,2}):(\\d{2})(?:[.,](\\d{1,3}))?\\]?\\s*$"));
    const auto m = re.match(str);
    if (!m.hasMatch())
        return -1;
    return toMs(m.captured(1), m.captured(2), m.captured(3), m.captured(4));
}

QString line(qint64 ms, const QString &speaker, const QString &text)
{
    QString out = u'[' + formatStamp(ms);
    if (!speaker.isEmpty())
        out += u' ' + speaker;
    return out + QStringLiteral("] ") + text;
}

int segmentAt(const QList<Segment> &segments, qsizetype offset)
{
    auto it = std::upper_bound(segments.begin(), segments.end(), offset,
                               [](qsizetype o, const Segment &s) { return o < s.lineStart; });
    if (it == segments.begin())
        return -1;
    return int(std::distance(segments.begin(), it)) - 1;
}

int segmentAtTime(const QList<Segment> &segments, qint64 ms)
{
    // Stamps are usually in order; when someone wrote one out of order, the
    // last segment that started before `ms` in file order still wins.
    auto it = std::upper_bound(segments.begin(), segments.end(), ms,
                               [](qint64 t, const Segment &s) { return t < s.time; });
    if (it == segments.begin())
        return segments.isEmpty() ? -1 : 0;
    return int(std::distance(segments.begin(), it)) - 1;
}

qint64 timeAt(const QString &text, const QList<Segment> &segments, const QList<Word> &words, qsizetype offset,
              qint64 duration)
{
    const int si = segmentAt(segments, offset);
    if (si < 0)
        return 0;
    const Segment &seg = segments.at(si);
    if (offset <= seg.textStart)
        return seg.time;
    qint64 next = si + 1 < segments.size() ? segments.at(si + 1).time : (duration > seg.time ? duration : seg.time + 8000);
    if (next <= seg.time)
        next = seg.time + 4000;

    // The recogniser's words in this stretch of time.
    auto first = std::lower_bound(words.begin(), words.end(), seg.time - 400,
                                  [](const Word &w, qint64 t) { return w.t0 < t; });
    QList<const Word *> heard;
    for (auto it = first; it != words.end() && it->t0 < next - 50; ++it)
        heard << &*it;

    const QList<Tok> toks = tokens(text, seg.textStart, seg.end);
    int k = -1;
    for (int i = 0; i < toks.size(); ++i)
        if (offset >= toks.at(i).start && offset <= toks.at(i).end) {
            k = i;
            break;
        }
    if (k < 0) // between words: the next word
        for (int i = 0; i < toks.size() && k < 0; ++i)
            if (toks.at(i).start >= offset)
                k = i;
    auto linear = [&] {
        const qreal f = qreal(offset - seg.textStart) / qMax<qsizetype>(1, seg.end - seg.textStart);
        return seg.time + qint64(f * (next - seg.time));
    };
    if (k < 0 || heard.isEmpty() || toks.isEmpty())
        return linear();

    // Longest common subsequence of the corrected words and the heard ones.
    const int n = int(toks.size()), m = int(heard.size());
    QList<int> dp((n + 1) * (m + 1), 0);
    auto at = [&](int i, int j) -> int & { return dp[i * (m + 1) + j]; };
    QList<QString> heardNorm;
    for (const Word *w : heard)
        heardNorm << norm(w->text);
    for (int i = n - 1; i >= 0; --i)
        for (int j = m - 1; j >= 0; --j)
            at(i, j) = toks.at(i).norm == heardNorm.at(j) && !heardNorm.at(j).isEmpty() ? at(i + 1, j + 1) + 1
                                                                                       : qMax(at(i + 1, j), at(i, j + 1));
    QList<int> match(n, -1);
    for (int i = 0, j = 0; i < n && j < m;) {
        if (toks.at(i).norm == heardNorm.at(j) && !heardNorm.at(j).isEmpty()) {
            match[i++] = j++;
        } else if (at(i + 1, j) >= at(i, j + 1)) {
            ++i;
        } else {
            ++j;
        }
    }
    if (match.at(k) >= 0) // a word may start a moment before its line's stamp
        return qBound(seg.time, heard.at(match.at(k))->t0, next);
    // A corrected word: between the nearest matched neighbours.
    int a = k - 1, b = k + 1;
    while (a >= 0 && match.at(a) < 0)
        --a;
    while (b < n && match.at(b) < 0)
        ++b;
    const qint64 ta = a >= 0 ? heard.at(match.at(a))->t1 : seg.time;
    const qint64 tb = b < n ? heard.at(match.at(b))->t0 : next;
    const int ia = a >= 0 ? a : -1, ib = b < n ? b : n;
    return qBound(seg.time, ta + (tb - ta) * (k - ia) / qMax(1, ib - ia), next);
}

namespace {
// Some models give half a minute as one segment, with a question and its answer together.
// Such a segment is cut after sentences, at the times of the tokens that begin them.
QList<QPair<qint64, QString>> sentences(const QJsonObject &segment, qint64 from, qint64 to, const QString &whole)
{
    const QList<QPair<qint64, QString>> uncut = {{from, whole}};
    if (to - from < 8000)
        return uncut;
    static const QRegularExpression ended(QStringLiteral("[.?!…。？！][\"'”’»」』)]*$"));
    QList<QPair<qint64, QString>> out;
    QString all, current;
    qint64 start = from;
    for (const QJsonValue &v : segment.value(QLatin1String("tokens")).toArray()) {
        const QJsonObject t = v.toObject();
        const QString piece = t.value(QLatin1String("text")).toString();
        if (piece.startsWith(QLatin1String("[_")) || piece.startsWith(QLatin1String("<|")))
            continue;
        const qint64 at = t.value(QLatin1String("offsets")).toObject().value(QLatin1String("from")).toInteger();
        const QString word = piece.trimmed();
        // "np. w pracy" goes on; a new sentence begins with a capital, a digit, a dash or a quotation mark.
        const bool begins = !word.isEmpty() && !word.at(0).isLower()
                            && (piece.at(0).isSpace() || word.at(0).script() == QChar::Script_Han
                                || word.at(0).script() == QChar::Script_Hiragana || word.at(0).script() == QChar::Script_Katakana);
        if (begins && at - start >= 2000 && at < to && ended.match(current.trimmed()).hasMatch()) {
            out.append({start, current.trimmed()});
            current.clear();
            start = at;
        }
        current += piece;
        all += piece;
    }
    // A character broken between two tokens does not come back whole: then the segment stays as it is.
    if (all.trimmed() != whole)
        return uncut;
    if (!current.trimmed().isEmpty())
        out.append({start, current.trimmed()});
    return out;
}
} // namespace

bool isBlank(const QString &text)
{
    const QList<Segment> segments = parse(text);
    if (segments.isEmpty())
        return text.trimmed().isEmpty();
    for (const Segment &s : segments)
        if (!QStringView(text).mid(s.textStart, s.end - s.textStart).trimmed().isEmpty())
            return false;
    return QStringView(text).left(segments.first().lineStart).trimmed().isEmpty();
}

bool fromWhisperJson(const QByteArray &json, Recognised *out, QString *error)
{
    QJsonParseError pe;
    const QJsonDocument doc = QJsonDocument::fromJson(json, &pe);
    const QJsonArray segs = doc.object().value(QLatin1String("transcription")).toArray();
    if (doc.isNull() || !doc.object().contains(QLatin1String("transcription"))) {
        if (error)
            *error = QCoreApplication::translate("Transcript", "The recogniser's output could not be read: %1")
                         .arg(pe.errorString());
        return false;
    }
    out->language = doc.object().value(QLatin1String("result")).toObject().value(QLatin1String("language")).toString();
    QStringList lines;
    out->words.clear();
    out->duration = 0;
    for (const QJsonValue &v : segs) {
        const QJsonObject s = v.toObject();
        const qint64 from = s.value(QLatin1String("offsets")).toObject().value(QLatin1String("from")).toInteger();
        const qint64 to = s.value(QLatin1String("offsets")).toObject().value(QLatin1String("to")).toInteger();
        const QString text = s.value(QLatin1String("text")).toString().trimmed();
        out->duration = qMax(out->duration, to);
        if (text.isEmpty())
            continue;
        for (const auto &[time, sentence] : sentences(s, from, to, text))
            lines << line(time, QString(), sentence);
        // Tokens are pieces of words; a leading space starts a new word.
        Word current;
        bool open = false;
        for (const QJsonValue &tv : s.value(QLatin1String("tokens")).toArray()) {
            const QJsonObject t = tv.toObject();
            const QString piece = t.value(QLatin1String("text")).toString();
            if (piece.startsWith(QLatin1String("[_")) || piece.startsWith(QLatin1String("<|")))
                continue;
            const QJsonObject off = t.value(QLatin1String("offsets")).toObject();
            const qint64 t0 = off.value(QLatin1String("from")).toInteger();
            const qint64 t1 = off.value(QLatin1String("to")).toInteger();
            const bool startsWord = piece.startsWith(u' ') && !piece.trimmed().isEmpty() && norm(piece) != QString();
            if (startsWord || !open) {
                if (open && !current.text.trimmed().isEmpty())
                    out->words << current;
                current = Word{t0, t1, piece.trimmed()};
                open = true;
            } else {
                current.text += piece;
                current.t1 = t1;
            }
        }
        if (open && !current.text.trimmed().isEmpty())
            out->words << current;
    }
    out->text = lines.join(u'\n') + u'\n';
    std::stable_sort(out->words.begin(), out->words.end(), [](const Word &a, const Word &b) { return a.t0 < b.t0; });
    return true;
}

QColor speakerColor(const QString &speaker, const QStringList &speakers)
{
    static const QColor colors[] = {QColor(0x3b, 0x82, 0xc4), QColor(0xc0, 0x5a, 0x2b), QColor(0x2e, 0x9a, 0x6a),
                                    QColor(0x9b, 0x4d, 0xca), QColor(0xb8, 0x8a, 0x00), QColor(0xc2, 0x3b, 0x6e)};
    constexpr int n = int(std::size(colors));
    const qsizetype i = speakers.indexOf(speaker);
    if (i >= 0)
        return colors[i % n];
    uint h = 0;
    for (QChar c : speaker)
        h = h * 31 + c.unicode();
    return colors[h % n];
}

QString wordsPath(const QString &transcriptPath)
{
    QString p = transcriptPath;
    const qsizetype dot = p.lastIndexOf(u'.');
    if (dot > p.lastIndexOf(u'/'))
        p.truncate(dot);
    return p + QStringLiteral(".words.json");
}

QList<Word> loadWords(const QString &path)
{
    QList<Word> out;
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly))
        return out;
    for (const QJsonValue &v : QJsonDocument::fromJson(f.readAll()).array()) {
        const QJsonArray a = v.toArray();
        out << Word{a.at(0).toInteger(), a.at(1).toInteger(), a.at(2).toString()};
    }
    std::stable_sort(out.begin(), out.end(), [](const Word &a, const Word &b) { return a.t0 < b.t0; });
    return out;
}

bool saveWords(const QString &path, const QList<Word> &words)
{
    // One word per line keeps the file readable and diffable.
    QByteArray out = "[\n";
    for (int i = 0; i < words.size(); ++i) {
        const Word &w = words.at(i);
        out += QJsonDocument(QJsonArray{w.t0, w.t1, w.text}).toJson(QJsonDocument::Compact);
        out += i + 1 < words.size() ? ",\n" : "\n";
    }
    out += "]\n";
    QSaveFile f(path);
    if (!f.open(QIODevice::WriteOnly))
        return false;
    f.write(out);
    return f.commit();
}

} // namespace Transcript

TranscriptHighlighter::TranscriptHighlighter(QTextDocument *doc)
    : QSyntaxHighlighter(doc)
{
}

void TranscriptHighlighter::setSpeakers(const QStringList &speakers)
{
    if (speakers == m_speakers)
        return;
    m_speakers = speakers;
    rehighlight();
}

void TranscriptHighlighter::setQuietColor(const QColor &c)
{
    m_quiet = c;
    rehighlight();
}

void TranscriptHighlighter::format(const QString &line, const QStringList &speakers, const QColor &quiet,
                                   const std::function<void(int, int, const QTextCharFormat &)> &apply)
{
    static const QRegularExpression stamp(QStringLiteral(
        "^\\[(?:\\d{1,2}:)?\\d{1,2}:\\d{2}(?:[.,]\\d{1,3})?(?:[ \\t]+([^\\]\\n]{0,40}?))?[ \\t]*\\]"));
    const auto m = stamp.match(line);
    if (!m.hasMatch())
        return;
    QTextCharFormat f;
    f.setForeground(quiet);
    apply(0, int(m.capturedLength()), f);
    if (m.capturedLength(1) > 0) {
        QTextCharFormat s;
        s.setForeground(Transcript::speakerColor(m.captured(1).trimmed(), speakers));
        s.setFontWeight(QFont::DemiBold);
        apply(int(m.capturedStart(1)), int(m.capturedLength(1)), s);
    }
}

void TranscriptHighlighter::highlightBlock(const QString &text)
{
    format(text, m_speakers, m_quiet, [this](int a, int n, const QTextCharFormat &f) { setFormat(a, n, f); });
}
