// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <QCoreApplication>
#include <QList>
#include <QString>
#include <QStringList>

#include <atomic>
#include <functional>

// Turns a PDF into a plain-text file, one form feed (\f) between pages, the way
// pdftotext does. Pages without a text layer go through Tesseract when it is
// installed.
class PdfImport
{
    Q_DECLARE_TR_FUNCTIONS(PdfImport)
public:
    struct Result {
        bool ok = false;
        QString error;
        int pages = 0;
        int ocrPages = 0;
        int emptyPages = 0; // no text layer and no OCR possible
        QStringList warnings;
    };
    struct Info {
        bool ok = false;
        int pages = 0;
        QString title;
        QString author;
        QString year;
        QString firstPageLabel;
    };

    static Info inspect(const QString &pdfPath);

    // Blocking: run off the GUI thread. `progress(done, total)` may be called from that thread.
    static Result extract(const QString &pdfPath, const QString &txtPath, const QString &ocrLanguages,
                          const std::function<void(int, int)> &progress = {},
                          const std::atomic_bool *cancel = nullptr);

    static QString tesseract();
    static QStringList installedOcrLanguages();
    // Tesseract language string for a text language, limited to what is installed
    // ("pol+eng"); `missing` names the language pack that would be needed.
    static QString ocrLanguagesFor(const QString &textLanguage, QString *missing = nullptr);

    // Text as a reader sees it, from what a PDF's fonts report: ligatures split ("ﬁ",
    // "ǳ"), old-style figures and small capitals from the private use area (U+F730..,
    // U+F761..) turned into ordinary ones, hyphenation marks (U+FFFE) dropped, and the
    // letters some fonts misreport (Junicode in Wolne Lektury books: "j" as U+0C17)
    // put right when nothing else on the page is in that script.
    static QString cleanText(const QString &text);

    // Page (1-based, in the PDF) that contains character `offset` of the text.
    static int pageForOffset(const QString &text, qsizetype offset);
    static QStringList pages(const QString &text);
};
