// SPDX-License-Identifier: MPL-2.0
#pragma once

#include "sources/Zotero.h"

#include <QDialog>
#include <QTimer>

class QLabel;
class QLineEdit;
class QListWidget;

// Search the Zotero library as you type; Enter cites the chosen item.
class ZoteroDialog : public QDialog
{
    Q_OBJECT
public:
    explicit ZoteroDialog(QWidget *parent = nullptr);
    void setQuery(const QString &words); // starts a search at once (also for tests)

    bool hasChoice() const { return !m_chosen.isEmpty(); }
    QJsonObject chosen() const { return m_chosen; }
    QLineEdit *searchEdit() const { return m_edit; }
    QListWidget *list() const { return m_list; }
    QLabel *statusLabel() const { return m_status; }

protected:
    bool eventFilter(QObject *watched, QEvent *event) override;
    void accept() override;

private:
    void show(const QList<Zotero::Item> &items);

    Zotero *m_zotero;
    QLineEdit *m_edit;
    QListWidget *m_list;
    QLabel *m_status;
    QTimer m_delay;
    QList<Zotero::Item> m_items;
    QJsonObject m_chosen;
};
