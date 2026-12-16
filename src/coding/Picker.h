// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <QColor>
#include <QDialog>

class QLineEdit;
class QListWidget;

// A small popup: type to filter, arrows to move, Enter to choose. Optionally a
// typed text that matches nothing can be chosen as a new item.
class Picker : public QDialog
{
    Q_OBJECT
public:
    struct Item {
        QString id;
        QString label;
        QColor color;     // a swatch; invalid for none
        bool ticked = false;
        QString detail;   // searched too, shown as the tooltip
        QString tickedHint;
    };
    explicit Picker(const QString &placeholder, QWidget *parent = nullptr);

    void setItems(const QList<Item> &items);
    // "New code “%1”": offered when the typed text matches no item exactly. Empty: never.
    void setCreateLabel(const QString &format) { m_createLabel = format; }

    QString chosen() const { return m_chosen; }          // an item's id
    QString createdText() const { return m_created; }    // when a new one was asked for
    bool chosenTicked() const { return m_chosenTicked; }

protected:
    bool eventFilter(QObject *watched, QEvent *event) override;
    void accept() override;

private:
    void fill();

    QList<Item> m_items;
    QString m_createLabel;
    QLineEdit *m_filter;
    QListWidget *m_list;
    QString m_chosen;
    QString m_created;
    bool m_chosenTicked = false;
};
