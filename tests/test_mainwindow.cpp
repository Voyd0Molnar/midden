// SPDX-License-Identifier: MPL-2.0
#include "app/MainWindow.h"
#include "editor/Editor.h"
#include "editor/FindBar.h"
#include "export/Exporter.h"
#include "preview/PreviewPanel.h"
#include "project/Project.h"
#include "project/ProjectData.h"
#include "sources/PdfImport.h"
#include "sources/SourceView.h"
#include "map/MapPanel.h"
#include "map/MapView.h"
#include "Tools.h"

#include <QPainter>
#include <QPdfWriter>
#include <QProcess>
#include <QUrlQuery>

#include <QApplication>
#include <QFile>
#include <QSignalSpy>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QTest>
#include <QLineEdit>
#include <QSettings>
#include <QSplitter>
#include <QTextCursor>

class TestMainWindow : public QObject
{
    Q_OBJECT
private slots:
    void initTestCase()
    {
        // Keep the user's real settings and data untouched.
        QVERIFY(m_home.isValid());
        qputenv("XDG_CONFIG_HOME", QFile::encodeName(m_home.filePath(QStringLiteral("config"))));
        QStandardPaths::setTestModeEnabled(true);
        QCoreApplication::setOrganizationName(QStringLiteral("midden-test"));
    }

    void openEditSave()
    {
        QTemporaryDir dir;
        QString first, error;
        QVERIFY2(Project::create(dir.path(), &error, &first), qPrintable(error));
        {
            QFile f(first);
            QVERIFY(f.open(QIODevice::WriteOnly));
            f.write("# Title\n\nSome *markdown* with $x^2$.\n");
        }
        MainWindow w;
        QVERIFY(w.openProject(dir.path(), first));
        QCOMPARE(w.editor()->toPlainText(), QStringLiteral("# Title\n\nSome *markdown* with $x^2$.\n"));

        // Highlighting runs from the event loop; it must not count as an edit.
        QTest::qWait(300);
        QVERIFY(!w.editor()->document()->isModified());

        QTextCursor c = w.editor()->textCursor();
        c.movePosition(QTextCursor::End);
        c.insertText(QStringLiteral("New line.\n"));
        // Autosave fires 1.5 s after the last edit.
        QTRY_COMPARE_WITH_TIMEOUT(
            [&] {
                QFile f(first);
                f.open(QIODevice::ReadOnly);
                return QString::fromUtf8(f.readAll());
            }(),
            QStringLiteral("# Title\n\nSome *markdown* with $x^2$.\nNew line.\n"), 4000);
        QVERIFY(!w.editor()->document()->isModified());
    }

    void newFileNames()
    {
        QTemporaryDir dir;
        QVERIFY(Project::create(dir.path(), nullptr));
        Project p;
        QVERIFY(p.open(dir.path()));
        QString error;
        const QString path = p.createFile(QStringLiteral("chapter"), &error);
        QVERIFY2(path.endsWith(QLatin1String("/text/chapter.md")), qPrintable(path + error));
        QVERIFY(p.createFile(QStringLiteral("chapter.md"), &error).isEmpty()); // exists
        QVERIFY(p.createFile(QStringLiteral("../escape.md"), &error).isEmpty());
        QVERIFY(p.createFile(QStringLiteral("image.png"), &error).isEmpty());
        QVERIFY(Project::isPlainText(p.createFile(QStringLiteral("notes.txt"), &error)));
    }
    // A whole stage-2 flow: source in the project, citations in the text,
    // preview links, opening the page, exporting with a bibliography.
    void citationsFlow()
    {
        QTemporaryDir dir;
        QString first;
        QVERIFY(Project::create(dir.path(), nullptr, &first));
        const QString pdf = dir.filePath(QStringLiteral("sources/kowalski2019.pdf"));
        {
            QPdfWriter w(pdf);
            w.setResolution(72);
            w.setPageSize(QPageSize(QPageSize::A5));
            QPainter p(&w);
            QFont f(QStringLiteral("DejaVu Serif"));
            f.setPixelSize(11);
            p.setFont(f);
            for (int i = 0; i < 5; ++i) {
                if (i)
                    w.newPage();
                p.drawText(QRect(36, 36, 348, 400), Qt::TextWordWrap,
                           QStringLiteral("Strona %1. Obserwator %1 rzędu wskazuje formę.").arg(100 + i));
            }
        }
        const QString txt = dir.filePath(QStringLiteral("sources/kowalski2019.txt"));
        QVERIFY(PdfImport::extract(pdf, txt, QString()).ok);
        {
            ProjectData d;
            QVERIFY(d.open(dir.path()));
            ProjectData::Source s;
            s.key = QStringLiteral("kowalski2019");
            s.kind = QStringLiteral("pdf");
            s.file = QStringLiteral("sources/kowalski2019.pdf");
            s.textFile = QStringLiteral("sources/kowalski2019.txt");
            s.pageShift = 99; // PDF page 1 = printed page 100
            s.pageCount = 5;
            QVERIFY(d.saveSource(s));
            QVERIFY(d.setSetting(QStringLiteral("language"), QStringLiteral("pl")));
        }
        {
            QFile bib(dir.filePath(QStringLiteral("bibliography.bib")));
            QVERIFY(bib.open(QIODevice::WriteOnly));
            bib.write("@book{kowalski2019, author={Kowalski, Jan}, title={Forma}, year={2019}}\n");
            QFile text(first);
            QVERIFY(text.open(QIODevice::WriteOnly));
            text.write("Autor: „Obserwator 103 rzędu wskazuje” [@kowalski2019, s. 103] i [@nieznany].\n");
        }
        MainWindow w;
        QVERIFY(w.openProject(dir.path(), first));

        // Preview: the known key is a link with page and quote, the unknown one is marked.
        const QString html = w.preview()->toHtml();
        QVERIFY2(html.contains(QLatin1String("midden-cite:kowalski2019")), qPrintable(html.left(2000)));
        QVERIFY(html.contains(QStringLiteral("Kowalski 2019, s. 103")));
        QVERIFY(!html.contains(QLatin1String("midden-cite:nieznany")));

        // Following the link opens PDF page 4 (printed 103) with the quote found.
        w.openCitation(QStringLiteral("kowalski2019"), 103, QStringLiteral("Obserwator 103 rzędu wskazuje"));
        QCOMPARE(w.sourceView()->currentKey(), QStringLiteral("kowalski2019"));
        QCOMPARE(w.sourceView()->currentPdfPage(), 3);
        QVERIFY(w.sourceView()->lastQuoteFound());

        // Export formats the citation with the bibliography, in Polish.
        if (Tools::pandoc().isEmpty())
            QSKIP("pandoc not installed");
        Exporter::Options o;
        o.bibliography = dir.filePath(QStringLiteral("bibliography.bib"));
        o.language = w.textLanguage();
        QFile src(first);
        QVERIFY(src.open(QIODevice::ReadOnly));
        const auto r = Exporter::run(first, QString::fromUtf8(src.readAll()), QStringLiteral("docx"),
                                     dir.filePath(QStringLiteral("export")), dir.filePath(QStringLiteral(".midden/latex")), o);
        QVERIFY2(r.ok, qPrintable(r.error));
        QProcess unzip;
        unzip.start(QStringLiteral("unzip"), {QStringLiteral("-p"), r.output, QStringLiteral("word/document.xml")});
        QVERIFY(unzip.waitForFinished(30000));
        const QString xml = QString::fromUtf8(unzip.readAllStandardOutput());
        QVERIFY2(xml.contains(QStringLiteral("Kowalski 2019, 103")), "citation formatted by citeproc");
        QVERIFY2(xml.contains(QStringLiteral("Forma")), "bibliography appended");
    }

    // [[links]] in the preview and the map; following a missing one writes the note.
    void notesAndMap()
    {
        QTemporaryDir dir;
        QString first;
        QVERIFY(Project::create(dir.path(), nullptr, &first));
        {
            QFile f(first);
            QVERIFY(f.open(QIODevice::WriteOnly));
            f.write("# Szkic\n\nZob. [[Forma]] i [[Nowy pomysł|pomysł]].\n");
            QFile g(dir.filePath(QStringLiteral("text/Forma.md")));
            QVERIFY(g.open(QIODevice::WriteOnly));
            g.write("# Forma\n\nWraca do [[draft]].\n");
        }
        MainWindow w;
        QVERIFY(w.openProject(dir.path(), first));
        const QString html = w.preview()->toHtml();
        QVERIFY2(html.contains(QLatin1String("midden-note:Forma")), qPrintable(html.left(1500)));

        w.showMap(true);
        const LinkGraph &g = w.map()->view()->graph();
        QVERIFY(g.indexOf(QStringLiteral("note:draft.md")) >= 0);
        QVERIFY(g.indexOf(QStringLiteral("note:Forma.md")) >= 0);
        QCOMPARE(g.nodes.at(g.indexOf(QStringLiteral("missing:nowy pomysł"))).kind, LinkGraph::MissingNote);
        QCOMPARE(w.map()->view()->current(), QStringLiteral("note:draft.md"));

        // Typing a link shows up on the map without saving.
        w.editor()->moveCursor(QTextCursor::End);
        w.editor()->insertPlainText(QStringLiteral("Por. [[Trzecia]]."));
        w.rebuildMap();
        QVERIFY(w.map()->view()->graph().indexOf(QStringLiteral("missing:trzecia")) >= 0);

        QVERIFY(w.openNote(QStringLiteral("forma")));
        QVERIFY(w.editor()->toPlainText().startsWith(QStringLiteral("# Forma")));

        QVERIFY(w.openNote(QStringLiteral("Nowy pomysł")));
        QVERIFY(QFileInfo::exists(dir.filePath(QStringLiteral("text/Nowy pomysł.md"))));
        QVERIFY(w.editor()->toPlainText().startsWith(QStringLiteral("# Nowy pomysł")));
        w.rebuildMap();
        const LinkGraph &h = w.map()->view()->graph();
        QVERIFY(h.indexOf(QStringLiteral("missing:nowy pomysł")) < 0);
        QVERIFY(h.indexOf(QStringLiteral("note:Nowy pomysł.md")) >= 0);
    }

private:
    QTemporaryDir m_home;
private slots:
    // Usability pass: find and replace, recent projects, private files, narrow windows.
    void findReplaceAndRecent()
    {
        QTemporaryDir dir;
        const QString root = dir.filePath(QStringLiteral("Esej"));
        QString error, first;
        QVERIFY2(Project::create(root, &error, &first), qPrintable(error));
        {
            QFile f(root + QStringLiteral("/text/draft.md"));
            QVERIFY(f.open(QIODevice::WriteOnly));
            f.write("Kot i kot. KOT na końcu.\n");
        }
        QSettings().remove(QStringLiteral("project/recent"));
        MainWindow w;
        QVERIFY(w.openProject(root, root + QStringLiteral("/text/draft.md")));
        QCOMPARE(MainWindow::recentProjects(), QStringList{QFileInfo(root).absoluteFilePath()});

        FindBar *bar = w.findBar();
        bar->showReplace();
        bar->findEdit()->setText(QStringLiteral("kot"));
        QVERIFY(bar->findNext());
        QCOMPARE(w.editor()->textCursor().selectedText(), QStringLiteral("Kot"));
        QVERIFY(bar->findNext());
        QVERIFY(bar->findNext());
        QCOMPARE(w.editor()->textCursor().selectedText(), QStringLiteral("KOT"));
        QVERIFY(bar->findNext()); // wraps to the start
        QCOMPARE(w.editor()->textCursor().selectionStart(), 0);
        bar->replaceEdit()->setText(QStringLiteral("pies"));
        QCOMPARE(bar->replaceAll(), 3);
        QCOMPARE(w.editor()->toPlainText(), QStringLiteral("pies i pies. pies na końcu.\n"));
        w.editor()->undo(); // one step for all of them
        QCOMPARE(w.editor()->toPlainText(), QStringLiteral("Kot i kot. KOT na końcu.\n"));
        bar->findEdit()->setText(QStringLiteral("żaba"));
        QVERIFY(!bar->findNext());

        // A file in private/ shows no preview.
        QDir().mkpath(root + QStringLiteral("/private"));
        {
            QFile f(root + QStringLiteral("/private/pseudonyms.txt"));
            QVERIFY(f.open(QIODevice::WriteOnly));
            f.write("Jan Kowalski = Piotr\n");
        }
        QVERIFY(w.openFile(root + QStringLiteral("/private/pseudonyms.txt")));
        QVERIFY(!w.preview()->toPlainText().contains(QStringLiteral("Kowalski")));

        // In a narrow window the text keeps most of the room.
        w.resize(1024, 640);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        QTest::qWait(50);
        const QList<int> sizes = w.findChild<QSplitter *>()->sizes();
        QVERIFY2(sizes.at(1) >= sizes.at(0) && sizes.at(1) >= sizes.at(2),
                 qPrintable(QStringLiteral("%1 %2 %3").arg(sizes.at(0)).arg(sizes.at(1)).arg(sizes.at(2))));

        // A project that is gone drops out of the list.
        w.close();
        QVERIFY(QDir(root).removeRecursively());
        QVERIFY(MainWindow::recentProjects().isEmpty());
    }
};


QTEST_MAIN(TestMainWindow)
#include "test_mainwindow.moc"
