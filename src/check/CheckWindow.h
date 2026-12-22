// SPDX-License-Identifier: MPL-2.0
#pragma once

#include "WorkCheck.h"

#include <QDialog>

class QLabel;
class QPushButton;
class QTreeWidget;

// What the check of the whole work found, beside the main window while it is put right:
// a click goes to the place, and where MIDDEN knows the page it can write it.
class CheckWindow : public QDialog
{
    Q_OBJECT
public:
    explicit CheckWindow(QWidget *parent = nullptr);

    void setRunning();
    void setProblems(const QList<WorkCheck::Problem> &problems, int texts);
    QTreeWidget *tree() const { return m_tree; }
    QPushButton *fixButton() const { return m_fix; }
    QPushButton *againButton() const { return m_again; }
    QString summary() const;

signals:
    void openRequested(const WorkCheck::Problem &problem);
    void fixRequested(const WorkCheck::Problem &problem);
    void againRequested();

private:
    const WorkCheck::Problem *current() const;

    QList<WorkCheck::Problem> m_problems;
    QLabel *m_summary;
    QTreeWidget *m_tree;
    QPushButton *m_fix;
    QPushButton *m_again;
};
