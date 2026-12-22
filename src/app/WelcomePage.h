// SPDX-License-Identifier: MPL-2.0
#pragma once

#include "StagesBar.h"

#include <QAbstractButton>
#include <QWidget>

class QGridLayout;
class QLabel;
class QPushButton;
class QVBoxLayout;

// One step of the way through a work: a small drawing, its name and what is done there.
// The same marked words go through all six drawings on one thread.
class StepCard : public QAbstractButton
{
    Q_OBJECT
public:
    explicit StepCard(StagesBar::Stage stage, QWidget *parent = nullptr);

    StagesBar::Stage stage() const { return m_stage; }
    static QString explanation(StagesBar::Stage stage);
    // Where the thread goes on: not before the first step or after the last one.
    void setThread(bool in, bool out);
    int heightForWidth(int width) const override;
    bool hasHeightForWidth() const override { return true; }
    QSize sizeHint() const override;

protected:
    void paintEvent(QPaintEvent *event) override;
    void enterEvent(QEnterEvent *event) override;
    void leaveEvent(QEvent *event) override;

private:
    void drawPicture(QPainter &p, const QRectF &r) const;

    StagesBar::Stage m_stage;
    bool m_in = true;
    bool m_out = true;
};

// The first screen: what MIDDEN is for, shown as the way of one quotation from its source
// to the finished text, and the ways to begin.
class WelcomePage : public QWidget
{
    Q_OBJECT
public:
    explicit WelcomePage(QWidget *parent = nullptr);

    // With a project open the page is a reminder: steps lead into that project.
    void setProjectOpen(bool open);
    QVBoxLayout *recentLayout() const { return m_recent; }
    QWidget *recentBox() const { return m_recentBox; }
    StepCard *step(StagesBar::Stage stage) const { return m_steps.at(stage); }

signals:
    void newRequested();
    void openRequested();
    void exampleRequested();
    void backRequested();
    void stepChosen(StagesBar::Stage stage);

protected:
    void resizeEvent(QResizeEvent *event) override;
    void changeEvent(QEvent *event) override;

private:
    void arrange();
    void tint();

    QList<StepCard *> m_steps;
    QGridLayout *m_grid;
    QLabel *m_name = nullptr;
    QLabel *m_hint = nullptr;
    QLabel *m_drop = nullptr;
    QLabel *m_headline;
    QPushButton *m_back;
    QPushButton *m_example = nullptr;
    QVBoxLayout *m_recent;
    QWidget *m_recentBox;
    QWidget *m_content;
    QWidget *m_begin;
    QWidget *m_sheet;
    int m_columns = 0;
};
