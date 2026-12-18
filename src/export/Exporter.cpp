// SPDX-License-Identifier: MPL-2.0
#include "Exporter.h"

#include "Tools.h"
#include "claims/Claims.h"
#include "map/LinkGraph.h"
#include "sources/Citations.h"
#include "preview/LatexBlocks.h"
#include "project/Project.h"

#include <QDir>
#include <QHash>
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

QString Exporter::resolveInterviewCitations(const QString &markdown, const QHash<QString, QString> &interviews)
{
    if (interviews.isEmpty() || !markdown.contains(u'@'))
        return markdown;
    QString out = markdown;
    const QList<Citations::Citation> all = Citations::parse(markdown);
    for (qsizetype n = all.size() - 1; n >= 0; --n) {
        const Citations::Citation &c = all.at(n);
        QStringList spoken, written;
        for (const Citations::Item &item : c.items) {
            if (interviews.contains(item.key)) {
                const QString name = interviews.value(item.key).isEmpty() ? item.key : interviews.value(item.key);
                QString part = item.locator.isEmpty() ? name : name + QStringLiteral(", ") + item.locator.trimmed();
                if (!item.prefix.isEmpty())
                    part = item.prefix + u' ' + part;
                spoken << part;
            } else {
                QString part = u'@' + item.key;
                if (!item.locator.isEmpty())
                    part += QStringLiteral(", ") + item.locator.trimmed();
                if (!item.prefix.isEmpty())
                    part = item.prefix + u' ' + part;
                written << part;
            }
        }
        if (spoken.isEmpty())
            continue;
        QString replacement;
        if (!written.isEmpty())
            replacement = u'[' + written.join(QStringLiteral("; ")) + QStringLiteral("] ");
        replacement += u'(' + spoken.join(QStringLiteral("; ")) + u')';
        out.replace(c.start, c.end - c.start, replacement);
    }
    return out;
}

QString Exporter::applyPseudonyms(const QString &text, const QList<QPair<QString, QString>> &pseudonyms)
{
    QString out = text;
    // Longer names first, so "Jan Kowalski" goes before "Jan".
    QList<QPair<QString, QString>> sorted = pseudonyms;
    std::stable_sort(sorted.begin(), sorted.end(), [](const auto &a, const auto &b) { return a.first.size() > b.first.size(); });
    for (const auto &[real, pseudonym] : sorted) {
        if (real.trimmed().isEmpty())
            continue;
        const QRegularExpression re(QStringLiteral("(?<![\\w@])") + QRegularExpression::escape(real.trimmed())
                                    + QStringLiteral("(?!\\w)"));
        out.replace(re, pseudonym.trimmed());
    }
    return out;
}

QList<QPair<QString, QString>> Exporter::readPseudonyms(const QString &path)
{
    QList<QPair<QString, QString>> out;
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly))
        return out;
    for (QString line : QString::fromUtf8(f.readAll()).split(u'\n')) {
        line = line.section(u'#', 0, 0).trimmed();
        const qsizetype eq = line.indexOf(u'=');
        if (eq <= 0)
            continue;
        out.append({line.left(eq).trimmed(), line.mid(eq + 1).trimmed()});
    }
    return out;
}

QString Exporter::bcp47(const QString &language)
{
    static const QHash<QString, QString> tags = {
        {QStringLiteral("pl"), QStringLiteral("pl-PL")}, {QStringLiteral("en"), QStringLiteral("en-US")},
        {QStringLiteral("ru"), QStringLiteral("ru-RU")}, {QStringLiteral("da"), QStringLiteral("da-DK")},
        {QStringLiteral("zh_CN"), QStringLiteral("zh-CN")}, {QStringLiteral("ja"), QStringLiteral("ja-JP")},
    };
    if (tags.contains(language))
        return tags.value(language);
    return QString(language).replace(u'_', u'-');
}

QStringList Exporter::pandocArguments(const QString &input, const QString &output, const QString &resources,
                                      bool markdown, const Options &options, bool hasCitations)
{
    QStringList args = {input, QStringLiteral("--from=markdown"), QStringLiteral("--output=") + output,
                        QStringLiteral("--resource-path=") + resources};
    if (!options.language.isEmpty())
        args << QStringLiteral("--metadata=lang:") + bcp47(options.language);
    QStringList bibliographies;
    for (const QString &b : options.bibliographies)
        if (!b.isEmpty() && QFileInfo::exists(b))
            bibliographies << b;
    if (markdown && hasCitations && !bibliographies.isEmpty()) {
        args << QStringLiteral("--citeproc");
        // pandoc lets a later file win; MIDDEN's own bibliography.bib comes first and should win.
        for (auto it = bibliographies.crbegin(); it != bibliographies.crend(); ++it)
            args << QStringLiteral("--bibliography=") + *it;
        if (!options.csl.isEmpty() && QFileInfo::exists(options.csl))
            args << QStringLiteral("--csl=") + options.csl;
    }
    return args;
}

QString Exporter::joinChapters(const QList<Chapter> &chapters, const QString &format)
{
    static const QRegularExpression note(QStringLiteral("\\[\\^([^\\]\\s]+)\\]"));
    QStringList parts;
    for (qsizetype i = 0; i < chapters.size(); ++i) {
        const Chapter &c = chapters.at(i);
        QString text = Project::isPlainText(c.file) ? escapePlainText(c.text) : c.text;
        text.replace(note, QStringLiteral("[^c%1-\\1]").arg(i + 1));
        if (i > 0 && format == QLatin1String("docx"))
            parts << QStringLiteral("```{=openxml}\n<w:p><w:r><w:br w:type=\"page\"/></w:r></w:p>\n```");
        parts << text.trimmed();
    }
    return parts.join(QStringLiteral("\n\n")) + u'\n';
}

Exporter::Result Exporter::run(const QString &sourceFile, const QString &text, const QString &format,
                               const QString &outputDir, const QString &cacheDir)
{
    return run(sourceFile, text, format, outputDir, cacheDir, Options());
}

Exporter::Result Exporter::run(const QString &sourceFile, const QString &text, const QString &format,
                               const QString &outputDir, const QString &cacheDir, const Options &options)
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

    if (!Project::isPlainText(sourceFile)) {
        markdown = Claims::forExport(markdown, options.claimNotes, options.claimEvidence, options.claimSee);
        markdown = Links::replaceWikiLinks(markdown, options.noteTitles);
        markdown = resolveInterviewCitations(markdown, options.interviews);
    }
    markdown = applyPseudonyms(markdown, options.pseudonyms);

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
    const bool markdownSource = !Project::isPlainText(sourceFile);
    p.start(pandoc, pandocArguments(input, output, resources, markdownSource, options,
                                    markdownSource && markdown.contains(u'@')));
    if (!p.waitForFinished(120000) || p.exitStatus() != QProcess::NormalExit || p.exitCode() != 0) {
        r.error = tr("pandoc failed: %1").arg(QString::fromUtf8(p.readAll()).trimmed());
        return r;
    }
    r.ok = true;
    r.output = output;
    return r;
}
