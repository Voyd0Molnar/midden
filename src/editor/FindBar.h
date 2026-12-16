// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <QWidget>

class QCheckBox;
class QLabel;
class QLineEdit;
class QPlainTextEdit;
class QPushButton;

// Find and replace in the open text, shown under the editor (Ctrl+F, Ctrl+H).
// Enter finds the next match, Shift+Enter the previous one, Esc closes.
class FindBar : public QWidget
{
    Q_OBJECT
public:
    explicit FindBar(QPlainTextEdit *editor, QWidget *parent = nullptr);

    void showFind();    // the selection, if any, becomes the searched text
    void showReplace();
    bool findNext();
    bool findPrevious();
    // Replaces the current match and moves to the next one.
    bool replaceOne();
    // Replaces every match as one undo step; returns how many.
    int replaceAll();
    QLineEdit *findEdit() const { return m_find; }
    QLineEdit *replaceEdit() const { return m_replace; }

protected:
    bool eventFilter(QObject *watched, QEvent *event) override;

private:
    bool find(bool backward);
    bool selectionMatches() const;
    void updateCount();
    void close();

    QPlainTextEdit *m_editor;
    QLineEdit *m_find;
    QLineEdit *m_replace;
    QCheckBox *m_case;
    QLabel *m_count;
    QWidget *m_replaceRow;
};
