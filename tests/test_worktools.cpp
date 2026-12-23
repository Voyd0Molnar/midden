// SPDX-License-Identifier: MPL-2.0
// What "@" and "[[" offer, the check of the whole work, dropped files and the text size.
#include "app/MainWindow.h"
#include "check/CheckWindow.h"
#include "editor/Editor.h"
#include "sources/QuoteFinder.h"
#include "vimode/ViMode.h"
#include "Tools.h"

#include <QApplication>
#include <QDialog>
#include <QDir>
#include <QDragEnterEvent>
#include <QFile>
#include <QMimeData>
#include <QPushButton>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QTest>
#include <QTimer>
#include <QTreeWidget>
#include <QWheelEvent>

namespace {

bool write(const QString &path, const QByteArray &bytes)
{
    QFile f(path);
    return QDir().mkpath(QFileInfo(path).path()) && f.open(QIODevice::WriteOnly) && f.write(bytes) == bytes.size();
}

QString kinds(const QList<WorkCheck::Problem> &problems)
{
    QStringList out;
    for (const auto &p : problems)
        out << QStringLiteral("%1:%2").arg(p.kind).arg(p.passage.simplified().left(24));
    return out.join(u'|');
}

} // namespace

class TestWorkTools : public QObject
{
    Q_OBJECT
    QTemporaryDir m_home;

    QString copy(const QTemporaryDir &dir)
    {
        return Tools::copyExample(QStringLiteral(MIDDEN_TEST_DATA) + QStringLiteral("/../../examples/Mill-example"), dir.path(), nullptr);
    }

private slots:
    void initTestCase()
    {
        QVERIFY(m_home.isValid());
        qputenv("XDG_CONFIG_HOME", QFile::encodeName(m_home.filePath(QStringLiteral("config"))));
        qputenv("MIDDEN_MUTE", "1");
        QStandardPaths::setTestModeEnabled(true);
        QCoreApplication::setOrganizationName(QStringLiteral("midden-test"));
    }

    void typingACitation()
    {
        Editor e;
        e.resize(600, 400);
        int asked = 0;
        e.setCompletionProvider([&](bool links) {
            ++asked;
            return links ? QList<Completion>{{"terms", "Terms"}, {"w/work-as-meaning", "◆ Work as meaning"}}
                         : QList<Completion>{{"kant1785", "Kant 1785 · Uzasadnienie"}, {"mill1859", "Mill 1859 · On Liberty"},
                                             {"zolw", "Żółwiński 2001 · Praca"}};
        });
        e.show();
        CompletionList *list = e.completionList();
        QTest::keyClicks(&e, "See [@");
        QVERIFY(list->isVisible());
        QCOMPARE(list->count(), 3);
        QTest::keyClicks(&e, "lib"); // by the title
        QCOMPARE(list->count(), 1);
        QCOMPARE(list->current(), QStringLiteral("mill1859"));
        QTest::keyClick(&e, Qt::Key_Return);
        QCOMPARE(e.toPlainText(), QStringLiteral("See [@mill1859]"));
        QVERIFY(!list->isVisible());
        QTest::keyClicks(&e, ", p. 3"); // the cursor is before the bracket
        QCOMPARE(e.toPlainText(), QStringLiteral("See [@mill1859, p. 3]"));
        QVERIFY(!list->isVisible());
        QCOMPARE(asked, 1);
        // A second source in the same brackets: they are closed already.
        QTest::keyClicks(&e, "; @KA");
        QTest::keyClick(&e, Qt::Key_Tab);
        QCOMPARE(e.toPlainText(), QStringLiteral("See [@mill1859, p. 3; @kant1785]"));
        // Undone in one step.
        e.undo();
        QCOMPARE(e.toPlainText(), QStringLiteral("See [@mill1859, p. 3; @KA]"));

        // Without brackets they are added; letters without their marks are enough.
        e.setPlainText(QString());
        QTest::keyClicks(&e, "@zolwin");
        QCOMPARE(list->current(), QStringLiteral("zolw"));
        QTest::keyClick(&e, Qt::Key_Return);
        QCOMPARE(e.toPlainText(), QStringLiteral("[@zolw]"));

        // Before a word that is there already: it stays. A key being changed is replaced whole.
        e.setPlainText(QStringLiteral("Word and more [@x]"));
        QTest::keyClicks(&e, "[@mill");
        QTest::keyClick(&e, Qt::Key_Return);
        QCOMPARE(e.toPlainText(), QStringLiteral("[@mill1859]Word and more [@x]"));
        e.setPlainText(QStringLiteral("[@kant1785, s. 2]"));
        QTextCursor in = e.textCursor();
        in.setPosition(2);
        e.setTextCursor(in);
        QTest::keyClicks(&e, "mi");
        QCOMPARE(list->isVisible(), true);
        QTest::keyClick(&e, Qt::Key_Return);
        QCOMPARE(e.toPlainText(), QStringLiteral("[@mill1859, s. 2]"));

        // Not an address, not after Esc, and Enter is a new line when nothing fits.
        e.setPlainText(QString());
        QTest::keyClicks(&e, "a@k");
        QVERIFY(!list->isVisible());
        QTest::keyClicks(&e, " @k");
        QVERIFY(list->isVisible());
        QTest::keyClick(&e, Qt::Key_Escape);
        QTest::keyClicks(&e, "a");
        QVERIFY(!list->isVisible());
        QTest::keyClick(&e, Qt::Key_Return);
        QCOMPARE(e.toPlainText(), QStringLiteral("a@k @ka\n"));
        QTest::keyClicks(&e, "@nobody");
        QVERIFY(!list->isVisible());
        // Written out in full: Enter does what it always does.
        QTest::keyClicks(&e, " [@mill1859");
        QVERIFY(!list->isVisible());

        // Arrows choose; moving away closes.
        e.setPlainText(QString());
        QTest::keyClicks(&e, "[@");
        QTest::keyClick(&e, Qt::Key_Down);
        QCOMPARE(list->current(), QStringLiteral("mill1859"));
        QTest::keyClick(&e, Qt::Key_Up);
        QTest::keyClick(&e, Qt::Key_Up);
        QCOMPARE(list->current(), QStringLiteral("zolw"));
        e.moveCursor(QTextCursor::Start);
        QVERIFY(!list->isVisible());
    }

    void typingALink()
    {
        Editor e;
        e.resize(600, 400);
        e.setCompletionProvider([](bool links) {
            return links ? QList<Completion>{{"terms", "Terms of art"}, {"w/work-as-meaning", "◆ Work as meaning"}} : QList<Completion>{};
        });
        e.show();
        QTest::keyClicks(&e, "a [[work as");
        QTest::keyClick(&e, Qt::Key_Return);
        QCOMPARE(e.toPlainText(), QStringLiteral("a [[w/work-as-meaning]]"));
        QTest::keyClicks(&e, " b"); // the cursor is after the link
        QCOMPARE(e.toPlainText(), QStringLiteral("a [[w/work-as-meaning]] b"));
        // Words after an unfinished link stay.
        e.setPlainText(QStringLiteral("x  tail"));
        QTextCursor c = e.textCursor();
        c.setPosition(2);
        e.setTextCursor(c);
        QTest::keyClicks(&e, "[[ter");
        QTest::keyClick(&e, Qt::Key_Return);
        QCOMPARE(e.toPlainText(), QStringLiteral("x [[terms]] tail"));
        // The vi mode, turned on later: the list gets Enter first, normal mode has no list.
        e.setPlainText(QString());
        e.vi()->setEnabled(true);
        QTest::keyClicks(&e, "i[[ter");
        QVERIFY(e.completionList()->isVisible());
        QTest::keyClick(&e, Qt::Key_Return);
        QCOMPARE(e.toPlainText(), QStringLiteral("[[terms]]"));
        QTest::keyClick(&e, Qt::Key_Escape);
        QCOMPARE(e.vi()->mode(), ViMode::Normal);
    }

    void whatTheProjectOffers()
    {
        QTemporaryDir dir;
        MainWindow w;
        QVERIFY(w.openProject(copy(dir)));
        const auto cites = w.completions(false);
        QCOMPARE(cites.first().insert, QStringLiteral("mill1859"));
        QVERIFY2(cites.first().label.contains(QStringLiteral("Mill")), qPrintable(cites.first().label));
        QStringList links;
        for (const Completion &c : w.completions(true))
            links << c.insert;
        QVERIFY2(links.contains(QStringLiteral("terms")), qPrintable(links.join(u' ')));
        QVERIFY(links.contains(QStringLiteral("02-fallibility")));
        QVERIFY(links.contains(QStringLiteral("w/we-can-never-be-sure-that")));
    }

    void pagesOverBreaks()
    {
        QTemporaryDir dir;
        QVERIFY(write(dir.filePath("s.txt"), "First words here and a well-\nknown \xEF\xAC\x81gure of speech that goes on\n17\n\f"
                                             "RUNNING HEAD\nover the page to its very end. Then others."));
        ProjectData::Source s;
        s.key = QStringLiteral("k");
        s.kind = QStringLiteral("pdf");
        s.textFile = QStringLiteral("s.txt");
        s.pageShift = 16;
        const QuoteFinder::Library lib({s}, dir.path());
        auto p = lib.find(QStringLiteral("a well-known figure of speech"));
        QCOMPARE(p.size(), 1);
        QCOMPARE(p.first().page, 17);
        p = lib.find(QStringLiteral("“well-known figure of speech that goes on over the page to its very end”"));
        QCOMPARE(p.size(), 1);
        QCOMPARE(p.first().page, 17);
        QCOMPARE(p.first().lastPage, 18);
        QVERIFY(lib.find(QStringLiteral("a well-known feature of speech")).isEmpty());
        QVERIFY(!QuoteFinder::Library::isEnough(QStringLiteral("„a b c”")));
        QVERIFY(QuoteFinder::Library::isEnough(QStringLiteral("「純粋経験」")));
    }

    void whatIsFound()
    {
        QTemporaryDir dir;
        QVERIFY(write(dir.filePath("src.txt"), "The first page speaks of silence and of noise in cities.\n\fThe second page praises "
                                               "slow and patient reading above all.\n\fA third page ends the book quietly."));
        ProjectData::Source s;
        s.key = QStringLiteral("book");
        s.kind = QStringLiteral("pdf");
        s.textFile = QStringLiteral("src.txt");
        WorkCheck::Input in;
        in.sources = {s};
        in.keys = {QStringLiteral("book"), QStringLiteral("other")};
        in.claims = {QStringLiteral("known")};
        in.root = dir.path();
        in.textDir = dir.filePath(QStringLiteral("text"));
        in.language = QStringLiteral("en");
        QVERIFY(write(dir.filePath("text/note.md"), "# Note\n"));
        const auto run = [&](const char *text) {
            in.texts = {{dir.filePath(QStringLiteral("text/a.md")), QString::fromUtf8(text)}};
            return WorkCheck::run(in);
        };
        // Nothing wrong: right pages, ranges, terms in quotation marks, code, a cited sentence.
        const QList<const char *> fine{
            "He says “speaks of silence and of noise” [@book, p. 1].",
            "He says “slow and patient reading” [@book, pp. 1-3].",
            "He says “slow and patient reading” [@book, p. 1 ff].",
            "A “so called reading” of a “text”.",
            "```\n“five long words in code here” [@nobody] [[nowhere]]\n```\nand `[[nowhere]]`",
            "As [@other, p. 3] has it, “five long words are said here”.",
            "“Five long words are said here,” he writes, and goes on [@other, p. 3].",
            "He ends: “Five long words are said here.” [@other, p. 3] And more.",
            "> Slow and patient reading above all.\n> [@book, p. 2]",
            "> Five long words are quoted here.\n\n[@other, p. 4]",
            "The chapter “Of the Liberty of Thought and Discussion” is long.",
            "[[note]] [[note#x|y]] [[w/known]] [[#here]]",
        };
        for (const char *t : fine)
            QVERIFY2(run(t).isEmpty(), qPrintable(QString::fromUtf8(t) + QStringLiteral(" -> ") + kinds(run(t))));

        const auto one = [&](const char *text, WorkCheck::Kind kind, bool fixable, const QString &detail) {
            const auto p = run(text);
            return p.size() == 1 && p.first().kind == kind && p.first().fixable == fixable && p.first().detail.contains(detail)
                ? QString() : QString::fromUtf8(text) + QStringLiteral(" -> ") + kinds(p) + (p.isEmpty() ? QString() : p.first().detail);
        };
        QCOMPARE(one("He says “slow and patient reading” [@book, p. 3].", WorkCheck::WrongPage, true, "p. 2"), QString());
        QCOMPARE(one("He says “slow and patient reading” [@book].", WorkCheck::NoPage, true, "p. 2"), QString());
        QCOMPARE(one("He says “slow and patient reading above all”. Next one.", WorkCheck::NoCitation, true, "@book, p. 2"), QString());
        QCOMPARE(one("He says “five long words from no source”.", WorkCheck::NoCitation, false, ""), QString());
        QCOMPARE(one("One “five long words from no source”. Two [@book, p. 1].", WorkCheck::NoCitation, false, ""), QString());
        QCOMPARE(one("He says “slow and hasty reading” [@book, p. 2].", WorkCheck::NotInSource, false, "@book"), QString());
        QCOMPARE(one("As in [@nobody, p. 2].", WorkCheck::UnknownKey, false, "@nobody"), QString());
        QCOMPARE(one("See [[nowhere]].", WorkCheck::MissingLink, false, "nowhere"), QString());
        QCOMPARE(one("See [[w/unknown|it]].", WorkCheck::MissingLink, false, "w/unknown"), QString());
        QCOMPARE(one("> Slow and patient reading above all.\n> [@book, p. 3]", WorkCheck::WrongPage, false, "p. 2"), QString());
        // Not imported: nothing to compare with, so nothing is claimed.
        QVERIFY(run("He says “something entirely different” [@other, p. 2].").isEmpty());

        WorkCheck::Problem p;
        p.start = 4;
        p.passage = QStringLiteral("abc");
        QCOMPARE(WorkCheck::locate(p, QStringLiteral("0123abc")), 4);
        QCOMPARE(WorkCheck::locate(p, QStringLiteral("abc 56789 abc")), 0);
        QCOMPARE(WorkCheck::locate(p, QStringLiteral("nothing")), -1);
    }

    void checkingAndCorrecting()
    {
        QTemporaryDir dir;
        const QString root = copy(dir);
        const QString file = root + QStringLiteral("/text/04-own.md");
        QVERIFY(write(file, "He writes “his errors are corrigible” [@mill1859, p. 4] and [[nowhere]].\n"));
        MainWindow w;
        w.resize(1100, 700);
        w.show();
        QVERIFY(w.openProject(root));
        w.checkWork();
        CheckWindow *check = w.checkWindow();
        QVERIFY(check && check->isVisible());
        QTRY_VERIFY(check->againButton()->isEnabled());
        QCOMPARE(check->tree()->topLevelItemCount(), 2);
        QTreeWidgetItem *row = check->tree()->topLevelItem(0)->child(0);
        QCOMPARE(row->text(0), QStringLiteral("04-own.md"));
        // The place is found although the text was edited since.
        QVERIFY(w.openFile(file));
        w.editor()->moveCursor(QTextCursor::Start);
        w.editor()->insertAtCursor(QStringLiteral("A new beginning. "));
        check->tree()->setCurrentItem(row);
        emit check->tree()->itemClicked(row, 0);
        QVERIFY(w.editor()->textCursor().selectedText().startsWith(QStringLiteral("“his errors")));
        QVERIFY(check->fixButton()->isEnabled());
        check->fixButton()->click();
        QVERIFY2(w.editor()->toPlainText().contains(QStringLiteral("corrigible” [@mill1859, p. 2] and")), qPrintable(w.editor()->toPlainText()));
        // Checked again by itself: only the dead link is left.
        QTRY_VERIFY(check->againButton()->isEnabled());
        QCOMPARE(check->tree()->topLevelItemCount(), 1);
        QVERIFY(!check->fixButton()->isEnabled());
        // Another project closes the list.
        QTemporaryDir other;
        QVERIFY(w.openProject(copy(other)));
        QVERIFY(!check->isVisible());
    }

    // The example is what a new user checks first: it should be in order.
    void examplesAreInOrder()
    {
        const QDir examples(QStringLiteral(MIDDEN_TEST_DATA) + QStringLiteral("/../../examples"));
        int found = 0;
        for (const QString &name : examples.entryList(QDir::Dirs | QDir::NoDotAndDotDot)) {
            QTemporaryDir dir;
            MainWindow w;
            QString error;
            const QString root = Tools::copyExample(examples.filePath(name), dir.path(), &error);
            QVERIFY2(!root.isEmpty(), qPrintable(error));
            QVERIFY(w.openProject(root));
            w.checkWork();
            QTRY_VERIFY(w.checkWindow()->againButton()->isEnabled());
            QTreeWidget *tree = w.checkWindow()->tree();
            for (int i = 0; i < tree->topLevelItemCount(); ++i)
                for (int k = 0; k < tree->topLevelItem(i)->childCount(); ++k) {
                    const auto *item = tree->topLevelItem(i)->child(k);
                    qWarning("%s: %s | %s | %s | %s", qPrintable(name), qPrintable(tree->topLevelItem(i)->text(0)), qPrintable(item->text(0)),
                             qPrintable(item->text(1)), qPrintable(item->text(2)));
                }
            found += tree->topLevelItemCount();
        }
        QCOMPARE(found, 0);
    }

    // A copy that fails leaves nothing behind, so that the next try can succeed.
    void exampleCopiedWholeOrNotAtAll()
    {
        QTemporaryDir from, into;
        const QString example = from.path() + QStringLiteral("/Example");
        QVERIFY(QDir().mkpath(example + QStringLiteral("/text")));
        for (const char *name : {"/project.sql", "/text/one.md"}) {
            QFile f(example + QLatin1String(name));
            QVERIFY(f.open(QIODevice::WriteOnly));
            f.write("-- x\n");
        }
        const QString locked = example + QStringLiteral("/text/one.md");
        QFile::setPermissions(locked, {});
        if (QFile f(locked); f.open(QIODevice::ReadOnly))
            QSKIP("Files cannot be made unreadable here");
        QString error;
        QVERIFY(Tools::copyExample(example, into.path(), &error).isEmpty());
        QVERIFY2(error.contains(QStringLiteral("one.md")), qPrintable(error));
        QVERIFY(!QFileInfo::exists(into.path() + QStringLiteral("/Example")));
        QFile::setPermissions(locked, QFile::ReadOwner | QFile::WriteOwner);
        const QString copy = Tools::copyExample(example, into.path(), &error);
        QVERIFY(QFileInfo::exists(copy + QStringLiteral("/project.sql")));
        QVERIFY(QFileInfo::exists(copy + QStringLiteral("/text/one.md")));
    }

    void droppedFiles()
    {
        QTemporaryDir dir;
        const QString root = copy(dir);
        MainWindow w;
        w.resize(1100, 700);
        w.show();
        const auto offer = [&](QWidget *on, const QString &path) {
            QMimeData data;
            data.setUrls({QUrl::fromLocalFile(path)});
            QDragEnterEvent enter(QPoint(5, 5), Qt::CopyAction | Qt::MoveAction, &data, Qt::LeftButton, Qt::NoModifier);
            enter.ignore();
            QApplication::sendEvent(on, &enter);
            return enter.isAccepted() && enter.dropAction() == Qt::CopyAction;
        };
        QVERIFY(offer(&w, root)); // a project
        w.openDropped({root});
        QCOMPARE(w.data()->sources().size(), 1);
        QVERIFY(offer(&w, dir.filePath(QStringLiteral("Book.PDF"))));
        QVERIFY(offer(&w, dir.filePath(QStringLiteral("talk.opus"))));
        QVERIFY(!offer(&w, dir.filePath(QStringLiteral("photo.jpg"))));
        // Over the text it is the window's, not a path to be written in.
        const QString before = w.editor()->toPlainText();
        QVERIFY(offer(w.editor()->viewport(), dir.filePath(QStringLiteral("Book.pdf"))));
        QCOMPARE(w.editor()->toPlainText(), before);
        // The import asks about it, as when it is chosen from the menu.
        const QString pdf = dir.filePath(QStringLiteral("Dropped.pdf"));
        QVERIFY(QFile::copy(root + QStringLiteral("/sources/mill1859.pdf"), pdf));
        QString title;
        QTimer::singleShot(300, this, [&] {
            if (auto *d = qobject_cast<QDialog *>(QApplication::activeModalWidget())) {
                title = QString::fromLatin1(d->metaObject()->className());
                d->reject();
            }
        });
        w.openDropped({pdf});
        QCOMPARE(title, QStringLiteral("ImportDialog"));
        QVERIFY(QFile::exists(pdf));
    }

    void textSize()
    {
        Editor e;
        const qreal usual = e.font().pointSizeF();
        e.setTextSize(3);
        QCOMPARE(e.font().pointSizeF(), usual + 3);
        e.setMonospace(true);
        QCOMPARE(e.textSize(), 3);
        QVERIFY(e.font().pointSizeF() >= 14);
        e.setMonospace(false);
        QWheelEvent wheel(QPointF(5, 5), QPointF(5, 5), {}, QPoint(0, -120), Qt::NoButton, Qt::ControlModifier, Qt::NoScrollPhase, false);
        QApplication::sendEvent(e.viewport(), &wheel);
        QCOMPARE(e.textSize(), 2);
        e.setTextSize(-100);
        QVERIFY(e.font().pointSizeF() >= 6);
        e.setTextSize(0);
        QCOMPARE(e.font().pointSizeF(), usual);
    }
};

QTEST_MAIN(TestWorkTools)
#include "test_worktools.moc"
