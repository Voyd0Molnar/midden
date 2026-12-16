// SPDX-License-Identifier: MPL-2.0
#include "FindBar.h"

#include <QCheckBox>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QTextBlock>
#include <QTextDocument>
#include <QToolButton>

FindBar::FindBar(QPlainTextEdit *editor, QWidget *parent)
    : QWidget(parent)
    , m_editor(editor)
    , m_find(new QLineEdit)
    , m_replace(new QLineEdit)
    , m_case(new QCheckBox(tr("Match &case")))
    , m_count(new QLabel)
    , m_replaceRow(new QWidget)
{
    m_find->setPlaceholderText(tr("Find in this text"));
    m_find->setAccessibleName(tr("Find"));
    m_find->setClearButtonEnabled(true);
    m_replace->setPlaceholderText(tr("Replace with"));
    m_replace->setAccessibleName(tr("Replace with"));
    m_count->setForegroundRole(QPalette::PlaceholderText);
    m_count->setMinimumWidth(m_count->fontMetrics().horizontalAdvance(QStringLiteral("0000 / 0000")));

    auto *previous = new QPushButton(tr("&Previous"));
    auto *next = new QPushButton(tr("&Next"));
    auto *replaceButton = new QPushButton(tr("&Replace"));
    auto *replaceAllButton = new QPushButton(tr("Replace &all"));
    auto *closeButton = new QToolButton;
    closeButton->setText(QStringLiteral("×"));
    closeButton->setToolTip(tr("Close (Esc)"));
    closeButton->setAccessibleName(tr("Close the find bar"));
    closeButton->setAutoRaise(true);

    auto *grid = new QGridLayout(this);
    grid->setContentsMargins(4, 4, 4, 2);
    grid->setHorizontalSpacing(6);
    grid->setVerticalSpacing(4);
    grid->addWidget(m_find, 0, 0);
    grid->addWidget(m_count, 0, 1);
    grid->addWidget(previous, 0, 2);
    grid->addWidget(next, 0, 3);
    grid->addWidget(m_case, 0, 4);
    grid->addWidget(closeButton, 0, 5);
    auto *rl = new QHBoxLayout(m_replaceRow);
    rl->setContentsMargins(0, 0, 0, 0);
    rl->addWidget(m_replace, 1);
    rl->addWidget(replaceButton);
    rl->addWidget(replaceAllButton);
    grid->addWidget(m_replaceRow, 1, 0, 1, 6);
    grid->setColumnStretch(0, 1);

    connect(previous, &QPushButton::clicked, this, &FindBar::findPrevious);
    connect(next, &QPushButton::clicked, this, &FindBar::findNext);
    connect(replaceButton, &QPushButton::clicked, this, &FindBar::replaceOne);
    connect(replaceAllButton, &QPushButton::clicked, this, &FindBar::replaceAll);
    connect(closeButton, &QToolButton::clicked, this, &FindBar::close);
    connect(m_case, &QCheckBox::toggled, this, &FindBar::updateCount);
    connect(m_find, &QLineEdit::textEdited, this, [this] {
        // Search as you type, from where the current match starts.
        QTextCursor c = m_editor->textCursor();
        c.setPosition(c.selectionStart());
        m_editor->setTextCursor(c);
        find(false);
    });
    connect(m_editor->document(), &QTextDocument::contentsChanged, this, [this] {
        if (isVisible())
            updateCount();
    });
    m_find->installEventFilter(this);
    m_replace->installEventFilter(this);
    setVisible(false);
}

void FindBar::showFind()
{
    const QString selected = m_editor->textCursor().selectedText();
    if (!selected.isEmpty() && !selected.contains(QChar::ParagraphSeparator))
        m_find->setText(selected);
    m_replaceRow->setVisible(false);
    setVisible(true);
    m_find->setFocus();
    m_find->selectAll();
    updateCount();
}

void FindBar::showReplace()
{
    showFind();
    m_replaceRow->setVisible(true);
    if (!m_find->text().isEmpty())
        m_replace->setFocus();
}

bool FindBar::findNext()
{
    return find(false);
}

bool FindBar::findPrevious()
{
    return find(true);
}

bool FindBar::find(bool backward)
{
    const QString text = m_find->text();
    if (text.isEmpty()) {
        updateCount();
        return false;
    }
    QTextDocument::FindFlags flags;
    if (backward)
        flags |= QTextDocument::FindBackward;
    if (m_case->isChecked())
        flags |= QTextDocument::FindCaseSensitively;
    QTextDocument *doc = m_editor->document();
    QTextCursor found = doc->find(text, m_editor->textCursor(), flags);
    if (found.isNull()) {
        // Wrap around once.
        QTextCursor from(doc);
        if (backward)
            from.movePosition(QTextCursor::End);
        found = doc->find(text, from, flags);
    }
    if (!found.isNull()) {
        m_editor->setTextCursor(found);
        m_editor->centerCursor();
    }
    updateCount();
    return !found.isNull();
}

bool FindBar::selectionMatches() const
{
    const QString selected = m_editor->textCursor().selectedText();
    return !selected.isEmpty()
        && selected.compare(m_find->text(), m_case->isChecked() ? Qt::CaseSensitive : Qt::CaseInsensitive) == 0;
}

bool FindBar::replaceOne()
{
    if (m_find->text().isEmpty())
        return false;
    if (selectionMatches())
        m_editor->textCursor().insertText(m_replace->text());
    return find(false);
}

int FindBar::replaceAll()
{
    const QString text = m_find->text();
    if (text.isEmpty())
        return 0;
    QTextDocument::FindFlags flags;
    if (m_case->isChecked())
        flags |= QTextDocument::FindCaseSensitively;
    QTextDocument *doc = m_editor->document();
    QTextCursor edit(doc);
    edit.beginEditBlock();
    int n = 0;
    QTextCursor at(doc);
    for (;;) {
        at = doc->find(text, at, flags);
        if (at.isNull())
            break;
        at.insertText(m_replace->text());
        ++n;
    }
    edit.endEditBlock();
    m_count->setText(tr("%n replaced", nullptr, n));
    return n;
}

void FindBar::updateCount()
{
    const QString text = m_find->text();
    if (text.isEmpty()) {
        m_count->clear();
        return;
    }
    const Qt::CaseSensitivity cs = m_case->isChecked() ? Qt::CaseSensitive : Qt::CaseInsensitive;
    const QString all = m_editor->document()->toPlainText();
    const int here = m_editor->textCursor().selectionStart();
    int total = 0, current = 0;
    for (qsizetype i = all.indexOf(text, 0, cs); i >= 0; i = all.indexOf(text, i + text.size(), cs)) {
        ++total;
        if (i == here && selectionMatches())
            current = total;
    }
    if (total == 0)
        m_count->setText(tr("Not found"));
    else if (current > 0)
        m_count->setText(tr("%1 of %2").arg(current).arg(total));
    else
        m_count->setText(tr("%n match(es)", nullptr, total));
}

void FindBar::close()
{
    setVisible(false);
    m_editor->setFocus();
}

bool FindBar::eventFilter(QObject *watched, QEvent *event)
{
    if (event->type() == QEvent::KeyPress) {
        auto *ke = static_cast<QKeyEvent *>(event);
        if (ke->key() == Qt::Key_Escape) {
            close();
            return true;
        }
        if (ke->key() == Qt::Key_Return || ke->key() == Qt::Key_Enter) {
            if (watched == m_replace)
                replaceOne();
            else if (ke->modifiers() & Qt::ShiftModifier)
                findPrevious();
            else
                findNext();
            return true;
        }
    }
    return QWidget::eventFilter(watched, event);
}
