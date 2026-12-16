// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <QColor>
#include <QHash>
#include <QList>
#include <QPair>
#include <QSet>
#include <QString>
#include <QStringList>

// References to conclusions in texts ([[w/slug]]) and the checks shown on the map.
namespace Claims {

// The colour of conclusions: the theme's link colour turned a third of the way round
// the wheel (past red and green), so a conclusion never looks like a citation or a warning.
QColor color(const QColor &linkColor);

// "w/praca-jako-sens" -> "praca-jako-sens"; empty for links to notes.
QString idFromTarget(const QString &linkTarget);
QString target(const QString &claimId); // "w/<id>"

struct Reference {
    qsizetype start = 0; // the whole [[...]]
    qsizetype end = 0;
    QString id;
    QString label; // after '|', may be empty
};
QList<Reference> references(const QString &text);
// The ids referenced between two offsets (a paragraph), in order, without repeats.
QStringList referencedIn(const QString &text, qsizetype from, qsizetype to);

// Which texts use which claims: claim id -> project-relative text files.
using Usage = QHash<QString, QStringList>;
Usage usage(const QString &textDir, const QHash<QString, QString> &overrides = {});

struct Relation {
    QString from;
    QString to;
    bool contradicts = false;
    bool backs = false; // "supports" or "premise": the source claim stands behind the target
};
struct Check {
    QSet<QString> unused; // not referenced in any text
    QSet<QString> bare;   // no fragment and nothing backing it
    QList<QPair<QString, QString>> undiscussed; // contradicting pairs no text uses together
};
Check check(const QStringList &claimIds, const QList<Relation> &relations, const QHash<QString, int> &evidenceCount,
            const Usage &usage);

// For export: [[w/id|label]] -> label; [[w/id]] -> nothing (the sentence is the author's).
// With footnotes, each reference becomes ^[<see> <citations>.] built from `evidence`
// (claim id -> pandoc citation items such as "@kant, s. 45" or "@W03 12:34").
QString forExport(const QString &markdown, bool footnotes, const QHash<QString, QStringList> &evidence,
                  const QString &see);

} // namespace Claims
