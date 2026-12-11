// SPDX-License-Identifier: MPL-2.0
#include "Exporter.h"

#include "Tools.h"
#include "preview/LatexBlocks.h"
#include "project/Project.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QPdfDocument>
#include <QProcess>
#include <QRegularExpression>
#include <QTemporaryDir>

QList<Exporter::Block> Exporter::findLatexBlocks(const QString &markdown)
{
    static const QRegularExpression re(QStringLiteral("^```[ \\t]*(?:latex|tex)[ \\t]*\\n(.*?)\\n```[ \\t]*$"),
                                       QRegularExpression::MultilineOption
                                           | QRegularExpression::DotMatchesEverythingOption);
    QList<Block> out;
    auto it = re.globalMatch(markdown);
    while (it.hasNext()) {
        const auto m = it.next();
        out.append({m.capturedStart(), m.capturedEnd(), m.captured(1)});
    }
    return out;
}

QString Exporter::escapePlainText(const QString &text)
{
    static const QString special = QStringLiteral("\\`*_{}[]()<>#+-.!|~$^&=:\"'@");
    QString out;
    out.reserve(text.size() * 11 / 10);
    for (const QChar c : text) {
        if (special.contains(c))
            out += u'\\';
        out += c;
    }
    return out;
}

Exporter::Result Exporter::run(const QString &sourceFile, const QString &text, const QString &format,
                               const QString &outputDir, const QString &cacheDir)
{
    Result r;
    const QString pandoc = Tools::pandoc();
    if (pandoc.isEmpty()) {
        r.error = tr("pandoc is not installed. MIDDEN uses it to write DOCX and ODT files.");
        return r;
    }
    QTemporaryDir tmp;
    if (!tmp.isValid()) {
        r.error = tr("Cannot create a temporary folder");
        return r;
    }

    QString markdown;
    if (Project::isPlainText(sourceFile)) {
        markdown = escapePlainText(text);
    } else {
        markdown = text;
        const QList<Block> blocks = findLatexBlocks(text);
        for (qsizetype i = blocks.size() - 1; i >= 0; --i) {
            const Block &b = blocks.at(i);
            QString error;
            const QString pdfPath = LatexBlocks::compileBlocking(b.source, cacheDir, &error);
            if (pdfPath.isEmpty()) {
                r.warnings << tr("A LaTeX block could not be typeset and stays as code: %1").arg(error);
                continue;
            }
            QPdfDocument pdf;
            if (pdf.load(pdfPath) != QPdfDocument::Error::None || pdf.pageCount() < 1) {
                r.warnings << tr("A LaTeX block could not be read back and stays as code");
                continue;
            }
            const QSizeF pt = pdf.pagePointSize(0);
            const qreal dpi = 300;
            QImage img = pdf.render(0, (pt * dpi / 72.0).toSize());
            img.setDotsPerMeterX(qRound(dpi / 0.0254));
            img.setDotsPerMeterY(qRound(dpi / 0.0254));
            const QString png = tmp.filePath(QStringLiteral("block-%1.png").arg(i));
            if (!img.save(png)) {
                r.warnings << tr("A LaTeX block image could not be saved");
                continue;
            }
            markdown.replace(b.start, b.end - b.start, QStringLiteral("![](%1)").arg(QFileInfo(png).fileName()));
        }
    }

    const QString input = tmp.filePath(QStringLiteral("input.md"));
    QFile f(input);
    if (!f.open(QIODevice::WriteOnly)) {
        r.error = tr("Cannot write a temporary file");
        return r;
    }
    f.write(markdown.toUtf8());
    f.close();

    QDir().mkpath(outputDir);
    const QString output = QDir(outputDir).filePath(QFileInfo(sourceFile).completeBaseName() + u'.' + format);
    const QString resources = tmp.path() + QDir::listSeparator() + QFileInfo(sourceFile).absolutePath();
    QProcess p;
    p.setProcessChannelMode(QProcess::MergedChannels);
    p.start(pandoc, {input, QStringLiteral("--from=markdown"), QStringLiteral("--output=") + output,
                     QStringLiteral("--resource-path=") + resources});
    if (!p.waitForFinished(120000) || p.exitStatus() != QProcess::NormalExit || p.exitCode() != 0) {
        r.error = tr("pandoc failed: %1").arg(QString::fromUtf8(p.readAll()).trimmed());
        return r;
    }
    r.ok = true;
    r.output = output;
    return r;
}
