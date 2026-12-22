// SPDX-License-Identifier: MPL-2.0
#pragma once

#include "project/ProjectData.h"

#include "interviews/Transcript.h"

// Where words quoted in a text come from: every place in the project's sources that has
// them, whatever the line breaks, hyphens at line ends and kinds of quotation marks.
namespace QuoteFinder {

struct Place {
    QString source;
    int start = 0; // offsets in the source's text file
    int end = 0;
    int page = 0;     // printed page
    int lastPage = 0; // where the words end
    qint64 time = -1; // interviews: ms in the recording
};

// The texts of all sources, read once for many quotations. Usable in any thread.
class Library
{
public:
    Library(const QList<ProjectData::Source> &sources, const QString &root);

    // Shorter than eight letters (four in Chinese and Japanese) is too little to tell.
    static bool isEnough(const QString &quote);
    bool hasText(const QString &source) const;
    // A quotation with an omission ("…", "[...]") or an editor's words in brackets is found
    // by its longest unbroken part; one that a page's header or footer cuts in two by its
    // beginning and end. Only in `source` when given.
    QList<Place> find(const QString &quote, int mostPerSource = 5, const QString &source = {}) const;

private:
    struct Text {
        ProjectData::Source source;
        QString text;
        QString letters; // the text's letters and digits in small letters
        QList<int> origin; // where each of them is in the text
        QList<Transcript::Segment> segments;
        QList<Transcript::Word> words;
    };
    Place place(const Text &t, qsizetype from, qsizetype to) const;

    QList<Text> m_texts;
};

QList<Place> find(const ProjectData *data, const QString &root, const QString &quote, int mostPerSource = 5);

} // namespace QuoteFinder
