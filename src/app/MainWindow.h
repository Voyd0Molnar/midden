// SPDX-License-Identifier: MPL-2.0
#pragma once

#include "project/Project.h"

#include <QMainWindow>
#include <QTimer>

class Editor;
class PreviewPanel;
class LatexBlocks;
class QFileSystemModel;
class QFileSystemWatcher;
class QLabel;
class QSplitter;
class QStackedWidget;
class QTreeView;
class QAction;
class QMenu;

class MainWindow : public QMainWindow
{
    Q_OBJECT
public:
    explicit MainWindow(QWidget *parent = nullptr);
    ~MainWindow() override;

    bool openProject(const QString &root, const QString &file = QString());
    bool openFile(const QString &path);
    void setViMode(bool on);
    PreviewPanel *preview() const { return m_preview; }
    Editor *editor() const { return m_editor; }

protected:
    void closeEvent(QCloseEvent *event) override;
    bool eventFilter(QObject *watched, QEvent *event) override;

private:
    void buildUi();
    void buildMenus();
    void buildThemeMenu(QMenu *menu);
    void buildLanguageMenu(QMenu *menu);
    void restoreSettings();
    void newProject();
    void chooseProject();
    void newFile();
    bool save();
    void exportTo(const QString &format);
    void documentChanged();
    void updateStatus();
    void updateTitle();
    void fileChangedOnDisk(const QString &path);
    void showAbout();

    Project m_project;
    QString m_file;
    bool m_dirty = false;
    bool m_loading = false;

    QStackedWidget *m_stack = nullptr;
    QSplitter *m_splitter = nullptr;
    QTreeView *m_tree = nullptr;
    QFileSystemModel *m_model = nullptr;
    Editor *m_editor = nullptr;
    LatexBlocks *m_blocks = nullptr;
    PreviewPanel *m_preview = nullptr;
    QFileSystemWatcher *m_watcher = nullptr;

    QLabel *m_modeLabel = nullptr;
    QLabel *m_commandLabel = nullptr;
    QLabel *m_wordsLabel = nullptr;
    QLabel *m_savedLabel = nullptr;

    QAction *m_viAction = nullptr;
    QAction *m_treeAction = nullptr;
    QAction *m_previewAction = nullptr;
    QAction *m_monoAction = nullptr;
    QList<QAction *> m_projectActions;

    QTimer m_previewTimer;
    QTimer m_autosaveTimer;
};
