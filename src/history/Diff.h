// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <QList>
#include <QString>

// Comparing two versions of a text: paragraph by paragraph, and inside a changed
// paragraph word by word.
namespace Diff {

struct Piece {
    enum Kind { Same, Added, Removed };
    Kind kind;
    QString text;
};
// Word-level differences from a to b.
QList<Piece> words(const QString &a, const QString &b);

// A paragraph of the old text against one of the new. Ranges are offsets into each
// text; a paragraph only in the old text has newStart == newEnd at the place where
// it would go back, and the other way round.
struct Block {
    enum Kind { Same, Changed, Added, Removed };
    Kind kind;
    qsizetype oldStart, oldEnd, newStart, newEnd;
};
QList<Block> paragraphs(const QString &oldText, const QString &newText);

// What turns the new text's part of a block back into the old one.
struct Edit {
    qsizetype position = 0;
    qsizetype length = 0; // characters of the new text to remove
    QString text;          // to insert
};
Edit restore(const QString &oldText, const QString &newText, const Block &block);

} // namespace Diff
