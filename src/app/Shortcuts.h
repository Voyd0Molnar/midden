// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <QDialog>
#include <QKeySequence>
#include <QList>

class QAction;
class QKeySequenceEdit;
class QLabel;
class QLineEdit;
class QMenu;
class QMenuBar;
class QPushButton;
class QTreeWidget;
class QTreeWidgetItem;

// The keys of the commands in the menus. Every action with an object name is a command;
// the name is its id in the settings, where only the keys the user changed are kept.
class Shortcuts : public QObject
{
    Q_OBJECT
public:
    struct Command
    {
        QAction *action;
        QString group, name; // the menu and the command, as shown
        QList<QKeySequence> usual;
        bool fixed;          // copy, undo and the like: the text itself answers to these keys
        QString id() const;
    };
    enum Refusal {
        None,
        Plain, // a letter or another key that writes or moves in the text
        Text,  // Ctrl+C, Ctrl+Left…: the text takes it before any command
        Menu,  // Alt and the letter underlined in the menu bar
    };

    // Reads the commands from the menus, then the user's keys from the settings.
    Shortcuts(QMenuBar *menus, const QString &alwaysNeeded, QObject *parent = nullptr);

    const QList<Command> &commands() const { return m_commands; }
    const Command *command(const QString &id) const;
    // The command that has this key, other than the one asked for.
    const Command *owner(const QKeySequence &key, const Command *except = nullptr) const;
    Refusal refusal(const QKeySequence &key) const;
    bool isChanged(const Command &c) const;
    // The command that brings the menu bar back must keep a key.
    bool mayLose(const Command &c, const QList<QKeySequence> &keys) const;
    // Gives the command these keys and takes them from the commands that had them.
    bool set(const Command &c, const QList<QKeySequence> &keys);
    void restoreAll();

    static QString shown(const QList<QKeySequence> &keys);
    // A text of the program that names the usual keys, with the present ones in their place.
    static QString inText(const QString &text);

signals:
    void changed();

private:
    void collect(QMenu *menu, const QString &group);
    void load();
    void store(const Command &c);
    void updateTexts();

    QMenuBar *m_menus;
    QString m_needed;
    QList<Command> m_commands;
};

// Help > Keyboard shortcuts: all commands with their keys, which can be changed here.
class ShortcutsDialog : public QDialog
{
    Q_OBJECT
public:
    explicit ShortcutsDialog(Shortcuts *shortcuts, bool viMode, QWidget *parent = nullptr);
    ~ShortcutsDialog() override;

    void select(const QString &id);
    QTreeWidget *tree() const { return m_tree; }
    QLineEdit *filter() const { return m_filter; }
    QKeySequenceEdit *keyEdit() const { return m_edit; }
    QPushButton *takeButton() const { return m_take; }
    QPushButton *noneButton() const { return m_none; }
    QPushButton *usualButton() const { return m_usual; }
    QPushButton *allButton() const { return m_all; }
    QString message() const;

protected:
    void showEvent(QShowEvent *event) override;

private:
    void fill();
    void showRows();
    void showCurrent();
    void applyFilter();
    const Shortcuts::Command *current() const;
    void ask(const QList<QKeySequence> &keys);
    void give(const QList<QKeySequence> &keys);

    Shortcuts *m_shortcuts;
    bool m_vi;
    QList<QKeySequence> m_wanted; // waits for "Take it over"
    QKeySequence m_heard;         // in the field now, and answered
    QLineEdit *m_filter;
    QTreeWidget *m_tree;
    QKeySequenceEdit *m_edit;
    QPushButton *m_take, *m_none, *m_usual, *m_all;
    QLabel *m_message;
};
