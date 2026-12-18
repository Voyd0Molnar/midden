// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <QHash>
#include <QPair>

#include <QCoreApplication>
#include <QList>
#include <QString>

// Exports a text to DOCX or ODT through pandoc. Math stays editable (native
// equations); ```latex blocks become images.
class Exporter
{
    Q_DECLARE_TR_FUNCTIONS(Exporter)
public:
    struct Result {
        bool ok = false;
        QString output;
        QString error;
        QStringList warnings;
    };
    struct Options {
        QStringList bibliographies; // .bib files; citations are formatted when one exists
        QString csl;          // citation style; pandoc's default (Chicago author-date) otherwise
        QString language;     // text language, "pl", "en", ...
        QHash<QString, QString> interviews; // interview key -> name shown in citations
        QList<QPair<QString, QString>> pseudonyms; // real name -> pseudonym, applied to the whole text
        // Conclusions: [[w/id]] markers vanish; with claimNotes each becomes a footnote
        // "<claimSee> <citations of its evidence>".
        bool claimNotes = false;
        QString claimSee;
        QHash<QString, QStringList> claimEvidence;
        // [[note]] links without their own text show the note's title (LinkGraph::noteTitles).
        QHash<QString, QString> noteTitles;
    };
    struct Block {
        qsizetype start = 0;
        qsizetype end = 0;
        QString source;
    };

    struct Chapter {
        QString file; // its path: .txt files are plain text
        QString text;
    };

    static QList<Block> findLatexBlocks(const QString &markdown);
    // Chapters in order as one Markdown text for run(): plain-text chapters escaped,
    // footnote labels kept apart per chapter ([^1] in two chapters are two notes),
    // and in DOCX each chapter after the first on a new page.
    static QString joinChapters(const QList<Chapter> &chapters, const QString &format);
    static QString escapePlainText(const QString &text);

    // Blocking; run it off the GUI thread.
    static Result run(const QString &sourceFile, const QString &text, const QString &format,
                      const QString &outputDir, const QString &cacheDir, const Options &options);
    static Result run(const QString &sourceFile, const QString &text, const QString &format,
                      const QString &outputDir, const QString &cacheDir);
    static QString bcp47(const QString &language);
    // [@W03 12:34] -> (Anna, 12:34); citations of books stay for citeproc.
    static QString resolveInterviewCitations(const QString &markdown, const QHash<QString, QString> &interviews);
    static QString applyPseudonyms(const QString &text, const QList<QPair<QString, QString>> &pseudonyms);
    // "Real Name = Pseudonym" lines; '#' starts a comment.
    static QList<QPair<QString, QString>> readPseudonyms(const QString &path);
    static QStringList pandocArguments(const QString &input, const QString &output, const QString &resources,
                                       bool markdown, const Options &options, bool hasCitations);
};
