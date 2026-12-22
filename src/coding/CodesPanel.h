// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <QWidget>

class ProjectData;
class QTreeWidget;
class QTreeWidgetItem;
class QLabel;

// The code book: codes with how often they are used, and under each code the
// coded fragments of interviews and books.
class CodesPanel : public QWidget
{
    Q_OBJECT
public:
    explicit CodesPanel(QWidget *parent = nullptr);
    void setProject(ProjectData *data);
    void refresh();
    void showKeys(); // the hint, with the present keys
    QTreeWidget *tree() const { return m_tree; }

signals:
    void fragmentActivated(const QString &fragmentId);
    void insertQuoteRequested(const QString &fragmentId);
    void addToClaimRequested(const QString &fragmentId);
    void message(const QString &text);

private:
    void contextMenu(const QPoint &pos);
    void newCode();
    QTreeWidgetItem *codeItem(const QString &id) const;

    ProjectData *m_data = nullptr;
    QTreeWidget *m_tree;
    QLabel *m_hint;
};
