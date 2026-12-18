// SPDX-License-Identifier: MPL-2.0
#pragma once

#include "project/ProjectData.h"

#include <QWidget>

class QCheckBox;
class QLabel;
class QListWidget;
class QListWidgetItem;
class QPushButton;

// Remarks from a reviewed DOCX as a list to tick off. Clicking one shows its place in the
// chapter; an insertion or a deletion can be applied there.
class RemarksPanel : public QWidget
{
    Q_OBJECT
public:
    explicit RemarksPanel(QWidget *parent = nullptr);
    void setData(ProjectData *projectData);
    // Remarks whose place was not found get a note; set by the window after locating them.
    void setUnplaced(const QSet<QString> &ids);
    void refresh();

    QListWidget *list() const { return m_list; }
    QPushButton *applyButton() const { return m_apply; }
    QCheckBox *showDoneBox() const { return m_showDone; }
    QString currentId() const;

signals:
    void loadRequested();
    void openRequested(const QString &id);
    void applyRequested(const QString &id);
    void removeRequested(const QString &document);

private:
    void updateButtons();

    ProjectData *m_data = nullptr;
    QSet<QString> m_unplaced;
    QPushButton *m_load;
    QPushButton *m_apply;
    QCheckBox *m_showDone;
    QListWidget *m_list;
    QLabel *m_empty;
    bool m_filling = false;
};
