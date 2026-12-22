// SPDX-License-Identifier: MPL-2.0
#include "CodesPanel.h"

#include "app/Shortcuts.h"
#include "interviews/Transcript.h"
#include "project/ProjectData.h"

#include <QColorDialog>
#include <QHash>
#include <QHeaderView>
#include <QInputDialog>
#include <QLabel>
#include <QMenu>
#include <QMessageBox>
#include <QPainter>
#include <QPushButton>
#include <QTreeWidget>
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
enum Role { IdRole = Qt::UserRole, KindRole, CodeRole };
}

CodesPanel::CodesPanel(QWidget *parent)
    : QWidget(parent)
    , m_tree(new QTreeWidget)
    , m_hint(new QLabel)
{
    auto *add = new QPushButton(tr("New code…"));
    m_tree->setHeaderHidden(true);
    m_tree->setFrameShape(QFrame::NoFrame);
    m_tree->setContextMenuPolicy(Qt::CustomContextMenu);
    m_tree->setUniformRowHeights(true);
    m_hint->setWordWrap(true);
    m_hint->setForegroundRole(QPalette::PlaceholderText);
    showKeys();
    auto *l = new QVBoxLayout(this);
    l->setContentsMargins(0, 4, 0, 0);
    l->addWidget(add);
    l->addWidget(m_tree, 1);
    l->addWidget(m_hint);
    connect(add, &QPushButton::clicked, this, &CodesPanel::newCode);
    connect(m_tree, &QTreeWidget::customContextMenuRequested, this, &CodesPanel::contextMenu);
    connect(m_tree, &QTreeWidget::itemActivated, this, [this](QTreeWidgetItem *item) {
        if (item->data(0, KindRole).toString() == QLatin1String("fragment"))
            emit fragmentActivated(item->data(0, IdRole).toString());
    });
}

void CodesPanel::setProject(ProjectData *data)
{
    m_data = data;
    refresh();
}

QTreeWidgetItem *CodesPanel::codeItem(const QString &id) const
{
    QList<QTreeWidgetItem *> stack;
    for (int i = 0; i < m_tree->topLevelItemCount(); ++i)
        stack << m_tree->topLevelItem(i);
    while (!stack.isEmpty()) {
        QTreeWidgetItem *it = stack.takeLast();
        if (it->data(0, KindRole).toString() == QLatin1String("code") && it->data(0, IdRole).toString() == id)
            return it;
        for (int i = 0; i < it->childCount(); ++i)
            stack << it->child(i);
    }
    return nullptr;
}

void CodesPanel::showKeys()
{
    m_hint->setText(Shortcuts::inText(tr("Select words in a transcript or a source's text and press Ctrl+K to code them.")));
}

void CodesPanel::refresh()
{
    // Remember what was open.
    QSet<QString> expanded;
    for (QTreeWidgetItemIterator it(m_tree); *it; ++it)
        if ((*it)->isExpanded())
            expanded.insert((*it)->data(0, IdRole).toString());
    m_tree->clear();
    if (!m_data || !m_data->isOpen())
        return;
    const QList<ProjectData::Code> codes = m_data->codes();
    QHash<QString, QTreeWidgetItem *> items;
    for (const ProjectData::Code &c : codes) {
        auto *item = new QTreeWidgetItem;
        item->setIcon(0, swatch(QColor(c.color)));
        const QList<ProjectData::Fragment> frags = m_data->fragmentsWithCode(c.id);
        item->setText(0, QStringLiteral("%1  (%2)").arg(c.name).arg(frags.size()));
        item->setToolTip(0, c.description.isEmpty() ? c.name : c.description);
        item->setData(0, IdRole, c.id);
        item->setData(0, KindRole, QStringLiteral("code"));
        for (const ProjectData::Fragment &f : frags) {
            auto *child = new QTreeWidgetItem(item);
            const QString where = f.timeStart >= 0 ? Transcript::formatShort(f.timeStart) : tr("p. %1").arg(f.page);
            QString quote = f.quote.simplified();
            if (quote.size() > 70)
                quote = quote.left(68) + QStringLiteral("…");
            child->setText(0, QStringLiteral("%1 %2 — %3").arg(f.source, where, quote));
            child->setToolTip(0, f.quote);
            child->setData(0, IdRole, f.id);
            child->setData(0, KindRole, QStringLiteral("fragment"));
            child->setData(0, CodeRole, c.id);
        }
        items.insert(c.id, item);
    }
    for (const ProjectData::Code &c : codes) {
        QTreeWidgetItem *item = items.value(c.id);
        QTreeWidgetItem *parent = items.value(c.parent);
        if (parent && parent != item)
            parent->insertChild(0, item);
        else
            m_tree->addTopLevelItem(item);
    }
    for (QTreeWidgetItemIterator it(m_tree); *it; ++it)
        if (expanded.contains((*it)->data(0, IdRole).toString()))
            (*it)->setExpanded(true);
    m_hint->setVisible(codes.isEmpty());
}

void CodesPanel::newCode()
{
    if (!m_data || !m_data->isOpen())
        return;
    bool ok = false;
    const QString name = QInputDialog::getText(this, tr("New code"), tr("Name:"), QLineEdit::Normal, QString(), &ok).trimmed();
    if (!ok || name.isEmpty())
        return;
    ProjectData::Code c;
    c.name = name;
    QTreeWidgetItem *current = m_tree->currentItem();
    if (current && current->data(0, KindRole).toString() == QLatin1String("code")
        && QMessageBox::question(this, tr("New code"), tr("Put “%1” under “%2”?").arg(name, m_data->code(current->data(0, IdRole).toString()).name))
               == QMessageBox::Yes)
        c.parent = current->data(0, IdRole).toString();
    QString error;
    if (!m_data->saveCode(c, &error))
        emit message(error);
}

void CodesPanel::contextMenu(const QPoint &pos)
{
    QTreeWidgetItem *item = m_tree->itemAt(pos);
    if (!item || !m_data)
        return;
    QMenu menu(this);
    const QString id = item->data(0, IdRole).toString();
    if (item->data(0, KindRole).toString() == QLatin1String("code")) {
        menu.addAction(tr("Rename…"), this, [this, id] {
            ProjectData::Code c = m_data->code(id);
            bool ok = false;
            const QString name = QInputDialog::getText(this, tr("Rename code"), tr("Name:"), QLineEdit::Normal, c.name, &ok).trimmed();
            if (ok && !name.isEmpty()) {
                c.name = name;
                m_data->saveCode(c);
            }
        });
        menu.addAction(tr("Description…"), this, [this, id] {
            ProjectData::Code c = m_data->code(id);
            bool ok = false;
            const QString d = QInputDialog::getMultiLineText(this, tr("Code description"),
                                                             tr("When to use “%1”:").arg(c.name), c.description, &ok);
            if (ok) {
                c.description = d.trimmed();
                m_data->saveCode(c);
            }
        });
        menu.addAction(tr("Colour…"), this, [this, id] {
            ProjectData::Code c = m_data->code(id);
            const QColor col = QColorDialog::getColor(QColor(c.color), this, tr("Code colour"));
            if (col.isValid()) {
                c.color = col.name();
                m_data->saveCode(c);
            }
        });
        menu.addSeparator();
        menu.addAction(tr("Delete code…"), this, [this, id] {
            const ProjectData::Code c = m_data->code(id);
            if (QMessageBox::question(this, tr("Delete code"),
                                      tr("Delete “%1”? It is removed from %n fragment(s); the fragments stay.", nullptr,
                                         m_data->codingCount(id)).arg(c.name))
                == QMessageBox::Yes)
                m_data->removeCode(id);
        });
    } else {
        const QString code = item->data(0, CodeRole).toString();
        menu.addAction(tr("Show in source"), this, [this, id] { emit fragmentActivated(id); });
        menu.addAction(tr("Insert quotation into the text"), this, [this, id] { emit insertQuoteRequested(id); });
        menu.addAction(tr("Evidence for a conclusion…"), this, [this, id] { emit addToClaimRequested(id); });
        menu.addSeparator();
        menu.addAction(tr("Remove this code"), this, [this, id, code] { m_data->removeCoding(id, code); });
    }
    menu.exec(m_tree->viewport()->mapToGlobal(pos));
}
