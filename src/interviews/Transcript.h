// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <QColor>
#include <QList>
#include <QString>
#include <QStringList>
#include <QSyntaxHighlighter>

// An interview transcript is a plain text file, one turn or sentence per line:
//
//   [00:12:34.5 Anna] Pracuję w szkole od dwudziestu lat.
//
// The stamp is where the line starts in the recording; the speaker label inside
// the brackets is optional (a line without one keeps the previous speaker), so
// nothing in the spoken text can be mistaken for it; lines without a
// stamp continue the previous segment. Word timings from the recogniser are
// kept beside the text (<key>.words.json), so the text can be corrected freely:
// times inside a corrected line are found by matching its words to the
// recogniser's.
namespace Transcript {

struct Word {
    qint64 t0 = 0; // ms
    qint64 t1 = 0;
    QString text;
};

struct Segment {
    qsizetype lineStart = 0; // the '[' of the stamp
    qsizetype textStart = 0; // after "[00:12:34.5 Speaker] "
    qsizetype end = 0;       // the start of the next segment, or the text's end
    qsizetype speakerStart = -1;
    qint64 time = 0;         // ms
    QString speaker;         // as written, or inherited from the previous segment
    bool speakerWritten = false;
};

QList<Segment> parse(const QString &text);

// "00:12:34.5"
QString formatStamp(qint64 ms);
// "12:34" or "1:02:03", for citations
QString formatShort(qint64 ms);
// "12:34", "1:02:03", "00:12:34.5" -> ms; -1 when it is not a time
qint64 parseTime(const QString &s);
QString line(qint64 ms, const QString &speaker, const QString &text);

// Nothing said yet: only stamps, or nothing at all.
bool isBlank(const QString &text);

// The segment containing a character offset, or the one playing at a time; -1 if none.
int segmentAt(const QList<Segment> &segments, qsizetype offset);
int segmentAtTime(const QList<Segment> &segments, qint64 ms);

// Where in the recording a character offset is.
qint64 timeAt(const QString &text, const QList<Segment> &segments, const QList<Word> &words, qsizetype offset,
              qint64 duration = 0);

struct Recognised {
    QString text;
    QList<Word> words;
    qint64 duration = 0;
    QString language; // as recognised, "pl"
};
// whisper.cpp's full JSON output (-ojf): segments with token timings.
bool fromWhisperJson(const QByteArray &json, Recognised *out, QString *error = nullptr);

// A speaker's colour: by their place in the interview's speaker list, so the
// researcher and the interviewee always differ; others by a stable hash.
QColor speakerColor(const QString &speaker, const QStringList &speakers);

QList<Word> loadWords(const QString &path);
bool saveWords(const QString &path, const QList<Word> &words);
QString wordsPath(const QString &transcriptPath);

} // namespace Transcript

// Quiet stamps and coloured speakers, for read-only transcript views.
class TranscriptHighlighter : public QSyntaxHighlighter
{
public:
    explicit TranscriptHighlighter(QTextDocument *doc);
    void setSpeakers(const QStringList &speakers);
    void setQuietColor(const QColor &c);
    // Formats one line; shared with the editor's highlighter.
    static void format(const QString &line, const QStringList &speakers, const QColor &quiet,
                       const std::function<void(int, int, const QTextCharFormat &)> &apply);

protected:
    void highlightBlock(const QString &text) override;

private:
    QStringList m_speakers;
    QColor m_quiet;
};
