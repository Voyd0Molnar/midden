// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <QWidget>

class QButtonGroup;
class QMenu;
class QToolButton;

// The way through a work, as a row of named tiles: sources, coding, conclusions,
// map, writing, export. A click arranges the panels for that stage; the tile of
// the stage the panels show is marked.
class StagesBar : public QWidget
{
    Q_OBJECT
public:
    enum Stage { Sources, Coding, Conclusions, Map, Writing, Export, None = -1 };

    explicit StagesBar(QWidget *parent = nullptr);

    // The export tile opens this menu instead of being a stage of its own.
    void setExportMenu(QMenu *menu);
    // Marks a tile without emitting stageChosen; None clears the mark.
    void setCurrent(Stage stage);
    Stage current() const;
    QToolButton *tile(Stage stage) const;
    static QString name(Stage stage);

signals:
    void stageChosen(StagesBar::Stage stage);

protected:
    void changeEvent(QEvent *event) override;

private:
    void retranslate();

    QButtonGroup *m_group;
    QList<QToolButton *> m_tiles;
};
