// SPDX-License-Identifier: MPL-2.0
#include "app/MainWindow.h"
#include "editor/Editor.h"
#include "project/Project.h"

#include <QApplication>
#include <QFile>
#include <QSignalSpy>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QTest>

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
private:
    QTemporaryDir m_home;
};

QTEST_MAIN(TestMainWindow)
#include "test_mainwindow.moc"
