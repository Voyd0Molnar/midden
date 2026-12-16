// SPDX-License-Identifier: MPL-2.0
#include "SourceLocator.h"
#include "PdfImport.h"

#include <QHash>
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
    // The whole quotation first, so all of it is marked when it fits on one line.
    if (words.size() > 5 && words.size() <= 24)
        add(0, words.size());
    add(0, 5);
    add(0, 3);
    add(qMax<qsizetype>(0, words.size() / 2 - 2), 4);
    add(qMax<qsizetype>(0, words.size() - 4), 4);
    add(0, 2);
    return out;
}

QString pageForm(const QString &pageText, const QString &phrase)
{
    // The cleaned page, with whitespace runs as one space, and for each of its
    // characters the raw character it came from.
    const bool otherTelugu = PdfImport::cleanText(pageText).contains(QRegularExpression(QStringLiteral("[\\x{0C00}-\\x{0C7F}]")));
    QString clean;
    QList<qsizetype> from;
    for (qsizetype i = 0; i < pageText.size(); ++i) {
        const QChar c = pageText.at(i);
        if (c.isSpace()) {
            if (!clean.isEmpty() && !clean.endsWith(u' ')) {
                clean += u' ';
                from << i;
            }
            continue;
        }
        const QString one = otherTelugu ? QString(c) : PdfImport::cleanText(QString(c));
        for (const QChar d : one) {
            clean += d;
            from << i;
        }
    }
    const QString wanted = phrase.simplified();
    const qsizetype at = clean.indexOf(wanted, 0, Qt::CaseInsensitive);
    if (at < 0 || wanted.isEmpty())
        return QString();
    const qsizetype start = from.at(at), end = from.at(at + wanted.size() - 1) + 1;
    return pageText.mid(start, end - start);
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
    QHash<int, QString> pageTexts;
    for (const QString &phrase : searchPhrases(quote)) {
        for (int p : order) {
            // Search for the page's own characters, which may differ from the cleaned text.
            if (!pageTexts.contains(p))
                pageTexts.insert(p, pdf->getAllText(p).text());
            QString form = pageForm(pageTexts.value(p), phrase);
            if (form.isEmpty())
                form = phrase;
            if (search->searchString() != form)
                search->setSearchString(form);
            const QList<QPdfLink> results = search->resultsOnPage(p);
            if (!results.isEmpty()) {
                hit.pdfPage = p;
                hit.quoteFound = true;
                hit.link = results.first();
                hit.searched = form;
                return hit;
            }
        }
    }
    if (hit.pdfPage < 0)
        hit.pdfPage = 0;
    return hit;
}

} // namespace SourceLocator
