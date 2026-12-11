// SPDX-License-Identifier: MIT
#include "ViMode.h"

#include <QPlainTextEdit>
#include <QSignalSpy>
#include <QTest>

class TestViMode : public QObject
{
    Q_OBJECT

    struct Fixture {
        QPlainTextEdit edit;
        ViMode vi{&edit};
        Fixture(const QString &text, int cursor = 0)
        {
            edit.setPlainText(text);
            QTextCursor c = edit.textCursor();
            c.setPosition(cursor);
            edit.setTextCursor(c);
            vi.setEnabled(true);
        }
        QString run(const QString &keys)
        {
            vi.feed(keys);
            return edit.toPlainText();
        }
        int pos() const { return edit.textCursor().position(); }
    };

private slots:
    void edits_data()
    {
        QTest::addColumn<QString>("text");
        QTest::addColumn<int>("cursor");
        QTest::addColumn<QString>("keys");
        QTest::addColumn<QString>("expected");

        QTest::newRow("dw") << "hello world" << 0 << "dw" << "world";
        QTest::newRow("dw polish") << QString::fromUtf8("zażółć gęślą jaźń") << 0 << "dw"
                                   << QString::fromUtf8("gęślą jaźń");
        QTest::newRow("dw last word keeps newline") << "one two\nthree" << 4 << "dw" << "one \nthree";
        QTest::newRow("cw") << "hello world" << 0 << "cwbye<Esc>" << "bye world";
        QTest::newRow("ce") << "hello world" << 0 << "ceyo<Esc>" << "yo world";
        QTest::newRow("x") << "abc" << 1 << "x" << "ac";
        QTest::newRow("3x") << "abcdef" << 1 << "3x" << "aef";
        QTest::newRow("X") << "abc" << 2 << "X" << "ac";
        QTest::newRow("dd") << "a\nb\nc" << 2 << "dd" << "a\nc";
        QTest::newRow("dd last line") << "a\nb\nc" << 4 << "dd" << "a\nb";
        QTest::newRow("2dd") << "a\nb\nc\nd" << 2 << "2dd" << "a\nd";
        QTest::newRow("d2j") << "a\nb\nc\nd" << 0 << "d2j" << "d";
        QTest::newRow("yyp") << "a\nb" << 0 << "yyp" << "a\na\nb";
        QTest::newRow("yyP") << "a\nb" << 2 << "yyP" << "a\nb\nb";
        QTest::newRow("ddp swaps lines") << "a\nb" << 0 << "ddp" << "b\na";
        QTest::newRow("xp swaps chars") << "ab" << 0 << "xp" << "ba";
        QTest::newRow("D") << "hello world" << 5 << "D" << "hello";
        QTest::newRow("C") << "hello world" << 6 << "Cthere<Esc>" << "hello there";
        QTest::newRow("ciw") << "one two three" << 5 << "ciwTWO<Esc>" << "one TWO three";
        QTest::newRow("daw") << "one two three" << 5 << "daw" << "one three";
        QTest::newRow("daw last word") << "one two" << 5 << "daw" << "one";
        QTest::newRow("diw") << "one two three" << 5 << "diw" << "one  three";
        QTest::newRow("di(") << "f(a, b) x" << 3 << "di(" << "f() x";
        QTest::newRow("da(") << "f(a, b) x" << 3 << "da(" << "f x";
        QTest::newRow("ci\"") << "say \"hi there\" now" << 7 << "ci\"bye<Esc>" << "say \"bye\" now";
        QTest::newRow("da\"") << "say \"hi\" now" << 6 << "da\"" << "say  now";
        QTest::newRow("dis") << "First one. Second one. Third." << 13 << "dis" << "First one.  Third.";
        QTest::newRow("das") << "First one. Second one. Third." << 13 << "das" << "First one. Third.";
        QTest::newRow("dap") << "p1 a\np1 b\n\np2" << 0 << "dap" << "p2";
        QTest::newRow("dip") << "p1 a\np1 b\n\np2" << 0 << "dip" << "\np2";
        QTest::newRow("d}") << "a b\nc\n\nd" << 0 << "d}" << "\nd";
        QTest::newRow("dt.") << "keep this. rest" << 0 << "dt." << ". rest";
        QTest::newRow("df.") << "keep this. rest" << 0 << "df." << " rest";
        QTest::newRow("d$") << "abc def" << 3 << "d$" << "abc";
        QTest::newRow("d0") << "abc def" << 4 << "d0" << "def";
        QTest::newRow("dG") << "a\nb\nc" << 2 << "dG" << "a";
        QTest::newRow("dgg") << "a\nb\nc" << 2 << "dgg" << "c";
        QTest::newRow("i") << "ac" << 1 << "ib<Esc>" << "abc";
        QTest::newRow("a") << "ac" << 0 << "ab<Esc>" << "abc";
        QTest::newRow("A") << "abc" << 0 << "A!<Esc>" << "abc!";
        QTest::newRow("I") << "  abc" << 4 << "I-<Esc>" << "  -abc";
        QTest::newRow("o") << "a\nc" << 0 << "ob<Esc>" << "a\nb\nc";
        QTest::newRow("O") << "a\nc" << 2 << "Ob<Esc>" << "a\nb\nc";
        QTest::newRow("3i") << "" << 0 << "3iab<Esc>" << "ababab";
        QTest::newRow("insert backspace") << "" << 0 << "iabc<BS>d<Esc>" << "abd";
        QTest::newRow("r") << "abc" << 1 << "rX" << "aXc";
        QTest::newRow("3r") << "abcd" << 0 << "3rz" << "zzzd";
        QTest::newRow("J") << "one\n  two" << 0 << "J" << "one two";
        QTest::newRow("3J") << "a\nb\nc" << 0 << "3J" << "a b c";
        QTest::newRow("~") << "abc" << 0 << "~~" << "ABc";
        QTest::newRow("gUiw") << "make loud now" << 6 << "gUiw" << "make LOUD now";
        QTest::newRow("guu") << "ABC DEF" << 0 << "guu" << "abc def";
        QTest::newRow("dot repeats dw") << "a b c d" << 0 << "dw." << "c d";
        QTest::newRow("dot repeats ciw") << "x y" << 0 << "ciwz<Esc>w." << "z z";
        QTest::newRow("dot repeats A") << "a\nb" << 0 << "A;<Esc>j." << "a;\nb;";
        QTest::newRow("undo") << "hello world" << 0 << "dwu" << "hello world";
        QTest::newRow("redo") << "hello world" << 0 << "dwu<C-r>" << "world";
        QTest::newRow("visual d") << "hello world" << 0 << "vlld" << "lo world";
        QTest::newRow("visual e d") << "hello world" << 0 << "ved" << " world";
        QTest::newRow("visual line d") << "a\nb\nc" << 2 << "Vd" << "a\nc";
        QTest::newRow("visual line jd") << "a\nb\nc" << 0 << "Vjd" << "c";
        QTest::newRow("visual iw c") << "one two" << 4 << "viwcX<Esc>" << "one X";
        QTest::newRow("visual U") << "one two" << 0 << "veU" << "ONE two";
        QTest::newRow("visual y then P") << "ab" << 0 << "vyP" << "aab";
        QTest::newRow("search then x") << "abc def ghi" << 0 << "/gh<CR>x" << "abc def hi";
        QTest::newRow("search backward") << "aa bb aa" << 7 << "?aa<CR>x" << "aa bb a";
        QTest::newRow("n") << "x1 x2 x3" << 0 << "/x<CR>nx" << "x1 x2 3";
        QTest::newRow("star") << "word other word" << 0 << "*x" << "word other ord";
        QTest::newRow(":s") << "a a\na a" << 0 << ":s/a/b/<CR>" << "b a\na a";
        QTest::newRow(":s g") << "a a\na a" << 0 << ":s/a/b/g<CR>" << "b b\na a";
        QTest::newRow(":%s g") << "a a\na a" << 0 << ":%s/a/b/g<CR>" << "b b\nb b";
        QTest::newRow(":%s groups") << "Jan Kowalski" << 0 << ":%s/(\\w+) (\\w+)/\\2, \\1/<CR>"
                                    << "Kowalski, Jan";
        QTest::newRow("register clipboard-free yank") << "abc" << 0 << "\"ayl$p" << "abca";
        QTest::newRow("count motion") << "a b c d" << 0 << "3wx" << "a b c ";
        QTest::newRow("e motion") << "abc def" << 0 << "ex" << "ab def";
        QTest::newRow("b motion") << "abc def" << 6 << "bx" << "abc ef";
        QTest::newRow("percent") << "(a (b) c)" << 0 << "%x" << "(a (b) c";
        QTest::newRow("semicolon") << "a,b,c,d" << 0 << "f,;x" << "a,bc,d";
        QTest::newRow("gg G") << "a\nb\nc" << 0 << "Gx" << "a\nb\n";
        QTest::newRow("j keeps column") << "abcd\nxy\nefgh" << 3 << "jjx" << "abcd\nxy\nefg";
    }

    void edits()
    {
        QFETCH(QString, text);
        QFETCH(int, cursor);
        QFETCH(QString, keys);
        QFETCH(QString, expected);
        Fixture f(text, cursor);
        QCOMPARE(f.run(keys), expected);
        QCOMPARE(f.vi.mode(), ViMode::Normal);
    }

    void cursorStaysOnLastChar()
    {
        Fixture f(QStringLiteral("abc"), 0);
        f.vi.feed(QStringLiteral("$"));
        QCOMPARE(f.pos(), 2);
        f.vi.feed(QStringLiteral("l"));
        QCOMPARE(f.pos(), 2);
    }

    void escapeMovesLeft()
    {
        Fixture f(QStringLiteral("abc"), 0);
        f.vi.feed(QStringLiteral("A<Esc>"));
        QCOMPARE(f.pos(), 2);
    }

    void exCommandsEmitSignals()
    {
        Fixture f(QStringLiteral("x"), 0);
        QSignalSpy write(&f.vi, &ViMode::writeRequested);
        QSignalSpy quit(&f.vi, &ViMode::quitRequested);
        f.vi.feed(QStringLiteral(":w<CR>"));
        QCOMPARE(write.count(), 1);
        f.vi.feed(QStringLiteral(":wq<CR>"));
        QCOMPARE(write.count(), 2);
        QCOMPARE(quit.count(), 1);
    }

    void commandLineShowsTyping()
    {
        Fixture f(QStringLiteral("x"), 0);
        QSignalSpy spy(&f.vi, &ViMode::commandLineChanged);
        f.vi.feed(QStringLiteral(":wq"));
        QCOMPARE(spy.last().first().toString(), QStringLiteral(":wq"));
        f.vi.feed(QStringLiteral("<Esc>"));
        QCOMPARE(spy.last().first().toString(), QString());
        QCOMPARE(f.vi.mode(), ViMode::Normal);
    }

    void disableRestoresInsertBehaviour()
    {
        Fixture f(QStringLiteral("abc"), 0);
        f.vi.setEnabled(false);
        QTest::keyClicks(&f.edit, QStringLiteral("x"));
        QCOMPARE(f.edit.toPlainText(), QStringLiteral("xabc"));
    }

    void realKeyEvents()
    {
        Fixture f(QStringLiteral("hello world"), 0);
        QTest::keyClicks(&f.edit, QStringLiteral("dw"));
        QCOMPARE(f.edit.toPlainText(), QStringLiteral("world"));
        QTest::keyClicks(&f.edit, QStringLiteral("iok "));
        QTest::keyClick(&f.edit, Qt::Key_Escape);
        QCOMPARE(f.edit.toPlainText(), QStringLiteral("ok world"));
        QCOMPARE(f.vi.mode(), ViMode::Normal);
        QTest::keyClick(&f.edit, Qt::Key_Period); // repeat the insert
        QCOMPARE(f.edit.toPlainText(), QStringLiteral("okok  world"));
    }
};

QTEST_MAIN(TestViMode)
#include "test_vimode.moc"
