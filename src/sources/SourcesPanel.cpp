// SPDX-License-Identifier: MPL-2.0
#include "SourcesPanel.h"

#include "interviews/Transcript.h"
#include "project/ProjectData.h"
#include "sources/Bibliography.h"

#include <QEvent>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QMenu>
#include <QPushButton>
#include <QTreeWidget>
#include <QVBoxLayout>

namespace {
enum Role { KeyRole = Qt::UserRole + 1, FragmentRole };

// Side by side while the panel is wide enough for both labels, one above the other
// when it is not (longer labels in some languages would be cut off otherwise).
class StackWhenNarrow : public QObject
{
public:
    StackWhenNarrow(QWidget *panel, QBoxLayout *row) : QObject(panel), m_panel(panel), m_row(row)
    {
        panel->installEventFilter(this);
    }
    bool eventFilter(QObject *, QEvent *e) override
    {
        if (e->type() == QEvent::Resize || e->type() == QEvent::LanguageChange || e->type() == QEvent::Show)
            update();
        return false;
    }
    void update()
    {
        int needed = m_row->spacing() * qMax(0, m_row->count() - 1);
        for (int i = 0; i < m_row->count(); ++i)
            if (QWidget *w = m_row->itemAt(i)->widget())
                needed += w->sizeHint().width();
        const QMargins m = m_panel->layout() ? m_panel->layout()->contentsMargins() : QMargins();
        const auto dir = m_panel->width() - m.left() - m.right() >= needed ? QBoxLayout::LeftToRight : QBoxLayout::TopToBottom;
        if (m_row->direction() != dir)
            m_row->setDirection(dir);
    }

private:
    QWidget *m_panel;
    QBoxLayout *m_row;
};
}

SourcesPanel::SourcesPanel(QWidget *parent)
    : QWidget(parent)
{
    auto *import = new QPushButton(tr("Import a source…"));
    import->setToolTip(tr("A PDF, or a text in ODT, DOCX, RTF or plain text (printed to PDF with LibreOffice)"));
    connect(import, &QPushButton::clicked, this, &SourcesPanel::importRequested);
    auto *interview = new QPushButton(tr("Add interview…"));
    interview->setToolTip(tr("A recorded interview: transcribe it, correct it with the recording, code it"));
    connect(interview, &QPushButton::clicked, this, &SourcesPanel::interviewRequested);

    m_tree = new QTreeWidget;
    m_tree->setHeaderHidden(true);
    m_tree->setFrameShape(QFrame::NoFrame);
    m_tree->setContextMenuPolicy(Qt::CustomContextMenu);
    m_tree->setWordWrap(true);
    m_tree->setUniformRowHeights(false);
    connect(m_tree, &QTreeWidget::customContextMenuRequested, this, &SourcesPanel::showMenu);
    connect(m_tree, &QTreeWidget::itemActivated, this, [this](QTreeWidgetItem *item) {
        const QString fragment = item->data(0, FragmentRole).toString();
        if (!fragment.isEmpty())
            emit fragmentActivated(fragment);
        else if (m_data && m_data->source(item->data(0, KeyRole).toString()).isInterview())
            emit transcriptRequested(item->data(0, KeyRole).toString());
        else
            emit sourceActivated(item->data(0, KeyRole).toString());
    });

    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(4, 4, 4, 0);
    auto *buttons = new QHBoxLayout;
    buttons->setSpacing(4);
    buttons->addWidget(import);
    buttons->addWidget(interview);
    layout->addLayout(buttons);
    layout->addWidget(m_tree, 1);
    new StackWhenNarrow(this, buttons);
}

void SourcesPanel::setProject(ProjectData *data, const Bibliography *bib)
{
    m_data = data;
    m_bib = bib;
    refresh();
}

void SourcesPanel::refresh()
{
    QStringList expanded;
    for (int i = 0; i < m_tree->topLevelItemCount(); ++i)
        if (m_tree->topLevelItem(i)->isExpanded())
            expanded << m_tree->topLevelItem(i)->data(0, KeyRole).toString();
    m_tree->clear();
    if (!m_data || !m_data->isOpen())
        return;
    for (const ProjectData::Source &s : m_data->sources()) {
        auto *item = new QTreeWidgetItem(m_tree);
        QString label = s.key;
        if (s.isInterview()) {
            label = s.label.isEmpty() ? s.key : QStringLiteral("%1 · %2").arg(s.key, s.label);
            if (s.duration > 0)
                label += QStringLiteral(" — ") + Transcript::formatShort(s.duration);
        } else if (m_bib && m_bib->contains(s.key)) {
            const auto e = m_bib->entry(s.key);
            label = e.shortLabel(tr("and"), tr("et al.")) + QStringLiteral(" — ") + e.field(QStringLiteral("title"));
        }
        item->setText(0, label);
        item->setToolTip(0, s.isInterview() ? tr("Interview @%1; double-click to correct the transcript").arg(s.key)
                                            : QStringLiteral("@%1 · %2").arg(s.key, tr("%n page(s)", nullptr, s.pageCount)));
        if (s.isInterview() && m_recordingNames.contains(s.key))
            item->setToolTip(0, item->toolTip(0) + u'\n' + tr("Recording: %1").arg(m_recordingNames.value(s.key)));
        item->setData(0, KeyRole, s.key);
        for (const ProjectData::Fragment &f : m_data->fragments(s.key)) {
            auto *child = new QTreeWidgetItem(item);
            QString quote = f.quote;
            if (quote.size() > 70)
                quote = quote.left(70) + QStringLiteral("…");
            child->setText(0, (f.timeStart >= 0 ? Transcript::formatShort(f.timeStart) : tr("p. %1").arg(f.page))
                                  + QStringLiteral(" — ") + quote);
            child->setToolTip(0, f.quote.left(600));
            child->setData(0, KeyRole, s.key);
            child->setData(0, FragmentRole, f.id);
        }
        item->setExpanded(expanded.contains(s.key));
    }
}

void SourcesPanel::setRecordingNames(const QHash<QString, QString> &names)
{
    m_recordingNames = names;
    refresh();
}

void SourcesPanel::selectFragment(const QString &id)
{
    for (int i = 0; i < m_tree->topLevelItemCount(); ++i) {
        QTreeWidgetItem *top = m_tree->topLevelItem(i);
        for (int j = 0; j < top->childCount(); ++j) {
            if (top->child(j)->data(0, FragmentRole).toString() == id) {
                top->setExpanded(true);
                m_tree->setCurrentItem(top->child(j));
                return;
            }
        }
    }
}

void SourcesPanel::showMenu(const QPoint &pos)
{
    QTreeWidgetItem *item = m_tree->itemAt(pos);
    QMenu menu;
    if (item) {
        const QString key = item->data(0, KeyRole).toString();
        const QString fragment = item->data(0, FragmentRole).toString();
        if (!fragment.isEmpty()) {
            menu.addAction(tr("Insert quotation into the text"), this,
                           [this, fragment] { emit insertQuoteRequested(fragment); });
            menu.addAction(tr("Show in source"), this, [this, fragment] { emit fragmentActivated(fragment); });
            menu.addAction(tr("Evidence for a conclusion…"), this, [this, fragment] { emit addToClaimRequested(fragment); });
            menu.addSeparator();
            menu.addAction(tr("Delete fragment"), this, [this, fragment] { emit removeFragmentRequested(fragment); });
        } else {
            if (m_data && m_data->source(key).isInterview()) {
                menu.addAction(tr("Correct the transcript"), this, [this, key] { emit transcriptRequested(key); });
                menu.addAction(tr("Show beside the text"), this, [this, key] { emit sourceActivated(key); });
                menu.addAction(tr("Transcribe…"), this, [this, key] { emit transcribeRequested(key); });
                menu.addAction(tr("Name, language and speakers…"), this, [this, key] { emit detailsRequested(key); });
            } else {
                menu.addAction(tr("Open"), this, [this, key] { emit sourceActivated(key); });
            }
            menu.addSeparator();
            menu.addAction(tr("Remove from project…"), this, [this, key] { emit removeSourceRequested(key); });
        }
        menu.addSeparator();
    }
    menu.addAction(tr("Import PDF…"), this, &SourcesPanel::importRequested);
    menu.addAction(tr("Add interview…"), this, &SourcesPanel::interviewRequested);
    menu.exec(m_tree->viewport()->mapToGlobal(pos));
}
