// SPDX-License-Identifier: MPL-2.0
#include "review/RemarksPanel.h"

#include <QCheckBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QListWidget>
#include <QMenu>
#include <QPushButton>
#include <QSet>
#include <QVBoxLayout>

namespace {
enum Role { IdRole = Qt::UserRole, KindRole, DocumentRole };
}

RemarksPanel::RemarksPanel(QWidget *parent)
    : QWidget(parent)
    , m_load(new QPushButton(tr("Read remarks from DOCX…")))
    , m_apply(new QPushButton(tr("Apply")))
    , m_showDone(new QCheckBox(tr("Show done")))
    , m_list(new QListWidget)
    , m_empty(new QLabel)
{
    m_apply->setToolTip(tr("Make the suggested insertion or deletion in the chapter"));
    m_list->setWordWrap(true);
    m_list->setSpacing(3);
    m_list->setContextMenuPolicy(Qt::CustomContextMenu);
    m_list->setTextElideMode(Qt::ElideNone);
    m_empty->setWordWrap(true);
    m_empty->setAlignment(Qt::AlignCenter);
    m_empty->setText(tr("Export the work to Word, send it, and when it comes back with comments or tracked "
                        "changes, read it here: each remark becomes an item to tick off, next to its place "
                        "in the chapter."));
    auto *buttons = new QHBoxLayout;
    buttons->addWidget(m_load);
    buttons->addWidget(m_apply);
    auto *l = new QVBoxLayout(this);
    l->setContentsMargins(4, 4, 4, 4);
    l->addLayout(buttons);
    l->addWidget(m_showDone);
    l->addWidget(m_list, 1);
    l->addWidget(m_empty, 1);
    connect(m_load, &QPushButton::clicked, this, &RemarksPanel::loadRequested);
    connect(m_apply, &QPushButton::clicked, this, [this] {
        if (!currentId().isEmpty())
            emit applyRequested(currentId());
    });
    connect(m_showDone, &QCheckBox::toggled, this, &RemarksPanel::refresh);
    connect(m_list, &QListWidget::currentItemChanged, this, [this] { updateButtons(); });
    connect(m_list, &QListWidget::itemClicked, this, [this](QListWidgetItem *item) {
        if (item) // null when a tick just rebuilt the list under the click
            emit openRequested(item->data(IdRole).toString());
    });
    connect(m_list, &QListWidget::itemChanged, this, [this](QListWidgetItem *item) {
        if (m_filling || !m_data || !item)
            return;
        const QString id = item->data(IdRole).toString();
        const bool done = item->checkState() == Qt::Checked;
        // Not now: the list is rebuilt on the change, and the view is still handling the
        // click on this very item.
        QMetaObject::invokeMethod(this, [this, id, done] {
            if (m_data)
                m_data->setRemarkDone(id, done);
        }, Qt::QueuedConnection);
    });
    connect(m_list, &QWidget::customContextMenuRequested, this, [this](const QPoint &pos) {
        QListWidgetItem *item = m_list->itemAt(pos);
        if (!item)
            return;
        QMenu menu;
        const QString id = item->data(IdRole).toString();
        const QString kind = item->data(KindRole).toString();
        if (kind != QLatin1String("comment") && item->checkState() != Qt::Checked && !m_unplaced.contains(id))
            menu.addAction(tr("Apply"), this, [this, id] { emit applyRequested(id); });
        const QString document = item->data(DocumentRole).toString();
        menu.addAction(tr("Remove the remarks from %1").arg(document), this,
                       [this, document] { emit removeRequested(document); });
        menu.exec(m_list->viewport()->mapToGlobal(pos));
    });
    updateButtons();
}

void RemarksPanel::setData(ProjectData *projectData)
{
    if (m_data)
        disconnect(m_data, nullptr, this, nullptr);
    m_data = projectData;
    m_unplaced.clear();
    if (m_data)
        connect(m_data, &ProjectData::remarksChanged, this, &RemarksPanel::refresh);
    refresh();
}

void RemarksPanel::setUnplaced(const QSet<QString> &ids)
{
    m_unplaced = ids;
    refresh();
}

QString RemarksPanel::currentId() const
{
    const QListWidgetItem *item = m_list->currentItem();
    return item ? item->data(IdRole).toString() : QString();
}

void RemarksPanel::refresh()
{
    const QString current = currentId();
    m_filling = true;
    m_list->clear();
    const QList<ProjectData::Remark> all = m_data && m_data->isOpen() ? m_data->remarks() : QList<ProjectData::Remark>{};
    int open = 0;
    for (const ProjectData::Remark &r : all) {
        if (!r.done)
            ++open;
        if (r.done && !m_showDone->isChecked())
            continue;
        QString head;
        if (r.kind == QLatin1String("comment"))
            head = tr("%1: %2").arg(r.author.isEmpty() ? tr("Comment") : r.author, r.body);
        else if (r.kind == QLatin1String("insertion"))
            head = tr("Insert: %1").arg(r.body);
        else
            head = tr("Delete: %1").arg(r.anchor);
        QString text = head;
        if (r.kind == QLatin1String("comment") && !r.anchor.isEmpty())
            text += QStringLiteral("\n„%1”").arg(r.anchor.size() > 160 ? r.anchor.left(160) + u'…' : r.anchor);
        if (m_unplaced.contains(r.id))
            text += u'\n' + tr("(not found in the chapters)");
        auto *item = new QListWidgetItem(text, m_list);
        item->setData(IdRole, r.id);
        item->setData(KindRole, r.kind);
        item->setData(DocumentRole, r.document);
        item->setFlags(item->flags() | Qt::ItemIsUserCheckable);
        item->setCheckState(r.done ? Qt::Checked : Qt::Unchecked);
        QStringList tip{r.document};
        if (!r.author.isEmpty())
            tip << r.author;
        if (!r.date.isEmpty())
            tip << r.date;
        item->setToolTip(tip.join(QStringLiteral(" · ")));
        if (r.done) {
            QFont f = item->font();
            f.setStrikeOut(true);
            item->setFont(f);
            item->setForeground(palette().color(QPalette::PlaceholderText));
        }
        if (r.id == current)
            m_list->setCurrentItem(item);
    }
    m_filling = false;
    m_list->setVisible(!all.isEmpty());
    m_empty->setVisible(all.isEmpty());
    m_showDone->setVisible(!all.isEmpty());
    m_showDone->setText(tr("Show done (%n of %1 left)", nullptr, open).arg(all.size()));
    updateButtons();
}

void RemarksPanel::updateButtons()
{
    const QListWidgetItem *item = m_list->currentItem();
    m_apply->setVisible(m_list->count() > 0);
    m_apply->setEnabled(item && item->data(KindRole).toString() != QLatin1String("comment")
                        && item->checkState() != Qt::Checked && !m_unplaced.contains(item->data(IdRole).toString()));
}
