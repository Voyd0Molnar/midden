// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <QCoreApplication>
#include <QString>
#include <QStringList>

// Texts that are not PDFs (ODT, DOCX, RTF, plain text) become sources by being
// printed to PDF with LibreOffice, so citations get the pages of a real printout.
class DocumentConvert
{
    Q_DECLARE_TR_FUNCTIONS(DocumentConvert)
public:
    struct Result {
        bool ok = false;
        QString pdf;
        QString error;
    };

    // Lower-case file name suffixes that can be printed to PDF ("odt", "docx", ...).
    static QStringList suffixes();
    static bool canConvert(const QString &path);
    // Blocking: run off the GUI thread. The PDF lands in `outDir` under the input's base name.
    static Result toPdf(const QString &input, const QString &outDir, int timeoutMs = 180000);
};
