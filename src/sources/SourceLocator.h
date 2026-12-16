// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <QPdfLink>
#include <QString>
#include <QStringList>

class QPdfDocument;
class QPdfSearchModel;

// Finds where a citation points in a PDF: the printed page number is turned into
// a PDF page through the source's page shift, and the quoted words (when there
// are any) are searched on that page, then on its neighbours, since printed
// numbering is often off by one or two.
namespace SourceLocator {

struct Hit {
    int pdfPage = -1;        // 0-based, -1 when nothing could be resolved
    bool quoteFound = false; // the quoted words were found on pdfPage
    QPdfLink link;           // location of the words, when found
    QString searched;        // the phrase that matched
};

int pdfPageFor(int printedPage, int pageShift, int pageCount);
// Short phrases worth searching for: PDF text search does not cross line breaks well.
QStringList searchPhrases(const QString &quote);
// The phrase as the page itself stores it: some fonts report letters as other code
// points (see PdfImport::cleanText), and the PDF search sees only those. Empty when
// the phrase is not on the page.
QString pageForm(const QString &pageText, const QString &phrase);
Hit locate(QPdfDocument *pdf, QPdfSearchModel *search, int printedPage, int pageShift, const QString &quote);

} // namespace SourceLocator
