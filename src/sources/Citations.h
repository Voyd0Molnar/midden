// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <QList>
#include <QString>

// Pandoc citation syntax: [@key, s. 45], [zob. @a, s. 3; @b, pp. 7-9], [@W03 12:34].
namespace Citations {

struct Item {
    QString key;
    QString locator; // the text after the key: "s. 45", "pp. 7-9", "12:34"
    int page = -1;   // first page number in the locator, -1 if none
    qint64 time = -1; // a time stamp in an interview ("12:34", "1:02:03"), in ms
    QString prefix;
};

struct Citation {
    qsizetype start = 0; // offsets of the whole [...] in the text
    qsizetype end = 0;
    QList<Item> items;
};

QList<Citation> parse(const QString &text);
// The citation that contains position `pos`, if any.
bool citationAt(const QString &text, qsizetype pos, Citation *out);
// First page number in a locator ("s. 45", "pp. 12–14", "45f") or -1.
int pageFromLocator(const QString &locator);
// A time stamp at the start of a locator ("12:34", "1:02:03.5") in ms, or -1.
qint64 timeFromLocator(const QString &locator);
// A quotation that ends right before `pos` („…”, “…”, «…», »…«, "…", 「…」), or empty.
QString quoteBefore(const QString &text, qsizetype pos);
// Opening and closing quotation marks for a text language ("pl", "en", ...).
QPair<QString, QString> quoteMarks(const QString &language);

} // namespace Citations
