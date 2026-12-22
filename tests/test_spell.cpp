// SPDX-License-Identifier: MPL-2.0
// Spelling, the right-click menus and the start screen.
#include "app/MainWindow.h"
#include "app/WelcomePage.h"
#include "editor/Editor.h"
#include "project/Project.h"
#include "project/ProjectData.h"
#include "sources/QuoteFinder.h"
#include "sources/SourceView.h"
#include "spell/SpellChecker.h"
#include "Tools.h"

#include <QApplication>
#include <QClipboard>
#include <QFile>
#include <QMenu>
#include <QPushButton>
#include <QScrollBar>
#include <QStandardPaths>
#include <QStatusBar>
#include <QTemporaryDir>
#include <QTest>
#include <QTimer>

namespace {

class FakeDictionary : public SpellDictionary
{
public:
    explicit FakeDictionary(const QStringList &known) : m_known(known) {}
    bool check(const QString &word) override
    {
        ++asked;
        return m_known.contains(word) || m_known.contains(word.toLower());
    }
    QStringList suggest(const QString &word) override
    {
        QStringList out;
        for (const QString &k : m_known)
            if (k.left(2) == word.left(2))
                out << k;
        return out;
    }
    static inline int asked = 0;

private:
    QStringList m_known;
};

SpellDictionaries fake(const QStringList &known)
{
    SpellDictionaries d;
    d.push_back(std::make_unique<FakeDictionary>(known));
    return d;
}

QStringList wordsOf(const QString &text, Prose::Kind kind = Prose::Kind::Markdown)
{
    QStringList out;
    Prose::State state;
    for (const QString &line : text.split(u'\n'))
        for (const Prose::Word &w : Prose::words(line, &state, kind))
            out << line.mid(w.start, w.length);
    return out;
}

bool write(const QString &path, const QByteArray &bytes)
{
    QFile f(path);
    return f.open(QIODevice::WriteOnly) && f.write(bytes) == bytes.size();
}

QAction *action(QMenu *menu, const QString &text)
{
    for (QAction *a : menu->actions())
        if (a->text().remove(u'&') == text)
            return a;
    return nullptr;
}

} // namespace

class TestSpell : public QObject
{
    Q_OBJECT
    QTemporaryDir m_home;

    QString example() { return QStringLiteral(MIDDEN_TEST_DATA) + QStringLiteral("/../../examples/Mill-example"); }

    void select(Editor *e, const QString &words)
    {
        const int at = int(e->toPlainText().indexOf(words));
        QVERIFY2(at >= 0, qPrintable(words));
        QTextCursor c(e->document());
        c.setPosition(at);
        c.setPosition(at + int(words.size()), QTextCursor::KeepAnchor);
        e->setTextCursor(c);
    }
    QPoint placeOf(Editor *e, const QString &words)
    {
        QTextCursor c(e->document());
        c.setPosition(int(e->toPlainText().indexOf(words)) + 2);
        e->setTextCursor(c);
        e->ensureCursorVisible();
        return e->cursorRect(c).center();
    }

private slots:
    void initTestCase()
    {
        QVERIFY(m_home.isValid());
        qputenv("XDG_CONFIG_HOME", QFile::encodeName(m_home.filePath(QStringLiteral("config"))));
        qputenv("MIDDEN_MUTE", "1");
        QStandardPaths::setTestModeEnabled(true);
        QCoreApplication::setOrganizationName(QStringLiteral("midden-test"));

        // A Polish dictionary in ISO 8859-2, as the system's often are, and an English one.
        const QString dicts = m_home.filePath(QStringLiteral("dicts"));
        QVERIFY(QDir().mkpath(dicts));
        QVERIFY(write(dicts + QStringLiteral("/pl_PL.aff"), "SET ISO8859-2\nTRY aeio\xb3\xf3\nREP 1\nREP u \xf3\n"));
        QVERIFY(write(dicts + QStringLiteral("/pl_PL.dic"), "3\ng\xf3ra\n\xbf\xf3\xb3w\nPolska\n"));
        QVERIFY(write(dicts + QStringLiteral("/en_GB.aff"), "SET UTF-8\nTRY esianrtolcdugmphbyfvkwz\n"));
        QVERIFY(write(dicts + QStringLiteral("/en_GB.dic"), "2\ncolour\ndon't\n"));
        QVERIFY(write(dicts + QStringLiteral("/en_US.aff"), "SET UTF-8\n"));
        QVERIFY(write(dicts + QStringLiteral("/en_US.dic"), "1\ncolor\n"));
        qputenv("MIDDEN_DICTIONARIES", QFile::encodeName(dicts));
    }

    void whatIsProse()
    {
        QCOMPARE(wordsOf(QStringLiteral("One *two* `code` $x_i$ three-four don’t")),
                 (QStringList{"One", "two", "three-four", "don’t"}));
        QCOMPARE(wordsOf(QStringLiteral("---\ntitle: Abc\n---\nword\n---\nmore")), (QStringList{"word", "more"}));
        QCOMPARE(wordsOf(QStringLiteral("a\n```latex\ncode\n~~~\n```\nb")), (QStringList{"a", "b"}));
        QCOMPARE(wordsOf(QStringLiteral("one $$ x\ny\nz $$ two")), (QStringList{"one", "two"}));
        QCOMPARE(wordsOf(QStringLiteral("> quoted block\nown")), (QStringList{"own"}));
        // The words of a source are left alone; words in marks without a citation are not.
        QCOMPARE(wordsOf(QStringLiteral("He says “olde wordes” [@mill1859, p. 2] and “mine”.")),
                 (QStringList{"He", "says", "and", "mine"}));
        QCOMPARE(wordsOf(QStringLiteral("see [[notes/terms|the note]] and [text](http://a.b/c) x[^1] https://a.b/cde")),
                 (QStringList{"see", "and", "text", "x"}));
        QCOMPARE(wordsOf(QStringLiteral("\\emph{word} <b>bold</b>")), (QStringList{"word", "bold"}));
        QCOMPARE(wordsOf(QStringLiteral("[00:01:02] Anna: tak"), Prose::Kind::Transcript), (QStringList{"Anna", "tak"}));
        QCOMPARE(wordsOf(QStringLiteral("$5 and $6 @x"), Prose::Kind::Plain), (QStringList{"5", "and", "6"}));
        // The state after a skipped line is the one after a read line.
        const QStringList lines{"---", "a: b", "---", "$$ x", "$$ y", "```", "$$", "```", "z"};
        Prose::State read, skipped;
        for (const QString &l : lines) {
            Prose::words(l, &read, Prose::Kind::Markdown);
            Prose::skipLine(l, &skipped, Prose::Kind::Markdown);
            QCOMPARE(skipped.yaml, read.yaml);
            QCOMPARE(skipped.math, read.math);
            QCOMPARE(skipped.fence, read.fence);
        }
    }

    void mistakesAndCache()
    {
        SpellChecker s;
        s.setLanguage(QStringLiteral("en"));
        s.setDictionaries(fake({"good", "word", "well"}));
        Prose::State state;
        const QString line = QStringLiteral("Good wrod NATO x 3rd слово well-wrod so\u00adft");
        QStringList found;
        for (const auto &w : s.mistakes(line, &state, Prose::Kind::Markdown))
            found << line.mid(w.start, w.length);
        QCOMPARE(found, (QStringList{"wrod", "wrod", "so\u00adft"}));
        const int asked = FakeDictionary::asked;
        s.mistakes(line, &state, Prose::Kind::Markdown);
        QCOMPARE(FakeDictionary::asked, asked);
        QVERIFY(!SpellChecker::isLanguageSupported(QStringLiteral("zh_CN")));
        QVERIFY(!SpellChecker::isLanguageSupported(QStringLiteral("ja")));
    }

    void ownWords()
    {
        QTemporaryDir dir;
        const QString file = dir.filePath(QStringLiteral("dictionary.txt"));
        SpellChecker s;
        s.setLanguage(QStringLiteral("pl"));
        s.setDictionaries(fake({"tak"}));
        s.setWordsFile(file);
        QVERIFY(!s.isCorrect(QStringLiteral("hermeneuta")));
        QVERIFY(s.addWord(QStringLiteral("hermeneuta")));
        QVERIFY(s.addWord(QStringLiteral("Żmudź")));
        QVERIFY(s.addWord(QStringLiteral("Żmudź"))); // once is enough
        QVERIFY(s.isCorrect(QStringLiteral("Hermeneuta")));
        QVERIFY(s.isCorrect(QStringLiteral("Żmudź")));
        QVERIFY(!s.isCorrect(QStringLiteral("żmudź")));
        QFile f(file);
        QVERIFY(f.open(QIODevice::ReadOnly));
        QCOMPARE(QString::fromUtf8(f.readAll()), QStringLiteral("hermeneuta\nŻmudź\n"));
        f.close();
        SpellChecker again;
        again.setLanguage(QStringLiteral("pl"));
        again.setDictionaries(fake({}));
        again.setWordsFile(file);
        QVERIFY(again.isOwnWord(QStringLiteral("Hermeneuta")));
        QVERIFY(again.removeWord(QStringLiteral("Hermeneuta")));
        QVERIFY(!again.isCorrect(QStringLiteral("hermeneuta")));
        // A folder that cannot be written: said, and nothing half done.
        s.setWordsFile(dir.filePath(QStringLiteral("no/such/dictionary.txt")));
        QString error;
        QVERIFY(!s.addWord(QStringLiteral("nowe"), &error));
        QVERIFY(!error.isEmpty());
        QVERIFY(!s.isOwnWord(QStringLiteral("nowe")));
    }

    void systemDictionaries()
    {
#if defined(Q_OS_WIN) || defined(Q_OS_MACOS)
        SpellChecker s;
        s.setLanguage(QStringLiteral("en"));
        if (!s.isAvailable())
            QSKIP("no English dictionary on this computer");
        QVERIFY(s.isCorrect(QStringLiteral("quotation")));
        QVERIFY(!s.isCorrect(QStringLiteral("quottation")));
        QVERIFY(s.suggestions(QStringLiteral("quottation")).contains(QStringLiteral("quotation")));
        // Every language of the menu opens, or says it has no dictionary.
        for (const char *code : {"pl", "ru", "da", "de", "fr", "en", "ja"}) {
            s.setLanguage(QLatin1String(code));
            qInfo("%s: %s", code, s.isAvailable() ? "available" : "no dictionary");
            // One that lets everything pass is no dictionary.
            const QString nonsense = qstrcmp(code, "ru") == 0 ? QStringLiteral("щзхъфыжц") : QStringLiteral("qzxwvkjq");
            QVERIFY2(!s.isAvailable() || !s.isCorrect(nonsense), code);
        }
        s.setLanguage(QStringLiteral("pl"));
        if (s.isAvailable())
            QVERIFY(s.isCorrect(QStringLiteral("góra")));
#else
        SpellChecker s;
        s.setLanguage(QStringLiteral("pl"));
        QVERIFY(s.isAvailable());
        QVERIFY(s.isCorrect(QStringLiteral("Żółw")));
        QVERIFY(s.isCorrect(QStringLiteral("góra")));
        QVERIFY(!s.isCorrect(QStringLiteral("gura")));
        QVERIFY(!s.isCorrect(QStringLiteral("façade"))); // a letter the encoding does not have
        QVERIFY(s.suggestions(QStringLiteral("gura")).contains(QStringLiteral("góra")));
        s.setLanguage(QStringLiteral("en"));
        QVERIFY(s.isCorrect(QStringLiteral("colour")));
        QVERIFY(s.isCorrect(QStringLiteral("color")));
        QVERIFY(s.isCorrect(QStringLiteral("don’t")));
        QVERIFY(!s.isCorrect(QStringLiteral("colur")));
        s.setLanguage(QStringLiteral("ja"));
        QVERIFY(!s.isAvailable());
#endif
    }

    void underlines()
    {
        Editor e;
        e.resize(500, 300);
        SpellChecker s;
        s.setLanguage(QStringLiteral("en"));
        s.setDictionaries(fake({"good", "word", "line"}));
        QTemporaryDir dir;
        s.setWordsFile(dir.filePath(QStringLiteral("dictionary.txt")));
        e.setPlainText(QStringLiteral("good wrod\n\n") + QStringLiteral("line good\n\n").repeated(300) + QStringLiteral("lnie"));
        e.setSpelling(&s);
        e.show();
        QTRY_COMPARE(e.misspelled(), (QList<QPair<int, int>>{{5, 9}}));
        // Only what is in view is looked at.
        e.verticalScrollBar()->setValue(e.verticalScrollBar()->maximum());
        QTRY_COMPARE(e.misspelled().size(), 1);
        QTRY_VERIFY(e.misspelled().first().first > 1000);
        e.verticalScrollBar()->setValue(0);
        QTRY_COMPARE(e.misspelled(), (QList<QPair<int, int>>{{5, 9}}));

        // The menu corrects, as one step to undo.
        QScopedPointer<QMenu> menu(e.buildMenu(placeOf(&e, QStringLiteral("wrod"))));
        QVERIFY(action(menu.data(), QStringLiteral("Cut")) || menu->actions().size() > 5);
        // "wo" is not "wr": this dictionary has nothing like it.
        QVERIFY(action(menu.data(), QStringLiteral("No suggestions")));
        action(menu.data(), QStringLiteral("Add “wrod” to the project’s dictionary"))->trigger();
        QTRY_VERIFY(e.misspelled().isEmpty());
        menu.reset(e.buildMenu(placeOf(&e, QStringLiteral("wrod"))));
        action(menu.data(), QStringLiteral("Remove “wrod” from the project’s dictionary"))->trigger();
        QTRY_COMPARE(e.misspelled().size(), 1);
        s.setDictionaries(fake({"good", "word", "wrap", "line"}));
        menu.reset(e.buildMenu(placeOf(&e, QStringLiteral("wrod"))));
        action(menu.data(), QStringLiteral("wrap"))->trigger();
        QVERIFY(e.toPlainText().startsWith(QStringLiteral("good wrap\n")));
        e.undo();
        QVERIFY(e.toPlainText().startsWith(QStringLiteral("good wrod\n")));
        QTRY_COMPARE(e.misspelled().size(), 1);
        e.setSpelling(nullptr);
        QVERIFY(e.misspelled().isEmpty());
        QVERIFY(e.extraSelections().isEmpty());
        // Underlining is not an edit.
        e.document()->setModified(false);
        e.setSpelling(&s);
        QVERIFY(!e.document()->isModified());
    }

    void toggleAround()
    {
        Editor e;
        e.setPlainText(QStringLiteral("a word here"));
        select(&e, QStringLiteral("word"));
        e.toggleAround(QStringLiteral("**"), QStringLiteral("**"));
        QCOMPARE(e.toPlainText(), QStringLiteral("a **word** here"));
        QCOMPARE(e.textCursor().selectedText(), QStringLiteral("word"));
        e.toggleAround(QStringLiteral("*"), QStringLiteral("*")); // bold and italics, not bold taken apart
        QCOMPARE(e.toPlainText(), QStringLiteral("a ***word*** here"));
        e.undo();
        select(&e, QStringLiteral("word"));
        e.toggleAround(QStringLiteral("**"), QStringLiteral("**"));
        QCOMPARE(e.toPlainText(), QStringLiteral("a word here"));
        select(&e, QStringLiteral("a word here"));
        e.toggleAround(QStringLiteral("*"), QStringLiteral("*"));
        e.toggleAround(QStringLiteral("*"), QStringLiteral("*"));
        QCOMPARE(e.toPlainText(), QStringLiteral("a word here"));
    }

    void giveThePage()
    {
        QTemporaryDir dir;
        QString error;
        const QString root = Tools::copyExample(example(), dir.path(), &error);
        QVERIFY2(!root.isEmpty(), qPrintable(error));
        MainWindow w;
        w.resize(1200, 800);
        w.show();
        QVERIFY(w.openProject(root));
        const QString file = root + QStringLiteral("/text/own.md");
        QVERIFY(write(file, "He writes “his errors are\ncorrigible” and more.\n\n"
                            "Then: Wrong opinions and practices [...] gradually yield to fact and argument.\n\n"
                            "As he puts it “It is as noxious, or more noxious” [@mill1859, p. 4].\n\n"
                            "Nothing of this is in the source at all.\n"));
        QVERIFY(w.openFile(file));
        Editor *e = w.editor();
        const auto cite = [&](const QString &words) {
            select(e, words);
            const QTextCursor c = e->textCursor();
            return w.citeQuotation(c.selectionStart(), c.selectionEnd());
        };
        // Selected without its marks: the citation goes after the closing one.
        QVERIFY(cite(QStringLiteral("his errors are\ncorrigible")));
        QVERIFY2(e->toPlainText().contains(QStringLiteral("corrigible” [@mill1859, p. 2] and")), qPrintable(e->toPlainText()));
        // Again: already right, nothing written twice.
        const QString before = e->toPlainText();
        QVERIFY(cite(QStringLiteral("his errors are\ncorrigible")));
        QCOMPARE(e->toPlainText(), before);
        // An omission.
        QVERIFY(cite(QStringLiteral("Wrong opinions and practices [...] gradually yield to fact and argument")));
        QVERIFY(e->toPlainText().contains(QStringLiteral("argument [@mill1859, p. 2].")));
        // A wrong page is corrected in place.
        QVERIFY(cite(QStringLiteral("“It is as noxious, or more noxious”")));
        QVERIFY2(e->toPlainText().contains(QStringLiteral("noxious” [@mill1859, p. 1].")), qPrintable(e->toPlainText()));
        QVERIFY(!e->toPlainText().contains(QStringLiteral("p. 4")));
        const QString all = e->toPlainText();
        QVERIFY(!cite(QStringLiteral("Nothing of this is in the source")));
        QVERIFY(!cite(QStringLiteral("all")));
        QCOMPARE(e->toPlainText(), all);

        // What the menu offers, and that it does it.
        select(e, QStringLiteral("Nothing of this"));
        QScopedPointer<QMenu> menu(e->buildMenu(e->cursorRect().center()));
        QVERIFY(action(menu.data(), QStringLiteral("Give the page: find these words in the sources")));
        action(menu.data(), QStringLiteral("New conclusion from these words"))->trigger();
        QCOMPARE(w.data()->claims().last().text, QStringLiteral("Nothing of this"));
        QVERIFY(e->toPlainText().contains(QStringLiteral("Nothing of this [[w/")));
        menu.reset(e->buildMenu(placeOf(e, QStringLiteral("@mill1859, p. 1"))));
        QVERIFY(action(menu.data(), QStringLiteral("Open the source here")));
        QVERIFY(action(menu.data(), QStringLiteral("Check the page of this quotation")));
    }

    void sourceMenu()
    {
        QTemporaryDir dir;
        QString error;
        const QString root = Tools::copyExample(example(), dir.path(), &error);
        MainWindow w;
        w.resize(1200, 800);
        w.show();
        QVERIFY(w.openProject(root));
        const QString file = root + QStringLiteral("/text/own.md");
        QVERIFY(write(file, "Start "));
        QVERIFY(w.openFile(file));
        w.editor()->moveCursor(QTextCursor::End);
        w.openCitation(QStringLiteral("mill1859"), 2, {});
        SourceView *view = w.sourceView();
        QTRY_COMPARE(view->currentKey(), QStringLiteral("mill1859"));
        QScopedPointer<QMenu> menu(w.buildSourceMenu());
        action(menu.data(), QStringLiteral("Copy the citation"))->trigger();
        QCOMPARE(QApplication::clipboard()->text(), QStringLiteral("[@mill1859, p. 2]"));

        view->showText(true);
        QPlainTextEdit *text = view->textView();
        const QString words = QStringLiteral("his errors are corrigible");
        const int at = int(text->toPlainText().indexOf(words));
        QVERIFY(at > 0);
        QTextCursor c(text->document());
        c.setPosition(at);
        c.setPosition(at + int(words.size()), QTextCursor::KeepAnchor);
        text->setTextCursor(c);
        const auto fragments = w.data()->fragments().size();
        menu.reset(w.buildSourceMenu());
        action(menu.data(), QStringLiteral("Copy with the citation"))->trigger();
        QCOMPARE(QApplication::clipboard()->text(), QStringLiteral("“his errors are corrigible” [@mill1859, p. 2]"));
        QCOMPARE(w.data()->fragments().size(), fragments);
        action(menu.data(), QStringLiteral("Quote in the text, with the page"))->trigger();
        QCOMPARE(w.editor()->toPlainText().trimmed(), QStringLiteral("Start “his errors are corrigible” [@mill1859, p. 2]"));
        QCOMPARE(w.data()->fragments().size(), fragments + 1);
    }

    void startScreen()
    {
        MainWindow w;
        w.resize(1280, 800);
        w.show();
        auto *page = w.findChild<WelcomePage *>();
        QVERIFY(page && page->isVisible());
        QVERIFY(!StepCard::explanation(StagesBar::Sources).isEmpty());
        // Every card has room for its words.
        for (int width : {1280, 900, 560}) {
            w.resize(width, 800);
            QTest::qWait(30);
            for (int s = StagesBar::Sources; s <= StagesBar::Export; ++s) {
                StepCard *card = page->step(StagesBar::Stage(s));
                QVERIFY2(card->height() >= card->heightForWidth(card->width()), qPrintable(QString::number(width)));
            }
        }
        // With a project the page comes back from the Help menu, and a step leads into it.
        QTemporaryDir dir;
        QString error;
        QVERIFY(w.openProject(Tools::copyExample(example(), dir.path(), &error)));
        QVERIFY(!page->isVisible());
        w.showWelcome();
        QVERIFY(page->isVisible());
        page->step(StagesBar::Conclusions)->click();
        QVERIFY(!page->isVisible());
        w.showWelcome();
        QVERIFY(w.openFile(dir.filePath(QStringLiteral("Mill-example/text/03-persecution.md"))));
        QVERIFY(!page->isVisible());
    }
};

QTEST_MAIN(TestSpell)
#include "test_spell.moc"
