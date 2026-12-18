// SPDX-License-Identifier: MPL-2.0
#include "StagesBar.h"

#include <QButtonGroup>
#include <QEvent>
#include <QHBoxLayout>
#include <QLabel>
#include <QMenu>
#include <QToolButton>

StagesBar::StagesBar(QWidget *parent)
    : QWidget(parent)
    , m_group(new QButtonGroup(this))
{
    // One row of text, never more, whatever room the window has.
    setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Fixed);
    auto *row = new QHBoxLayout(this);
    row->setContentsMargins(0, 2, 0, 4);
    row->setSpacing(2);
    row->addStretch();
    for (int s = Sources; s <= Export; ++s) {
        if (s != Sources) {
            auto *arrow = new QLabel(QStringLiteral("›"));
            arrow->setObjectName(QStringLiteral("stageArrow"));
            arrow->setAccessibleName(QString()); // decoration only
            row->addWidget(arrow);
        }
        auto *tile = new QToolButton;
        tile->setObjectName(QStringLiteral("stageTile"));
        tile->setFocusPolicy(Qt::TabFocus);
        tile->setCursor(Qt::PointingHandCursor);
        tile->setAutoRaise(true); // a name, not a button, until the pointer is over it
        if (s != Export) {
            tile->setCheckable(true);
            m_group->addButton(tile, s);
        } else {
            tile->setPopupMode(QToolButton::InstantPopup);
        }
        m_tiles << tile;
        row->addWidget(tile);
    }
    row->addStretch();
    m_group->setExclusive(true);
    connect(m_group, &QButtonGroup::idClicked, this, [this](int id) { emit stageChosen(Stage(id)); });
    retranslate();
}

QString StagesBar::name(Stage stage)
{
    switch (stage) {
    case Sources:
        return tr("Sources");
    case Coding:
        return tr("Coding");
    case Conclusions:
        return tr("Conclusions");
    case Map:
        return tr("Map");
    case Writing:
        return tr("Writing");
    case Export:
        return tr("Export");
    case None:
        break;
    }
    return {};
}

void StagesBar::retranslate()
{
    static const char *const tips[] = {
        QT_TR_NOOP("Read the sources: books, texts and interviews"),
        QT_TR_NOOP("Mark fragments and give them codes"),
        QT_TR_NOOP("Draw conclusions from the fragments"),
        QT_TR_NOOP("See how notes, sources and conclusions link up"),
        QT_TR_NOOP("Write, with the preview beside the text"),
        QT_TR_NOOP("Export the text or the whole work"),
    };
    for (int s = Sources; s <= Export; ++s) {
        m_tiles.at(s)->setText(name(Stage(s)));
        m_tiles.at(s)->setToolTip(tr(tips[s]));
    }
}

void StagesBar::setExportMenu(QMenu *menu)
{
    m_tiles.at(Export)->setMenu(menu);
}

void StagesBar::setCurrent(Stage stage)
{
    if (stage == None || stage == Export) {
        // An exclusive group keeps one button checked; lift that while clearing.
        m_group->setExclusive(false);
        if (QAbstractButton *b = m_group->checkedButton())
            b->setChecked(false);
        m_group->setExclusive(true);
        return;
    }
    if (QAbstractButton *b = m_group->button(stage))
        b->setChecked(true);
}

StagesBar::Stage StagesBar::current() const
{
    const int id = m_group->checkedId();
    return id < 0 ? None : Stage(id);
}

QToolButton *StagesBar::tile(Stage stage) const
{
    return stage >= Sources && stage <= Export ? m_tiles.at(stage) : nullptr;
}

void StagesBar::changeEvent(QEvent *event)
{
    QWidget::changeEvent(event);
    if (event->type() == QEvent::LanguageChange)
        retranslate();
}
