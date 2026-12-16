// SPDX-License-Identifier: MPL-2.0
#include "StandardButtons.h"

#include <QAbstractButton>
#include <QApplication>
#include <QDialogButtonBox>
#include <QEvent>

namespace {

struct Text {
    QDialogButtonBox::StandardButton button;
    const char *text;
};

const Text texts[] = {
    {QDialogButtonBox::Ok, QT_TRANSLATE_NOOP("StandardButtons", "&OK")},
    {QDialogButtonBox::Save, QT_TRANSLATE_NOOP("StandardButtons", "&Save")},
    {QDialogButtonBox::SaveAll, QT_TRANSLATE_NOOP("StandardButtons", "Save All")},
    {QDialogButtonBox::Open, QT_TRANSLATE_NOOP("StandardButtons", "&Open")},
    {QDialogButtonBox::Yes, QT_TRANSLATE_NOOP("StandardButtons", "&Yes")},
    {QDialogButtonBox::YesToAll, QT_TRANSLATE_NOOP("StandardButtons", "Yes to &All")},
    {QDialogButtonBox::No, QT_TRANSLATE_NOOP("StandardButtons", "&No")},
    {QDialogButtonBox::NoToAll, QT_TRANSLATE_NOOP("StandardButtons", "N&o to All")},
    {QDialogButtonBox::Abort, QT_TRANSLATE_NOOP("StandardButtons", "Abort")},
    {QDialogButtonBox::Retry, QT_TRANSLATE_NOOP("StandardButtons", "Retry")},
    {QDialogButtonBox::Ignore, QT_TRANSLATE_NOOP("StandardButtons", "Ignore")},
    {QDialogButtonBox::Close, QT_TRANSLATE_NOOP("StandardButtons", "&Close")},
    {QDialogButtonBox::Cancel, QT_TRANSLATE_NOOP("StandardButtons", "&Cancel")},
    {QDialogButtonBox::Discard, QT_TRANSLATE_NOOP("StandardButtons", "&Discard")},
    {QDialogButtonBox::Help, QT_TRANSLATE_NOOP("StandardButtons", "&Help")},
    {QDialogButtonBox::Apply, QT_TRANSLATE_NOOP("StandardButtons", "&Apply")},
    {QDialogButtonBox::Reset, QT_TRANSLATE_NOOP("StandardButtons", "&Reset")},
    {QDialogButtonBox::RestoreDefaults, QT_TRANSLATE_NOOP("StandardButtons", "Restore Defaults")},
};

class Filter : public QObject
{
public:
    using QObject::QObject;
    bool eventFilter(QObject *watched, QEvent *event) override
    {
        if (event->type() == QEvent::Show)
            if (auto *box = qobject_cast<QDialogButtonBox *>(watched))
                for (QAbstractButton *b : box->buttons()) {
                    const QDialogButtonBox::StandardButton which = box->standardButton(b);
                    for (const Text &t : texts)
                        if (t.button == which) {
                            b->setText(QCoreApplication::translate("StandardButtons", t.text));
                            break;
                        }
                }
        return false;
    }
};

} // namespace

namespace StandardButtons {

void install(QApplication *app)
{
    app->installEventFilter(new Filter(app));
}

} // namespace StandardButtons
