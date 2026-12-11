// SPDX-License-Identifier: MPL-2.0
#include "MainWindow.h"

#include "Themes.h"
#include "Tools.h"
#include "ViMode.h"
#include "editor/Editor.h"
#include "export/Exporter.h"
#include "preview/LatexBlocks.h"
#include "preview/PreviewPanel.h"

#include <QAction>
#include <QActionGroup>
#include <QApplication>
#include <QCloseEvent>
#include <QDesktopServices>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QFileSystemModel>
#include <QFileSystemWatcher>
#include <QFutureWatcher>
#include <QHeaderView>
#include <QInputDialog>
#include <QLabel>
#include <QMenuBar>
#include <QMessageBox>
#include <QPushButton>
#include <QSaveFile>
#include <QSettings>
#include <QSplitter>
#include <QStackedWidget>
#include <QStatusBar>
#include <QTreeView>
#include <QUrl>
#include <QVBoxLayout>
#include <QtConcurrent>

MainWindow::MainWindow(QWidget *parent)
    : QMainWindow(parent)
{
    buildUi();
    buildMenus();

    m_previewTimer.setSingleShot(true);
    m_previewTimer.setInterval(250);
    connect(&m_previewTimer, &QTimer::timeout, this, [this] {
        m_preview->setText(m_editor->toPlainText(), Project::isPlainText(m_file));
    });
    m_autosaveTimer.setSingleShot(true);
    m_autosaveTimer.setInterval(1500);
    connect(&m_autosaveTimer, &QTimer::timeout, this, &MainWindow::save);

    restoreSettings();
}

MainWindow::~MainWindow()
{
    m_editor->document()->disconnect(this);
    m_previewTimer.stop();
    m_autosaveTimer.stop();
}

void MainWindow::buildUi()
{
    m_blocks = new LatexBlocks(this);
    m_editor = new Editor;
    m_editor->installEventFilter(this);
    m_preview = new PreviewPanel(m_blocks);

    m_model = new QFileSystemModel(this);
    m_model->setNameFilters({QStringLiteral("*.md"), QStringLiteral("*.markdown"), QStringLiteral("*.txt")});
    m_model->setNameFilterDisables(false);
    m_model->setFilter(QDir::AllDirs | QDir::Files | QDir::NoDotAndDotDot);
    m_tree = new QTreeView;
    m_tree->setModel(m_model);
    m_tree->setHeaderHidden(true);
    for (int c = 1; c < m_model->columnCount(); ++c)
        m_tree->hideColumn(c);
    m_tree->setFrameShape(QFrame::NoFrame);
    connect(m_tree, &QTreeView::activated, this, [this](const QModelIndex &index) {
        const QString path = m_model->filePath(index);
        if (QFileInfo(path).isFile())
            openFile(path);
    });
    connect(m_tree, &QTreeView::clicked, this, [this](const QModelIndex &index) {
        const QString path = m_model->filePath(index);
        if (QFileInfo(path).isFile())
            openFile(path);
    });

    m_splitter = new QSplitter(Qt::Horizontal);
    m_splitter->addWidget(m_tree);
    m_splitter->addWidget(m_editor);
    m_splitter->addWidget(m_preview);
    m_splitter->setStretchFactor(0, 0);
    m_splitter->setStretchFactor(1, 3);
    m_splitter->setStretchFactor(2, 2);
    m_splitter->setSizes({200, 640, 480});
    m_splitter->setChildrenCollapsible(false);

    // Shown until a project is open.
    auto *welcome = new QWidget;
    auto *wl = new QVBoxLayout(welcome);
    wl->addStretch();
    auto *title = new QLabel(QStringLiteral("MIDDEN"));
    QFont tf = title->font();
    tf.setPointSizeF(tf.pointSizeF() * 2.4);
    tf.setWeight(QFont::DemiBold);
    title->setFont(tf);
    title->setAlignment(Qt::AlignCenter);
    auto *sub = new QLabel(tr("Margins, Interviews, Drafts, Data, Evidence, Notes"));
    sub->setAlignment(Qt::AlignCenter);
    sub->setForegroundRole(QPalette::PlaceholderText);
    auto *newBtn = new QPushButton(tr("New project…"));
    auto *openBtn = new QPushButton(tr("Open project…"));
    connect(newBtn, &QPushButton::clicked, this, &MainWindow::newProject);
    connect(openBtn, &QPushButton::clicked, this, &MainWindow::chooseProject);
    wl->addWidget(title);
    wl->addWidget(sub);
    wl->addSpacing(24);
    for (QPushButton *b : {newBtn, openBtn}) {
        b->setMinimumWidth(220);
        wl->addWidget(b, 0, Qt::AlignHCenter);
    }
    wl->addStretch();

    m_stack = new QStackedWidget;
    m_stack->addWidget(welcome);
    m_stack->addWidget(m_splitter);
    setCentralWidget(m_stack);

    m_modeLabel = new QLabel;
    m_commandLabel = new QLabel;
    m_wordsLabel = new QLabel;
    m_savedLabel = new QLabel;
    QFont mono = m_commandLabel->font();
    mono.setFamily(QStringLiteral("monospace"));
    mono.setStyleHint(QFont::Monospace);
    m_commandLabel->setFont(mono);
    m_modeLabel->setFont(mono);
    statusBar()->addWidget(m_modeLabel);
    statusBar()->addWidget(m_commandLabel, 1);
    statusBar()->addPermanentWidget(m_wordsLabel);
    statusBar()->addPermanentWidget(m_savedLabel);

    connect(m_editor->document(), &QTextDocument::contentsChanged, this, &MainWindow::documentChanged);
    ViMode *vi = m_editor->vi();
    connect(vi, &ViMode::modeChanged, this, &MainWindow::updateStatus);
    connect(vi, &ViMode::commandLineChanged, this, [this](const QString &t) { m_commandLabel->setText(t); });
    connect(vi, &ViMode::pendingKeysChanged, this, [this](const QString &t) {
        if (m_editor->vi()->mode() != ViMode::CommandLine)
            m_commandLabel->setText(t);
    });
    connect(vi, &ViMode::message, this, [this](const QString &t) { statusBar()->showMessage(t, 4000); });
    connect(vi, &ViMode::writeRequested, this, [this] {
        if (save())
            statusBar()->showMessage(tr("Saved %1").arg(QFileInfo(m_file).fileName()), 3000);
    });
    connect(vi, &ViMode::quitRequested, this, &QWidget::close);

    m_watcher = new QFileSystemWatcher(this);
    connect(m_watcher, &QFileSystemWatcher::fileChanged, this, &MainWindow::fileChangedOnDisk);
}

void MainWindow::buildMenus()
{
    QMenu *file = menuBar()->addMenu(tr("&File"));
    file->addAction(tr("&New project…"), this, &MainWindow::newProject);
    file->addAction(tr("&Open project…"), QKeySequence::Open, this, &MainWindow::chooseProject);
    file->addSeparator();
    QAction *newFileAct = file->addAction(tr("New &text…"), QKeySequence::New, this, &MainWindow::newFile);
    QAction *saveAct = file->addAction(tr("&Save"), QKeySequence::Save, this, &MainWindow::save);
    file->addSeparator();
    QAction *docx = file->addAction(tr("Export to &Word (DOCX)"), this, [this] { exportTo(QStringLiteral("docx")); });
    docx->setShortcut(QKeySequence(Qt::CTRL | Qt::Key_E));
    QAction *odt = file->addAction(tr("Export to &OpenDocument (ODT)"), this,
                                   [this] { exportTo(QStringLiteral("odt")); });
    QAction *showExports = file->addAction(tr("Show &exports folder"), this, [this] {
        QDir().mkpath(m_project.exportDir());
        QDesktopServices::openUrl(QUrl::fromLocalFile(m_project.exportDir()));
    });
    file->addSeparator();
    QAction *quit = file->addAction(tr("&Quit"), QKeySequence::Quit, this, &QWidget::close);
    quit->setMenuRole(QAction::QuitRole);
    m_projectActions = {newFileAct, saveAct, docx, odt, showExports};

    QMenu *view = menuBar()->addMenu(tr("&View"));
    m_viAction = view->addAction(tr("&Vi mode"));
    m_viAction->setCheckable(true);
    m_viAction->setShortcut(QKeySequence(Qt::CTRL | Qt::ALT | Qt::Key_V));
    connect(m_viAction, &QAction::toggled, this, &MainWindow::setViMode);
    m_monoAction = view->addAction(tr("&Monospaced font"));
    m_monoAction->setCheckable(true);
    connect(m_monoAction, &QAction::toggled, m_editor, &Editor::setMonospace);
    view->addSeparator();
    m_treeAction = view->addAction(tr("Project &files"));
    m_treeAction->setCheckable(true);
    m_treeAction->setChecked(true);
    m_treeAction->setShortcut(QKeySequence(Qt::CTRL | Qt::Key_1));
    connect(m_treeAction, &QAction::toggled, m_tree, &QWidget::setVisible);
    m_previewAction = view->addAction(tr("&Preview"));
    m_previewAction->setCheckable(true);
    m_previewAction->setChecked(true);
    m_previewAction->setShortcut(QKeySequence(Qt::CTRL | Qt::Key_2));
    connect(m_previewAction, &QAction::toggled, m_preview, &QWidget::setVisible);

    view->addSeparator();
    buildThemeMenu(view->addMenu(tr("&Theme")));
    buildLanguageMenu(view->addMenu(tr("&Language")));

    QMenu *help = menuBar()->addMenu(tr("&Help"));
    QAction *about = help->addAction(tr("&About MIDDEN"), this, &MainWindow::showAbout);
    about->setMenuRole(QAction::AboutRole);

    for (QAction *a : m_projectActions)
        a->setEnabled(false);
}

void MainWindow::buildThemeMenu(QMenu *menu)
{
    const QString current = QSettings().value(QStringLiteral("view/theme")).toString();
    auto *group = new QActionGroup(this);
    auto add = [&](const QString &label, const QString &id) {
        QAction *a = menu->addAction(label);
        a->setCheckable(true);
        a->setChecked(id == current);
        a->setData(id);
        group->addAction(a);
        return a;
    };
    add(tr("System"), Themes::systemId());
    menu->addSeparator();
    for (const Themes::Theme &t : Themes::curated())
        add(t.name, t.name);
    menu->addSeparator();
    add(tr("My theme (theme.json)"), Themes::customId());
    connect(group, &QActionGroup::triggered, this, [this](QAction *a) {
        QString error;
        if (!Themes::apply(a->data().toString(), &error)) {
            QMessageBox::warning(this, tr("Theme"), error);
            return;
        }
        QSettings().setValue(QStringLiteral("view/theme"), a->data().toString());
    });
    menu->addSeparator();
    menu->addAction(tr("Edit theme.json…"), this, [this] {
        QString error;
        if (!Themes::ensureCustomThemeFile(&error)) {
            QMessageBox::warning(this, tr("Theme"), error);
            return;
        }
        QDesktopServices::openUrl(QUrl::fromLocalFile(Themes::customThemePath()));
    });
    menu->addAction(tr("Reload theme"), this, [this] {
        QString error;
        if (!Themes::apply(QSettings().value(QStringLiteral("view/theme")).toString(), &error))
            QMessageBox::warning(this, tr("Theme"), error);
    });
}

void MainWindow::buildLanguageMenu(QMenu *menu)
{
    const QString current = QSettings().value(QStringLiteral("ui/language")).toString();
    auto *group = new QActionGroup(this);
    // Language names are written in their own language on purpose.
    const QList<QPair<QString, QString>> languages = {
        {QString(), tr("System")},
        {QStringLiteral("pl"), QStringLiteral("Polski")},
        {QStringLiteral("en"), QStringLiteral("English")},
        {QStringLiteral("ru"), QStringLiteral("Русский")},
        {QStringLiteral("da"), QStringLiteral("Dansk")},
        {QStringLiteral("zh_CN"), QStringLiteral("简体中文")},
        {QStringLiteral("ja"), QStringLiteral("日本語")},
    };
    for (const auto &[code, label] : languages) {
        QAction *a = menu->addAction(label);
        a->setCheckable(true);
        a->setChecked(code == current);
        a->setData(code);
        group->addAction(a);
        if (code.isEmpty())
            menu->addSeparator();
    }
    connect(group, &QActionGroup::triggered, this, [this](QAction *a) {
        QSettings().setValue(QStringLiteral("ui/language"), a->data().toString());
        QMessageBox::information(this, tr("Language"), tr("The new language will be used after MIDDEN restarts."));
    });
}

void MainWindow::restoreSettings()
{
    QSettings s;
    restoreGeometry(s.value(QStringLiteral("window/geometry")).toByteArray());
    m_splitter->restoreState(s.value(QStringLiteral("window/splitter")).toByteArray());
    m_monoAction->setChecked(s.value(QStringLiteral("editor/monospace"), false).toBool());
    m_viAction->setChecked(s.value(QStringLiteral("editor/vi"), false).toBool());
    m_treeAction->setChecked(s.value(QStringLiteral("view/files"), true).toBool());
    m_previewAction->setChecked(s.value(QStringLiteral("view/preview"), true).toBool());
    updateStatus();
}

void MainWindow::closeEvent(QCloseEvent *event)
{
    if (m_dirty && !save()) {
        const auto answer = QMessageBox::warning(this, tr("Unsaved text"),
                                                 tr("The text could not be saved. Close anyway?"),
                                                 QMessageBox::Close | QMessageBox::Cancel);
        if (answer != QMessageBox::Close) {
            event->ignore();
            return;
        }
    }
    QSettings s;
    s.setValue(QStringLiteral("window/geometry"), saveGeometry());
    s.setValue(QStringLiteral("window/splitter"), m_splitter->saveState());
    s.setValue(QStringLiteral("editor/monospace"), m_monoAction->isChecked());
    s.setValue(QStringLiteral("editor/vi"), m_viAction->isChecked());
    s.setValue(QStringLiteral("view/files"), m_treeAction->isChecked());
    s.setValue(QStringLiteral("view/preview"), m_previewAction->isChecked());
    if (m_project.isOpen()) {
        s.setValue(QStringLiteral("project/last"), m_project.root());
        s.setValue(QStringLiteral("project/lastFile"), m_file);
    }
    event->accept();
}

bool MainWindow::eventFilter(QObject *watched, QEvent *event)
{
    if (watched == m_editor && event->type() == QEvent::FocusOut && m_dirty)
        save();
    return QMainWindow::eventFilter(watched, event);
}

bool MainWindow::openProject(const QString &root, const QString &file)
{
    if (m_dirty)
        save();
    if (!m_project.open(root))
        return false;
    m_blocks->setCacheDir(m_project.cacheDir());
    m_model->setRootPath(m_project.root());
    m_tree->setRootIndex(m_model->index(m_project.root()));
    m_tree->expand(m_model->index(m_project.textDir()));
    m_stack->setCurrentIndex(1);
    for (QAction *a : m_projectActions)
        a->setEnabled(true);

    QString target = file;
    if (target.isEmpty() || !QFileInfo::exists(target)) {
        const QDir text(m_project.textDir());
        const QStringList files = text.entryList({QStringLiteral("*.md"), QStringLiteral("*.txt")}, QDir::Files,
                                                 QDir::Name);
        target = files.isEmpty() ? QString() : text.filePath(files.first());
    }
    if (!target.isEmpty())
        openFile(target);
    else
        updateTitle();
    QSettings().setValue(QStringLiteral("project/last"), m_project.root());
    return true;
}

bool MainWindow::openFile(const QString &path)
{
    if (path == m_file)
        return true;
    if (m_dirty && !save())
        return false;
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly)) {
        QMessageBox::warning(this, tr("Cannot open"), tr("Cannot open %1").arg(path));
        return false;
    }
    const QString text = QString::fromUtf8(f.readAll());
    if (!m_file.isEmpty())
        m_watcher->removePath(m_file);
    m_file = QFileInfo(path).absoluteFilePath();
    m_watcher->addPath(m_file);

    m_loading = true;
    m_editor->setMarkdown(!Project::isPlainText(m_file));
    m_editor->setPlainText(text);
    m_editor->document()->setModified(false);
    m_loading = false;
    m_dirty = false;
    m_tree->setCurrentIndex(m_model->index(m_file));
    m_preview->setText(text, Project::isPlainText(m_file));
    m_editor->setFocus();
    updateTitle();
    updateStatus();
    QSettings().setValue(QStringLiteral("project/lastFile"), m_file);
    return true;
}

void MainWindow::setViMode(bool on)
{
    if (m_viAction->isChecked() != on)
        m_viAction->setChecked(on);
    m_editor->vi()->setEnabled(on);
    updateStatus();
}

void MainWindow::newProject()
{
    const QString dir = QFileDialog::getExistingDirectory(this, tr("Choose or create an empty folder for the project"));
    if (dir.isEmpty())
        return;
    QString error, first;
    if (!Project::create(dir, &error, &first)) {
        QMessageBox::warning(this, tr("New project"), error);
        return;
    }
    openProject(dir, first);
}

void MainWindow::chooseProject()
{
    const QString dir = QFileDialog::getExistingDirectory(this, tr("Open a project folder"));
    if (dir.isEmpty())
        return;
    if (!Project::looksLikeProject(dir)) {
        const auto answer = QMessageBox::question(
            this, tr("Open project"),
            tr("This folder has no text/ folder yet. Set it up as a MIDDEN project?"));
        if (answer != QMessageBox::Yes)
            return;
        QString error;
        if (!Project::create(dir, &error)) {
            QMessageBox::warning(this, tr("Open project"), error);
            return;
        }
    }
    openProject(dir);
}

void MainWindow::newFile()
{
    if (!m_project.isOpen())
        return;
    bool ok = false;
    const QString name = QInputDialog::getText(this, tr("New text"),
                                               tr("File name (.md for markdown, .txt for plain text):"),
                                               QLineEdit::Normal, QStringLiteral("chapter.md"), &ok);
    if (!ok || name.trimmed().isEmpty())
        return;
    QString error;
    const QString path = m_project.createFile(name, &error);
    if (path.isEmpty()) {
        QMessageBox::warning(this, tr("New text"), error);
        return;
    }
    openFile(path);
}

bool MainWindow::save()
{
    m_autosaveTimer.stop();
    if (m_file.isEmpty() || !m_dirty)
        return true;
    QSaveFile f(m_file);
    if (!f.open(QIODevice::WriteOnly)) {
        m_savedLabel->setText(tr("Not saved"));
        return false;
    }
    f.write(m_editor->toPlainText().toUtf8());
    if (!f.commit()) {
        m_savedLabel->setText(tr("Not saved"));
        return false;
    }
    // QSaveFile replaces the file, so the watcher has to follow the new inode.
    m_watcher->removePath(m_file);
    m_watcher->addPath(m_file);
    m_editor->document()->setModified(false);
    m_dirty = false;
    updateStatus();
    return true;
}

void MainWindow::documentChanged()
{
    if (m_loading)
        return;
    m_previewTimer.start();
    // Syntax highlighting also emits contentsChanged; only real edits set the modified flag.
    if (m_editor->document()->isModified()) {
        m_dirty = true;
        m_autosaveTimer.start();
    } else if (m_dirty) { // undone back to the saved text
        m_dirty = false;
        m_autosaveTimer.stop();
    }
    updateStatus();
}

void MainWindow::fileChangedOnDisk(const QString &path)
{
    if (path != m_file)
        return;
    if (!QFileInfo::exists(path)) {
        statusBar()->showMessage(tr("%1 was removed from disk").arg(QFileInfo(path).fileName()), 6000);
        return;
    }
    m_watcher->addPath(path);
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly))
        return;
    const QString text = QString::fromUtf8(f.readAll());
    if (text == m_editor->toPlainText())
        return;
    if (m_dirty) {
        statusBar()->showMessage(tr("%1 changed on disk; your version is kept").arg(QFileInfo(path).fileName()), 6000);
        return;
    }
    const int pos = m_editor->textCursor().position();
    m_loading = true;
    m_editor->setPlainText(text);
    m_editor->document()->setModified(false);
    m_loading = false;
    QTextCursor c = m_editor->textCursor();
    c.setPosition(qMin(pos, int(text.size())));
    m_editor->setTextCursor(c);
    m_preview->setText(text, Project::isPlainText(m_file));
    statusBar()->showMessage(tr("Reloaded %1 (changed on disk)").arg(QFileInfo(path).fileName()), 4000);
}

void MainWindow::exportTo(const QString &format)
{
    if (m_file.isEmpty())
        return;
    save();
    statusBar()->showMessage(tr("Exporting…"));
    const QString file = m_file, text = m_editor->toPlainText();
    const QString outDir = m_project.exportDir(), cache = m_project.cacheDir();
    auto *watcher = new QFutureWatcher<Exporter::Result>(this);
    connect(watcher, &QFutureWatcher<Exporter::Result>::finished, this, [this, watcher] {
        const Exporter::Result r = watcher->result();
        watcher->deleteLater();
        if (!r.ok) {
            statusBar()->clearMessage();
            QMessageBox::warning(this, tr("Export"), r.error);
            return;
        }
        statusBar()->showMessage(tr("Exported to %1").arg(QDir(m_project.root()).relativeFilePath(r.output)), 8000);
        if (!r.warnings.isEmpty())
            QMessageBox::information(this, tr("Export"), r.warnings.join(u'\n'));
    });
    watcher->setFuture(QtConcurrent::run([=] { return Exporter::run(file, text, format, outDir, cache); }));
}

void MainWindow::updateStatus()
{
    const bool vi = m_editor->vi()->isEnabled();
    QString mode;
    if (vi) {
        switch (m_editor->vi()->mode()) {
        case ViMode::Normal: mode = tr("NORMAL"); break;
        case ViMode::Insert: mode = tr("INSERT"); break;
        case ViMode::Visual: mode = tr("VISUAL"); break;
        case ViMode::VisualLine: mode = tr("V-LINE"); break;
        case ViMode::CommandLine: mode = tr("COMMAND"); break;
        }
    }
    m_modeLabel->setText(mode);
    m_modeLabel->setVisible(vi);
    m_wordsLabel->setText(m_file.isEmpty() ? QString() : tr("%n word(s)", nullptr, m_editor->wordCount()));
    m_savedLabel->setText(m_file.isEmpty() ? QString() : (m_dirty ? tr("Editing") : tr("Saved")));
}

void MainWindow::updateTitle()
{
    QString title = QStringLiteral("MIDDEN");
    if (m_project.isOpen())
        title = m_project.name() + QStringLiteral(" — ") + title;
    if (!m_file.isEmpty())
        title = QFileInfo(m_file).fileName() + QStringLiteral(" · ") + title;
    setWindowTitle(title);
}

void MainWindow::showAbout()
{
    const QString tools = tr("pandoc: %1<br/>TeX engine: %2")
                              .arg(Tools::pandoc().isEmpty() ? tr("not found") : Tools::pandoc(),
                                   LatexBlocks::engine().isEmpty() ? tr("not found") : LatexBlocks::engine());
    QMessageBox::about(
        this, tr("About MIDDEN"),
        tr("<h3>MIDDEN %1</h3>"
           "<p>Margins, Interviews, Drafts, Data, Evidence, Notes.<br/>A writing environment for the humanities.</p>"
           "<p>Licensed under the Mozilla Public License 2.0. The vi mode is MIT-licensed.<br/>"
           "Uses Qt (LGPL 3), KSyntaxHighlighting (MIT), md4c (MIT) and MicroTeX (MIT).</p>"
           "<p>%2</p>")
            .arg(QApplication::applicationVersion(), tools));
}
