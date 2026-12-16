// SPDX-License-Identifier: MPL-2.0
#include "CodePicker.h"

#include "project/ProjectData.h"

#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QPainter>
#include <QVBoxLayout>

namespace {
QIcon swatch(const QColor &c)
{
    QPixmap pm(14, 14);
    pm.fill(Qt::transparent);
    QPainter p(&pm);
    p.setRenderHint(QPainter::Antialiasing);
    p.setPen(Qt::NoPen);
    p.setBrush(c);
    p.drawRoundedRect(QRectF(1, 1, 12, 12), 4, 4);
    return QIcon(pm);
}
} // namespace

CodePicker::CodePicker(ProjectData *data, const QStringList &current, QWidget *parent)
    : QDialog(parent, Qt::Popup)
    , m_data(data)
    , m_current(current)
    , m_filter(new QLineEdit)
    , m_list(new QListWidget)
{
    m_filter->setPlaceholderText(tr("Code… (Enter applies, a new name creates it)"));
    m_filter->installEventFilter(this);
    m_list->setMinimumSize(300, 220);
    auto *l = new QVBoxLayout(this);
    l->setContentsMargins(8, 8, 8, 8);
    l->addWidget(m_filter);
    l->addWidget(m_list);
    connect(m_filter, &QLineEdit::textChanged, this, &CodePicker::fill);
    connect(m_list, &QListWidget::itemActivated, this, [this] { accept(); });
    fill();
    m_filter->setFocus();
}

void CodePicker::fill()
{
    const QString f = m_filter->text().trimmed();
    m_list->clear();
    bool exact = false;
    for (const ProjectData::Code &c : m_data->codes()) {
        if (!f.isEmpty() && !c.name.contains(f, Qt::CaseInsensitive))
            continue;
        exact = exact || c.name.compare(f, Qt::CaseInsensitive) == 0;
        auto *item = new QListWidgetItem(swatch(QColor(c.color)), c.name, m_list);
        item->setData(Qt::UserRole, c.id);
        if (m_current.contains(c.id)) {
            item->setText(QStringLiteral("✓ ") + c.name);
            item->setToolTip(tr("Already on this fragment; Enter removes it"));
        }
    }
    if (!f.isEmpty() && !exact) {
        auto *item = new QListWidgetItem(tr("New code “%1”").arg(f));
        item->setData(Qt::UserRole, QString());
        m_list->insertItem(0, item);
    }
    if (m_list->count() > 0)
        m_list->setCurrentRow(0);
}

bool CodePicker::eventFilter(QObject *watched, QEvent *event)
{
    if (watched == m_filter && event->type() == QEvent::KeyPress) {
        auto *k = static_cast<QKeyEvent *>(event);
        if (k->key() == Qt::Key_Down || k->key() == Qt::Key_Up) {
            const int row = qBound(0, m_list->currentRow() + (k->key() == Qt::Key_Down ? 1 : -1), m_list->count() - 1);
            m_list->setCurrentRow(row);
            return true;
        }
    }
    return QDialog::eventFilter(watched, event);
}

void CodePicker::accept()
{
    QListWidgetItem *item = m_list->currentItem();
    if (!item)
        return;
    QString id = item->data(Qt::UserRole).toString();
    if (id.isEmpty()) {
        ProjectData::Code c;
        c.name = m_filter->text().trimmed();
        if (c.name.isEmpty() || !m_data->saveCode(c))
            return;
        id = c.id;
    }
    m_chosen = id;
    m_removes = m_current.contains(id);
    QDialog::accept();
}
