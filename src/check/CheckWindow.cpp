// SPDX-License-Identifier: MPL-2.0
#include "CheckWindow.h"

#include <QDialogButtonBox>
#include <QFileInfo>
#include <QHeaderView>
#include <QLabel>
#include <QPushButton>
#include <QTreeWidget>
#include <QVBoxLayout>

CheckWindow::CheckWindow(QWidget *parent)
    : QDialog(parent)
{
    setWindowTitle(tr("Check of the whole work"));
    auto *layout = new QVBoxLayout(this);
    m_summary = new QLabel;
    m_summary->setWordWrap(true);
    layout->addWidget(m_summary);
    m_tree = new QTreeWidget;
    m_tree->setColumnCount(3);
    m_tree->setHeaderLabels({tr("Place"), tr("Text"), tr("Note")});
    m_tree->setUniformRowHeights(true);
    m_tree->setTextElideMode(Qt::ElideRight);
    m_tree->header()->setStretchLastSection(false);
    m_tree->header()->setSectionResizeMode(0, QHeaderView::ResizeToContents);
    m_tree->header()->setSectionResizeMode(1, QHeaderView::Stretch);
    m_tree->header()->setSectionResizeMode(2, QHeaderView::ResizeToContents);
    layout->addWidget(m_tree, 1);
    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Close);
    m_again = buttons->addButton(tr("Check &again"), QDialogButtonBox::ActionRole);
    m_fix = buttons->addButton(tr("&Write the right page"), QDialogButtonBox::ActionRole);
    m_fix->setEnabled(false);
    for (QPushButton *b : {m_again, m_fix})
        b->setAutoDefault(false);
    layout->addWidget(buttons);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    connect(m_again, &QPushButton::clicked, this, &CheckWindow::againRequested);
    connect(m_fix, &QPushButton::clicked, this, [this] {
        if (const auto *p = current())
            emit fixRequested(WorkCheck::Problem(*p));
    });
    connect(m_tree, &QTreeWidget::currentItemChanged, this, [this] {
        const auto *p = current();
        m_fix->setEnabled(p && p->fixable);
    });
    const auto open = [this] {
        if (const auto *p = current())
            emit openRequested(WorkCheck::Problem(*p));
    };
    connect(m_tree, &QTreeWidget::itemClicked, this, open);
    connect(m_tree, &QTreeWidget::itemActivated, this, open);
    resize(820, 460);
}

const WorkCheck::Problem *CheckWindow::current() const
{
    const QTreeWidgetItem *item = m_tree->currentItem();
    const QVariant n = item ? item->data(0, Qt::UserRole) : QVariant();
    return n.isValid() && n.toInt() < m_problems.size() ? &m_problems.at(n.toInt()) : nullptr;
}

QString CheckWindow::summary() const
{
    return m_summary->text();
}

void CheckWindow::setRunning()
{
    m_summary->setText(tr("Comparing the quotations with the sources…"));
    m_again->setEnabled(false);
    m_fix->setEnabled(false);
    m_tree->setEnabled(false);
}

void CheckWindow::setProblems(const QList<WorkCheck::Problem> &problems, int texts)
{
    // The same row again after a correction, so the list is worked through from the top.
    const QVariant row = m_tree->currentItem() ? m_tree->currentItem()->data(0, Qt::UserRole) : QVariant();
    m_problems = problems;
    m_tree->clear();
    m_tree->setEnabled(true);
    m_again->setEnabled(true);
    const QString where = tr("%n text(s) checked.", nullptr, texts);
    m_summary->setText(problems.isEmpty() ? where + u' ' + tr("Nothing to correct.")
                                          : where + u' ' + tr("%n place(s) to look at; a click shows the place.", nullptr, int(problems.size())));
    QTreeWidgetItem *group = nullptr, *again = nullptr;
    int count = 0;
    for (int i = 0; i < problems.size(); ++i) {
        const WorkCheck::Problem &p = problems.at(i);
        if (i == 0 || problems.at(i - 1).kind != p.kind) {
            group = new QTreeWidgetItem(m_tree);
            group->setFlags(Qt::ItemIsEnabled);
            group->setFirstColumnSpanned(true);
            QFont f = m_tree->font();
            f.setWeight(QFont::DemiBold);
            group->setFont(0, f);
            group->setExpanded(true);
            count = 0;
        }
        group->setText(0, QStringLiteral("%1 (%2)").arg(WorkCheck::title(p.kind)).arg(++count));
        auto *item = new QTreeWidgetItem(group, {QFileInfo(p.file).fileName(), p.passage.simplified(), p.detail});
        item->setToolTip(1, p.passage.simplified());
        item->setToolTip(2, p.detail);
        item->setData(0, Qt::UserRole, i);
        if (row.isValid() && i == qMin(row.toInt(), int(problems.size()) - 1))
            again = item;
    }
    if (again)
        m_tree->setCurrentItem(again);
}
