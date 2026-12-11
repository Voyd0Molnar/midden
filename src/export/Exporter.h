// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <QCoreApplication>
#include <QList>
#include <QString>

// Exports a text to DOCX or ODT through pandoc. Math stays editable (native
// equations); ```latex blocks become images.
class Exporter
{
    Q_DECLARE_TR_FUNCTIONS(Exporter)
public:
    struct Result {
        bool ok = false;
        QString output;
        QString error;
        QStringList warnings;
    };
    struct Block {
        qsizetype start = 0;
        qsizetype end = 0;
        QString source;
    };

    static QList<Block> findLatexBlocks(const QString &markdown);
    static QString escapePlainText(const QString &text);

    // Blocking; run it off the GUI thread.
    static Result run(const QString &sourceFile, const QString &text, const QString &format,
                      const QString &outputDir, const QString &cacheDir);
};
