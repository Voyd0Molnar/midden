// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <QList>
#include <QPair>
#include <QString>

// Fragments remember their quote and where it was. When the text changes (a
// corrected transcript), the quote is found again: at the old place, or the
// nearest occurrence, ignoring line breaks, spacing and time stamps.
namespace Anchors {

// The quote for a selection: whitespace collapsed, transcript stamps removed.
QString quoteOf(const QString &text, int start, int end, bool transcript);
// Where the quote is now, or {-1, -1}.
QPair<int, int> locate(const QString &text, const QString &quote, int oldStart, bool transcript);

// For many quotes in one text: the text is prepared once.
class Finder
{
public:
    Finder(const QString &text, bool transcript);
    QPair<int, int> locate(const QString &quote, int oldStart);

private:
    const QString &m_text;
    bool m_transcript;
    bool m_prepared = false;
    QString m_norm;
    QList<int> m_origin;
};

} // namespace Anchors
