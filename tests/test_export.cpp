// SPDX-License-Identifier: MPL-2.0
#include "export/Exporter.h"

#include "Tools.h"
#include "preview/LatexBlocks.h"

#include <QDir>
#include <QFile>
#include <QProcess>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QTest>

namespace {
// Lists or reads members of a zip (DOCX and ODT are zip files) with bsdtar/unzip.
QByteArray zipMember(const QString &zip, const QString &member)
{
    QProcess p;
    p.start(QStringLiteral("unzip"), {QStringLiteral("-p"), zip, member});
    p.waitForFinished(30000);
    return p.readAllStandardOutput();
}
QString zipList(const QString &zip)
{
    QProcess p;
    p.start(QStringLiteral("unzip"), {QStringLiteral("-Z1"), zip});
    p.waitForFinished(30000);
    return QString::fromUtf8(p.readAllStandardOutput());
}
const char *kDoc = "# Rozdział\n\nTekst z wzorem $p \\to q$ i zażółć.\n\n$$\\frac{a}{b}$$\n\n"
                   "```latex\n\\[ \\int_0^1 x\\,dx \\]\n```\n";
} // namespace

class TestExport : public QObject
{
    Q_OBJECT
private slots:
    void findsLatexBlocksOnly()
    {
        const QString md = QStringLiteral("# T\n\n```latex\n\\[x\\]\n```\n\n```python\nx=1\n```\n\n```tex\ny\n```\n");
        const auto blocks = Exporter::findLatexBlocks(md);
        QCOMPARE(blocks.size(), 2);
        QCOMPARE(blocks.at(0).source, QStringLiteral("\\[x\\]"));
        QCOMPARE(blocks.at(1).source, QStringLiteral("y"));
        QCOMPARE(md.mid(blocks.at(0).start, blocks.at(0).end - blocks.at(0).start),
                 QStringLiteral("```latex\n\\[x\\]\n```"));
    }
    void plainTextIsEscaped()
    {
        QCOMPARE(Exporter::escapePlainText(QStringLiteral("# not a heading *or* $math$")),
                 QStringLiteral("\\# not a heading \\*or\\* \\$math\\$"));
        QCOMPARE(Exporter::escapePlainText(QStringLiteral("1. item")), QStringLiteral("1\\. item"));
        QCOMPARE(Exporter::escapePlainText(QString::fromUtf8("zażółć")), QString::fromUtf8("zażółć"));
    }
    void exportsDocxAndOdt_data()
    {
        QTest::addColumn<QString>("format");
        QTest::newRow("docx") << QStringLiteral("docx");
        QTest::newRow("odt") << QStringLiteral("odt");
    }
    void exportsDocxAndOdt()
    {
        QFETCH(QString, format);
        if (Tools::pandoc().isEmpty())
            QSKIP("pandoc not installed");
        if (QStandardPaths::findExecutable(QStringLiteral("unzip")).isEmpty())
            QSKIP("unzip not installed");
        const bool tex = !LatexBlocks::engine().isEmpty();
        QTemporaryDir dir;
        const QString src = dir.filePath(QStringLiteral("text/chapter.md"));
        QDir().mkpath(dir.filePath(QStringLiteral("text")));
        const auto r = Exporter::run(src, QString::fromUtf8(kDoc), format, dir.filePath(QStringLiteral("export")),
                                     dir.filePath(QStringLiteral(".midden/latex")));
        QVERIFY2(r.ok, qPrintable(r.error));
        QCOMPARE(r.output, dir.filePath(QStringLiteral("export/chapter.") + format));
        if (tex)
            QVERIFY2(r.warnings.isEmpty(), qPrintable(r.warnings.join(u'\n')));
        const QString files = zipList(r.output);
        if (format == QLatin1String("docx")) {
            const QString xml = QString::fromUtf8(zipMember(r.output, QStringLiteral("word/document.xml")));
            QVERIFY(xml.contains(QString::fromUtf8("zażółć")));
            QVERIFY2(xml.contains(QLatin1String("<m:oMath")), "math should be native Word equations");
            if (tex)
                QVERIFY2(files.contains(QLatin1String("word/media/")), qPrintable(files));
        } else {
            const QString xml = QString::fromUtf8(zipMember(r.output, QStringLiteral("content.xml")));
            QVERIFY(xml.contains(QString::fromUtf8("zażółć")));
            QVERIFY2(xml.contains(QLatin1String("math")), "math should be an ODF formula");
            if (tex)
                QVERIFY2(files.contains(QLatin1String("Pictures/")), qPrintable(files));
        }
    }

    // The whole work: chapters joined in order, each with its own footnotes.
    void joinsChapters()
    {
        const QList<Exporter::Chapter> chapters = {
            {QStringLiteral("/p/text/01-wstep.md"), QStringLiteral("# Wstęp\n\nTekst[^1].\n\n[^1]: Pierwszy przypis.\n")},
            {QStringLiteral("/p/text/02-notatki.txt"), QStringLiteral("Zwykły tekst z *gwiazdkami*.")},
            {QStringLiteral("/p/text/03-rozdzial.md"), QStringLiteral("# Rozdział\n\nDalej[^1].\n\n[^1]: Drugi przypis.\n")},
        };
        const QString odt = Exporter::joinChapters(chapters, QStringLiteral("odt"));
        QVERIFY(odt.indexOf(QStringLiteral("# Wstęp")) < odt.indexOf(QStringLiteral("# Rozdział")));
        QVERIFY(odt.contains(QStringLiteral("[^c1-1]: Pierwszy przypis.")));
        QVERIFY(odt.contains(QStringLiteral("Dalej[^c3-1].")));
        QVERIFY(odt.contains(QStringLiteral("\\*gwiazdkami\\*"))); // plain text stays plain
        QVERIFY(!odt.contains(QStringLiteral("openxml")));
        const QString docx = Exporter::joinChapters(chapters, QStringLiteral("docx"));
        QCOMPARE(docx.count(QStringLiteral("w:type=\"page\"")), 2);

        if (Tools::pandoc().isEmpty())
            QSKIP("pandoc not installed");
        if (QStandardPaths::findExecutable(QStringLiteral("unzip")).isEmpty())
            QSKIP("unzip not installed");
        QTemporaryDir dir;
        QDir().mkpath(dir.filePath(QStringLiteral("text")));
        const auto r = Exporter::run(dir.filePath(QStringLiteral("text/Praca.md")), docx, QStringLiteral("docx"),
                                     dir.filePath(QStringLiteral("export")), dir.filePath(QStringLiteral(".midden/latex")));
        QVERIFY2(r.ok, qPrintable(r.error));
        QCOMPARE(r.output, dir.filePath(QStringLiteral("export/Praca.docx")));
        const QString notes = QString::fromUtf8(zipMember(r.output, QStringLiteral("word/footnotes.xml")));
        QVERIFY(notes.contains(QStringLiteral("Pierwszy przypis.")));
        QVERIFY(notes.contains(QStringLiteral("Drugi przypis.")));
        const QString xml = QString::fromUtf8(zipMember(r.output, QStringLiteral("word/document.xml")));
        QCOMPARE(xml.count(QStringLiteral("w:type=\"page\"")), 2);
        QVERIFY(xml.contains(QStringLiteral("gwiazdkami")));
    }
};

QTEST_MAIN(TestExport)
#include "test_export.moc"
