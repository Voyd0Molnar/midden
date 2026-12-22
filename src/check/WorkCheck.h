// SPDX-License-Identifier: MPL-2.0
#pragma once

#include "project/ProjectData.h"

#include <QCoreApplication>
#include <QList>
#include <QSet>
#include <QString>

// Everything in the texts that a reader of the finished work would stumble over: quotations
// that say nothing of their source, wrong pages, links and citations that lead nowhere.
class WorkCheck
{
    Q_DECLARE_TR_FUNCTIONS(WorkCheck)
public:
    enum Kind {
        UnknownKey,   // a citation of something that is not in the bibliography
        WrongPage,    // the words are in the source, on another page
        NoPage,       // a quotation cited without a page
        NoCitation,   // a longer quotation with no source named
        MissingLink,  // a [[note]] or a conclusion that does not exist
        NotInSource,  // the words are not there: a slip, or the author's own translation
        KindCount
    };
    struct Problem {
        Kind kind = UnknownKey;
        QString file; // absolute
        int start = 0; // the place in the text
        int end = 0;
        QString passage; // the text there, to find it again after edits
        QString detail;  // what is wrong
        bool fixable = false; // MIDDEN can write the right citation itself
    };
    struct Text {
        QString file;
        QString text;
    };
    // All that is needed, taken from the project beforehand, so the check runs in the background.
    struct Input {
        QList<Text> texts;
        QList<ProjectData::Source> sources;
        QSet<QString> keys; // in the bibliography
        QSet<QString> claims;
        QString root;
        QString textDir;
        QString language;
    };

    static QList<Problem> run(const Input &input);
    static QString title(Kind kind);
    // The problem's place in a text edited since: the same words nearest to where they were; -1 if gone.
    static int locate(const Problem &problem, const QString &text);
};
