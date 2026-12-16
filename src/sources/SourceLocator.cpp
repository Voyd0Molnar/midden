// SPDX-License-Identifier: MPL-2.0
#include "SourceLocator.h"

#include <QPdfDocument>
#include <QPdfSearchModel>
#include <QRegularExpression>

namespace SourceLocator {

int pdfPageFor(int printedPage, int pageShift, int pageCount)
{
    if (printedPage < 0 || pageCount <= 0)
        return -1;
    return qBound(0, printedPage - pageShift - 1, pageCount - 1);
}

QStringList searchPhrases(const QString &quote)
{
    QString q = quote.simplified();
    // Ellipses and editorial brackets in a quotation are not in the source.
    static const QRegularExpression cut(QStringLiteral("\\s*(?:\\[[^\\]]*\\]|\\(\\.\\.\\.\\)|…|\\.\\.\\.)\\s*"));
    const QStringList parts = q.split(cut, Qt::SkipEmptyParts);
    const QString longest = parts.isEmpty() ? q
        : *std::max_element(parts.begin(), parts.end(),
                            [](const QString &a, const QString &b) { return a.size() < b.size(); });
    const QStringList words = longest.split(u' ', Qt::SkipEmptyParts);
    QStringList out;
    auto add = [&](qsizetype from, qsizetype count) {
        if (from < 0 || from >= words.size())
            return;
        const QString phrase = words.mid(from, count).join(u' ');
        if (phrase.size() >= 4 && !out.contains(phrase))
            out << phrase;
    };
    add(0, 5);
    add(0, 3);
    add(qMax<qsizetype>(0, words.size() / 2 - 2), 4);
    add(qMax<qsizetype>(0, words.size() - 4), 4);
    add(0, 2);
    return out;
}

Hit locate(QPdfDocument *pdf, QPdfSearchModel *search, int printedPage, int pageShift, const QString &quote)
{
    Hit hit;
    const int count = pdf ? pdf->pageCount() : 0;
    if (count <= 0)
        return hit;
    const int target = pdfPageFor(printedPage, pageShift, count);
    hit.pdfPage = target;
    if (quote.trimmed().isEmpty() || !search)
        return hit;

    // Pages to try, nearest first; with no page number, the whole document.
    QList<int> order;
    if (target >= 0) {
        order << target;
        for (int d = 1; d <= 2; ++d)
            for (int p : {target + d, target - d})
                if (p >= 0 && p < count)
                    order << p;
    } else {
        for (int p = 0; p < count; ++p)
            order << p;
    }
    search->setDocument(pdf);
    for (const QString &phrase : searchPhrases(quote)) {
        search->setSearchString(phrase);
        for (int p : order) {
            const QList<QPdfLink> results = search->resultsOnPage(p);
            if (!results.isEmpty()) {
                hit.pdfPage = p;
                hit.quoteFound = true;
                hit.link = results.first();
                hit.searched = phrase;
                return hit;
            }
        }
    }
    if (hit.pdfPage < 0)
        hit.pdfPage = 0;
    return hit;
}

} // namespace SourceLocator
