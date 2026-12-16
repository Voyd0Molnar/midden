// SPDX-License-Identifier: MPL-2.0
// Stage 6: the version history. Word and paragraph comparison, versions, marks and
// variants on a real (local) repository, and taking a paragraph back in the window.
#include "app/MainWindow.h"
#include "editor/Editor.h"
#include "history/Diff.h"
#include "history/History.h"
#include "history/HistoryDialog.h"
#include "project/Project.h"

#include <QApplication>
#include <QDir>
#include <QFile>
#include <QListWidget>
#include <QSettings>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QTest>
#include <QTextBrowser>

namespace {

void writeFile(const QString &path, const QString &text)
{
    QDir().mkpath(QFileInfo(path).absolutePath());
    QFile f(path);
    QVERIFY(f.open(QIODevice::WriteOnly));
    f.write(text.toUtf8());
}

QString readFile(const QString &path)
{
    QFile f(path);
    return f.open(QIODevice::ReadOnly) ? QString::fromUtf8(f.readAll()) : QString();
}

QString apply(QString text, const Diff::Edit &e)
{
    return text.replace(e.position, e.length, e.text);
}

} // namespace

class TestHistory : public QObject
{
    Q_OBJECT

private slots:
    void initTestCase()
    {
        QStandardPaths::setTestModeEnabled(true);
        QSettings::setDefaultFormat(QSettings::IniFormat);
        QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, m_settings.path());
        // libgit2 reads the user's git settings; the tests use their own.
        qputenv("HOME", m_settings.path().toUtf8());
        qputenv("XDG_CONFIG_HOME", m_settings.path().toUtf8());
        qputenv("GIT_CONFIG_NOSYSTEM", "1");
    }

    void words()
    {
        const auto pieces = Diff::words(QStringLiteral("Praca była dla mnie sensem."),
                                        QStringLiteral("Praca była dla nas sensem życia."));
        QString removed, added, same;
        for (const Diff::Piece &p : pieces)
            (p.kind == Diff::Piece::Removed ? removed : p.kind == Diff::Piece::Added ? added : same) += p.text;
        QCOMPARE(removed, QStringLiteral("mnie"));
        QCOMPARE(added, QStringLiteral("nas życia"));
        // Neighbouring changes are one struck-out and one added stretch.
        const auto joined = Diff::words(QStringLiteral("było przede wszystkim utratą zarobku"),
                                        QStringLiteral("było utratą czegoś więcej niż zarobku"));
        QCOMPARE(joined.size(), 4);
        QCOMPARE(joined.at(1).text, QStringLiteral("przede wszystkim utratą"));
        QCOMPARE(joined.at(2).text, QStringLiteral("utratą czegoś więcej niż"));
        QVERIFY(same.startsWith(QStringLiteral("Praca była dla ")));
    }

    void paragraphsAndRestore()
    {
        const QString old = QStringLiteral("Wstęp do rozdziału.\n\nAnna bała się zwolnień.\n\nKoniec.\n");
        // Changed, removed and added paragraphs.
        const QString now = QStringLiteral("Wstęp do rozdziału.\n\nAnna bardzo bała się zwolnień w stoczni.\n\nNowy akapit o czymś zupełnie innym.\n");
        const QList<Diff::Block> blocks = Diff::paragraphs(old, now);
        QList<Diff::Block> changes;
        for (const Diff::Block &b : blocks)
            if (b.kind != Diff::Block::Same)
                changes << b;
        QCOMPARE(changes.size(), 3);
        QCOMPARE(changes.at(0).kind, Diff::Block::Changed);
        QCOMPARE(now.mid(changes.at(0).newStart, changes.at(0).newEnd - changes.at(0).newStart),
                 QStringLiteral("Anna bardzo bała się zwolnień w stoczni."));

        // Taking back the changed paragraph puts the old words in its place only.
        QCOMPARE(apply(now, Diff::restore(old, now, changes.at(0))),
                 QStringLiteral("Wstęp do rozdziału.\n\nAnna bała się zwolnień.\n\nNowy akapit o czymś zupełnie innym.\n"));
        // Each kind, applied to the text as it is: the result is the old text in the end.
        QString text = now;
        for (int guard = 0; guard < 10; ++guard) {
            const QList<Diff::Block> left = Diff::paragraphs(old, text);
            auto it = std::find_if(left.begin(), left.end(), [](const Diff::Block &b) { return b.kind != Diff::Block::Same; });
            if (it == left.end())
                break;
            text = apply(text, Diff::restore(old, text, *it));
        }
        QCOMPARE(text.trimmed(), old.trimmed());
        // A paragraph gone at the very start comes back before the rest.
        const QString cut = QStringLiteral("Anna bała się zwolnień.\n\nKoniec.\n");
        const auto first = Diff::paragraphs(old, cut).first();
        QCOMPARE(first.kind, Diff::Block::Removed);
        QCOMPARE(apply(cut, Diff::restore(old, cut, first)), old);
        QVERIFY(Diff::paragraphs(old, old).size() == 3);
    }

    void versionsMarksAndVariants()
    {
        QTemporaryDir dir;
        const QString root = dir.path() + QStringLiteral("/projekt");
        QVERIFY(Project::create(root, nullptr));
        writeFile(root + QStringLiteral("/text/rozdzial.md"), QStringLiteral("Pierwsza wersja.\n"));
        writeFile(root + QStringLiteral("/sources/ksiazka.pdf"), QStringLiteral("%PDF-1.4 big"));
        writeFile(root + QStringLiteral("/sources/W03.opus"), QStringLiteral("audio"));
        writeFile(root + QStringLiteral("/sources/W03.txt"), QStringLiteral("0:00 Anna: Dzień dobry.\n"));
        writeFile(root + QStringLiteral("/project.sql"), QStringLiteral("-- data\n"));

        History h(root);
        QVERIFY(!h.exists());
        QVERIFY(!h.isOn());
        QString error;
        QVERIFY2(h.turnOn(&error), qPrintable(error));
        QVERIFY(h.exists() && h.isOn());
        QVERIFY(QFileInfo(root + QStringLiteral("/.git")).isDir());
        QCOMPARE(h.currentVariant(), QStringLiteral("main"));
        // Texts, transcripts and data are kept; recordings and PDFs stay out.
        const QList<History::Version> first = h.versions();
        QCOMPARE(first.size(), 1);
        const QStringList files = h.filesAt(first.first().id);
        QVERIFY(files.contains(QStringLiteral("text/rozdzial.md")));
        QVERIFY(files.contains(QStringLiteral("sources/W03.txt")));
        QVERIFY(files.contains(QStringLiteral("project.sql")));
        QVERIFY(files.contains(QStringLiteral(".gitignore")));
        QVERIFY(!files.contains(QStringLiteral("sources/ksiazka.pdf")));
        QVERIFY(!files.contains(QStringLiteral("sources/W03.opus")));
        QVERIFY(!h.hasChanges());

        // Nothing changed: no new version.
        QCOMPARE(h.saveVersion(QStringLiteral("Bez zmian"), false, &error), first.first().id);
        QCOMPARE(h.versions().size(), 1);

        writeFile(root + QStringLiteral("/text/rozdzial.md"), QStringLiteral("Druga wersja.\n"));
        writeFile(root + QStringLiteral("/text/inny.md"), QStringLiteral("Inny tekst.\n"));
        QVERIFY(h.hasChanges());
        QVERIFY(!h.saveVersion(QString(), true, &error).isEmpty());
        QVERIFY(h.versions().first().automatic);
        QCOMPARE(h.versions().first().message, History::automaticMessage());
        writeFile(root + QStringLiteral("/text/inny.md"), QStringLiteral("Inny tekst, poprawiony.\n"));
        QFile::remove(root + QStringLiteral("/text/rozdzial.md")); // deleted files leave the next version
        QVERIFY(!h.saveVersion(QStringLiteral("Poprawki"), false, &error).isEmpty());
        QCOMPARE(h.versions().size(), 3);
        // Only the versions that changed the file.
        QCOMPARE(h.versions({}, QStringLiteral("text/inny.md")).size(), 2);
        QCOMPARE(h.versions({}, QStringLiteral("text/rozdzial.md")).size(), 3);
        bool found = true;
        h.fileAt(h.versions().first().id, QStringLiteral("text/rozdzial.md"), &found);
        QVERIFY(!found);
        QCOMPARE(QString::fromUtf8(h.fileAt(h.versions().at(1).id, QStringLiteral("text/rozdzial.md"), &found)),
                 QStringLiteral("Druga wersja.\n"));
        QVERIFY(found);

        // A mark, with the user's words.
        writeFile(root + QStringLiteral("/text/inny.md"), QStringLiteral("Do oddania.\n"));
        QVERIFY2(h.mark(QStringLiteral("Dla promotora, rozdział 2"), &error), qPrintable(error));
        QVERIFY(h.mark(QStringLiteral("Dla promotora, rozdział 2"), &error)); // the same name twice
        QCOMPARE(h.versions().first().marks.size(), 2);
        QCOMPARE(h.versions().first().marks.first(), QStringLiteral("Dla promotora, rozdział 2"));
        QCOMPARE(History::refName(QStringLiteral("Dla promotora, rozdział 2")), QStringLiteral("dla-promotora-rozdzial-2"));

        // A variant: its own files, the other variant untouched.
        QVERIFY2(h.newVariant(QStringLiteral("Wersja krótsza"), &error), qPrintable(error));
        QCOMPARE(h.currentVariant(), QStringLiteral("wersja-krotsza"));
        writeFile(root + QStringLiteral("/text/inny.md"), QStringLiteral("Krótko.\n"));
        QVERIFY2(h.switchVariant(QStringLiteral("main"), &error), qPrintable(error));
        QCOMPARE(readFile(root + QStringLiteral("/text/inny.md")), QStringLiteral("Do oddania.\n"));
        QVERIFY(QFile::exists(root + QStringLiteral("/sources/ksiazka.pdf"))); // ignored files stay
        const QList<History::Variant> variants = h.variants();
        QCOMPARE(variants.size(), 2);
        auto shorter = std::find_if(variants.begin(), variants.end(), [](const History::Variant &v) { return !v.current; });
        QCOMPARE(shorter->label, QStringLiteral("Wersja krótsza"));
        // The other variant's file is readable without switching.
        const QString tip = h.versions(shorter->name, {}, 1).first().id;
        QCOMPARE(QString::fromUtf8(h.fileAt(tip, QStringLiteral("text/inny.md"))), QStringLiteral("Krótko.\n"));
        QVERIFY(h.switchVariant(shorter->name, &error));
        QCOMPARE(readFile(root + QStringLiteral("/text/inny.md")), QStringLiteral("Krótko.\n"));

        // Turned off: the history stays, the switch remembers.
        h.turnOff();
        QVERIFY(h.exists() && !h.isOn());
        QVERIFY(!History(root).isOn());
        QVERIFY(History(root).exists());
    }

    void projectInsideAnotherRepository()
    {
        // A project in a folder that is itself under git: MIDDEN never writes into that one.
        QTemporaryDir dir;
        History outer(dir.path());
        QString error;
        QVERIFY(outer.turnOn(&error));
        const QString root = dir.path() + QStringLiteral("/thesis");
        QVERIFY(Project::create(root, nullptr));
        History inner(root);
        QVERIFY(!inner.exists());
        QVERIFY(inner.turnOn(&error));
        QVERIFY(QFileInfo(root + QStringLiteral("/.git")).isDir());
    }

    void takeBackInTheWindow()
    {
        QTemporaryDir dir;
        const QString root = dir.path() + QStringLiteral("/projekt");
        QString first;
        QVERIFY(Project::create(root, nullptr, &first));
        writeFile(first, QStringLiteral("Wstęp.\n\nAnna bała się zwolnień.\n"));
        MainWindow w;
        QVERIFY(w.openProject(root, first));
        QVERIFY(w.history() && !w.history()->isOn());
        QVERIFY(w.setHistoryOn(true));
        QVERIFY(w.history()->isOn());

        // Writing, then a version, then more writing.
        w.editor()->selectAll();
        w.editor()->insertPlainText(QStringLiteral("Wstęp.\n\nAnna bardzo bała się zwolnień w stoczni.\n"));
        QVERIFY(w.saveVersion(QStringLiteral("Dłużej")));
        QCOMPARE(w.history()->versions().size(), 2);
        w.editor()->selectAll();
        w.editor()->insertPlainText(QStringLiteral("Wstęp.\n\nAnna bała się.\n\nNowy akapit.\n"));

        HistoryDialog dialog(w.history(), QStringLiteral("text/draft.md"),
                             [&w](const QString &f) { return w.currentText(f); });
        QObject::connect(&dialog, &HistoryDialog::restoreRequested, &w, &MainWindow::applyRestore);
        QCOMPARE(dialog.versionList()->count(), 2);
        QCOMPARE(dialog.versionList()->currentRow(), 0);
        QCOMPARE(dialog.blocks().size(), 2);
        QVERIFY(dialog.browser()->toHtml().contains(QStringLiteral("line-through")));
        dialog.restoreBlock(0);
        QCOMPARE(w.editor()->toPlainText(), QStringLiteral("Wstęp.\n\nAnna bardzo bała się zwolnień w stoczni.\n\nNowy akapit.\n"));
        QCOMPARE(dialog.blocks().size(), 1); // the comparison follows the text
        // One Ctrl+Z takes the paragraph back out again.
        w.editor()->undo();
        QCOMPARE(w.editor()->toPlainText(), QStringLiteral("Wstęp.\n\nAnna bała się.\n\nNowy akapit.\n"));
        // The first version, the whole file.
        dialog.versionList()->setCurrentRow(1);
        dialog.restoreFile();
        QCOMPARE(w.editor()->toPlainText(), QStringLiteral("Wstęp.\n\nAnna bała się zwolnień.\n"));
        QCOMPARE(readFile(first), w.editor()->toPlainText()); // saved

        // A variant from the window: the editor follows the files.
        QString error;
        QVERIFY(w.history()->newVariant(QStringLiteral("Inna"), &error));
        w.editor()->selectAll();
        w.editor()->insertPlainText(QStringLiteral("Całkiem inaczej.\n"));
        QVERIFY(w.switchVariant(QStringLiteral("main")));
        QCOMPARE(w.editor()->toPlainText(), QStringLiteral("Wstęp.\n\nAnna bała się zwolnień.\n"));
        QVERIFY(w.switchVariant(QStringLiteral("inna")));
        QCOMPARE(w.editor()->toPlainText(), QStringLiteral("Całkiem inaczej.\n"));
    }

private:
    QTemporaryDir m_settings;
};

QTEST_MAIN(TestHistory)
#include "test_history.moc"
