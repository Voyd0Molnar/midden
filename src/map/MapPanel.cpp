// SPDX-License-Identifier: MPL-2.0
#include "MapPanel.h"

#include "MapView.h"

#include <QButtonGroup>
#include <QHBoxLayout>
#include <QSettings>
#include <QToolButton>
#include <QVBoxLayout>

MapPanel::MapPanel(QWidget *parent)
    : QWidget(parent)
    , m_view(new MapView)
    , m_local(new QToolButton)
    , m_all(new QToolButton)
    , m_sources(new QToolButton)
    , m_fit(new QToolButton)
{
    m_local->setText(tr("Local"));
    m_local->setToolTip(tr("The open note and what links to it, two steps out"));
    m_all->setText(tr("All"));
    m_all->setToolTip(tr("Every note in the project"));
    m_sources->setText(tr("Sources"));
    m_sources->setToolTip(tr("Show cited sources (squares)"));
    m_fit->setText(QStringLiteral("⤢"));
    m_fit->setToolTip(tr("Fit to view (or double-click the background)"));
    for (QToolButton *b : {m_local, m_all, m_sources})
        b->setCheckable(true);
    auto *group = new QButtonGroup(this);
    group->addButton(m_local);
    group->addButton(m_all);
    group->setExclusive(true);

    const QSettings s;
    (s.value(QStringLiteral("map/local"), true).toBool() ? m_local : m_all)->setChecked(true);
    m_sources->setChecked(s.value(QStringLiteral("map/sources"), true).toBool());

    auto *bar = new QHBoxLayout;
    bar->setContentsMargins(4, 2, 4, 2);
    bar->setSpacing(2);
    bar->addWidget(m_local);
    bar->addWidget(m_all);
    bar->addStretch();
    bar->addWidget(m_sources);
    bar->addWidget(m_fit);
    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(0);
    layout->addLayout(bar);
    layout->addWidget(m_view, 1);

    connect(group, &QButtonGroup::buttonToggled, this, [this](QAbstractButton *, bool on) {
        if (!on)
            return;
        QSettings().setValue(QStringLiteral("map/local"), isLocal());
        update();
        m_view->fitToView(true);
    });
    connect(m_sources, &QToolButton::toggled, this, [this](bool on) {
        QSettings().setValue(QStringLiteral("map/sources"), on);
        update();
    });
    connect(m_fit, &QToolButton::clicked, this, [this] { m_view->fitToView(true); });
    connect(m_view, &MapView::noteActivated, this, &MapPanel::noteActivated);
    connect(m_view, &MapView::missingNoteActivated, this, &MapPanel::missingNoteActivated);
    connect(m_view, &MapView::sourceActivated, this, &MapPanel::sourceActivated);
    connect(m_view, &MapView::claimActivated, this, &MapPanel::claimActivated);
}

bool MapPanel::isLocal() const
{
    return m_local->isChecked();
}

void MapPanel::setLocal(bool local)
{
    (local ? m_local : m_all)->setChecked(true);
}

void MapPanel::setShowSources(bool show)
{
    m_sources->setChecked(show);
}

void MapPanel::setGraph(const LinkGraph &graph)
{
    m_full = graph;
    update();
}

void MapPanel::setCurrentNote(const QString &id)
{
    const bool changed = id != m_current;
    m_current = id;
    m_view->setCurrent(id);
    if (changed && isLocal()) {
        update();
        m_view->fitToView(true);
    }
}

void MapPanel::update()
{
    LinkGraph g = m_sources->isChecked() ? m_full : m_full.withoutSources();
    if (isLocal())
        g = g.neighbourhood(m_current, 2);
    m_view->setGraph(g);
    m_view->setCurrent(m_current);
}
