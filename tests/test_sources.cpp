// SPDX-License-Identifier: MPL-2.0
#include "coding/Anchors.h"
#include "project/ProjectData.h"
#include "sources/Bibliography.h"
#include "sources/Citations.h"
#include "sources/DocumentConvert.h"
#include "sources/PdfImport.h"
#include "sources/SourceLocator.h"
#include "sources/SourcesPanel.h"
#include "Tools.h"

#include <QFile>
#include <QPainter>
#include <QPdfDocument>
#include <QPdfSearchModel>
#include <QPdfWriter>
#include <QPushButton>
#include <QTemporaryDir>
#include <QTest>

namespace {

QString pageSentence(int printed)
{
    return QStringLiteral("Rozdział %1 opisuje formę numer %1 oraz zasadę przekroczenia granicy.").arg(printed);
}

QString pageParagraph(int printed)
{
    return QStringLiteral("Akapit drugi strony %1 jest dłuższy i łamie się na kilka wierszy, bo zawiera "
                          "wywód o systemie, środowisku i obserwatorze drugiego rzędu, który widzi "
                          "rozróżnienie numer %1 i to, czego pierwszy obserwator nie widzi.")
        .arg(printed);
}

// A PDF with a real text layer; printed page numbers start at `firstPrinted`.
void writeTextPdf(const QString &path, int pages, int firstPrinted)
{
    QPdfWriter w(path);
    w.setResolution(72);
    w.setPageSize(QPageSize(QPageSize::A5));
    w.setTitle(QStringLiteral("Forma i system"));
#if QT_VERSION >= QT_VERSION_CHECK(6, 10, 0) // QPdfWriter::setAuthor is newer than Qt 6.8
    w.setAuthor(QStringLiteral("Jan Kowalski"));
#endif
    QPainter p(&w);
    QFont f(QStringLiteral("DejaVu Serif"));
    f.setPixelSize(10);
    p.setFont(f);
    const QRect area(36, 36, 348, 500);
    for (int i = 0; i < pages; ++i) {
        if (i > 0)
            w.newPage();
        const int printed = firstPrinted + i;
        p.drawText(area, Qt::TextWordWrap, pageSentence(printed) + QStringLiteral("\n\n") + pageParagraph(printed));
        p.drawText(QRect(36, 560, 348, 20), Qt::AlignCenter, QString::number(printed));
    }
}

// A "scan": the page is a picture of text, with no text layer.
void writeScannedPdf(const QString &path)
{
    QImage img(1240, 1754, QImage::Format_RGB32);
    img.fill(Qt::white);
    {
        QPainter p(&img);
        QFont f(QStringLiteral("DejaVu Serif"));
        f.setPixelSize(44);
        p.setFont(f);
        p.setPen(Qt::black);
        p.drawText(QRect(100, 200, 1040, 600), Qt::TextWordWrap,
                   QStringLiteral("The observer draws a distinction and marks one side of it."));
    }
    QPdfWriter w(path);
    w.setResolution(150);
    w.setPageSize(QPageSize(QPageSize::A4));
    QPainter p(&w);
    p.drawImage(QRect(0, 0, w.width(), w.height()), img);
}

} // namespace

class TestSources : public QObject
{
    Q_OBJECT
private slots:
    // --- the example project ------------------------------------------------
    void exampleIsCopiedOnceAndKept()
    {
        const QString example = QStringLiteral(MIDDEN_TEST_DATA "/../../examples/Kant-przyklad");
        QVERIFY(QFileInfo::exists(example + QStringLiteral("/project.sql")));
        QTemporaryDir dir;
        QString error;
        const QString copy = Tools::copyExample(example, dir.filePath(QStringLiteral("MIDDEN")), &error);
        QVERIFY2(!copy.isEmpty(), qPrintable(error));
        QVERIFY(QFileInfo::exists(copy + QStringLiteral("/text/01-wprowadzenie.md")));
        QVERIFY(QFileInfo::exists(copy + QStringLiteral("/sources/kant1785.pdf")));
        QVERIFY(QFileInfo(copy + QStringLiteral("/text/01-wprowadzenie.md")).isWritable());
        // The user's changes stay: a second time opens the same copy.
        {
            QFile f(copy + QStringLiteral("/text/01-wprowadzenie.md"));
            QVERIFY(f.open(QIODevice::WriteOnly));
            f.write("moje zmiany");
        }
        QCOMPARE(Tools::copyExample(example, dir.filePath(QStringLiteral("MIDDEN")), &error), copy);
        QFile f(copy + QStringLiteral("/text/01-wprowadzenie.md"));
        QVERIFY(f.open(QIODevice::ReadOnly));
        QCOMPARE(f.readAll(), QByteArray("moje zmiany"));
        // A folder of the same name that is not the example is left alone.
        QTemporaryDir other;
        QVERIFY(QDir().mkpath(other.filePath(QStringLiteral("Kant-przyklad/cos"))));
        QVERIFY(Tools::copyExample(example, other.path(), &error).isEmpty());
        QVERIFY(!error.isEmpty());
    }

    void everyLanguageHasAnExampleThatStillFits()
    {
        QCOMPARE(Tools::exampleFor(QStringLiteral("pl_PL")), QStringLiteral("Kant-przyklad"));
        QCOMPARE(Tools::exampleFor(QStringLiteral("zh_CN")), QStringLiteral("Mengzi-shili"));
        QCOMPARE(Tools::exampleFor(QStringLiteral("ja")), QStringLiteral("Nishida-rei"));
        QCOMPARE(Tools::exampleFor(QStringLiteral("de_DE")), QStringLiteral("Mill-example"));
        for (const QString &name : Tools::exampleNames()) {
            const QString root = QStringLiteral(MIDDEN_TEST_DATA "/../../examples/") + name;
            ProjectData d;
            QVERIFY2(d.open(root), qPrintable(name));
            QVERIFY2(!d.sources().isEmpty() && !d.claims().isEmpty(), qPrintable(name));
            for (const auto &src : d.sources()) {
                QFile f(root + u'/' + src.textFile);
                QVERIFY2(f.open(QIODevice::ReadOnly), qPrintable(src.textFile));
                const QString text = QString::fromUtf8(f.readAll());
                // Every coded passage is found where it was saved, on its page.
                for (const auto &fr : d.fragments(src.key)) {
                    const auto at = Anchors::locate(text, fr.quote, fr.start, false);
                    QVERIFY2(at.first == fr.start && at.second == fr.end, qPrintable(name + u' ' + fr.quote));
                    QCOMPARE(PdfImport::pageForOffset(text, fr.start), fr.page);
                }
            }
            d.close();
        }
    }

    // --- the panel ----------------------------------------------------------
    void buttonsStackWhenThePanelIsNarrow()
    {
        // Inside a window as in the main window's splitter: a top-level widget could not get
        // narrower than its layout's minimum.
        QWidget window;
        window.resize(820, 420);
        auto &panel = *new SourcesPanel(&window);
        const QList<QPushButton *> b = panel.findChildren<QPushButton *>();
        QCOMPARE(b.size(), 2);
        panel.resize(800, 400);
        window.show();
        QVERIFY(QTest::qWaitForWindowExposed(&window));
        QTRY_COMPARE(b.at(0)->y(), b.at(1)->y()); // side by side
        panel.resize(b.at(0)->sizeHint().width() + 10, 400);
        QTRY_VERIFY(b.at(0)->y() != b.at(1)->y()); // one above the other, neither cut off
        QVERIFY(b.at(0)->width() >= b.at(0)->sizeHint().width());
        QVERIFY(b.at(1)->width() >= b.at(1)->sizeHint().width());
        panel.resize(800, 400);
        QTRY_COMPARE(b.at(0)->y(), b.at(1)->y());
    }
    // --- citations -------------------------------------------------------
    void cleanPdfText()
    {
        // What the Junicode font of a Wolne Lektury PDF reports, line by line.
        const QString raw = QString::fromUtf16(u"Ta lektura, podobnie \u0C17ak tysi\u0105ce, \u0C17est dost\u0119pna; fun\uFFFEdac\u0C17\u0119\n"
                                               u"\uF774\u0C1D\uF775\uF76D. \uF731\uF739\uF735\uF738, \u01F3ie\u0142o, \u01F2ie\u0142o, \uEECAazes, nim\uEECD, \uFB01lozof, przyjm\u0133my");
        QCOMPARE(PdfImport::cleanText(raw),
                 QStringLiteral("Ta lektura, podobnie jak tysiące, jest dostępna; fundację\n"
                                "tłum. 1958, dzieło, Dzieło, frazes, nimfy, filozof, przyjmijmy"));
        // The PDF search sees the page's own characters, so a quote is searched in that form.
        const QString page = QStringLiteral("Oni dla siebie, dla swo\u0C17e\u0C17\nkorzy\u015Bci, \u0C1Dad");
        QCOMPARE(SourceLocator::pageForm(page, QStringLiteral("dla swojej korzyści")),
                 QStringLiteral("dla swo\u0C17e\u0C17\nkorzy\u015Bci"));
        QCOMPARE(SourceLocator::pageForm(page, QStringLiteral("Ład")), QStringLiteral("\u0C1Dad"));
        QVERIFY(SourceLocator::pageForm(page, QStringLiteral("nie ma")).isEmpty());
        // Real Telugu stays as it is.
        const QString telugu = QString::fromUtf16(u"\u0C24\u0C46\u0C32\u0C41\u0C17\u0C41");
        QCOMPARE(PdfImport::cleanText(telugu), telugu);
    }

    void parseCitations()
    {
        const QString t = QStringLiteral("A „cytat” [@kowalski2019, s. 45] i [zob. @a_b:c, ss. 12–14; @nowak2001] "
                                         "oraz [link](http://x) i [mail@example.org] i [@W03 12:34].");
        const auto cs = Citations::parse(t);
        QCOMPARE(cs.size(), 3);
        QCOMPARE(cs.at(0).items.size(), 1);
        QCOMPARE(cs.at(0).items.at(0).key, QStringLiteral("kowalski2019"));
        QCOMPARE(cs.at(0).items.at(0).locator, QStringLiteral("s. 45"));
        QCOMPARE(cs.at(0).items.at(0).page, 45);
        QCOMPARE(t.mid(cs.at(0).start, cs.at(0).end - cs.at(0).start), QStringLiteral("[@kowalski2019, s. 45]"));
        QCOMPARE(cs.at(1).items.size(), 2);
        QCOMPARE(cs.at(1).items.at(0).prefix, QStringLiteral("zob."));
        QCOMPARE(cs.at(1).items.at(0).key, QStringLiteral("a_b:c"));
        QCOMPARE(cs.at(1).items.at(0).page, 12);
        QCOMPARE(cs.at(1).items.at(1).key, QStringLiteral("nowak2001"));
        QCOMPARE(cs.at(1).items.at(1).page, -1);
        QCOMPARE(cs.at(2).items.at(0).key, QStringLiteral("W03"));
        QCOMPARE(cs.at(2).items.at(0).page, -1); // a time stamp, not a page
    }
    void citationUnderCursor()
    {
        const QString t = QStringLiteral("Para one.\n\nWord [@k1, s. 3] end.");
        Citations::Citation c;
        QVERIFY(Citations::citationAt(t, t.indexOf(u'@'), &c));
        QCOMPARE(c.items.at(0).key, QStringLiteral("k1"));
        QVERIFY(!Citations::citationAt(t, 2, &c));
    }
    void quoteBeforeCitation_data()
    {
        QTest::addColumn<QString>("text");
        QTest::addColumn<QString>("quote");
        QTest::newRow("pl") << QStringLiteral("Pisze: „forma jest\nrozróżnieniem” ") << QStringLiteral("forma jest rozróżnieniem");
        QTest::newRow("en") << QStringLiteral("He wrote “a mark”, ") << QStringLiteral("a mark");
        QTest::newRow("ru") << QStringLiteral("«форма» ") << QStringLiteral("форма");
        QTest::newRow("da") << QStringLiteral("»form« ") << QStringLiteral("form");
        QTest::newRow("ja") << QStringLiteral("「形式」") << QStringLiteral("形式");
        QTest::newRow("none") << QStringLiteral("No quote here ") << QString();
    }
    void quoteBeforeCitation()
    {
        QFETCH(QString, text);
        QFETCH(QString, quote);
        QCOMPARE(Citations::quoteBefore(text, text.size()), quote);
    }

    // --- bibliography ----------------------------------------------------
    void bibliography()
    {
        Bibliography b;
        b.parse(QStringLiteral(
            "% comment\n@comment{ignored}\n"
            "@Book{kowalski2019,\n  author = {Kowalski, Jan and Nowak, Anna},\n  title = {Forma {i} system},\n"
            "  year = 2019,\n  publisher = \"PWN\"\n}\n"
            "@article{luhmann1984, author={Niklas Luhmann}, title={Soziale Systeme}, date={1984-05-01}}\n"
            "@misc{three, author={A, B and C, D and E, F}, year={2000}}\n"));
        QCOMPARE(b.size(), 3);
        QCOMPARE(b.keys(), (QStringList{QStringLiteral("kowalski2019"), QStringLiteral("luhmann1984"),
                                        QStringLiteral("three")}));
        const auto k = b.entry(QStringLiteral("kowalski2019"));
        QCOMPARE(k.type, QStringLiteral("book"));
        QCOMPARE(k.field(QStringLiteral("title")), QStringLiteral("Forma i system"));
        QCOMPARE(k.field(QStringLiteral("publisher")), QStringLiteral("PWN"));
        QCOMPARE(k.shortLabel(QStringLiteral("i")), QStringLiteral("Kowalski i Nowak 2019"));
        QCOMPARE(b.entry(QStringLiteral("luhmann1984")).shortLabel(), QStringLiteral("Luhmann 1984"));
        QCOMPARE(b.entry(QStringLiteral("three")).shortLabel(QStringLiteral("i"), QStringLiteral("i in.")),
                 QStringLiteral("A i in. 2000"));

        // No author: the short title, as citation styles shorten it (up to a colon), not three words.
        b.parse(QStringLiteral(
            "@unpublished{exemplum, title={Exemplum. Tractatus de libris: de ordine et nihilo}, year={2026}}\n"
            "@misc{long, title={Bardzo długi tytuł pracy bez dwukropka o wielu sprawach naraz}, year={1999}}\n"
            "@misc{notitle, year={2001}}\n"));
        QCOMPARE(b.entry(QStringLiteral("exemplum")).shortLabel(), QStringLiteral("Exemplum. Tractatus de libris 2026"));
        QCOMPARE(b.entry(QStringLiteral("long")).shortLabel(), QStringLiteral("Bardzo długi tytuł pracy bez… 1999"));
        QCOMPARE(b.entry(QStringLiteral("notitle")).shortLabel(), QStringLiteral("notitle 2001"));
    }
    void bibliographyAppendRoundTrip()
    {
        QTemporaryDir dir;
        const QString path = dir.filePath(QStringLiteral("bibliography.bib"));
        Bibliography::Entry e;
        e.key = QStringLiteral("łukasiewicz1929");
        e.type = QStringLiteral("book");
        e.fields.insert(QStringLiteral("author"), QStringLiteral("Łukasiewicz, Jan"));
        e.fields.insert(QStringLiteral("title"), QStringLiteral("Elementy logiki {matematycznej}"));
        e.fields.insert(QStringLiteral("year"), QStringLiteral("1929"));
        QVERIFY(Bibliography::append(path, e));
        QVERIFY(Bibliography::append(path, e));
        Bibliography b;
        QVERIFY(b.load(path));
        QCOMPARE(b.size(), 1);
        QCOMPARE(b.entry(e.key).field(QStringLiteral("title")), QStringLiteral("Elementy logiki matematycznej"));
    }
    void suggestKey()
    {
        QCOMPARE(Bibliography::suggestKey(QStringLiteral("Jan Łukasiewicz"), QStringLiteral("1929"), {}),
                 QStringLiteral("lukasiewicz1929"));
        QCOMPARE(Bibliography::suggestKey(QStringLiteral("Kowalski, Jan"), QStringLiteral("2019"),
                                          {QStringLiteral("kowalski2019")}),
                 QStringLiteral("kowalski2019a"));
        QCOMPARE(Bibliography::suggestKey(QString(), QString(), {}), QStringLiteral("source"));
    }

    // --- project.sql -----------------------------------------------------
    void projectDataRoundTrip()
    {
        QTemporaryDir dir;
        {
            ProjectData d;
            QVERIFY(d.open(dir.path()));
            ProjectData::Source s;
            s.key = QStringLiteral("kowalski2019");
            s.kind = QStringLiteral("pdf");
            s.file = QStringLiteral("sources/kowalski2019.pdf");
            s.textFile = QStringLiteral("sources/kowalski2019.txt");
            s.pageShift = 10;
            s.pageCount = 30;
            QVERIFY(d.saveSource(s));
            ProjectData::Fragment f;
            f.source = s.key;
            f.page = 45;
            f.start = 100;
            f.end = 140;
            f.quote = QStringLiteral("line one\nit's two");
            QVERIFY(d.saveFragment(f));
            QVERIFY(f.id.startsWith(u'f'));
            QVERIFY(d.setSetting(QStringLiteral("language"), QStringLiteral("pl")));
        }
        QFile dump(dir.filePath(QStringLiteral("project.sql")));
        QVERIFY(dump.open(QIODevice::ReadOnly));
        const QString text = QString::fromUtf8(dump.readAll());
        // One row per line, quotes doubled, line breaks encoded.
        QVERIFY(text.contains(QLatin1String("'line one'||char(10)||'it''s two'")));
        const QStringList inserts = text.split(u'\n').filter(QStringLiteral("INSERT INTO"));
        QCOMPARE(inserts.size(), 3);
        QVERIFY(inserts.at(0).startsWith(QLatin1String("INSERT INTO settings")));
        dump.close(); // Windows does not replace a file that is open

        // A foreign statement in the file is ignored, the rest is restored.
        QFile append(dir.filePath(QStringLiteral("project.sql")));
        QVERIFY(append.open(QIODevice::Append));
        append.write("DROP TABLE sources;\n");
        append.close();
        ProjectData d;
        QVERIFY(d.open(dir.path()));
        QCOMPARE(d.sources().size(), 1);
        QCOMPARE(d.source(QStringLiteral("kowalski2019")).pageShift, 10);
        // That line would be gone at the next save, so the file as it was is kept.
        QVERIFY(!d.backupPath().isEmpty());
        QVERIFY(QFile::exists(d.backupPath()));
        {
            QFile backup(d.backupPath());
            QVERIFY(backup.open(QIODevice::ReadOnly));
            QVERIFY(backup.readAll().contains("DROP TABLE sources;"));
        }
        // Closed first: Windows keeps open files. A virus scanner may hold a new file for a moment.
        {
            QFile backup(d.backupPath());
            for (int i = 0; i < 30 && !backup.remove(); ++i)
                QTest::qWait(100);
            QVERIFY2(!backup.exists(), qPrintable(backup.errorString()));
        }
        const auto frags = d.fragments(QStringLiteral("kowalski2019"));
        QCOMPARE(frags.size(), 1);
        QCOMPARE(frags.first().quote, QStringLiteral("line one\nit's two"));
        QCOMPARE(d.setting(QStringLiteral("language")), QStringLiteral("pl"));
        QVERIFY(d.removeSource(QStringLiteral("kowalski2019")));
        QVERIFY(d.fragments().isEmpty());
        d.close();

        // A file MIDDEN wrote itself leaves no copy behind.
        ProjectData again;
        QVERIFY(again.open(dir.path()));
        QVERIFY(again.backupPath().isEmpty());
        again.close();

        // A read-only project folder still opens, with its data.
        const QFileDevice::Permissions ro = QFileDevice::ReadOwner | QFileDevice::ExeOwner;
        const QString cache = dir.filePath(QStringLiteral(".midden"));
        QFile::setPermissions(cache, ro);
        QFile::setPermissions(dir.path(), ro);
        ProjectData readOnly;
        const bool opened = readOnly.open(dir.path());
        const QString lang = readOnly.setting(QStringLiteral("language"));
        readOnly.close();
        QFile::setPermissions(dir.path(), ro | QFileDevice::WriteOwner);
        QFile::setPermissions(cache, ro | QFileDevice::WriteOwner);
        QVERIFY(opened);
        QCOMPARE(lang, QStringLiteral("pl"));
    }

    // --- PDF import ------------------------------------------------------
    void importTextLayer()
    {
        QTemporaryDir dir;
        const QString pdf = dir.filePath(QStringLiteral("book.pdf"));
        writeTextPdf(pdf, 4, 11);
        const auto info = PdfImport::inspect(pdf);
        QVERIFY(info.ok);
        QCOMPARE(info.pages, 4);
#if QT_VERSION >= QT_VERSION_CHECK(6, 10, 0)
        QCOMPARE(info.author, QStringLiteral("Jan Kowalski"));
#endif
        const QString txt = dir.filePath(QStringLiteral("book.txt"));
        const auto r = PdfImport::extract(pdf, txt, QString());
        QVERIFY2(r.ok, qPrintable(r.error));
        QCOMPARE(r.pages, 4);
        QCOMPARE(r.ocrPages, 0);
        QFile f(txt);
        QVERIFY(f.open(QIODevice::ReadOnly));
        const QString text = QString::fromUtf8(f.readAll());
        const QStringList pages = PdfImport::pages(text);
        QCOMPARE(pages.size(), 4);
        QVERIFY2(pages.at(2).simplified().contains(QStringLiteral("Rozdział 13 opisuje formę")), qPrintable(pages.at(2)));
        QVERIFY(pages.at(2).contains(QStringLiteral("przekroczenia")));
        QCOMPARE(PdfImport::pageForOffset(text, text.indexOf(QStringLiteral("Rozdział 13"))), 3);
    }
    void importTextThroughLibreOffice()
    {
        if (Tools::soffice().isEmpty())
            QSKIP("LibreOffice is not installed");
        QTemporaryDir dir;
        const QString txt = dir.filePath(QStringLiteral("wiersz.txt"));
        {
            QFile f(txt);
            QVERIFY(f.open(QIODevice::WriteOnly));
            f.write(QStringLiteral("Zażółć gęślą jaźń.\nŚmierć to wyrównanie.\n").toUtf8());
        }
        QVERIFY(DocumentConvert::canConvert(txt));
        QVERIFY(DocumentConvert::canConvert(QStringLiteral("a/Praca.ODT")));
        QVERIFY(!DocumentConvert::canConvert(QStringLiteral("a/b.pdf")));
        const auto printed = DocumentConvert::toPdf(txt, dir.filePath(QStringLiteral("out")));
        QVERIFY2(printed.ok, qPrintable(printed.error));
        QCOMPARE(QFileInfo(printed.pdf).fileName(), QStringLiteral("wiersz.pdf"));
        QVERIFY(!QFileInfo::exists(dir.filePath(QStringLiteral("out/.lo-profile"))));
        const auto r = PdfImport::extract(printed.pdf, dir.filePath(QStringLiteral("wiersz-out.txt")), QString());
        QVERIFY2(r.ok, qPrintable(r.error));
        QCOMPARE(r.pages, 1);
        QFile f(dir.filePath(QStringLiteral("wiersz-out.txt")));
        QVERIFY(f.open(QIODevice::ReadOnly));
        const QString text = QString::fromUtf8(f.readAll());
        QVERIFY2(text.contains(QStringLiteral("Zażółć gęślą jaźń.")), qPrintable(text));
        QVERIFY(text.contains(QStringLiteral("Śmierć to wyrównanie.")));
        // Set in a book face, not LibreOffice's monospace default for plain text.
        QFile pdf(printed.pdf);
        QVERIFY(pdf.open(QIODevice::ReadOnly));
        const QByteArray bytes = pdf.readAll();
        QVERIFY(!bytes.contains("Mono"));
    }
    void importScanWithOcr()
    {
        if (PdfImport::tesseract().isEmpty() || !PdfImport::installedOcrLanguages().contains(QStringLiteral("eng")))
            QSKIP("tesseract with English data is not installed");
        QTemporaryDir dir;
        const QString pdf = dir.filePath(QStringLiteral("scan.pdf"));
        writeScannedPdf(pdf);
        const QString txt = dir.filePath(QStringLiteral("scan.txt"));
        const auto r = PdfImport::extract(pdf, txt, QStringLiteral("eng"));
        QVERIFY2(r.ok, qPrintable(r.error));
        QCOMPARE(r.ocrPages, 1);
        QFile f(txt);
        QVERIFY(f.open(QIODevice::ReadOnly));
        const QString text = QString::fromUtf8(f.readAll()).simplified();
        QVERIFY2(text.contains(QStringLiteral("draws a distinction")), qPrintable(text));
    }
    void ocrLanguageChoice()
    {
        QString missing;
        const QString langs = PdfImport::ocrLanguagesFor(QStringLiteral("pl"), &missing);
        const QStringList installed = PdfImport::installedOcrLanguages();
        if (installed.contains(QStringLiteral("pol")))
            QVERIFY(langs.startsWith(QLatin1String("pol")));
        else if (!PdfImport::tesseract().isEmpty())
            QCOMPARE(missing, QStringLiteral("pol"));
    }

    // --- locating citations ----------------------------------------------
    void searchPhrasesSkipEllipses()
    {
        const QStringList p = SourceLocator::searchPhrases(QStringLiteral("forma […] jest rozróżnieniem i wskazaniem zarazem"));
        QVERIFY(!p.isEmpty());
        QCOMPARE(p.first(), QStringLiteral("jest rozróżnieniem i wskazaniem zarazem"));
    }

    // Stage 2 is done when every quote of a 20-quote chapter opens the right page.
    void twentyQuotesOpenTheRightPage()
    {
        QTemporaryDir dir;
        const QString pdf = dir.filePath(QStringLiteral("kowalski2019.pdf"));
        const int firstPrinted = 11; // PDF page 1 is printed page 11
        writeTextPdf(pdf, 30, firstPrinted);
        const int shift = firstPrinted - 1;

        QString chapter = QStringLiteral("# Rozdział\n\n");
        QList<int> expected;
        for (int i = 0; i < 20; ++i) {
            const int pdfPage = (i * 7) % 30; // spread over the book, not in order
            const int printed = firstPrinted + pdfPage;
            QString quote;
            int citedPage = printed;
            switch (i % 4) {
            case 0: quote = pageSentence(printed); break;
            case 1: // from the long paragraph that wraps across lines
                quote = QStringLiteral("obserwatorze drugiego rzędu, który widzi rozróżnienie numer %1").arg(printed);
                break;
            case 2: // shortened with an ellipsis
                quote = QStringLiteral("Rozdział %1 opisuje […] zasadę przekroczenia granicy").arg(printed);
                break;
            case 3: // the author cited the page one off
                quote = pageSentence(printed);
                citedPage = printed + (i % 8 == 3 ? 1 : -1);
                break;
            }
            chapter += QStringLiteral("Autor pisze: „%1” [@kowalski2019, s. %2].\n\n").arg(quote).arg(citedPage);
            expected << pdfPage;
        }

        const auto citations = Citations::parse(chapter);
        QCOMPARE(citations.size(), 20);
        QPdfDocument doc;
        QCOMPARE(doc.load(pdf), QPdfDocument::Error::None);
        QPdfSearchModel search;
        for (int i = 0; i < citations.size(); ++i) {
            const auto &c = citations.at(i);
            const QString quote = Citations::quoteBefore(chapter, c.start);
            QVERIFY2(!quote.isEmpty(), qPrintable(QString::number(i)));
            const auto hit = SourceLocator::locate(&doc, &search, c.items.first().page, shift, quote);
            QVERIFY2(hit.quoteFound, qPrintable(QStringLiteral("quote %1 not found: %2").arg(i).arg(quote)));
            QVERIFY2(hit.pdfPage == expected.at(i),
                     qPrintable(QStringLiteral("quote %1: page %2, expected %3").arg(i).arg(hit.pdfPage).arg(expected.at(i))));
        }
    }
};

QTEST_MAIN(TestSources)
#include "test_sources.moc"
