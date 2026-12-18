// SPDX-License-Identifier: MPL-2.0
#pragma once

#include "project/ProjectData.h"

#include <QCoreApplication>
#include <QJsonDocument>

// Comments and tracked changes from a reviewed DOCX (the work exported, then commented by a
// supervisor or an editor), and where each one falls in the chapters of the project.
namespace Remarks {

// Runs pandoc on the DOCX. On failure the list is empty and *error says why.
QList<ProjectData::Remark> readDocx(const QString &path, QString *error);
// The same from pandoc's JSON (public for tests).
QList<ProjectData::Remark> fromPandocJson(const QJsonDocument &doc);

struct Place {
    QString file;     // relative to the project, e.g. text/02-rozdzial.md
    int start = -1;   // the anchor's span in that file; for an insertion start == end
    int end = -1;
    bool found() const { return start >= 0; }
};
struct Chapter {
    QString file;
    QString text;
    bool note = false; // a note in a subfolder of text/: searched only when the chapters fail
};
// The best place for the remark; the words around it decide between repeated anchors.
Place locate(const ProjectData::Remark &remark, const QList<Chapter> &chapters);

// The chapters folded once, for placing many remarks.
class Index
{
public:
    explicit Index(const QList<Chapter> &chapters);
    Place locate(const ProjectData::Remark &remark) const;

private:
    struct Entry {
        Chapter chapter;
        QString folded; // letters and digits, lower case
        QList<int> pos; // their positions in chapter.text
    };
    Place locateIn(const ProjectData::Remark &remark, bool notes) const;
    QList<Entry> m_chapters;
};
// What applying an insertion or a deletion at `place` changes in the text (spaces kept
// tidy). position < 0: nothing to apply (a comment, or no place).
struct Edit {
    int position = -1;
    int length = 0;
    QString text;
};
Edit editFor(const QString &text, const ProjectData::Remark &remark, const Place &place);
} // namespace Remarks
