// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <QListWidget>

// One thing that can be written after "@" or "[[".
struct Completion {
    QString insert; // what goes into the text: a citation key, a note's name, "w/slug"
    QString label;  // "Kant 1785 · Uzasadnienie metafizyki moralności"
};

// The list under the cursor while a citation or a link is typed. It never takes the focus:
// the arrows, Enter, Tab and Esc reach it through the text it belongs to.
class CompletionList : public QListWidget
{
    Q_OBJECT
public:
    explicit CompletionList(QWidget *editor);

    void setItems(const QList<Completion> &items) { m_items = items; }
    // Shows the items that have every typed word, the ones beginning with it first.
    // Nothing to choose from: hidden.
    void filter(const QString &typed);
    void placeAt(const QRect &cursor); // in the editor's coordinates
    QString current() const;

signals:
    void accepted(const QString &insert);
    void dismissed();

protected:
    bool eventFilter(QObject *watched, QEvent *event) override;

private:
    QWidget *m_editor;
    QList<Completion> m_items;
};
