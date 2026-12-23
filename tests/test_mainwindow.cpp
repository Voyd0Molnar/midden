// SPDX-License-Identifier: MPL-2.0
#include "app/LicencesDialog.h"
#include "app/MainWindow.h"
#include "app/StagesBar.h"
#include "coding/CodesPanel.h"
#include "claims/ClaimsPanel.h"
#include "editor/Editor.h"
#include "editor/FindBar.h"
#include "export/Exporter.h"
#include "preview/LatexBlocks.h"
#include "preview/PreviewPanel.h"
#include "project/Project.h"
#include "project/ProjectData.h"
#include "sources/PdfImport.h"
#include "sources/SourceView.h"
#include "map/MapPanel.h"
#include "map/MapView.h"
#include "Tools.h"

#include <QDirIterator>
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
#include <QTimer>

#include "ZipTool.h"
#include <QLineEdit>
#include <QListWidget>
#include <QPlainTextEdit>
#include <QSettings>
#include <QMenu>
#include <QMenuBar>
#include <QScrollBar>
#include <QTabWidget>
#include <QToolButton>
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

    // The licences shipped with a package can be read in the program: what is in it first.
    void licencesAreListed()
    {
        QTemporaryDir dir;
        QVERIFY(QDir(dir.path()).mkpath(QStringLiteral("licenses/qt")));
        const auto write = [&dir](const char *name, const QByteArray &text) {
            QFile f(dir.filePath(QLatin1String(name)));
            return f.open(QIODevice::WriteOnly) && f.write(text) == text.size();
        };
        QVERIFY(write("LICENSE", "Mozilla"));
        QVERIFY(write("THIRD-PARTY-NOTICES.txt", "Qt – LGPL"));
        QVERIFY(write("licenses/qt/LGPL.txt", "GNU LESSER"));
        QVERIFY(write("licenses/COPYING.rtf", "{\\rtf}"));
        LicencesDialog dialog(dir.path());
        auto *list = dialog.findChild<QListWidget *>();
        auto *text = dialog.findChild<QPlainTextEdit *>();
        QVERIFY(list && text);
        QCOMPARE(list->count(), 3);
        QCOMPARE(list->item(0)->text(), QStringLiteral("THIRD-PARTY-NOTICES.txt"));
        QCOMPARE(list->item(1)->text(), QStringLiteral("LICENSE"));
        QCOMPARE(list->item(2)->text(), QStringLiteral("qt/LGPL.txt"));
        QCOMPARE(text->toPlainText(), QStringLiteral("Qt – LGPL"));
        list->setCurrentRow(2);
        QCOMPARE(text->toPlainText(), QStringLiteral("GNU LESSER"));
        QVERIFY(text->isReadOnly());
    }

    // What is not the writer's change stays as it was: no-break spaces are kept, and a file
    // in another encoding is refused instead of being saved with its letters lost.
    void filesAreNotDamaged()
    {
        QTemporaryDir dir;
        const QString root = dir.filePath(QStringLiteral("p"));
        QString error, first;
        QVERIFY2(Project::create(root, &error, &first), qPrintable(error));
        const auto write = [](const QString &path, const QByteArray &bytes) {
            QFile f(path);
            return f.open(QIODevice::WriteOnly) && f.write(bytes) == bytes.size();
        };
        const auto read = [](const QString &path) {
            QFile f(path);
            return f.open(QIODevice::ReadOnly) ? f.readAll() : QByteArray("(gone)");
        };
        MainWindow w;
        QVERIFY(w.openProject(root));
        const QByteArray spaces = "W\xC2\xA0" "domu i\xE2\x80\xAFw lesie, s.\xC2\xA0" "3.\n";
        const QString nbsp = root + QStringLiteral("/text/nbsp.md");
        QVERIFY(write(nbsp, spaces));
        QVERIFY(w.openFile(nbsp));
        w.editor()->moveCursor(QTextCursor::End);
        w.editor()->insertPlainText(QStringLiteral("X"));
        QVERIFY(w.save());
        QCOMPARE(read(nbsp), spaces + "X");

        // CP1250, UTF-16, and a letter cut off at the very end.
        const QList<QByteArray> foreign{"Za\xBF\xF3\xB3\xE6 g\xEA\x9Cl\xB9.\n", QByteArray("\xFF\xFEZ\0a\0", 6), "abc\xC5"};
        for (const QByteArray &bytes : foreign) {
            const QString path = root + QStringLiteral("/text/foreign.md");
            QVERIFY(write(path, bytes));
            QTimer::singleShot(0, &w, [] {
                if (QWidget *box = QApplication::activeModalWidget())
                    box->close();
            });
            QVERIFY(!w.openFile(path));
            QCOMPARE(w.currentRelativeFile(), QStringLiteral("text/nbsp.md"));
            QCOMPARE(read(path), bytes);
        }
    }

    // A project without texts shows an empty editor; what is typed there becomes its first
    // text and never goes into the project that was open before.
    void anEmptyProjectTakesNothingFromTheLast()
    {
        QTemporaryDir dir;
        const QString root = dir.filePath(QStringLiteral("a")), empty = dir.filePath(QStringLiteral("b"));
        QString error, first;
        QVERIFY2(Project::create(root, &error, &first), qPrintable(error));
        QVERIFY(QDir().mkpath(empty + QStringLiteral("/text")));
        MainWindow w;
        QVERIFY(w.openProject(root));
        const QString old = root + u'/' + w.currentRelativeFile();
        w.editor()->insertPlainText(QStringLiteral("first project "));
        QVERIFY(w.openProject(empty));
        QCOMPARE(w.currentRelativeFile(), QString());
        QVERIFY(w.editor()->toPlainText().isEmpty());
        w.editor()->insertPlainText(QStringLiteral("second project"));
        QVERIFY(w.save());
        QCOMPARE(w.currentRelativeFile(), QStringLiteral("text/draft.md"));
        QFile a(old), b(empty + QStringLiteral("/text/draft.md"));
        QVERIFY(a.open(QIODevice::ReadOnly) && b.open(QIODevice::ReadOnly));
        const QByteArray kept = a.readAll();
        QVERIFY(kept.contains("first project") && !kept.contains("second"));
        QCOMPARE(b.readAll(), QByteArray("second project"));
    }

#ifdef Q_OS_UNIX
    // A picture that is a device (or anything but an ordinary file) is not read.
    void thePreviewReadsOnlyOrdinaryFiles()
    {
        class Probe : public PreviewPanel
        {
        public:
            using PreviewPanel::PreviewPanel;
            using PreviewPanel::loadResource;
        };
        QTemporaryDir dir;
        QFile f(dir.filePath(QStringLiteral("a.txt")));
        QVERIFY(f.open(QIODevice::WriteOnly) && f.write("abc") == 3);
        f.close();
        LatexBlocks blocks;
        Probe p(&blocks);
        QCOMPARE(p.loadResource(QTextDocument::ImageResource, QUrl::fromLocalFile(f.fileName())).toByteArray(), QByteArray("abc"));
        // An empty picture, or Qt opens the file by itself. (/dev/zero would eat all the memory.)
        QCOMPARE(p.loadResource(QTextDocument::ImageResource, QUrl(QStringLiteral("file:///dev/null"))).value<QImage>().size(), QSize(1, 1));
        QCOMPARE(p.loadResource(QTextDocument::ImageResource, QUrl(QStringLiteral("/dev/null"))).value<QImage>().size(), QSize(1, 1));
    }
#endif

    // A quotation inserted from a fragment is cited the way the project's own texts
    // cite: "s. 3" in Polish, "с. 3" in Russian, the bare number right after the
    // closing mark in Chinese and Japanese.
    void insertedQuotationsFollowTheTextLanguage()
    {
        for (const QString &name : Tools::exampleNames()) {
            QTemporaryDir dir;
            QString error;
            const QString root = Tools::copyExample(QStringLiteral(MIDDEN_TEST_DATA "/../../examples/") + name, dir.path(), &error);
            QVERIFY2(!root.isEmpty(), qPrintable(error));
            QString written;
            QDirIterator it(root + QStringLiteral("/text"), {QStringLiteral("*.md")}, QDir::Files, QDirIterator::Subdirectories);
            while (it.hasNext()) {
                QFile f(it.next());
                QVERIFY(f.open(QIODevice::ReadOnly));
                written += QString::fromUtf8(f.readAll());
            }
            MainWindow w;
            QVERIFY(w.openProject(root));
            const ProjectData::Fragment fragment = w.data()->fragments(w.data()->sources().first().key).first();
            QTextCursor end(w.editor()->document());
            end.movePosition(QTextCursor::End);
            w.editor()->setTextCursor(end);
            w.insertQuote(fragment.id);
            const QString text = w.editor()->toPlainText();
            // The closing mark, what follows it and the citation, as inserted.
            const qsizetype at = text.lastIndexOf(QStringLiteral("[@"));
            QVERIFY2(at > 0, qPrintable(name));
            const qsizetype close = text.lastIndexOf(fragment.quote, at) + fragment.quote.size();
            const QString cited = text.mid(close, text.indexOf(u']', at) + 1 - close);
            QVERIFY2(written.contains(cited), qPrintable(name + QStringLiteral(": ") + cited));
            QVERIFY(w.save());
        }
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
                return f.open(QIODevice::ReadOnly) ? QString::fromUtf8(f.readAll()) : QString();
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
        o.bibliographies = {dir.filePath(QStringLiteral("bibliography.bib"))};
        o.language = w.textLanguage();
        QFile src(first);
        QVERIFY(src.open(QIODevice::ReadOnly));
        const auto r = Exporter::run(first, QString::fromUtf8(src.readAll()), QStringLiteral("docx"),
                                     dir.filePath(QStringLiteral("export")), dir.filePath(QStringLiteral(".midden/latex")), o);
        QVERIFY2(r.ok, qPrintable(r.error));
        if (!ZipTool::available())
            QSKIP("no unzip or bsdtar");
        const QString xml = QString::fromUtf8(ZipTool::member(r.output, QStringLiteral("word/document.xml")));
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
        {
            MainWindow w;
            QVERIFY(w.openProject(root, root + QStringLiteral("/text/draft.md")));
            QCOMPARE(MainWindow::recentProjects(), QStringList{QFileInfo(root).absoluteFilePath()});
            {
                QFile f(root + QStringLiteral("/text/drugi.md"));
                QVERIFY(f.open(QIODevice::WriteOnly));
                f.write("Drugi.\n");
            }
            // --file may name the text from the project folder or from text/.
            QVERIFY(w.openProject(root, QStringLiteral("text/drugi.md")));
            QCOMPARE(w.currentRelativeFile(), QStringLiteral("text/drugi.md"));
            QVERIFY(w.openProject(root, QStringLiteral("draft.md")));
            QCOMPARE(w.currentRelativeFile(), QStringLiteral("text/draft.md"));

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
            w.close();
        }
        // A project that is gone drops out of the list. (The window is gone first: Windows
        // does not delete a folder that is watched.)
        // A virus scanner may hold a new file for a moment: a few tries, then what is left.
        for (int i = 0; i < 30 && !QDir(root).removeRecursively(); ++i)
            QTest::qWait(100);
        QStringList left;
        for (QDirIterator it(root, QDir::AllEntries | QDir::Hidden | QDir::NoDotAndDotDot, QDirIterator::Subdirectories); it.hasNext();)
            left << it.next();
        QVERIFY2(!QFileInfo::exists(root), qPrintable(left.join(u' ')));
        QVERIFY(MainWindow::recentProjects().isEmpty());
    }

    // A text opened before the window is shown wraps in the editor, not under its right edge.
    void wrapsWithoutSideScroll()
    {
        QTemporaryDir dir;
        QString first;
        QVERIFY(Project::create(dir.path(), nullptr, &first));
        {
            QFile f(first);
            QVERIFY(f.open(QIODevice::WriteOnly));
            QString text = QStringLiteral("# Tytuł\n\n");
            for (int i = 0; i < 12; ++i)
                text += QStringLiteral("Centralną figurą traktatu jest Null: nie byt, lecz brak przeszkody dla istnienia "
                                       "bytu, który pozwala zaistnieć [[w/null-to-bog-teologii-apofatycznej-nie]] i dalej "
                                       "[@exemplum, s. 1] oraz jeszcze dłuższy ciąg słów w akapicie numer %1.\n\n")
                            .arg(i);
            f.write(text.toUtf8());
        }
        MainWindow w;
        w.resize(1680, 1050);
        QVERIFY(w.openProject(dir.path(), first));
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        QTest::qWait(300);
        QScrollBar *side = w.editor()->horizontalScrollBar();
        QVERIFY2(side->maximum() == 0, qPrintable(QString::number(side->maximum())));
        // And again after the window shrinks.
        w.resize(1100, 800);
        QTest::qWait(300);
        QVERIFY2(side->maximum() == 0, qPrintable(QString::number(side->maximum())));
        // And for a second text opened in the shown window.
        w.resize(1680, 1050);
        QTest::qWait(300);
        const QString second = dir.filePath(QStringLiteral("text/drugi.md"));
        QVERIFY(QFile::copy(first, second));
        QVERIFY(w.openFile(second));
        QTest::qWait(300);
        QVERIFY2(side->maximum() == 0, qPrintable(QString::number(side->maximum())));
    }

    // The tiles above the panels: one click arranges the panels for a stage of the work.
    void stagesOfTheWork()
    {
        QTemporaryDir dir;
        QString first;
        QVERIFY(Project::create(dir.path(), nullptr, &first));
        MainWindow w;
        w.resize(1400, 900);
        QVERIFY(w.openProject(dir.path(), first));
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        StagesBar *bar = w.stagesBar();
        QVERIFY(bar->isVisible());
        QCOMPARE(bar->current(), StagesBar::Writing);

        auto tabs = [&w](bool left) {
            const QList<QTabWidget *> all = w.findChildren<QTabWidget *>();
            // The left panel holds the file tree, the right one the preview.
            for (QTabWidget *t : all)
                if ((left && t->indexOf(w.codes()) >= 0) || (!left && t->indexOf(w.preview()) >= 0))
                    return t;
            return static_cast<QTabWidget *>(nullptr);
        };
        QTabWidget *left = tabs(true), *right = tabs(false);
        QVERIFY(left && right);

        bar->tile(StagesBar::Coding)->click();
        QCOMPARE(left->currentWidget(), static_cast<QWidget *>(w.codes()));
        QCOMPARE(right->currentWidget(), static_cast<QWidget *>(w.sourceView()));
        QCOMPARE(bar->current(), StagesBar::Coding);
        bar->tile(StagesBar::Conclusions)->click();
        QCOMPARE(right->currentWidget(), static_cast<QWidget *>(w.claims()));
        bar->tile(StagesBar::Map)->click();
        QCOMPARE(right->currentWidget(), static_cast<QWidget *>(w.map()));
        QCOMPARE(bar->current(), StagesBar::Map);
        bar->tile(StagesBar::Sources)->click();
        QCOMPARE(right->currentWidget(), static_cast<QWidget *>(w.sourceView()));
        QCOMPARE(bar->current(), StagesBar::Sources);

        // Choosing a tab by hand marks the stage it belongs to.
        right->setCurrentWidget(w.preview());
        QCOMPARE(bar->current(), StagesBar::Writing);
        right->setCurrentWidget(w.claims());
        QCOMPARE(bar->current(), StagesBar::Conclusions);

        // A hidden side panel comes back with its stage.
        w.findChild<QSplitter *>()->widget(2)->setVisible(false);
        bar->tile(StagesBar::Writing)->click();
        QVERIFY(w.findChild<QSplitter *>()->widget(2)->isVisible());

        // Export is a menu of the export commands, not a stage.
        QMenu *menu = bar->tile(StagesBar::Export)->menu();
        QVERIFY(menu);
        int commands = 0;
        for (QAction *a : menu->actions())
            commands += a->isSeparator() ? 0 : 1;
        QCOMPARE(commands, 7); // with the check of the work and reading remarks from the reviewed DOCX
        QVERIFY(!bar->tile(StagesBar::Export)->isCheckable());

        // View → Stages of the work hides the row.
        QAction *toggle = nullptr;
        for (QAction *a : w.findChildren<QAction *>())
            if (a->text() == QStringLiteral("&Stages of the work"))
                toggle = a;
        QVERIFY(toggle);
        toggle->setChecked(false);
        QVERIFY(!bar->isVisible());
        toggle->setChecked(true);
        QVERIFY(bar->isVisible());

        // The menu bar hides too, and its shortcut still works without it.
        QAction *menuToggle = nullptr;
        for (QAction *a : w.findChildren<QAction *>())
            if (a->text() == QStringLiteral("&Menu bar"))
                menuToggle = a;
        QVERIFY(menuToggle);
        QVERIFY(w.actions().contains(menuToggle));
        QVERIFY(w.actions().contains(toggle));
        menuToggle->setChecked(false);
        QVERIFY(!w.menuBar()->isVisible());
        QVERIFY(bar->actions().contains(menuToggle)); // right click on the tiles brings it back
        menuToggle->setChecked(true);
        QVERIFY(w.menuBar()->isVisible());
    }

    // The note map sits in the middle of its panel, whole.
    void mapIsCentred()
    {
        QTemporaryDir dir;
        QString first;
        QVERIFY(Project::create(dir.path(), nullptr, &first));
        const QStringList names = {QStringLiteral("01-wstep"), QStringLiteral("02-traktat"), QStringLiteral("03-sceny"),
                                   QStringLiteral("04-jezyk"), QStringLiteral("binarne"), QStringLiteral("postacie")};
        for (const QString &n : names) {
            QFile f(dir.filePath(QStringLiteral("text/%1.md").arg(n)));
            QVERIFY(f.open(QIODevice::WriteOnly));
            QString t = QStringLiteral("# %1\n\n").arg(n);
            for (const QString &m : names)
                if (m != n && (qHash(n + m) % 2))
                    t += QStringLiteral("[[%1]] ").arg(m);
            f.write(t.toUtf8());
        }
        MainWindow w;
        w.resize(1680, 1050);
        QVERIFY(w.openProject(dir.path(), dir.filePath(QStringLiteral("text/02-traktat.md"))));
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        QTest::qWait(300);
        w.openFile(dir.filePath(QStringLiteral("text/03-sceny.md")));
        w.showMap(true);
        QTest::qWait(1500);
        MapView *view = w.map()->view();
        QRectF box;
        for (const LinkGraph::Node &n : view->graph().nodes) {
            const QPointF p = view->screenPosition(n.id);
            box = box.isNull() ? QRectF(p, QSizeF(1, 1)) : box.united(QRectF(p, QSizeF(1, 1)));
        }
        const QRectF area = view->rect();
        QVERIFY2(area.contains(box), qPrintable(QStringLiteral("%1,%2 %3x%4 in %5x%6").arg(box.x()).arg(box.y())
                                                    .arg(box.width()).arg(box.height()).arg(area.width()).arg(area.height())));
        const QPointF off = box.center() - area.center();
        QVERIFY2(qAbs(off.x()) < area.width() * 0.1 && qAbs(off.y()) < area.height() * 0.1,
                 qPrintable(QStringLiteral("off by %1,%2 (box %3x%4 in %5x%6)").arg(off.x()).arg(off.y())
                                .arg(box.width()).arg(box.height()).arg(area.width()).arg(area.height())));
    }
};


QTEST_MAIN(TestMainWindow)
#include "test_mainwindow.moc"
