// SPDX-License-Identifier: MPL-2.0
// What a right click offers in the text and in a source, and the spelling switch.
#include "MainWindow.h"

#include "claims/Claims.h"
#include "coding/Picker.h"
#include "editor/Editor.h"
#include "interviews/PlayerBar.h"
#include "interviews/Transcript.h"
#include "search/SearchPanel.h"
#include "sources/Citations.h"
#include "sources/QuoteFinder.h"
#include "sources/SourceView.h"
#include "sources/SourcesPanel.h"
#include "spell/SpellChecker.h"

#include <QAction>
#include <QApplication>
#include <QClipboard>
#include <QLocale>
#include <QMenu>
#include <QPlainTextEdit>
#include <QStatusBar>
#include <QTabWidget>

namespace {

QString place(const QString &lang, const QString &key, int page, qint64 time)
{
    return time >= 0 ? QStringLiteral("@%1 %2").arg(key, Transcript::formatShort(time))
                     : QStringLiteral("@%1, %2").arg(key, Citations::pageLocator(lang, page));
}

} // namespace

// --- the text ------------------------------------------------------------------

void MainWindow::addEditorMenu(QMenu *menu, const QPoint &viewportPos)
{
    if (!m_project.isOpen() || m_file.isEmpty())
        return;
    const QTextCursor c = m_editor->textCursor();
    const bool selection = c.hasSelection();
    const QString words = c.selectedText().simplified();

    if (!m_transcriptKey.isEmpty()) {
        if (selection) {
            menu->addAction(tr("&Code the selection…"), this, &MainWindow::codeSelection);
            menu->addAction(tr("&Evidence for a conclusion…"), this, &MainWindow::evidenceForSelection);
            menu->addAction(tr("Search the project for these words"), this, [this, words] { searchFor(words); });
        }
        const int at = m_editor->cursorForPosition(viewportPos).position();
        menu->addAction(tr("Play from here"), this, [this, at] { emit m_editor->transcriptClicked(at); });
        return;
    }

    if (selection) {
        const int start = c.selectionStart(), end = c.selectionEnd();
        menu->addAction(tr("Give the page: find these words in the sources"), this,
                        [this, start, end] { citeQuotation(start, end); });
        menu->addAction(tr("Search the project for these words"), this, [this, words] { searchFor(words); });
        menu->addAction(tr("New conclusion from these words"), this, [this, words, end] {
            ProjectData::Claim claim;
            claim.text = words;
            QString error;
            if (!m_data->saveClaim(claim, &error)) {
                statusBar()->showMessage(error, 6000);
                return;
            }
            QTextCursor after(m_editor->document());
            after.setPosition(end);
            m_editor->setTextCursor(after);
            insertClaimReference(claim.id);
        });
        const QString raw = c.selectedText();
        if (raw.size() <= 80 && !raw.contains(QChar::ParagraphSeparator) && !raw.contains(u'[') && !raw.contains(u']'))
            menu->addAction(tr("Link to a note"), this,
                            [this] { m_editor->toggleAround(QStringLiteral("[["), QStringLiteral("]]")); });
        QMenu *format = menu->addMenu(tr("Format"));
        format->addAction(tr("Italics"), this, [this] { m_editor->toggleAround(QStringLiteral("*"), QStringLiteral("*")); });
        format->addAction(tr("Bold"), this, [this] { m_editor->toggleAround(QStringLiteral("**"), QStringLiteral("**")); });
        format->addAction(tr("Quotation marks"), this, [this] {
            const auto [open, close] = Citations::quoteMarks(textLanguage());
            m_editor->toggleAround(open, close);
        });
        return;
    }

    const QString text = m_editor->toPlainText();
    const int at = m_editor->cursorForPosition(viewportPos).position();
    Citations::Citation citation;
    Citations::Item item;
    QString quote, link;
    if (m_editor->citationAt(viewportPos, &item, &quote) && Citations::citationAt(text, at, &citation)) {
        menu->addAction(tr("Open the source here"), this,
                        [this, item, quote] { openCitation(item.key, item.page, quote, item.time); });
        qsizetype start = -1;
        if (!Citations::quoteBefore(text, citation.start, &start).isEmpty() && start >= 0)
            menu->addAction(tr("Check the page of this quotation"), this,
                            [this, start, end = citation.start] { citeQuotation(int(start), int(end)); });
        return;
    }
    if (m_editor->linkAt(viewportPos, &link)) {
        menu->addAction(Claims::idFromTarget(link).isEmpty() ? tr("Open the note") : tr("Show the conclusion"), this,
                        [this, link] { openNote(link); });
        return;
    }
    menu->addAction(tr("&Insert conclusion or fragment…"), this, &MainWindow::quickInsert);
    menu->addAction(tr("Cite from &Zotero…"), this, &MainWindow::citeFromZotero);
}

void MainWindow::searchFor(const QString &words)
{
    showSearch();
    m_searchPanel->setQuery(words.left(200));
    m_searchPanel->search();
}

bool MainWindow::citeQuotation(int start, int end)
{
    if (!m_project.isOpen() || m_file.isEmpty())
        return false;
    const QString text = m_editor->toPlainText();
    while (end > start && text.at(end - 1).isSpace())
        --end;
    const QString lang = textLanguage();

    // The closing mark belongs to the quotation; then a citation may be there already.
    static const QString closing = QStringLiteral("”“»«\"」");
    int after = end;
    if (after < text.size() && closing.contains(text.at(after)) && !(end > start && closing.contains(text.at(end - 1))))
        ++after;
    qsizetype next = after;
    while (next < text.size() && (text.at(next) == u' ' || text.at(next) == QChar(0x00a0)))
        ++next;
    Citations::Citation old;
    const bool cited = next < text.size() && text.at(next) == u'[' && Citations::citationAt(text, next + 1, &old);

    QList<QuoteFinder::Place> places = QuoteFinder::find(m_data, m_project.root(), text.mid(start, end - start));
    if (places.isEmpty()) {
        statusBar()->showMessage(end - start < 8 ? tr("Select a few more words, so their place can be found")
                                                 : tr("These words are not in any imported source"), 6000);
        return false;
    }
    if (cited) {
        // Written already for one of the sources: only its places count.
        QList<QuoteFinder::Place> same;
        for (const auto &p : std::as_const(places))
            for (const Citations::Item &i : std::as_const(old.items))
                if (i.key == p.source)
                    same << p;
        if (same.isEmpty()) {
            statusBar()->showMessage(tr("Found in %1; the citation after it is left as it is")
                                         .arg(place(lang, places.first().source, places.first().page, places.first().time)), 8000);
            return false;
        }
        places = same;
    }

    // One line per page or moment.
    QStringList labels;
    QList<QuoteFinder::Place> distinct;
    for (const auto &p : std::as_const(places)) {
        const QString label = place(lang, p.source, p.page, p.time);
        if (!labels.contains(label)) {
            labels << label;
            distinct << p;
        }
    }
    int chosen = 0;
    if (cited) {
        for (const auto &p : std::as_const(distinct))
            for (const Citations::Item &i : std::as_const(old.items))
                if (i.key == p.source && ((p.time < 0 && i.page == p.page) || (p.time >= 0 && i.time / 1000 == p.time / 1000))) {
                    statusBar()->showMessage(tr("The page is right: %1").arg(place(lang, p.source, p.page, p.time)), 6000);
                    return true;
                }
        if (old.items.size() > 1) {
            statusBar()->showMessage(tr("Found in %1; the citation after it is left as it is").arg(labels.first()), 8000);
            return false;
        }
    }
    if (distinct.size() > 1) {
        Picker picker(tr("The words are in several places…"), this);
        QList<Picker::Item> items;
        for (int i = 0; i < distinct.size(); ++i)
            items << Picker::Item{QString::number(i), labels.at(i), {}, false, {}, {}};
        picker.setItems(items);
        picker.move(m_editor->viewport()->mapToGlobal(m_editor->cursorRect().bottomLeft() + QPoint(0, 6)));
        if (picker.exec() != QDialog::Accepted || picker.chosen().isEmpty())
            return false;
        chosen = picker.chosen().toInt();
    }

    QString citation = labels.at(chosen);
    QTextCursor c(m_editor->document());
    if (cited) {
        if (!old.items.first().prefix.isEmpty())
            citation.prepend(old.items.first().prefix + u' ');
        c.setPosition(int(old.start));
        c.setPosition(int(old.end), QTextCursor::KeepAnchor);
        c.insertText(u'[' + citation + u']');
    } else {
        c.setPosition(after);
        c.insertText(Citations::gap(lang) + u'[' + citation + u']');
    }
    m_editor->setTextCursor(c);
    m_editor->setFocus();
    statusBar()->showMessage(tr("Cited: %1").arg(labels.at(chosen)), 6000);
    return true;
}

// --- a source ------------------------------------------------------------------

QMenu *MainWindow::buildSourceMenu()
{
    auto *menu = new QMenu(this);
    const QString lang = textLanguage();
    const QString key = m_sourceView->currentKey();
    if (key.isEmpty())
        return menu;
    int page = 0;
    qint64 time = -1;
    m_sourceView->citedPlace(&page, &time);
    const QString citation = u'[' + place(lang, key, page, time) + u']';
    // Quotations go into a text, not into the transcript of another interview.
    const bool intoText = !m_file.isEmpty() && m_transcriptKey.isEmpty();

    if (m_sourceView->hasSelection()) {
        const auto fragment = [this] {
            QString error;
            const QString id = m_sourceView->fragmentFromSelection(&error);
            if (!error.isEmpty())
                statusBar()->showMessage(error, 6000);
            return id;
        };
        QAction *insert = menu->addAction(tr("Quote in the text, with the page"), this, [this, fragment] {
            const QString id = fragment();
            if (!id.isEmpty())
                insertQuote(id);
        });
        insert->setEnabled(intoText);
        const QString quote = m_sourceView->selectedQuote();
        menu->addAction(tr("Copy with the citation"), this, [this, lang, quote, citation] {
            const auto [open, close] = Citations::quoteMarks(lang);
            QApplication::clipboard()->setText(open + quote + close + Citations::gap(lang) + citation);
            statusBar()->showMessage(tr("Copied: %1").arg(citation), 4000);
        });
        menu->addSeparator();
        menu->addAction(tr("&Code the selection…"), this, &MainWindow::codeSelection);
        menu->addAction(tr("&Evidence for a conclusion…"), this, &MainWindow::evidenceForSelection);
        menu->addAction(tr("New fragment"), this, [this, fragment] {
            const QString id = fragment();
            if (!id.isEmpty())
                m_sources->selectFragment(id);
        });
        menu->addAction(tr("Search the project for these words"), this, [this, quote] { searchFor(quote); });
        menu->addSeparator();
        menu->addAction(tr("&Copy"), m_sourceView->textView(), &QPlainTextEdit::copy);
        return menu;
    }

    QAction *cite = menu->addAction(time >= 0 ? tr("Cite this moment") : tr("Cite this page"), this, [this, citation] {
        m_editor->insertAtCursor(citation);
        m_editor->setFocus();
    });
    cite->setEnabled(intoText);
    menu->addAction(tr("Copy the citation"), this, [this, citation] {
        QApplication::clipboard()->setText(citation);
        statusBar()->showMessage(tr("Copied: %1").arg(citation), 4000);
    });
    if (time < 0 && !m_sourceView->textView()->isVisible())
        menu->addAction(tr("Show the text, to select words"), this, [this] { m_sourceView->showText(true); });
    return menu;
}

// --- spelling ------------------------------------------------------------------

void MainWindow::setSpelling(bool on)
{
    m_editor->setSpelling(on ? m_spell : nullptr);
}

void MainWindow::explainSpelling()
{
    const QString lang = textLanguage();
    // Said once for a language: a text in Chinese or Japanese has nothing to miss.
    if (!m_spellAction->isChecked() || m_spellExplained.contains(lang) || !SpellChecker::isLanguageSupported(lang)
        || m_spell->isAvailable())
        return;
    m_spellExplained.insert(lang);
    // Qt calls the bare "en" American English; either English dictionary will do.
    const QString name = lang == QLatin1String("en") ? QStringLiteral("English") : QLocale(lang).nativeLanguageName();
#if defined(Q_OS_WIN) || defined(Q_OS_MACOS)
    statusBar()->showMessage(tr("Spelling is not checked: this computer has no dictionary for %1. "
                                "Add the language in the system’s settings.").arg(name), 15000);
#else
    statusBar()->showMessage(tr("Spelling is not checked: this computer has no dictionary for %1. "
                                "Install the Hunspell one, for example hunspell-%2.").arg(name, lang.left(2)), 15000);
#endif
}
