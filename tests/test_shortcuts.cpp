// SPDX-License-Identifier: MPL-2.0
// The keys of the commands: changing them, keeping them, and what cannot be given away.
#include "app/MainWindow.h"
#include "app/Shortcuts.h"
#include "coding/CodesPanel.h"
#include "editor/Editor.h"
#include "interviews/PlayerBar.h"
#include "project/Project.h"
#include "sources/SourceView.h"
#include "vimode/ViMode.h"

#include <QAction>
#include <QApplication>
#include <QKeySequenceEdit>
#include <QLabel>
#include <QLineEdit>
#include <QMenu>
#include <QMenuBar>
#include <QMessageBox>
#include <QPushButton>
#include <QSettings>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QTest>
#include <QTimer>
#include <QToolButton>
#include <QTreeWidget>

using Keys = QList<QKeySequence>;

class TestShortcuts : public QObject
{
    Q_OBJECT
    QTemporaryDir m_home;

    static Keys keysOf(const MainWindow &w, const char *id)
    {
        const auto *c = w.shortcuts()->command(QLatin1String(id));
        return c ? c->action->shortcuts() : Keys{QKeySequence(QStringLiteral("F35"))};
    }
    static QVariant saved(const char *id) { return QSettings().value(QStringLiteral("shortcuts/") + QLatin1String(id)); }
    static Keys k(const char *text) { return QKeySequence::listFromString(QLatin1String(text), QKeySequence::PortableText); }

private slots:
    void initTestCase()
    {
        QVERIFY(m_home.isValid());
        qputenv("XDG_CONFIG_HOME", QFile::encodeName(m_home.filePath(QStringLiteral("config"))));
        qputenv("MIDDEN_MUTE", "1");
        QStandardPaths::setTestModeEnabled(true);
        QCoreApplication::setOrganizationName(QStringLiteral("midden-test"));
        QCoreApplication::setApplicationName(QStringLiteral("shortcuts"));
        QSettings().clear();
    }
    void cleanup() { QSettings().clear(); }
    void cleanupTestCase() { QSettings().clear(); }

    void everyCommandHasAName()
    {
        MainWindow w;
        QStringList ids, fixed;
        for (const auto &c : w.shortcuts()->commands()) {
            QVERIFY2(!ids.contains(c.id()), qPrintable(c.id()));
            ids << c.id();
            if (c.fixed)
                fixed << c.id();
            QVERIFY2(!w.shortcuts()->isChanged(c), qPrintable(c.id()));
            // No two commands share a key to begin with.
            for (const QKeySequence &key : c.usual)
                QVERIFY2(!w.shortcuts()->owner(key, &c), qPrintable(c.id() + u' ' + key.toString()));
        }
        QCOMPARE(fixed, (QStringList{"edit.undo", "edit.redo", "edit.cut", "edit.copy", "edit.paste", "edit.selectAll"}));
        // A command with keys but no name would be missing from the window.
        std::function<void(QMenu *)> walk = [&](QMenu *menu) {
            for (QAction *a : menu->actions()) {
                if (a->menu())
                    walk(a->menu());
                else if (!a->shortcuts().isEmpty())
                    QVERIFY2(!a->objectName().isEmpty(), qPrintable(a->text()));
            }
        };
        for (QAction *top : w.menuBar()->actions())
            walk(top->menu());
        QVERIFY(ids.size() > 60);
    }

    void changedKeysWorkAndStay()
    {
        QTemporaryDir dir;
        QString first;
        QVERIFY(Project::create(dir.path(), nullptr, &first));
        {
            MainWindow w;
            QVERIFY(w.openProject(dir.path(), first));
            w.show();
            QVERIFY(QTest::qWaitForWindowActive(&w));
            w.editor()->setFocus();
            int larger = w.editor()->textSize();
            QVERIFY(w.shortcuts()->set(*w.shortcuts()->command("view.larger"), k("Ctrl+Alt+P")));
            QTest::keyClick(w.editor(), Qt::Key_P, Qt::ControlModifier | Qt::AltModifier);
            QCOMPARE(w.editor()->textSize(), larger + 1);
            QTest::keyClick(w.editor(), Qt::Key_Equal, Qt::ControlModifier); // the usual one no more
            QCOMPARE(w.editor()->textSize(), larger + 1);
            QCOMPARE(saved("view.larger").toString(), QStringLiteral("Ctrl+Alt+P"));
            // Taking a key: the command that had two keeps the other one.
            QVERIFY(w.shortcuts()->set(*w.shortcuts()->command("file.newProject"), k("F9")));
            QCOMPARE(keysOf(w, "interview.play"), k("Ctrl+Space"));
            QVERIFY(w.shortcuts()->set(*w.shortcuts()->command("project.zotero"), {}));
            QVERIFY(saved("project.zotero").isValid() && saved("project.zotero").toString().isEmpty());
        }
        MainWindow w;
        QCOMPARE(keysOf(w, "view.larger"), k("Ctrl+Alt+P"));
        QCOMPARE(keysOf(w, "file.newProject"), k("F9"));
        QCOMPARE(keysOf(w, "interview.play"), k("Ctrl+Space"));
        QCOMPARE(keysOf(w, "project.zotero"), Keys());
        QCOMPARE(keysOf(w, "file.save"), Keys{QKeySequence(QKeySequence::Save)});
        w.shortcuts()->restoreAll();
        QCOMPARE(keysOf(w, "interview.play"), k("F9; Ctrl+Space"));
        QCOMPARE(keysOf(w, "file.newProject"), Keys());
        QVERIFY(!saved("view.larger").isValid() && !saved("project.zotero").isValid());
    }

    void settingsWrittenByHand()
    {
        QSettings s;
        s.setValue("shortcuts/view.larger", "A");              // would stop the letter
        s.setValue("shortcuts/view.smaller", "Ctrl+C");        // the text's
        s.setValue("shortcuts/view.usualSize", "Ctrl+J");
        s.setValue("shortcuts/view.monospace", "Ctrl+J; F10"); // given twice
        s.setValue("shortcuts/view.files", "nonsense+");
        s.setValue("shortcuts/view.menuBar", "");              // must keep a key
        s.setValue("shortcuts/edit.copy", "F11");
        s.setValue("shortcuts/help.about", "Ctrl+E");          // a usual key of another command
        s.setValue("shortcuts/no.such", "F12");
        s.sync();
        MainWindow w;
        QCOMPARE(keysOf(w, "view.larger"), k("Ctrl++; Ctrl+="));
        QCOMPARE(keysOf(w, "view.smaller"), k("Ctrl+-"));
        const Keys usual = keysOf(w, "view.usualSize"), mono = keysOf(w, "view.monospace");
        QCOMPARE(usual.contains(k("Ctrl+J").first()) + mono.contains(k("Ctrl+J").first()), 1);
        QVERIFY(mono.contains(k("F10").first()));
        QCOMPARE(keysOf(w, "view.files"), k("Ctrl+1"));
        QCOMPARE(keysOf(w, "view.menuBar"), k("Ctrl+Shift+M"));
        QCOMPARE(keysOf(w, "edit.copy"), w.shortcuts()->command("edit.copy")->usual);
        QCOMPARE(keysOf(w, "help.about"), k("Ctrl+E"));
        QCOMPARE(keysOf(w, "file.exportDocx"), Keys());
    }

    void menuBarAlwaysComesBack()
    {
        {
            QSettings s;
            s.setValue("shortcuts/help.about", "Ctrl+Shift+M");
        }
        MainWindow w;
        QCOMPARE(keysOf(w, "view.menuBar"), k("Ctrl+Shift+M"));
        QCOMPARE(keysOf(w, "help.about"), Keys());
        QVERIFY(!w.shortcuts()->set(*w.shortcuts()->command("view.menuBar"), {}));
        QVERIFY(!w.shortcuts()->set(*w.shortcuts()->command("help.about"), k("Ctrl+Shift+M")));
        QVERIFY(w.shortcuts()->set(*w.shortcuts()->command("view.menuBar"), k("F6")));
        QVERIFY(w.shortcuts()->set(*w.shortcuts()->command("help.about"), k("Ctrl+Shift+M")));
    }

    void keysWorkWithoutTheMenuBar()
    {
        QTemporaryDir dir;
        QString first;
        QVERIFY(Project::create(dir.path(), nullptr, &first));
        MainWindow w;
        QVERIFY(w.openProject(dir.path(), first));
        w.show();
        QVERIFY(QTest::qWaitForWindowActive(&w));
        w.editor()->setFocus();
        const int size = w.editor()->textSize();
        QTest::keyClick(w.editor(), Qt::Key_Equal, Qt::ControlModifier);
        QCOMPARE(w.editor()->textSize(), size + 1); // once, not twice
        QTest::keyClick(w.editor(), Qt::Key_M, Qt::ControlModifier | Qt::ShiftModifier);
        QVERIFY(!w.menuBar()->isVisible());
        QTest::keyClick(w.editor(), Qt::Key_Equal, Qt::ControlModifier);
        QCOMPARE(w.editor()->textSize(), size + 2);
        QTest::keyClick(w.editor(), Qt::Key_M, Qt::ControlModifier | Qt::ShiftModifier);
        QVERIFY(w.menuBar()->isVisible());
    }

    void theWindow()
    {
        MainWindow w;
        ShortcutsDialog d(w.shortcuts(), true);
        d.show();
        QVERIFY(!d.keyEdit()->isEnabled() && !d.takeButton()->isVisible());
        d.select("interview.code");
        QVERIFY(d.keyEdit()->isEnabled() && !d.usualButton()->isEnabled());
        QCOMPARE(d.keyEdit()->keySequence(), k("Ctrl+K").first());

        // Pressed as a user presses them.
        const auto press = [&](Qt::Key key, Qt::KeyboardModifiers mods) {
            d.keyEdit()->setFocus();
            QWidget *field = d.keyEdit()->focusProxy() ? d.keyEdit()->focusProxy() : d.keyEdit();
            QTest::keyClick(field, key, mods);
        };
        press(Qt::Key_J, Qt::ControlModifier);
        QTRY_COMPARE(keysOf(w, "interview.code"), k("Ctrl+J"));
        QVERIFY(d.message().contains(QStringLiteral("now has")));
        QCOMPARE(d.tree()->currentItem()->text(1), Shortcuts::shown(k("Ctrl+J")));
        QVERIFY(d.usualButton()->isEnabled());

        // Keys that cannot be given: nothing changes, and the reason is said.
        press(Qt::Key_B, Qt::NoModifier);
        QTRY_VERIFY2(d.message().contains(QStringLiteral("needed for writing")), qPrintable(d.message()));
        press(Qt::Key_C, Qt::ControlModifier);
        QTRY_VERIFY2(d.message().contains(QStringLiteral("in the text itself")), qPrintable(d.message()));
        press(Qt::Key_F, Qt::AltModifier);
#ifdef Q_OS_MACOS // no letters underlined there, and Option writes
        QTRY_VERIFY2(d.message().contains(QStringLiteral("needed for writing")), qPrintable(d.message()));
#else
        QTRY_VERIFY2(d.message().contains(QStringLiteral("opens a menu")), qPrintable(d.message()));
#endif
        d.select("interview.code");
        press(Qt::Key_M, Qt::ControlModifier | Qt::ShiftModifier);
        QTRY_VERIFY2(d.message().contains(QStringLiteral("needs keys of its own")), qPrintable(d.message()));
        QVERIFY(!d.takeButton()->isVisible());
        QCOMPARE(keysOf(w, "interview.code"), k("Ctrl+J"));

        // A key in use: only when the user says so.
        press(Qt::Key_L, Qt::ControlModifier);
        QTRY_VERIFY(d.takeButton()->isVisible());
        QVERIFY2(d.message().contains(QStringLiteral("Evidence for a conclusion")), qPrintable(d.message()));
        QCOMPARE(keysOf(w, "conclusions.evidence"), k("Ctrl+L"));
        d.takeButton()->click();
        QCOMPARE(keysOf(w, "interview.code"), k("Ctrl+L"));
        QCOMPARE(keysOf(w, "conclusions.evidence"), Keys());
        QVERIFY(!d.takeButton()->isVisible());
        // The usual keys of the one that lost them ask in the same way.
        d.select("conclusions.evidence");
        QVERIFY(!d.noneButton()->isEnabled());
        d.usualButton()->click();
        QVERIFY(d.takeButton()->isVisible());
        d.takeButton()->click();
        QCOMPARE(keysOf(w, "conclusions.evidence"), k("Ctrl+L"));
        QCOMPARE(keysOf(w, "interview.code"), Keys());
        // Another command chosen meanwhile: the question is gone.
        d.select("interview.code");
        press(Qt::Key_L, Qt::ControlModifier);
        QTRY_VERIFY(d.takeButton()->isVisible());
        d.select("file.save");
        QVERIFY(!d.takeButton()->isVisible());
        d.takeButton()->click();
        QCOMPARE(keysOf(w, "conclusions.evidence"), k("Ctrl+L"));

        // The vi mode has its own keys with Ctrl; on a Mac that is the Control key, not Command.
#ifdef Q_OS_MACOS
        press(Qt::Key_R, Qt::MetaModifier);
#else
        press(Qt::Key_D, Qt::ControlModifier);
#endif
        QTRY_VERIFY2(d.message().contains(QStringLiteral("vi mode")), qPrintable(d.message()));
        d.noneButton()->click();
        QCOMPARE(keysOf(w, "file.save"), Keys());

        d.select("edit.copy");
        QVERIFY(!d.keyEdit()->isEnabled() && !d.noneButton()->isEnabled());

        // Typing in the filter does not hide the command for good, and finds keys too.
        d.filter()->setText(QStringLiteral("zotero"));
        int shown = 0;
        for (QTreeWidgetItemIterator it(d.tree()); *it; ++it)
            shown += !(*it)->isHidden() && !(*it)->data(0, Qt::UserRole).isNull();
        QVERIFY(shown >= 1 && shown <= 2);
        d.filter()->clear();

        const auto answer = [](QMessageBox::StandardButton b) {
            QTimer::singleShot(0, [b] {
                if (auto *box = qobject_cast<QMessageBox *>(QApplication::activeModalWidget()))
                    box->button(b)->click();
            });
        };
        answer(QMessageBox::No);
        d.allButton()->click();
        QCOMPARE(keysOf(w, "file.save"), Keys());
        answer(QMessageBox::Yes);
        d.allButton()->click();
        for (const auto &c : w.shortcuts()->commands())
            QVERIFY2(!w.shortcuts()->isChanged(c), qPrintable(c.id()));
        QSettings s;
        s.beginGroup("shortcuts");
        QVERIFY2(s.allKeys().isEmpty(), qPrintable(s.allKeys().join(u' ')));
    }

    void closedWhileTheFieldIsInUse()
    {
        MainWindow w;
        {
            ShortcutsDialog d(w.shortcuts(), false);
            d.show();
            QVERIFY(QTest::qWaitForWindowActive(&d));
            d.select("interview.code");
            d.keyEdit()->setFocus();
            QWidget *field = d.keyEdit()->focusProxy() ? d.keyEdit()->focusProxy() : d.keyEdit();
            QTest::keyClick(field, Qt::Key_J, Qt::ControlModifier);
            const QString said = d.message();
            QVERIFY(said.contains(QStringLiteral("now has")));
            // The field repeats itself after a second and when it is left.
            QTest::qWait(1200);
            QCOMPARE(d.message(), said);
            QTest::keyClick(field, Qt::Key_L, Qt::ControlModifier);
            QVERIFY(d.takeButton()->isVisible());
            d.takeButton()->setFocus();
            QTest::qWait(50);
            QVERIFY(d.takeButton()->isVisible());
            d.keyEdit()->setFocus();
        }
        QCOMPARE(keysOf(w, "interview.code"), k("Ctrl+J"));
        QCOMPARE(keysOf(w, "conclusions.evidence"), k("Ctrl+L"));
        QAction cjk(QStringLiteral("ファイル(&F)…"));
        QMenuBar bar;
        QMenu *menu = bar.addMenu(QStringLiteral("編集(&E)"));
        cjk.setObjectName(QStringLiteral("x"));
        menu->addAction(&cjk);
        Shortcuts s(&bar, QString());
        QCOMPARE(s.commands().first().name, QStringLiteral("ファイル"));
        QCOMPARE(s.commands().first().group, QStringLiteral("編集"));
    }

    void textsNameThePresentKeys()
    {
        MainWindow w;
        const auto hint = [&] {
            for (QLabel *l : w.findChild<CodesPanel *>()->findChildren<QLabel *>())
                if (l->text().contains(QStringLiteral("to code them")))
                    return l->text();
            return QString();
        };
        QVERIFY(hint().contains(QStringLiteral("Ctrl+K")));
        QCOMPARE(w.player()->backButton()->toolTip(), QStringLiteral("Back 5 seconds (F7)"));
        // The player in the source panel does not answer to these keys.
        QCOMPARE(w.sourceView()->player()->backButton()->toolTip(), QStringLiteral("Back 5 seconds"));
        QVERIFY(w.shortcuts()->set(*w.shortcuts()->command("interview.code"), k("F4")));
        QVERIFY2(hint().contains(QStringLiteral("press F4 to")), qPrintable(hint()));
        QVERIFY(w.shortcuts()->set(*w.shortcuts()->command("interview.back"), {}));
        QCOMPARE(w.player()->backButton()->toolTip(), QStringLiteral("Back 5 seconds"));
        QVERIFY(w.shortcuts()->set(*w.shortcuts()->command("project.import"), {}));
        QVERIFY2(w.editor()->placeholderText().contains(QStringLiteral("“Import a source")), qPrintable(w.editor()->placeholderText()));
        // Longer keys are not mistaken for shorter ones, and the rest is left alone.
        QCOMPARE(Shortcuts::inText(QStringLiteral("（Ctrl+K）Ctrl+Shift+K, Ctrl+Kx, Ctrl+click")),
                 QStringLiteral("（F4）Ctrl+Shift+K, Ctrl+Kx, Ctrl+click"));
        w.shortcuts()->restoreAll();
        QVERIFY(hint().contains(QStringLiteral("Ctrl+K")));
    }

    void viKeys()
    {
#ifdef Q_OS_MACOS
        QVERIFY(ViMode::takes(k("Meta+D").first()) && !ViMode::takes(k("Ctrl+D").first()));
#else
        QVERIFY(ViMode::takes(k("Ctrl+D").first()));
#endif
        QVERIFY(!ViMode::takes(k("Ctrl+K").first()) && !ViMode::takes(k("F9").first()) && !ViMode::takes({}));
    }
};

QTEST_MAIN(TestShortcuts)
#include "test_shortcuts.moc"
