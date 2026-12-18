// SPDX-License-Identifier: MPL-2.0
#include "sources/ZoteroDialog.h"

#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QVBoxLayout>

ZoteroDialog::ZoteroDialog(QWidget *parent)
    : QDialog(parent)
    , m_zotero(new Zotero(this))
    , m_edit(new QLineEdit)
    , m_list(new QListWidget)
    , m_status(new QLabel)
{
    setWindowTitle(tr("Cite from Zotero"));
    m_edit->setPlaceholderText(tr("Author, title or year…"));
    m_edit->setClearButtonEnabled(true);
    m_edit->installEventFilter(this);
    m_list->setMinimumSize(520, 300);
    m_list->setWordWrap(true);
    m_status->setWordWrap(true);
    m_status->setText(tr("Type to search your Zotero library. Enter puts the citation at the cursor and copies "
                         "the entry into bibliography.bib."));
    auto *l = new QVBoxLayout(this);
    l->addWidget(m_edit);
    l->addWidget(m_list, 1);
    l->addWidget(m_status);
    m_delay.setSingleShot(true);
    m_delay.setInterval(300);
    connect(&m_delay, &QTimer::timeout, this, [this] {
        const QString words = m_edit->text().trimmed();
        if (words.size() < 2) {
            m_zotero->cancel(); // a late answer must not fill the list again
            m_items.clear();
            m_list->clear();
            return;
        }
        m_status->setText(tr("Searching…"));
        m_zotero->search(words);
    });
    connect(m_edit, &QLineEdit::textChanged, this, [this] { m_delay.start(); });
    connect(m_zotero, &Zotero::found, this, &ZoteroDialog::show);
    connect(m_zotero, &Zotero::failed, this, [this](const QString &message) {
        m_list->clear();
        m_status->setText(message);
    });
    connect(m_list, &QListWidget::itemActivated, this, [this] { accept(); });
    m_edit->setFocus();
}

void ZoteroDialog::setQuery(const QString &words)
{
    m_edit->setText(words);
    m_delay.stop();
    m_status->setText(tr("Searching…"));
    m_zotero->search(words);
}

void ZoteroDialog::show(const QList<Zotero::Item> &items)
{
    m_items = items;
    m_list->clear();
    for (const Zotero::Item &it : items) {
        auto *row = new QListWidgetItem(it.label() + QStringLiteral(" — ") + it.title(), m_list);
        row->setToolTip(it.title());
    }
    if (!items.isEmpty())
        m_list->setCurrentRow(0);
    m_status->setText(items.isEmpty() ? tr("Nothing found in Zotero.") : tr("%n item(s)", nullptr, int(items.size())));
}

bool ZoteroDialog::eventFilter(QObject *watched, QEvent *event)
{
    if (watched == m_edit && event->type() == QEvent::KeyPress) {
        auto *k = static_cast<QKeyEvent *>(event);
        if ((k->key() == Qt::Key_Down || k->key() == Qt::Key_Up) && m_list->count() > 0) {
            const int row = qBound(0, m_list->currentRow() + (k->key() == Qt::Key_Down ? 1 : -1), m_list->count() - 1);
            m_list->setCurrentRow(row);
            return true;
        }
        if (k->key() == Qt::Key_Return || k->key() == Qt::Key_Enter) {
            accept();
            return true;
        }
    }
    return QDialog::eventFilter(watched, event);
}

void ZoteroDialog::accept()
{
    const int row = m_list->currentRow();
    if (row < 0 || row >= m_items.size())
        return;
    m_chosen = m_items.at(row).data;
    QDialog::accept();
}
