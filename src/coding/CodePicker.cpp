// SPDX-License-Identifier: MPL-2.0
#include "CodePicker.h"

#include "project/ProjectData.h"

CodePicker::CodePicker(ProjectData *data, const QStringList &current, QWidget *parent)
    : Picker(tr("Code… (Enter applies, a new name creates it)"), parent)
    , m_data(data)
{
    QList<Item> items;
    for (const ProjectData::Code &c : data->codes())
        items << Item{c.id, c.name, QColor(c.color), current.contains(c.id), c.description,
                      tr("Already on this fragment; Enter removes it")};
    setCreateLabel(tr("New code “%1”"));
    setItems(items);
}

void CodePicker::accept()
{
    Picker::accept();
    if (result() != Accepted)
        return;
    m_code = Picker::chosen();
    if (!createdText().isEmpty()) {
        ProjectData::Code c;
        c.name = createdText();
        if (!m_data->saveCode(c)) {
            setResult(Rejected);
            return;
        }
        m_code = c.id;
    }
}
