// SPDX-License-Identifier: MPL-2.0
#include "Shortcuts.h"

#include "ViMode.h"

#include <QAction>
#include <QCoreApplication>
#include <QDialogButtonBox>
#include <QHBoxLayout>
#include <QHash>
#include <QHeaderView>
#include <QKeyEvent>
#include <QKeySequenceEdit>
#include <QLabel>
#include <QLineEdit>
#include <QMenu>
#include <QMenuBar>
#include <QMessageBox>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QRegularExpression>
#include <QSettings>
#include <QSignalBlocker>
#include <QTreeWidget>
#include <QVBoxLayout>

#include <algorithm>

namespace {

const QString kGroup = QStringLiteral("shortcuts/");

QString plainName(const QAction *a)
{
    // Chinese and Japanese menus have the underlined letter in brackets: "ファイル(&F)".
    static const QRegularExpression letter(QStringLiteral("\\(&.\\)"));
    return a->text().remove(letter).remove(u'&').remove(QChar(0x2026));
}

// Whether a text field takes the key for itself, before the shortcuts of the window.
bool textTakes(const QKeySequence &key)
{
    static const auto *edit = new QPlainTextEdit; // never shown; as long as the program
    const QKeyCombination k = key[0];
    QKeyEvent e(QEvent::ShortcutOverride, k.key(), k.keyboardModifiers());
    e.ignore();
    QCoreApplication::sendEvent(const_cast<QPlainTextEdit *>(edit), &e);
    return e.isAccepted();
}

// Usual key (as the texts write it) -> what to say instead.
QHash<QString, QString> &replacements()
{
    static QHash<QString, QString> map;
    return map;
}

} // namespace

QString Shortcuts::Command::id() const
{
    return action->objectName();
}

Shortcuts::Shortcuts(QMenuBar *menus, const QString &alwaysNeeded, QObject *parent)
    : QObject(parent)
    , m_menus(menus)
    , m_needed(alwaysNeeded)
{
    for (QAction *top : menus->actions())
        if (top->menu())
            collect(top->menu(), plainName(top));
    load();
    updateTexts();
}

void Shortcuts::collect(QMenu *menu, const QString &group)
{
    for (QAction *a : menu->actions()) {
        if (a->menu())
            collect(a->menu(), group);
        else if (!a->isSeparator() && !a->objectName().isEmpty())
            m_commands << Command{a, group, plainName(a), a->shortcuts(),
                                  !a->shortcuts().isEmpty() && textTakes(a->shortcuts().first())};
    }
}

const Shortcuts::Command *Shortcuts::command(const QString &id) const
{
    const auto it = std::find_if(m_commands.cbegin(), m_commands.cend(), [&](const Command &c) { return c.id() == id; });
    return it == m_commands.cend() ? nullptr : &*it;
}

const Shortcuts::Command *Shortcuts::owner(const QKeySequence &key, const Command *except) const
{
    for (const Command &c : m_commands)
        if (&c != except && c.action->shortcuts().contains(key))
            return &c;
    return nullptr;
}

Shortcuts::Refusal Shortcuts::refusal(const QKeySequence &key) const
{
    const QKeyCombination k = key[0];
    const bool function = (k.key() >= Qt::Key_F1 && k.key() <= Qt::Key_F35) || k.key() >= Qt::Key_Back; // and media keys
#ifdef Q_OS_MACOS
    const Qt::KeyboardModifiers commands = Qt::ControlModifier | Qt::MetaModifier; // Option writes: "ƒ", "ł"
#else
    const Qt::KeyboardModifiers commands = Qt::ControlModifier | Qt::AltModifier | Qt::MetaModifier;
#endif
    if (!function && !(k.keyboardModifiers() & commands))
        return Plain;
    if (textTakes(key))
        return Text;
    for (const QAction *top : m_menus->actions())
        if (!key.isEmpty() && QKeySequence::mnemonic(top->text()) == key)
            return Menu;
    return None;
}

bool Shortcuts::isChanged(const Command &c) const
{
    return c.action->shortcuts() != c.usual;
}

bool Shortcuts::mayLose(const Command &c, const QList<QKeySequence> &keys) const
{
    if (c.fixed)
        return false;
    if (c.id() != m_needed)
        return true;
    const QList<QKeySequence> has = c.action->shortcuts();
    return std::any_of(has.cbegin(), has.cend(), [&](const QKeySequence &k) { return !keys.contains(k); });
}

void Shortcuts::store(const Command &c)
{
    QSettings s;
    if (isChanged(c))
        s.setValue(kGroup + c.id(), QKeySequence::listToString(c.action->shortcuts(), QKeySequence::PortableText));
    else
        s.remove(kGroup + c.id());
}

bool Shortcuts::set(const Command &c, const QList<QKeySequence> &keys)
{
    if (c.fixed || (keys.isEmpty() && c.id() == m_needed))
        return false;
    QList<const Command *> losers;
    for (const Command &other : std::as_const(m_commands)) {
        const QList<QKeySequence> has = other.action->shortcuts();
        if (&other == &c || !std::any_of(has.cbegin(), has.cend(), [&](const QKeySequence &k) { return keys.contains(k); }))
            continue;
        if (!mayLose(other, keys))
            return false;
        losers << &other;
    }
    for (const Command *other : std::as_const(losers)) {
        QList<QKeySequence> left = other->action->shortcuts();
        left.removeIf([&](const QKeySequence &k) { return keys.contains(k); });
        other->action->setShortcuts(left);
        store(*other);
    }
    c.action->setShortcuts(keys);
    store(c);
    updateTexts();
    emit changed();
    return true;
}

void Shortcuts::restoreAll()
{
    for (const Command &c : std::as_const(m_commands)) {
        c.action->setShortcuts(c.usual);
        store(c);
    }
    updateTexts();
    emit changed();
}

void Shortcuts::load()
{
    // The settings can be edited by hand, or be from another version: a key that cannot
    // work is left out, and one given twice stays with the first command.
    const QSettings s;
    QList<QKeySequence> taken;
    QList<const Command *> untouched;
    for (const Command &c : std::as_const(m_commands)) {
        const QVariant v = s.value(kGroup + c.id());
        if (c.fixed || !v.isValid()) {
            untouched << &c;
            continue;
        }
        const QString text = v.toString();
        QList<QKeySequence> keys;
        for (const QKeySequence &k : QKeySequence::listFromString(text, QKeySequence::PortableText))
            if (k.count() == 1 && k[0].key() != Qt::Key_unknown && refusal(k) == None && !taken.contains(k) && !keys.contains(k))
                keys << k;
        if (keys.isEmpty() && (!text.isEmpty() || c.id() == m_needed)) {
            untouched << &c;
            continue;
        }
        c.action->setShortcuts(keys);
        taken << keys;
    }
    for (const Command *c : std::as_const(untouched)) {
        QList<QKeySequence> left = c->usual;
        left.removeIf([&](const QKeySequence &k) { return taken.contains(k); });
        // Its only key went to another command by hand: that one gives it back.
        if (left.isEmpty() && c->id() == m_needed) {
            for (const Command &other : std::as_const(m_commands))
                if (&other != c) {
                    QList<QKeySequence> keys = other.action->shortcuts();
                    if (keys.removeIf([&](const QKeySequence &k) { return c->usual.contains(k); }))
                        other.action->setShortcuts(keys);
                }
            left = c->usual;
        }
        if (left != c->usual)
            c->action->setShortcuts(left);
    }
}

QString Shortcuts::shown(const QList<QKeySequence> &keys)
{
    QStringList out;
    for (const QKeySequence &k : keys)
        out << k.toString(QKeySequence::NativeText);
    return out.join(QStringLiteral(", "));
}

void Shortcuts::updateTexts()
{
    replacements().clear();
    for (const Command &c : std::as_const(m_commands)) {
        const QList<QKeySequence> has = c.action->shortcuts();
        for (const QKeySequence &k : c.usual)
            if (!has.contains(k))
                replacements().insert(k.toString(QKeySequence::PortableText),
                                      has.isEmpty() ? QStringLiteral("“%1”").arg(c.name)
                                                    : has.first().toString(QKeySequence::NativeText));
    }
}

QString Shortcuts::inText(const QString &text)
{
    if (replacements().isEmpty())
        return text;
    static const QRegularExpression key(QStringLiteral("(?:(?:Ctrl|Alt|Shift)\\+)+(?:[A-Z0-9](?![A-Za-z0-9])|/)"));
    QString out;
    qsizetype at = 0;
    for (auto it = key.globalMatch(text); it.hasNext();) {
        const QRegularExpressionMatch m = it.next();
        out += QStringView(text).mid(at, m.capturedStart() - at);
        out += replacements().value(m.captured(), m.captured());
        at = m.capturedEnd();
    }
    out += QStringView(text).mid(at);
    return out;
}

// --- the window -------------------------------------------------------------------------

ShortcutsDialog::ShortcutsDialog(Shortcuts *shortcuts, bool viMode, QWidget *parent)
    : QDialog(parent)
    , m_shortcuts(shortcuts)
    , m_vi(viMode)
{
    setWindowTitle(tr("Keyboard shortcuts"));
    auto *layout = new QVBoxLayout(this);
    m_filter = new QLineEdit;
    m_filter->setPlaceholderText(tr("Filter, e.g. version or F9"));
    m_filter->setClearButtonEnabled(true);
    layout->addWidget(m_filter);
    m_tree = new QTreeWidget;
    m_tree->setColumnCount(2);
    m_tree->setHeaderLabels({tr("Command"), tr("Shortcut")});
    m_tree->setRootIsDecorated(false);
    m_tree->setAlternatingRowColors(true);
    m_tree->setUniformRowHeights(true);
    layout->addWidget(m_tree, 1);

    auto *row = new QHBoxLayout;
    auto *label = new QLabel(tr("&New keys:"));
    m_edit = new QKeySequenceEdit;
    m_edit->setMaximumSequenceLength(1);
    label->setBuddy(m_edit);
    m_none = new QPushButton(tr("N&o keys"));
    m_usual = new QPushButton(tr("&Usual keys"));
    row->addWidget(label);
    row->addWidget(m_edit, 1);
    row->addWidget(m_none);
    row->addWidget(m_usual);
    layout->addLayout(row);

    auto *answer = new QHBoxLayout;
    m_message = new QLabel;
    m_message->setWordWrap(true);
    m_message->setTextFormat(Qt::PlainText);
    // Room for two lines, so that the list does not jump with every message.
    m_message->setMinimumHeight(2 * m_message->fontMetrics().lineSpacing());
    m_take = new QPushButton(tr("&Take it over"));
    m_take->setVisible(false);
    answer->addWidget(m_message, 1);
    answer->addWidget(m_take);
    layout->addLayout(answer);

    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Close);
    m_all = buttons->addButton(tr("&Restore all…"), QDialogButtonBox::ResetRole);
    layout->addWidget(buttons);
    for (QPushButton *b : {m_none, m_usual, m_take, m_all})
        b->setAutoDefault(false);

    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    connect(m_filter, &QLineEdit::textChanged, this, &ShortcutsDialog::applyFilter);
    connect(m_tree, &QTreeWidget::currentItemChanged, this, &ShortcutsDialog::showCurrent);
    connect(m_tree, &QTreeWidget::itemActivated, this, [this] {
        if (m_edit->isEnabled())
            m_edit->setFocus();
    });
    connect(m_edit, &QKeySequenceEdit::keySequenceChanged, this, [this](const QKeySequence &key) {
        // The field tells the same keys again when it loses the focus.
        if (key.isEmpty() || key == m_heard)
            return;
        m_heard = key;
        ask({key});
    });
    connect(m_take, &QPushButton::clicked, this, [this] { give(m_wanted); });
    connect(m_none, &QPushButton::clicked, this, [this] { ask({}); });
    connect(m_usual, &QPushButton::clicked, this, [this] {
        if (const auto *c = current())
            ask(c->usual);
    });
    connect(m_all, &QPushButton::clicked, this, [this] {
        if (QMessageBox::question(this, tr("Keyboard shortcuts"), tr("Give every command its usual keys again?")) != QMessageBox::Yes)
            return;
        m_shortcuts->restoreAll();
        showCurrent();
    });
    connect(m_shortcuts, &Shortcuts::changed, this, &ShortcutsDialog::showRows);
    fill();
    showCurrent();
    resize(660, 680);
}

ShortcutsDialog::~ShortcutsDialog()
{
    // The field loses the focus while the window goes, and would still tell it.
    m_edit->disconnect(this);
}

void ShortcutsDialog::showEvent(QShowEvent *event)
{
    QDialog::showEvent(event);
    // The rows were measured before the window had its style (they were too low on Windows).
    m_tree->doItemsLayout();
}

QString ShortcutsDialog::message() const
{
    return m_message->text();
}

void ShortcutsDialog::fill()
{
    QTreeWidgetItem *group = nullptr;
    const auto heading = [this](const QString &text) {
        auto *item = new QTreeWidgetItem(m_tree, {text});
        QFont f = item->font(0);
        f.setBold(true);
        item->setFont(0, f);
        item->setFlags(Qt::ItemIsEnabled);
        item->setFirstColumnSpanned(true);
        return item;
    };
    for (const Shortcuts::Command &c : m_shortcuts->commands()) {
        if (!group || group->text(0) != c.group)
            group = heading(c.group);
        auto *item = new QTreeWidgetItem(group, {c.name});
        item->setData(0, Qt::UserRole, c.id());
    }
    // Keys that live in the text itself.
    group = heading(tr("In the text"));
    new QTreeWidgetItem(group, {tr("Open a citation's source, a note or a conclusion"), tr("Ctrl+click")});
    new QTreeWidgetItem(group, {tr("Find bar: next / previous match"), tr("Enter / Shift+Enter")});
    new QTreeWidgetItem(group, {tr("Close the find bar"), tr("Esc")});
    showRows();
    m_tree->expandAll();
    m_tree->resizeColumnToContents(0);
}

void ShortcutsDialog::showRows()
{
    for (QTreeWidgetItemIterator it(m_tree); *it; ++it) {
        const auto *c = m_shortcuts->command((*it)->data(0, Qt::UserRole).toString());
        if (!c)
            continue;
        const bool changed = m_shortcuts->isChanged(*c);
        (*it)->setText(1, Shortcuts::shown(c->action->shortcuts()));
        QFont f = m_tree->font();
        f.setBold(changed);
        (*it)->setFont(1, f);
        (*it)->setToolTip(1, !changed ? QString()
                             : c->usual.isEmpty() ? tr("Usually without keys")
                                                  : tr("Usually %1").arg(Shortcuts::shown(c->usual)));
    }
    applyFilter();
}

void ShortcutsDialog::applyFilter()
{
    const QString t = m_filter->text().trimmed();
    for (int g = 0; g < m_tree->topLevelItemCount(); ++g) {
        QTreeWidgetItem *group = m_tree->topLevelItem(g);
        int shown = 0;
        for (int i = 0; i < group->childCount(); ++i) {
            QTreeWidgetItem *it = group->child(i);
            // The command being changed stays in view when its new keys no longer match.
            const bool match = t.isEmpty() || it->text(0).contains(t, Qt::CaseInsensitive)
                || it->text(1).contains(t, Qt::CaseInsensitive) || (it->isSelected() && !m_filter->hasFocus());
            it->setHidden(!match);
            shown += match;
        }
        group->setHidden(shown == 0);
    }
}

const Shortcuts::Command *ShortcutsDialog::current() const
{
    const QTreeWidgetItem *item = m_tree->currentItem();
    return item ? m_shortcuts->command(item->data(0, Qt::UserRole).toString()) : nullptr;
}

void ShortcutsDialog::select(const QString &id)
{
    for (QTreeWidgetItemIterator it(m_tree); *it; ++it)
        if ((*it)->data(0, Qt::UserRole).toString() == id)
            m_tree->setCurrentItem(*it);
}

void ShortcutsDialog::showCurrent()
{
    const auto *c = current();
    const bool free = c && !c->fixed;
    m_wanted.clear();
    m_take->hide();
    {
        const QSignalBlocker block(m_edit);
        const QList<QKeySequence> keys = c ? c->action->shortcuts() : QList<QKeySequence>();
        m_heard = keys.isEmpty() ? QKeySequence() : keys.first();
        m_edit->setKeySequence(m_heard);
    }
    m_edit->setEnabled(free);
    m_none->setEnabled(free && !c->action->shortcuts().isEmpty());
    m_usual->setEnabled(free && m_shortcuts->isChanged(*c));
    m_message->setText(free ? tr("Click the field and press the new keys for “%1”.").arg(c->name)
                       : m_tree->currentItem() ? tr("These keys belong to the text and stay as they are.")
                                               : tr("Choose a command to change its keys."));
}

void ShortcutsDialog::ask(const QList<QKeySequence> &keys)
{
    const auto *c = current();
    if (!c || c->fixed)
        return;
    m_wanted.clear();
    m_take->hide();
    if (keys == c->action->shortcuts()) {
        showCurrent();
        return;
    }
    if (keys.isEmpty() && !m_shortcuts->mayLose(*c, c->action->shortcuts())) {
        m_message->setText(tr("“%1” needs keys of its own: they bring the hidden menu bar back.").arg(c->name));
        return;
    }
    for (const QKeySequence &k : keys) {
        const QString name = k.toString(QKeySequence::NativeText);
        if (c->usual.contains(k))
            continue;
        switch (m_shortcuts->refusal(k)) {
        case Shortcuts::None:
            continue;
        case Shortcuts::Plain:
            m_message->setText(tr("%1 is needed for writing. Add Ctrl, or take one of the F keys.").arg(name));
            return;
        case Shortcuts::Text:
            m_message->setText(tr("%1 already does something in the text itself. Choose other keys.").arg(name));
            return;
        case Shortcuts::Menu:
            m_message->setText(tr("%1 opens a menu. Choose other keys.").arg(name));
            return;
        }
    }
    QStringList owners;
    for (const QKeySequence &k : keys)
        if (const auto *o = m_shortcuts->owner(k, c)) {
            if (!m_shortcuts->mayLose(*o, keys)) {
                m_message->setText(tr("“%1” needs keys of its own: they bring the hidden menu bar back.").arg(o->name));
                return;
            }
            if (!owners.contains(o->name))
                owners << o->name;
        }
    if (!owners.isEmpty()) {
        m_wanted = keys;
        m_message->setText(tr("%1 is used by “%2”, which would lose it.").arg(Shortcuts::shown(keys), owners.join(QStringLiteral("”, “"))));
        m_take->show();
        return;
    }
    give(keys);
}

void ShortcutsDialog::give(const QList<QKeySequence> &keys)
{
    const auto *c = current();
    if (!c || !m_shortcuts->set(*c, keys))
        return;
    showCurrent();
    QString said = keys.isEmpty() ? tr("“%1” has no keys now.").arg(c->name)
                                  : tr("“%1” now has %2.").arg(c->name, Shortcuts::shown(keys));
    // Outside insert mode the vi mode comes first.
    if (m_vi && std::any_of(keys.cbegin(), keys.cend(), [](const QKeySequence &k) { return ViMode::takes(k); }))
        said += u' ' + tr("In vi mode the keys work only while inserting text.");
    m_message->setText(said);
}
