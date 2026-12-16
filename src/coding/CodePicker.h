// SPDX-License-Identifier: MPL-2.0
#pragma once

#include "Picker.h"

class ProjectData;

// Ctrl+K on a selection: type to filter the codes, Enter to apply one, or type
// a new name and press Enter to create it. Codes already on the fragment are ticked.
class CodePicker : public Picker
{
    Q_OBJECT
public:
    CodePicker(ProjectData *data, const QStringList &current, QWidget *parent = nullptr);

    // The chosen code's id (created if it was new), or empty.
    QString chosen() const { return m_code; }
    // Removing a ticked code instead of adding it.
    bool removes() const { return chosenTicked(); }

protected:
    void accept() override;

private:
    ProjectData *m_data;
    QString m_code;
};
