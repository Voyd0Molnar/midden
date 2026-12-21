// SPDX-License-Identifier: MPL-2.0
#include "Picker.h"

#include <QKeyEvent>
#include <QLineEdit>
#include <QListWidget>
#include <QPainter>
#include <QVBoxLayout>

namespace {
QIcon swatch(const QColor &c)
{
    QPixmap pm(14, 14);
    pm.fill(Qt::transparent);
    if (c.isValid()) {
        QPainter p(&pm);
        p.setRenderHint(QPainter::Antialiasing);
        p.setPen(Qt::NoPen);
        p.setBrush(c);
        p.drawRoundedRect(QRectF(1, 1, 12, 12), 4, 4);
    }
    return QIcon(pm);
}
enum Role { IdRole = Qt::UserRole, NewRole, TickRole };
} // namespace

Picker::Picker(const QString &placeholder, QWidget *parent)
    : QDialog(parent, Qt::Popup)
    , m_filter(new QLineEdit)
    , m_list(new QListWidget)
{
    m_filter->setPlaceholderText(placeholder);
    m_filter->installEventFilter(this);
    m_list->setMinimumSize(360, 240);
    m_list->setWordWrap(true);
    auto *l = new QVBoxLayout(this);
    l->setContentsMargins(8, 8, 8, 8);
    l->addWidget(m_filter);
    l->addWidget(m_list);
    connect(m_filter, &QLineEdit::textChanged, this, &Picker::fill);
    connect(m_list, &QListWidget::itemActivated, this, [this] { accept(); });
    m_filter->setFocus();
}

void Picker::setItems(const QList<Item> &items)
{
    m_items = items;
    fill();
}

void Picker::fill()
{
    const QString f = m_filter->text().trimmed();
    m_list->clear();
    bool exact = false;
    for (const Item &it : m_items) {
        if (!f.isEmpty() && !it.label.contains(f, Qt::CaseInsensitive) && !it.detail.contains(f, Qt::CaseInsensitive))
            continue;
        exact = exact || it.label.compare(f, Qt::CaseInsensitive) == 0;
        auto *item = new QListWidgetItem(swatch(it.color), it.ticked ? QStringLiteral("✓ ") + it.label : it.label, m_list);
        item->setData(IdRole, it.id);
        item->setData(TickRole, it.ticked);
        item->setToolTip(it.ticked && !it.tickedHint.isEmpty() ? it.tickedHint : it.detail.left(400));
    }
    if (!f.isEmpty() && !exact && !m_createLabel.isEmpty()) {
        auto *item = new QListWidgetItem(m_createLabel.arg(f));
        item->setData(NewRole, true);
        m_list->insertItem(0, item);
    }
    if (m_list->count() > 0)
        m_list->setCurrentRow(0);
}

bool Picker::eventFilter(QObject *watched, QEvent *event)
{
    if (watched == m_filter && event->type() == QEvent::KeyPress) {
        auto *k = static_cast<QKeyEvent *>(event);
        if (k->key() == Qt::Key_Down || k->key() == Qt::Key_Up) {
            const int row = qBound(0, m_list->currentRow() + (k->key() == Qt::Key_Down ? 1 : -1), m_list->count() - 1);
            m_list->setCurrentRow(row);
            return true;
        }
        // Enter takes the highlighted item: the dialog has no default button for
        // QDialog to press, so without this Enter in the filter did nothing.
        if ((k->key() == Qt::Key_Return || k->key() == Qt::Key_Enter)
            && !(k->modifiers() & ~Qt::KeypadModifier)) {
            accept();
            return true;
        }
    }
    return QDialog::eventFilter(watched, event);
}

void Picker::accept()
{
    QListWidgetItem *item = m_list->currentItem();
    if (!item)
        return;
    if (item->data(NewRole).toBool()) {
        m_created = m_filter->text().trimmed();
        if (m_created.isEmpty())
            return;
    } else {
        m_chosen = item->data(IdRole).toString();
        m_chosenTicked = item->data(TickRole).toBool();
    }
    QDialog::accept();
}
