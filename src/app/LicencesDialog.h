// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <QDialog>

class QListWidget;
class QPlainTextEdit;

// The licences of MIDDEN and of the programs and libraries shipped with it: a list of
// the texts in `folder` (Tools::licencesFolder()) and the chosen one beside it. An
// installed Store package keeps its folder out of sight, so the texts are read here.
class LicencesDialog : public QDialog
{
    Q_OBJECT
public:
    explicit LicencesDialog(const QString &folder, QWidget *parent = nullptr);

private:
    void showText(int row);

    QListWidget *m_list = nullptr;
    QPlainTextEdit *m_text = nullptr;
};
