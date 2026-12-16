// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <QDialog>

class ProjectData;
class QLineEdit;
class QListWidget;

// Ctrl+K on a selection: type to filter the codes, Enter to apply one, or type
// a new name and press Enter to create it. Codes already on the fragment are ticked.
class CodePicker : public QDialog
{
    Q_OBJECT
public:
    CodePicker(ProjectData *data, const QStringList &current, QWidget *parent = nullptr);

    // The chosen code's id (created if it was new), or empty.
    QString chosen() const { return m_chosen; }
    // Removing a ticked code instead of adding it.
    bool removes() const { return m_removes; }

protected:
    bool eventFilter(QObject *watched, QEvent *event) override;

private:
    void fill();
    void accept() override;

    ProjectData *m_data;
    QStringList m_current;
    QLineEdit *m_filter;
    QListWidget *m_list;
    QString m_chosen;
    bool m_removes = false;
};
