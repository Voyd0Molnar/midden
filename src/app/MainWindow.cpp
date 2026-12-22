// SPDX-License-Identifier: MPL-2.0
#include "MainWindow.h"

#include "StagesBar.h"
#include "Themes.h"
#include "Tools.h"
#include "WelcomePage.h"
#include "ViMode.h"
#include "editor/Editor.h"
#include "editor/FindBar.h"
#include "export/Exporter.h"
#include "preview/LatexBlocks.h"
#include "preview/PreviewPanel.h"
#include "project/ProjectData.h"
#include "sources/DocumentConvert.h"
#include "sources/ImportDialog.h"
#include "sources/PdfImport.h"
#include "sources/SourceView.h"
#include "Shortcuts.h"
#include "spell/SpellChecker.h"
#include "sources/SourcesPanel.h"
#include "sources/Zotero.h"
#include "review/RemarksPanel.h"
#include "sources/ZoteroDialog.h"
#include "ai/LocalModels.h"
#include "claims/ClaimMapView.h"
#include "search/SearchIndex.h"
#include "search/SearchPanel.h"
#include "claims/Claims.h"
#include "check/CheckWindow.h"
#include "claims/ClaimsPanel.h"
#include "coding/Anchors.h"
#include "coding/Picker.h"
#include "coding/CodePicker.h"
#include "coding/CodesPanel.h"
#include "interviews/InterviewDialog.h"
#include "interviews/ModelsDialog.h"
#include "interviews/PlayerBar.h"
#include "interviews/Whisper.h"
#include "history/History.h"
#include "history/HistoryDialog.h"
#include "map/LinkGraph.h"
#include "map/MapPanel.h"
#include "map/MapView.h"

#include <QDirIterator>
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
#include <QEventLoop>
#include <QFutureWatcher>
#include <QTemporaryDir>
#include <QHeaderView>
#include <QInputDialog>
#include <QLabel>
#include <QMenuBar>
#include <QMessageBox>
#include <QProgressBar>
#include <QPushButton>
#include <QSaveFile>
#include <QSettings>
#include <QSplitter>
#include <QStackedWidget>
#include <QStandardPaths>
#include <QStatusBar>
#include <QTimer>
#include <QStringDecoder>
#include <QTabWidget>
#include <QTreeView>
#include <QUrl>
#include <QVBoxLayout>
#include <QPointer>
#include <QDialog>
#include <QListWidget>
#include <QDialogButtonBox>
#include <QIcon>
#include <QLineEdit>
#include <QPlainTextEdit>
#include <QTextBrowser>
#include <QTextEdit>
#include <QToolButton>
#include <QPainter>
#include <QHBoxLayout>
#include <QPainterPath>
#include <QTreeWidget>
#include <QRegularExpression>
#include <QPainter>
#include <QHBoxLayout>
#include <QScrollBar>
#include <QTextBlock>
#include <QToolButton>
#include <QtConcurrent>

namespace {

// A text cut to about `length` characters at a word, with "…" when it was cut.
QString shortened(const QString &text, int length)
{
    const QString t = text.simplified();
    if (t.size() <= length)
        return t;
    qsizetype cut = t.lastIndexOf(u' ', length);
    if (cut < length / 2) // a long word, or no spaces at all (Chinese, Japanese)
        cut = length;
    return t.left(cut).trimmed() + QStringLiteral("…");
}


// A rounded panel on the window background. Children keep a small inset so
// their square corners stay inside the curve.
class Card : public QWidget
{
public:
    explicit Card(QWidget *child, QWidget *parent = nullptr)
        : QWidget(parent)
    {
        auto *l = new QVBoxLayout(this);
        l->setContentsMargins(6, 4, 6, 6);
        l->addWidget(child);
    }

protected:
    void paintEvent(QPaintEvent *) override
    {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        p.setPen(Qt::NoPen);
        p.setBrush(palette().color(QPalette::Base));
        p.drawRoundedRect(QRectF(rect()), 12, 12);
    }
};
} // namespace

MainWindow::MainWindow(QWidget *parent)
    : QMainWindow(parent)
{
    buildUi();
    buildMenus();

    m_previewTimer.setSingleShot(true);
    m_previewTimer.setInterval(250);
    connect(&m_previewTimer, &QTimer::timeout, this, [this] {
        updatePreview(m_editor->toPlainText());
        updateStatus();
    });
    m_autosaveTimer.setSingleShot(true);
    m_autosaveTimer.setInterval(1500);
    connect(&m_autosaveTimer, &QTimer::timeout, this, &MainWindow::save);

    restoreSettings();
}

MainWindow::~MainWindow()
{
    m_indexTimer.stop();
    waitForIndex(); // a background update holds its own connection: let it finish first
    m_editor->document()->disconnect(this);
    m_previewTimer.stop();
    m_autosaveTimer.stop();
}

void MainWindow::buildUi()
{
    m_blocks = new LatexBlocks(this);
    m_editor = new Editor;
    m_editor->installEventFilter(this);
    m_spell = new SpellChecker(this);
    m_editor->setCompletionProvider([this](bool links) { return completions(links); });
    setAcceptDrops(true);
    m_editor->setMenuProvider([this](QMenu *menu, const QPoint &pos) { addEditorMenu(menu, pos); });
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
    m_data = new ProjectData(this);
    m_sources = new SourcesPanel;
    m_sourceView = new SourceView;
    m_leftTabs = new QTabWidget;
    m_leftTabs->setDocumentMode(true);
    // Four tabs in a narrow panel: shorten the names rather than hide a tab behind arrows.
    m_leftTabs->tabBar()->setUsesScrollButtons(false);
    m_leftTabs->tabBar()->setElideMode(Qt::ElideRight);
    m_leftTabs->addTab(m_tree, tr("Files"));
    m_leftTabs->addTab(m_sources, tr("Sources"));
    m_map = new MapPanel;
    m_searchPanel = new SearchPanel;
    m_leftTabs->addTab(m_searchPanel, tr("Search"));
    m_models = new LocalModels(this);
    m_codesPanel = new CodesPanel;
    m_leftTabs->insertTab(2, m_codesPanel, tr("Codes"));
    m_rightTabs = new QTabWidget;
    m_rightTabs->setDocumentMode(true);
    m_rightTabs->addTab(m_preview, tr("Preview"));
    m_rightTabs->addTab(m_sourceView, tr("Source"));
    m_claimsPanel = new ClaimsPanel;
    m_rightTabs->addTab(m_claimsPanel, tr("Conclusions"));
    // The map of notes sits on the right, to glance at while writing.
    m_rightTabs->addTab(m_map, tr("Map"));
    // Remarks from a reviewed copy sit beside the text they are about.
    m_remarksPanel = new RemarksPanel;
    m_rightTabs->addTab(m_remarksPanel, tr("Remarks"));
    connect(m_remarksPanel, &RemarksPanel::loadRequested, this, [this] { readRemarks(); });
    // Where each remark is can change with every edit: looked up again when the list is shown
    // and when the remarks change.
    connect(m_rightTabs, &QTabWidget::currentChanged, this, [this] {
        if (m_rightTabs->currentWidget() == m_remarksPanel)
            locateRemarks();
    });
    connect(m_data, &ProjectData::remarksChanged, this, [this] {
        QMetaObject::invokeMethod(this, &MainWindow::locateRemarks, Qt::QueuedConnection);
    });
    connect(m_remarksPanel, &RemarksPanel::openRequested, this, &MainWindow::showRemark);
    connect(m_remarksPanel, &RemarksPanel::applyRequested, this, &MainWindow::applyRemark);
    connect(m_remarksPanel, &RemarksPanel::removeRequested, this, [this](const QString &document) {
        if (QMessageBox::question(this, tr("Remarks"), tr("Remove all remarks read from %1?").arg(document))
            == QMessageBox::Yes)
            m_data->removeRemarks(document);
    });

    m_leftCard = new Card(m_leftTabs);
    m_rightCard = new Card(m_rightTabs);
    // The player sits above the editor while a transcript is open.
    m_player = new PlayerBar;
    m_player->setVisible(false);
    auto *editorBox = new QWidget;
    auto *ebl = new QVBoxLayout(editorBox);
    ebl->setContentsMargins(0, 0, 0, 0);
    ebl->setSpacing(2);
    ebl->addWidget(m_player);
    // Shown over a file in private/ (real names): it stays out of exports and history.
    m_privateBanner = new QLabel(tr("Private file: real names stay here. It is kept out of version history and "
                                    "the preview is off; mind it when sharing your screen."));
    m_privateBanner->setWordWrap(true);
    m_privateBanner->setContentsMargins(10, 6, 10, 6);
    m_privateBanner->setAutoFillBackground(true);
    m_privateBanner->setBackgroundRole(QPalette::ToolTipBase);
    m_privateBanner->setForegroundRole(QPalette::ToolTipText);
    m_privateBanner->setVisible(false);
    ebl->addWidget(m_privateBanner);
    ebl->addWidget(m_editor, 1);
    m_findBar = new FindBar(m_editor);
    ebl->addWidget(m_findBar);
    m_preview->setPlaceholderText(tr("The preview appears here as you write."));
    auto *editorCard = new Card(editorBox);
    editorCard->layout()->setContentsMargins(6, 6, 6, 6);
    m_splitter->addWidget(m_leftCard);
    m_splitter->addWidget(editorCard);
    m_splitter->addWidget(m_rightCard);
    m_splitter->setHandleWidth(8);
    m_splitter->setStretchFactor(0, 0);
    m_splitter->setStretchFactor(1, 3);
    m_splitter->setStretchFactor(2, 2);
    m_splitter->setSizes({270, 610, 460});
    m_splitter->setChildrenCollapsible(false);
    // In a narrow window the text keeps its room; the side panels give way first.
    m_splitter->installEventFilter(this);
    m_leftTabs->tabBar()->setExpanding(true);
    m_rightTabs->tabBar()->setExpanding(true);
    m_rightTabs->tabBar()->setUsesScrollButtons(false);
    m_rightTabs->tabBar()->setElideMode(Qt::ElideRight);
    // Narrow panels cut long tab names (Russian ones at the usual width): the whole name
    // is in the tab's tooltip.
    for (QTabWidget *tabs : {m_leftTabs, m_rightTabs})
        for (int i = 0; i < tabs->count(); ++i)
            if (tabs->tabToolTip(i).isEmpty())
                tabs->setTabToolTip(i, tabs->tabText(i).remove(u'&'));
    // An explicit minimum replaces the widest page's hint, so the panels can give way.
    m_leftCard->setMinimumWidth(240);
    m_rightCard->setMinimumWidth(300);

    // Shown until a project is open, and from the Help menu.
    m_welcome = new WelcomePage;
    connect(m_welcome, &WelcomePage::newRequested, this, &MainWindow::newProject);
    connect(m_welcome, &WelcomePage::openRequested, this, &MainWindow::chooseProject);
    connect(m_welcome, &WelcomePage::exampleRequested, this, &MainWindow::openExampleProject);
    connect(m_welcome, &WelcomePage::backRequested, this, [this] { m_stack->setCurrentIndex(1); });
    connect(m_welcome, &WelcomePage::stepChosen, this, &MainWindow::welcomeStep);
    m_welcomeRecentBox = m_welcome->recentBox();
    m_welcomeRecent = m_welcome->recentLayout();
    fillWelcomeRecent();

    m_stack = new QStackedWidget;
    m_stack->addWidget(m_welcome);
    auto *workspace = new QWidget;
    auto *wsl = new QVBoxLayout(workspace);
    wsl->setContentsMargins(8, 2, 8, 0);
    wsl->setSpacing(0);
    // The way through the work, one tile per stage, above the panels.
    m_stagesBar = new StagesBar;
    connect(m_stagesBar, &StagesBar::stageChosen, this, &MainWindow::goToStage);
    auto markStage = [this] { m_stagesBar->setCurrent(stageShown()); };
    connect(m_leftTabs, &QTabWidget::currentChanged, this, markStage);
    connect(m_rightTabs, &QTabWidget::currentChanged, this, markStage);
    markStage();
    wsl->addWidget(m_stagesBar);
    wsl->addWidget(m_splitter);
    m_stack->addWidget(workspace);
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
    // The project folder too: zotero.bib may appear after the project is open (Better BibTeX's
    // first export), or come back after an export that replaces the file.
    connect(m_watcher, &QFileSystemWatcher::directoryChanged, this, [this](const QString &dir) {
        if (!m_project.isOpen() || QFileInfo(dir).absoluteFilePath() != QFileInfo(m_project.root()).absoluteFilePath())
            return;
        for (const QString &path : bibliographyPaths())
            if (QFileInfo::exists(path) && !m_watcher->files().contains(path)) {
                reloadBibliography();
                return;
            }
    });

    m_progress = new QProgressBar;
    m_progress->setMaximumWidth(180);
    m_progress->setVisible(false);
    statusBar()->addPermanentWidget(m_progress);

    // Sources and citations
    connect(m_data, &ProjectData::sourcesChanged, this, [this] {
        m_sources->refresh();
        updateCitationContext();
    });
    connect(m_data, &ProjectData::fragmentsChanged, m_sources, &SourcesPanel::refresh);
    connect(m_sources, &SourcesPanel::importRequested, this, &MainWindow::importPdf);
    connect(m_sources, &SourcesPanel::sourceActivated, this, [this](const QString &key) { openCitation(key, -1, {}); });
    connect(m_sources, &SourcesPanel::fragmentActivated, this, [this](const QString &id) { showFragment(id); });
    connect(m_sources, &SourcesPanel::insertQuoteRequested, this, &MainWindow::insertQuote);
    connect(m_sources, &SourcesPanel::removeSourceRequested, this, &MainWindow::removeSource);
    connect(m_sources, &SourcesPanel::removeFragmentRequested, this, [this](const QString &id) {
        QString error;
        if (!m_data->removeFragment(id, &error))
            QMessageBox::warning(this, tr("Sources"), error);
    });
    connect(m_sourceView, &SourceView::message, this, [this](const QString &t) { statusBar()->showMessage(t, 6000); });
    connect(m_sourceView, &SourceView::fragmentCreated, m_sources, &SourcesPanel::selectFragment);
    connect(m_sourceView, &SourceView::menuRequested, this, [this](const QPoint &globalPos) {
        std::unique_ptr<QMenu> menu(buildSourceMenu());
        menu->exec(globalPos);
    });
    connect(m_editor, &Editor::citationActivated, this, [this](const Citations::Item &item, const QString &quote) {
        openCitation(item.key, item.page, quote, item.time);
    });
    connect(m_preview, &PreviewPanel::citationClicked, this, &MainWindow::openCitation);

    // Interviews and coding
    m_transcriptTimer.setSingleShot(true);
    m_transcriptTimer.setInterval(300);
    connect(&m_transcriptTimer, &QTimer::timeout, this, &MainWindow::updateTranscriptState);
    connect(m_editor, &Editor::transcriptClicked, this, [this](int pos) {
        updateTranscriptState();
        const qint64 d = m_data->source(m_transcriptKey).duration;
        m_player->playFrom(Transcript::timeAt(m_editor->toPlainText(), m_segments, m_words, pos, d));
    });
    connect(m_player, &PlayerBar::positionChanged, this, [this](qint64 ms) {
        if (m_transcriptKey.isEmpty() || m_segments.isEmpty())
            return;
        const int si = Transcript::segmentAtTime(m_segments, ms);
        if (si < 0)
            return;
        const auto &seg = m_segments.at(si);
        m_editor->setPlayingRange(int(seg.lineStart), int(seg.end));
        if (m_player->isPlaying() && m_player->follow()) {
            QTextCursor c(m_editor->document());
            c.setPosition(qMin(int(seg.lineStart), m_editor->document()->characterCount() - 1));
            const QRect r = m_editor->cursorRect(c);
            if (r.top() < 0 || r.bottom() > m_editor->viewport()->height() - 20) {
                // Scroll without moving the writing cursor.
                const int line = c.block().firstLineNumber();
                m_editor->verticalScrollBar()->setValue(qMax(0, line - 4));
            }
        }
    });
    // One recording at a time.
    connect(m_player, &PlayerBar::playingChanged, this, [this](bool on) {
        if (on)
            m_sourceView->player()->pause();
    });
    connect(m_sourceView->player(), &PlayerBar::playingChanged, this, [this](bool on) {
        if (on)
            m_player->pause();
    });
    connect(m_sources, &SourcesPanel::interviewRequested, this, &MainWindow::addInterviewDialog);
    connect(m_sources, &SourcesPanel::transcriptRequested, this, &MainWindow::openTranscript);
    connect(m_sources, &SourcesPanel::transcribeRequested, this, &MainWindow::transcribeDialog);
    connect(m_codesPanel, &CodesPanel::fragmentActivated, this, &MainWindow::showFragment);
    connect(m_codesPanel, &CodesPanel::insertQuoteRequested, this, &MainWindow::insertQuote);
    connect(m_codesPanel, &CodesPanel::message, this, [this](const QString &t) { statusBar()->showMessage(t, 6000); });
    connect(m_data, &ProjectData::codesChanged, this, [this] {
        m_codesPanel->refresh();
        m_transcriptTimer.start();
    });
    connect(m_data, &ProjectData::fragmentsChanged, this, [this] {
        m_codesPanel->refresh();
        m_transcriptTimer.start();
    });
    // Search
    m_indexTimer.setSingleShot(true);
    m_indexTimer.setInterval(1500);
    connect(&m_indexTimer, &QTimer::timeout, this, &MainWindow::updateSearchIndex);
    connect(m_data, &ProjectData::sourcesChanged, this, [this] { m_indexTimer.start(); });
    connect(m_models, &LocalModels::status, this, [this](const QString &t) {
        if (!t.isEmpty())
            statusBar()->showMessage(t, 8000);
    });
    connect(m_searchPanel, &SearchPanel::modelsRequested, this, [this] {
        ModelsDialog dialog(LocalModels::modelsCatalogue(), this);
        dialog.exec();
        m_models->stop();
    });
    connect(m_searchPanel, &SearchPanel::activated, this, [this](const SearchIndex::Chunk &c, int start, int end) {
        const QString quote = c.text.mid(start - c.start, end - start);
        switch (c.kind) {
        case SearchIndex::Source:
            openCitation(c.ref, c.page, quote);
            break;
        case SearchIndex::Interview:
            openCitation(c.ref, 0, quote, c.time);
            break;
        case SearchIndex::Text:
            if (openFile(m_project.root() + u'/' + c.path)) {
                QTextCursor cur(m_editor->document());
                cur.setPosition(qMin(start, m_editor->document()->characterCount() - 1));
                cur.setPosition(qMin(end, m_editor->document()->characterCount() - 1), QTextCursor::KeepAnchor);
                m_editor->setTextCursor(cur);
                m_editor->centerCursor();
            }
            break;
        case SearchIndex::Claim:
            showClaim(c.ref);
            break;
        default:
            break;
        }
    });
    auto fragmentOf = [this](const SearchIndex::Chunk &c, int start, int end) { return searchFragment(c.ref, start, end); };
    connect(m_searchPanel, &SearchPanel::evidenceRequested, this, [this, fragmentOf](const SearchIndex::Chunk &c, int s, int e) {
        const QString f = fragmentOf(c, s, e);
        if (!f.isEmpty())
            addToClaim(f);
    });
    connect(m_searchPanel, &SearchPanel::quoteRequested, this, [this, fragmentOf](const SearchIndex::Chunk &c, int s, int e) {
        const QString f = fragmentOf(c, s, e);
        if (!f.isEmpty())
            insertQuote(f);
    });

    // Conclusions
    connect(m_claimsPanel, &ClaimsPanel::insertReferenceRequested, this, &MainWindow::insertClaimReference);
    connect(m_claimsPanel, &ClaimsPanel::fragmentActivated, this, &MainWindow::showFragment);
    connect(m_claimsPanel, &ClaimsPanel::insertQuoteRequested, this, &MainWindow::insertQuote);
    connect(m_claimsPanel, &ClaimsPanel::message, this, [this](const QString &t) { statusBar()->showMessage(t, 6000); });
    connect(m_data, &ProjectData::claimsChanged, this, [this] {
        refreshClaims();
        m_mapTimer.start();
    });
    connect(m_editor, &QPlainTextEdit::cursorPositionChanged, this, &MainWindow::updateParagraphClaims);
    connect(m_sources, &SourcesPanel::addToClaimRequested, this, &MainWindow::addToClaim);
    connect(m_codesPanel, &CodesPanel::addToClaimRequested, this, &MainWindow::addToClaim);
    m_editor->setLinkTooltip([this](const QString &target) -> QString {
        const QString id = Claims::idFromTarget(target);
        if (id.isEmpty() || !m_data->isOpen())
            return {};
        const ProjectData::Claim c = m_data->claim(id);
        if (c.id.isEmpty())
            return tr("<b>◆ %1</b><br/><i>No such conclusion yet. Ctrl+click creates it.</i>").arg(id.toHtmlEscaped());
        const QStringList ev = m_data->evidenceOf(id);
        QString html = QStringLiteral("<b>◆ %1</b>").arg(c.text.toHtmlEscaped());
        for (int i = 0; i < qMin<qsizetype>(3, ev.size()); ++i)
            html += QStringLiteral("<br/>· %1").arg(ClaimsPanel::describe(m_data, ev.at(i)).toHtmlEscaped());
        if (ev.size() > 3)
            html += QStringLiteral("<br/>· …");
        html += QStringLiteral("<br/><i>%1</i>").arg(tr("%n fragment(s). Ctrl+click shows it on the map.", nullptr, int(ev.size())));
        return html;
    });
    connect(m_editor, &Editor::stripeClicked, this, [this](const QString &id) {
        QStringList names;
        for (const QString &c : m_data->codesOf(id))
            names << m_data->code(c).name;
        statusBar()->showMessage(names.join(QStringLiteral(", ")), 5000);
    });
    m_editor->setCitationTooltip([this](const Citations::Item &item) { return citationTooltip(item); });

    // The map and [[links]]
    m_mapTimer.setSingleShot(true);
    m_mapTimer.setInterval(600);
    connect(&m_mapTimer, &QTimer::timeout, this, &MainWindow::rebuildMap);
    connect(m_map, &MapPanel::noteActivated, this, [this](const QString &path) { openFile(path); });
    connect(m_map, &MapPanel::missingNoteActivated, this, [this](const QString &name) { openNote(name); });
    connect(m_map, &MapPanel::sourceActivated, this, [this](const QString &key) { openCitation(key, -1, {}); });
    connect(m_map, &MapPanel::claimActivated, this, &MainWindow::showClaim);
    connect(m_editor, &Editor::noteLinkActivated, this, &MainWindow::openNote);
    connect(m_preview, &PreviewPanel::noteLinkClicked, this, &MainWindow::openNote);
    connect(m_rightTabs, &QTabWidget::currentChanged, this, [this] {
        if (m_rightTabs->currentWidget() == m_map && m_mapStale)
            rebuildMap();
    });
    for (auto signal : {&QFileSystemModel::rowsInserted, &QFileSystemModel::rowsRemoved})
        connect(m_model, signal, this, [this] { m_mapTimer.start(); });
    connect(m_model, &QFileSystemModel::fileRenamed, this, [this] { m_mapTimer.start(); });
    connect(m_data, &ProjectData::sourcesChanged, this, [this] { m_mapTimer.start(); });
    m_preview->setClaimResolver([this](const QString &id) { return !m_data->isOpen() || !m_data->claim(id).id.isEmpty(); });
    m_preview->setNoteResolver([this](const QString &name) {
        return !m_project.isOpen() || !LinkGraph::resolve(m_project.textDir(), name).isEmpty();
    });
    m_preview->setCitationLabels([this](const Citations::Item &item) { return citationLabel(item); },
                                 [this](const QString &key) { return m_bib.contains(key) || m_data->hasSource(key); });
}

void MainWindow::buildMenus()
{
    QMenu *file = menuBar()->addMenu(tr("&File"));
    file->addAction(tr("&New project…"), this, &MainWindow::newProject)
        ->setObjectName(QStringLiteral("file.newProject"));
    file->addAction(tr("&Open project…"), QKeySequence::Open, this, &MainWindow::chooseProject)
        ->setObjectName(QStringLiteral("file.openProject"));
    m_recentMenu = file->addMenu(tr("&Recent projects"));
    connect(m_recentMenu, &QMenu::aboutToShow, this, &MainWindow::fillRecentMenu);
    fillRecentMenu();
    file->addSeparator();
    QAction *newFileAct = file->addAction(tr("New &text…"), QKeySequence::New, this, &MainWindow::newFile);
    newFileAct->setObjectName(QStringLiteral("file.newText"));
    QAction *saveAct = file->addAction(tr("&Save"), QKeySequence::Save, this, &MainWindow::save);
    saveAct->setObjectName(QStringLiteral("file.save"));
    file->addSeparator();
    QAction *docx = file->addAction(tr("Export to DOC&X"), this, [this] { exportTo(QStringLiteral("docx")); });
    docx->setObjectName(QStringLiteral("file.exportDocx"));
    docx->setShortcut(QKeySequence(Qt::CTRL | Qt::Key_E));
    QAction *odt = file->addAction(tr("Export to Open&Document (ODT)"), this,
                                   [this] { exportTo(QStringLiteral("odt")); });
    odt->setObjectName(QStringLiteral("file.exportOdt"));
    QAction *workDocx = file->addAction(tr("Export the whole wor&k to DOCX…"), this,
                                        [this] { exportWork(QStringLiteral("docx")); });
    workDocx->setObjectName(QStringLiteral("file.exportWorkDocx"));
    workDocx->setShortcut(QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_E));
    QAction *workOdt = file->addAction(tr("Export the whole work to OpenDocu&ment (ODT)…"), this,
                                       [this] { exportWork(QStringLiteral("odt")); });
    workOdt->setObjectName(QStringLiteral("file.exportWorkOdt"));
    QAction *check = file->addAction(tr("Chec&k the whole work…"), this, &MainWindow::checkWork);
    check->setObjectName(QStringLiteral("file.checkWork"));
    check->setShortcut(QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_K));
    QAction *remarks = file->addAction(tr("Read &remarks from a reviewed DOCX…"), this, [this] { readRemarks(); });
    remarks->setObjectName(QStringLiteral("file.readRemarks"));
    QAction *showExports = file->addAction(tr("Show &exports folder"), this, [this] {
        QDir().mkpath(m_project.exportDir());
        QDesktopServices::openUrl(QUrl::fromLocalFile(m_project.exportDir()));
    });
    showExports->setObjectName(QStringLiteral("file.showExports"));
    file->addSeparator();
    QAction *quit = file->addAction(tr("&Quit"), QKeySequence::Quit, this, &QWidget::close);
    quit->setObjectName(QStringLiteral("file.quit"));
    quit->setMenuRole(QAction::QuitRole);
    m_projectActions = {newFileAct, saveAct, docx, odt, workDocx, workOdt, check, remarks, showExports};
    auto *exportMenu = new QMenu(this);
    exportMenu->addAction(check);
    exportMenu->addSeparator();
    exportMenu->addActions({workDocx, workOdt});
    exportMenu->addSeparator();
    exportMenu->addActions({docx, odt});
    exportMenu->addSeparator();
    exportMenu->addAction(remarks);
    exportMenu->addAction(showExports);
    m_stagesBar->setExportMenu(exportMenu);

    buildEditMenu();

    QMenu *project = menuBar()->addMenu(tr("&Project"));
    buildProjectMenu(project);

    QMenu *conclusions = menuBar()->addMenu(tr("&Conclusions"));
    QAction *newClaim = conclusions->addAction(tr("&New conclusion…"), this, [this] {
        showClaim(QString());
        m_claimsPanel->newClaim();
    });
    newClaim->setObjectName(QStringLiteral("conclusions.new"));
    QAction *evidence = conclusions->addAction(tr("&Evidence for a conclusion…"), this, &MainWindow::evidenceForSelection);
    evidence->setObjectName(QStringLiteral("conclusions.evidence"));
    evidence->setShortcut(QKeySequence(Qt::CTRL | Qt::Key_L));
    QAction *quick = conclusions->addAction(tr("&Insert conclusion or fragment…"), this, &MainWindow::quickInsert);
    quick->setObjectName(QStringLiteral("conclusions.insert"));
    quick->setShortcut(QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_L));
    conclusions->addSeparator();
    m_claimNotesAction = conclusions->addAction(tr("Export &footnotes with the evidence"));
    m_claimNotesAction->setObjectName(QStringLiteral("conclusions.footnotes"));
    m_claimNotesAction->setCheckable(true);
    m_claimNotesAction->setToolTip(tr("On export, each reference to a conclusion becomes a footnote citing its fragments"));
    connect(m_claimNotesAction, &QAction::toggled, this, [this](bool on) {
        if (m_data->isOpen())
            m_data->setSetting(QStringLiteral("export/claimNotes"), on ? QStringLiteral("1") : QString());
    });
    m_projectActions << newClaim << evidence << quick << m_claimNotesAction << conclusions->menuAction();

    QMenu *interview = menuBar()->addMenu(tr("&Interview"));
    QAction *addInterview = interview->addAction(tr("&Add interview…"), this, &MainWindow::addInterviewDialog);
    addInterview->setObjectName(QStringLiteral("interview.add"));
    addInterview->setShortcut(QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_R));
    QAction *models = interview->addAction(tr("Speech &models…"), this, [this] {
        ModelsDialog d(this);
        d.exec();
    });
    models->setObjectName(QStringLiteral("interview.speechModels"));
    interview->addSeparator();
    QAction *play = interview->addAction(tr("&Play / pause"), this, [this] { m_player->togglePlay(); });
    play->setObjectName(QStringLiteral("interview.play"));
    // Ctrl+Space also switches the input method on many systems (Chinese, Japanese), so F9 too,
    // as transcription programs do.
    play->setShortcuts({QKeySequence(Qt::Key_F9), QKeySequence(Qt::CTRL | Qt::Key_Space)});
    QAction *playHere = interview->addAction(tr("Play from the &cursor"), this, [this] {
        updateTranscriptState();
        m_player->playFrom(Transcript::timeAt(m_editor->toPlainText(), m_segments, m_words,
                                              m_editor->textCursor().position(), m_data->source(m_transcriptKey).duration));
    });
    playHere->setObjectName(QStringLiteral("interview.playFromCursor"));
    playHere->setShortcuts({QKeySequence(Qt::SHIFT | Qt::Key_F9), QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_Space)});
    QAction *back = interview->addAction(tr("&Back 5 seconds"), this, [this] { m_player->seekBy(-5000); });
    back->setObjectName(QStringLiteral("interview.back"));
    // Not Ctrl+Alt+arrows: several desktops switch workspaces with them.
    back->setShortcut(QKeySequence(Qt::Key_F7));
    QAction *forward = interview->addAction(tr("&Forward 5 seconds"), this, [this] { m_player->seekBy(5000); });
    forward->setObjectName(QStringLiteral("interview.forward"));
    forward->setShortcut(QKeySequence(Qt::Key_F8));
    QAction *newLine = interview->addAction(tr("&New line at the playing moment"), this, &MainWindow::insertTimedLine);
    newLine->setObjectName(QStringLiteral("interview.newLine"));
    newLine->setShortcut(QKeySequence(Qt::CTRL | Qt::Key_Return));
    QMenu *speakerMenu = interview->addMenu(tr("&Speaker of this line"));
    for (int i = 0; i < 9; ++i) {
        QAction *a = speakerMenu->addAction(tr("Speaker %1").arg(i + 1), this, [this, i] { setSpeaker(i); });
        a->setObjectName(QStringLiteral("interview.speaker%1").arg(i + 1));
        a->setShortcut(QKeySequence(Qt::ALT | Qt::Key(Qt::Key_1 + i)));
        m_transcriptActions << a;
    }
    QAction *speakers = interview->addAction(tr("Name the &speakers…"), this, [this] {
        if (m_transcriptKey.isEmpty())
            return;
        ProjectData::Source s = m_data->source(m_transcriptKey);
        bool ok = false;
        const QString text = QInputDialog::getText(this, tr("Speakers"),
                                                   Shortcuts::inText(tr("Speaker labels in order, separated by semicolons (Alt+1, Alt+2…):")),
                                                   QLineEdit::Normal, s.speakers.split(u';').join(QStringLiteral("; ")), &ok);
        if (!ok)
            return;
        QStringList list;
        for (const QString &part : text.split(u';', Qt::SkipEmptyParts))
            if (!part.trimmed().isEmpty())
                list << part.trimmed();
        s.speakers = list.join(u';');
        m_data->saveSource(s);
    });
    speakers->setObjectName(QStringLiteral("interview.speakers"));
    QAction *pseudonyms = interview->addAction(tr("&Pseudonyms for export"), this, [this] {
        // Real names -> pseudonyms, applied to every export; kept out of git.
        const QString dir = m_project.root() + QStringLiteral("/private");
        QDir().mkpath(dir);
        Project::ensureIgnored(m_project.root(), {QStringLiteral("private/")});
        const QString path = dir + QStringLiteral("/pseudonyms.txt");
        if (!QFileInfo::exists(path)) {
            QFile f(path);
            if (f.open(QIODevice::WriteOnly))
                f.write(tr("# Real name = pseudonym, one per line. Every export replaces the names on the left.\n"
                           "# This folder is listed in .gitignore: keep it out of shared copies.\n"
                           "# Jan Kowalski = Piotr\n").toUtf8());
        }
        openFile(path);
    });
    pseudonyms->setObjectName(QStringLiteral("interview.pseudonyms"));
    interview->addSeparator();
    QAction *code = interview->addAction(tr("&Code the selection…"), this, &MainWindow::codeSelection);
    code->setObjectName(QStringLiteral("interview.code"));
    code->setShortcut(QKeySequence(Qt::CTRL | Qt::Key_K));
    m_transcriptActions << play << playHere << back << forward << newLine << speakerMenu->menuAction() << speakers;
    for (QAction *a : m_transcriptActions)
        a->setEnabled(false); // until a transcript is open
    m_projectActions << addInterview << code << pseudonyms << interview->menuAction();
    Q_UNUSED(models)

    QMenu *searchMenu = menuBar()->addMenu(tr("&Search"));
    QAction *find = searchMenu->addAction(tr("&Search the project"), this, [this] { showSearch(false); });
    find->setObjectName(QStringLiteral("search.project"));
    find->setShortcut(QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_F));
    QAction *askAction = searchMenu->addAction(tr("&Ask the sources"), this, [this] { showSearch(true); });
    askAction->setObjectName(QStringLiteral("search.ask"));
    askAction->setShortcut(QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_A));
    searchMenu->addSeparator();
    searchMenu->addAction(tr("&Language models…"), this, [this] {
        ModelsDialog dialog(LocalModels::modelsCatalogue(), this);
        dialog.exec();
        m_models->stop(); // the next use starts the chosen models
    })
        ->setObjectName(QStringLiteral("search.languageModels"));
    m_projectActions << find << askAction << searchMenu->menuAction();

    buildVersionsMenu();

    QMenu *view = menuBar()->addMenu(tr("&View"));
    m_viAction = view->addAction(tr("&Vi mode"));
    m_viAction->setObjectName(QStringLiteral("view.vi"));
    m_viAction->setCheckable(true);
    m_viAction->setShortcut(QKeySequence(Qt::CTRL | Qt::ALT | Qt::Key_V));
    connect(m_viAction, &QAction::toggled, this, &MainWindow::setViMode);
    m_monoAction = view->addAction(tr("&Monospaced font"));
    m_monoAction->setObjectName(QStringLiteral("view.monospace"));
    m_monoAction->setCheckable(true);
    connect(m_monoAction, &QAction::toggled, m_editor, &Editor::setMonospace);
    QAction *larger = view->addAction(tr("&Larger text"), this, [this] { m_editor->setTextSize(m_editor->textSize() + 1); });
    larger->setObjectName(QStringLiteral("view.larger"));
    // Ctrl and the "+" key itself, with or without Shift.
    larger->setShortcuts({QKeySequence(Qt::CTRL | Qt::Key_Plus), QKeySequence(Qt::CTRL | Qt::Key_Equal)});
    QAction *smaller = view->addAction(tr("S&maller text"), this, [this] { m_editor->setTextSize(m_editor->textSize() - 1); });
    smaller->setObjectName(QStringLiteral("view.smaller"));
    smaller->setShortcut(QKeySequence(Qt::CTRL | Qt::Key_Minus));
    QAction *usual = view->addAction(tr("&Usual text size"), this, [this] { m_editor->setTextSize(0); });
    usual->setObjectName(QStringLiteral("view.usualSize"));
    usual->setShortcut(QKeySequence(Qt::CTRL | Qt::Key_0));
    view->addSeparator();
    m_treeAction = view->addAction(tr("Project &files"));
    m_treeAction->setObjectName(QStringLiteral("view.files"));
    m_treeAction->setCheckable(true);
    m_treeAction->setChecked(true);
    m_treeAction->setShortcut(QKeySequence(Qt::CTRL | Qt::Key_1));
    connect(m_treeAction, &QAction::toggled, m_leftCard, &QWidget::setVisible);
    m_previewAction = view->addAction(tr("&Preview"));
    m_previewAction->setObjectName(QStringLiteral("view.preview"));
    m_previewAction->setCheckable(true);
    m_previewAction->setChecked(true);
    m_previewAction->setShortcut(QKeySequence(Qt::CTRL | Qt::Key_2));
    connect(m_previewAction, &QAction::toggled, m_rightCard, &QWidget::setVisible);
    QAction *claimsView = view->addAction(tr("&Conclusions map"), this, [this] { showClaim(m_claimsPanel->selected()); });
    claimsView->setObjectName(QStringLiteral("view.conclusions"));
    claimsView->setShortcut(QKeySequence(Qt::CTRL | Qt::Key_3));
    view->addSeparator();
    m_stagesAction = view->addAction(tr("&Stages of the work"));
    m_stagesAction->setObjectName(QStringLiteral("view.stages"));
    m_stagesAction->setCheckable(true);
    m_stagesAction->setChecked(true);
    m_stagesAction->setShortcut(QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_T));
    connect(m_stagesAction, &QAction::toggled, m_stagesBar, &QWidget::setVisible);
    m_menuBarAction = view->addAction(tr("&Menu bar"));
    m_menuBarAction->setObjectName(QStringLiteral("view.menuBar"));
    m_menuBarAction->setCheckable(true);
    m_menuBarAction->setChecked(true);
    m_menuBarAction->setShortcut(QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_M));
    connect(m_menuBarAction, &QAction::toggled, this, [this](bool on) {
        menuBar()->setVisible(on);
        if (!on && isVisible())
            statusBar()->showMessage(tr("Menu bar hidden: %1 shows it again")
                                         .arg(m_menuBarAction->shortcut().toString(QKeySequence::NativeText)),
                                     6000);
    });
    // The same switches on the tiles.
    m_stagesBar->setContextMenuPolicy(Qt::ActionsContextMenu);
    m_stagesBar->addAction(m_menuBarAction);
    m_stagesBar->addAction(m_stagesAction);

    view->addSeparator();
    buildThemeMenu(view->addMenu(tr("&Theme")));
    buildLanguageMenu(view->addMenu(tr("&Language")));

    QMenu *help = menuBar()->addMenu(tr("&Help"));
    help->addAction(tr("&How MIDDEN works"), this, &MainWindow::showWelcome)
        ->setObjectName(QStringLiteral("help.how"));
    help->addAction(tr("&First steps"), this, &MainWindow::showFirstSteps)
        ->setObjectName(QStringLiteral("help.firstSteps"));
    if (!Tools::exampleProject().isEmpty())
        help->addAction(tr("Open the &example project"), this, &MainWindow::openExampleProject)
            ->setObjectName(QStringLiteral("help.example"));
    QAction *keys = help->addAction(tr("&Keyboard shortcuts"), this, &MainWindow::showShortcuts);
    keys->setObjectName(QStringLiteral("help.shortcuts"));
    keys->setShortcut(QKeySequence(Qt::CTRL | Qt::Key_Slash));
    help->addSeparator();
    QAction *about = help->addAction(tr("&About MIDDEN"), this, &MainWindow::showAbout);
    about->setObjectName(QStringLiteral("help.about"));
    about->setMenuRole(QAction::AboutRole);

    m_shortcuts = new Shortcuts(menuBar(), m_menuBarAction->objectName(), this);
    // On the window too: actions of a hidden menu bar do not answer to their keys.
    for (const Shortcuts::Command &c : m_shortcuts->commands())
        addAction(c.action);
    connect(m_shortcuts, &Shortcuts::changed, this, &MainWindow::showKeysInTexts);
    showKeysInTexts();

    for (QAction *a : m_projectActions) {
        a->setEnabled(false);
        // Chosen while the start screen is shown again: what it does is behind that screen.
        connect(a, &QAction::triggered, this, [this] { m_stack->setCurrentIndex(1); });
    }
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
    menu->addAction(tr("Edit theme.json"), this, [this] {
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
    m_editor->setTextSize(s.value(QStringLiteral("editor/textSize"), 0).toInt());
    m_monoAction->setChecked(s.value(QStringLiteral("editor/monospace"), false).toBool());
    m_viAction->setChecked(s.value(QStringLiteral("editor/vi"), false).toBool());
    m_spellAction->setChecked(s.value(QStringLiteral("editor/spelling"), true).toBool());
    m_stagesAction->setChecked(s.value(QStringLiteral("view/stages"), true).toBool());
    m_menuBarAction->setChecked(s.value(QStringLiteral("view/menubar"), true).toBool());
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
    // A version of the day's work when the project closes.
    autoVersion();
    QSettings s;
    s.setValue(QStringLiteral("window/geometry"), saveGeometry());
    s.setValue(QStringLiteral("window/splitter"), m_splitter->saveState());
    s.setValue(QStringLiteral("editor/textSize"), m_editor->textSize());
    s.setValue(QStringLiteral("editor/monospace"), m_monoAction->isChecked());
    s.setValue(QStringLiteral("editor/vi"), m_viAction->isChecked());
    s.setValue(QStringLiteral("editor/spelling"), m_spellAction->isChecked());
    s.setValue(QStringLiteral("view/stages"), m_stagesAction->isChecked());
    s.setValue(QStringLiteral("view/menubar"), m_menuBarAction->isChecked());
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
    if (watched == m_splitter && event->type() == QEvent::Resize)
        QTimer::singleShot(0, this, &MainWindow::rebalanceSplitter);
    return QMainWindow::eventFilter(watched, event);
}

bool MainWindow::openProject(const QString &root, const QString &file)
{
    if (!QFileInfo(root).isDir() || !leaveText())
        return false;
    if (m_project.isOpen())
        autoVersion(); // the project being left
    if (!m_project.open(root))
        return false;
    m_history = std::make_unique<History>(m_project.root());
    updateVersionActions();
    m_blocks->setCacheDir(m_project.cacheDir());
    QString dataError;
    if (!m_data->open(m_project.root(), &dataError))
        QMessageBox::warning(this, tr("Project data"), tr("project.sql could not be read: %1").arg(dataError));
    if (!m_data->backupPath().isEmpty())
        QMessageBox::warning(this, tr("Project data"),
                             tr("Part of project.sql could not be read, so sources, codes or conclusions may be "
                                "missing. The file as it was is kept as %1.")
                                 .arg(QFileInfo(m_data->backupPath()).fileName()));
    if (m_data->setting(QStringLiteral("language")).isEmpty()) {
        const QString ui = QLocale().name();
        m_data->setSetting(QStringLiteral("language"), ui.startsWith(QLatin1String("zh")) ? QStringLiteral("zh_CN") : ui.left(2));
    }
    ++m_checkRun; // a check of the project open before is of no use now
    if (m_checkWindow)
        m_checkWindow->hide();
    m_spell->setLanguage(textLanguage());
    m_spell->setWordsFile(m_project.root() + QStringLiteral("/dictionary.txt"));
    reloadBibliography();
    m_sources->setProject(m_data, &m_bib);
    m_codesPanel->setProject(m_data);
    m_claimsPanel->setProject(m_data);
    m_remarksPanel->setData(m_data);
    locateRemarks();
    {
        waitForIndex();
        m_searchPanel->setIndex(nullptr, nullptr);
        m_search = std::make_unique<SearchIndex>(m_project.root());
        m_search->setLanguage(textLanguage());
        m_searchPanel->setIndex(m_search.get(), m_models);
        m_indexAgain = false;
        updateSearchIndex();
    }
    if (m_claimNotesAction) {
        const QSignalBlocker block(m_claimNotesAction);
        m_claimNotesAction->setChecked(m_data->setting(QStringLiteral("export/claimNotes")) == QLatin1String("1"));
    }
    m_sourceView->setProject(m_data, m_project.root());
    if (m_languageMenu)
        for (QAction *a : m_languageMenu->actions())
            a->setChecked(a->data().toString() == textLanguage());
    m_model->setRootPath(m_project.root());
    // Only the writing lives here; sources have their own tab (their text files
    // carry fragment offsets and must not be edited).
    QDir().mkpath(m_project.textDir());
    m_model->setRootPath(m_project.textDir());
    m_tree->setRootIndex(m_model->index(m_project.textDir()));
    m_stack->setCurrentIndex(1);
    for (QAction *a : m_projectActions)
        a->setEnabled(true);

    // A relative path may name the file from the current folder, the project or its text folder.
    QString target = file;
    if (!target.isEmpty() && QFileInfo(target).isRelative() && !QFileInfo::exists(target)) {
        for (const QString &base : {m_project.root(), m_project.textDir()})
            if (QFileInfo::exists(QDir(base).filePath(target))) {
                target = QDir(base).filePath(target);
                break;
            }
    }
    if (target.isEmpty() || !QFileInfo::exists(target)) {
        const QDir text(m_project.textDir());
        const QStringList files = text.entryList({QStringLiteral("*.md"), QStringLiteral("*.txt")}, QDir::Files,
                                                 QDir::Name);
        target = files.isEmpty() ? QString() : text.filePath(files.first());
    }
    m_mapStale = true;
    // Nothing of the project that was open stays in the editor: typing would go on
    // changing its file. (The same file again, after a reload, is kept.)
    if (!m_file.isEmpty() && m_file != QFileInfo(target).absoluteFilePath())
        closeText();
    if (!target.isEmpty())
        openFile(target);
    updateTitle();
    rebuildMap();
    QSettings().setValue(QStringLiteral("project/last"), m_project.root());
    rememberProject(m_project.root());
    explainSpelling();
    return true;
}

bool MainWindow::openFile(const QString &path)
{
    if (m_project.isOpen())
        m_stack->setCurrentIndex(1);
    if (path == m_file)
        return true;
    if (!leaveText())
        return false;
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly)) {
        QMessageBox::warning(this, tr("Cannot open"), tr("Cannot open %1").arg(path));
        return false;
    }
    QStringDecoder decode(QStringDecoder::Utf8, QStringDecoder::Flag::Stateless);
    const QString text = decode(f.readAll());
    if (decode.hasError()) {
        // Opened anyway, the letters it could not read would be lost at the first save.
        QMessageBox::warning(this, tr("Cannot open"),
                             tr("%1 is not UTF-8 text, so editing it here would damage it. "
                                "Convert it to UTF-8 first.").arg(QFileInfo(path).fileName()));
        return false;
    }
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
    m_privateBanner->setVisible(isPrivateFile());
    updatePreview(text);
    // A transcript of an interview gets the player and the transcript tools.
    m_transcriptKey.clear();
    if (m_data->isOpen())
        for (const ProjectData::Source &s : m_data->sources())
            if (s.isInterview() && QFileInfo(m_project.root() + u'/' + s.textFile).absoluteFilePath() == m_file)
                m_transcriptKey = s.key;
    m_editor->setTranscriptMode(!m_transcriptKey.isEmpty());
    for (QAction *a : m_transcriptActions)
        a->setEnabled(!m_transcriptKey.isEmpty());
    if (m_transcriptKey.isEmpty()) {
        m_player->pause();
        m_player->setVisible(false);
        m_segments.clear();
        m_words.clear();
    } else {
        const ProjectData::Source s = m_data->source(m_transcriptKey);
        m_editor->setSpeakers(s.speakerLabels());
        m_player->setSource(m_project.root() + u'/' + s.file);
        m_player->setVisible(true);
        m_words = Transcript::loadWords(Transcript::wordsPath(m_file));
        updateTranscriptState();
    }
    m_map->setCurrentNote(LinkGraph::noteId(m_project.textDir(), m_file));
    m_mapTimer.start();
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

bool MainWindow::openExampleProject()
{
    const QString example = Tools::exampleProject();
    if (example.isEmpty())
        return false;
    const QString into = QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation) + QStringLiteral("/MIDDEN");
    QString error;
    const QString copy = Tools::copyExample(example, into, &error);
    if (copy.isEmpty()) {
        QMessageBox::warning(this, tr("Example project"), error);
        return false;
    }
    openProject(copy);
    return true;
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

bool MainWindow::leaveText()
{
    if (!m_dirty || save())
        return true;
    if (QMessageBox::warning(this, tr("Unsaved text"), tr("The text could not be saved. Close anyway?"),
                             QMessageBox::Close | QMessageBox::Cancel)
        != QMessageBox::Close)
        return false;
    m_dirty = false;
    return true;
}

void MainWindow::closeText()
{
    m_autosaveTimer.stop();
    m_watcher->removePath(m_file);
    m_file.clear();
    m_transcriptKey.clear();
    m_segments.clear();
    m_words.clear();
    m_player->pause();
    m_player->setVisible(false);
    for (QAction *a : m_transcriptActions)
        a->setEnabled(false);
    m_loading = true;
    m_editor->setTranscriptMode(false);
    m_editor->setMarkdown(true);
    m_editor->clear();
    m_editor->document()->setModified(false);
    m_loading = false;
    m_dirty = false;
    m_privateBanner->setVisible(false);
    updatePreview({});
    updateStatus();
}

bool MainWindow::save()
{
    m_autosaveTimer.stop();
    if (!m_dirty)
        return true;
    if (m_file.isEmpty()) {
        // Written in a project that has no text yet: it becomes the first one.
        if (!m_project.isOpen() || m_editor->toPlainText().trimmed().isEmpty())
            return true;
        QString path;
        for (int n = 1; n < 100 && path.isEmpty(); ++n)
            path = m_project.createFile(n == 1 ? QStringLiteral("draft.md") : QStringLiteral("draft-%1.md").arg(n), nullptr);
        if (path.isEmpty()) {
            m_savedLabel->setText(tr("Not saved"));
            return false;
        }
        m_file = QFileInfo(path).absoluteFilePath();
        m_tree->setCurrentIndex(m_model->index(m_file));
        updateTitle();
    }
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
    m_indexTimer.start();
    if (!m_transcriptKey.isEmpty()) {
        reanchorFragments();
        if (m_sourceView->currentKey() == m_transcriptKey)
            m_sourceView->reload();
    }
    return true;
}

void MainWindow::documentChanged()
{
    if (m_loading)
        return;
    m_previewTimer.start();
    m_mapTimer.start();
    if (!m_transcriptKey.isEmpty())
        m_transcriptTimer.start();
    // Syntax highlighting also emits contentsChanged; only real edits set the modified flag.
    if (m_editor->document()->isModified()) {
        m_dirty = true;
        m_autosaveTimer.start();
    } else if (m_dirty) { // undone back to the saved text
        m_dirty = false;
        m_autosaveTimer.stop();
    }
    // Counting the words of a whole thesis takes a moment: done in a pause, with the preview.
    updateStatus(false);
}

void MainWindow::fileChangedOnDisk(const QString &path)
{
    if (bibliographyPaths().contains(path)) {
        m_watcher->addPath(path);
        reloadBibliography();
        return;
    }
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
    QStringDecoder decode(QStringDecoder::Utf8, QStringDecoder::Flag::Stateless);
    const QString text = decode(f.readAll());
    if (decode.hasError()) {
        statusBar()->showMessage(tr("%1 changed on disk; your version is kept").arg(QFileInfo(path).fileName()), 6000);
        return;
    }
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
    updatePreview(text);
    statusBar()->showMessage(tr("Reloaded %1 (changed on disk)").arg(QFileInfo(path).fileName()), 4000);
}

void MainWindow::exportTo(const QString &format)
{
    if (m_file.isEmpty())
        return;
    save();
    startExport(m_file, m_editor->toPlainText(), format);
}

QStringList MainWindow::chapterFiles() const
{
    const QDir text(m_project.textDir());
    QStringList files;
    for (const QString &name : text.entryList({QStringLiteral("*.md"), QStringLiteral("*.txt")}, QDir::Files, QDir::Name))
        files << text.filePath(name);
    return files;
}

void MainWindow::exportWork(const QString &format)
{
    if (!m_project.isOpen())
        return;
    save();
    const QStringList files = chapterFiles();
    if (files.isEmpty())
        return;
    const QStringList skipped = m_data->setting(QStringLiteral("export/skip")).split(u'\n', Qt::SkipEmptyParts);

    QDialog dialog(this);
    dialog.setWindowTitle(tr("Export the whole work"));
    auto *layout = new QVBoxLayout(&dialog);
    auto *intro = new QLabel(tr("The texts go into one document in the order of their file names, so name "
                                "chapters 01-…, 02-… Notes in folders under text/ stay out."));
    intro->setWordWrap(true);
    layout->addWidget(intro);
    auto *list = new QListWidget;
    for (const QString &f : files) {
        auto *item = new QListWidgetItem(QFileInfo(f).fileName(), list);
        item->setData(Qt::UserRole, f);
        item->setFlags(item->flags() | Qt::ItemIsUserCheckable);
        item->setCheckState(skipped.contains(QFileInfo(f).fileName()) ? Qt::Unchecked : Qt::Checked);
    }
    layout->addWidget(list);
    if (format == QLatin1String("docx")) {
        auto *pages = new QLabel(tr("Each chapter starts on a new page."));
        pages->setEnabled(false);
        layout->addWidget(pages);
    }
    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Cancel);
    QPushButton *go = buttons->addButton(tr("&Export"), QDialogButtonBox::AcceptRole);
    go->setDefault(true);
    QPushButton *check = buttons->addButton(tr("Chec&k first…"), QDialogButtonBox::ActionRole);
    check->setToolTip(tr("Finds quotations without a source, wrong pages and links that lead nowhere"));
    connect(check, &QPushButton::clicked, &dialog, [this, &dialog] {
        dialog.reject();
        QTimer::singleShot(0, this, &MainWindow::checkWork);
    });
    connect(buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    connect(list, &QListWidget::itemChanged, go, [list, go] {
        bool any = false;
        for (int i = 0; i < list->count(); ++i)
            any = any || list->item(i)->checkState() == Qt::Checked;
        go->setEnabled(any);
    });
    layout->addWidget(buttons);
    dialog.resize(460, 420);
    if (dialog.exec() != QDialog::Accepted)
        return;

    QStringList skip;
    QList<Exporter::Chapter> chapters;
    for (int i = 0; i < list->count(); ++i) {
        const QListWidgetItem *item = list->item(i);
        const QString path = item->data(Qt::UserRole).toString();
        if (item->checkState() != Qt::Checked) {
            skip << item->text();
            continue;
        }
        QFile f(path);
        if (!f.open(QIODevice::ReadOnly)) {
            QMessageBox::warning(this, tr("Export"), tr("Cannot open %1").arg(path));
            return;
        }
        chapters << Exporter::Chapter{path, QString::fromUtf8(f.readAll())};
    }
    m_data->setSetting(QStringLiteral("export/skip"), skip.join(u'\n'));
    // Named after the project: export/<project>.docx.
    const QString file = QDir(m_project.textDir()).filePath(m_project.name() + QStringLiteral(".md"));
    startExport(file, Exporter::joinChapters(chapters, format), format);
}

Exporter::Options MainWindow::exportOptions() const
{
    Exporter::Options options;
    options.bibliographies = bibliographyPaths();
    options.csl = m_project.root() + QStringLiteral("/style.csl");
    options.language = textLanguage();
    for (const ProjectData::Source &s : m_data->sources())
        if (s.isInterview())
            options.interviews.insert(s.key, s.label);
    options.claimNotes = m_data->setting(QStringLiteral("export/claimNotes")) == QLatin1String("1");
    {
        // "See" in the text's language, not the interface's.
        static const QHash<QString, QString> see = {{"pl", "Zob."}, {"en", "See"}, {"ru", "См."}, {"da", "Se"},
                                                    {"de", "Vgl."}, {"zh", "参见"}, {"ja", "参照"}};
        options.claimSee = see.value(textLanguage().left(2), QStringLiteral("See"));
        const QString lang = textLanguage();
        for (const ProjectData::Claim &c : m_data->claims()) {
            QStringList items;
            for (const QString &fid : m_data->evidenceOf(c.id)) {
                const ProjectData::Fragment f = m_data->fragment(fid);
                if (f.timeStart >= 0)
                    items << QStringLiteral("@%1 %2").arg(f.source, Transcript::formatShort(f.timeStart));
                else if (f.page > 0)
                    items << QStringLiteral("@%1, %2").arg(f.source, Citations::pageLocator(lang, f.page));
                else
                    items << u'@' + f.source;
            }
            items.removeDuplicates();
            if (!items.isEmpty())
                options.claimEvidence.insert(c.id, items);
        }
    }
    options.noteTitles = LinkGraph::noteTitles(m_project.textDir());
    options.pseudonyms = Exporter::readPseudonyms(m_project.root() + QStringLiteral("/private/pseudonyms.txt"));
    return options;
}

void MainWindow::startExport(const QString &file, const QString &text, const QString &format)
{
    statusBar()->showMessage(tr("Exporting…"));
    const QString outDir = m_project.exportDir(), cache = m_project.cacheDir();
    const Exporter::Options options = exportOptions();
    if (!options.pseudonyms.isEmpty())
        statusBar()->showMessage(tr("Exporting with %n pseudonym(s)…", nullptr, int(options.pseudonyms.size())));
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
    watcher->setFuture(QtConcurrent::run([=] { return Exporter::run(file, text, format, outDir, cache, options); }));
}

void MainWindow::updateStatus(bool countWords)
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
    if (m_file.isEmpty())
        m_wordsLabel->clear();
    else if (countWords)
        m_wordsLabel->setText(tr("%n word(s)", nullptr, m_editor->wordCount()));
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
    QString tools = tr("pandoc: %1<br/>TeX engine: %2")
                              .arg(Tools::pandoc().isEmpty() ? tr("not found") : Tools::pandoc(),
                                   LatexBlocks::engine().isEmpty() ? tr("not found") : LatexBlocks::engine());
#if !defined(Q_OS_WIN) && !defined(Q_OS_MACOS)
    tools += QStringLiteral("<br/>") + tr("Spelling: %1").arg(QStringLiteral("Hunspell (MPL 1.1 / GPL 2 / LGPL 2.1)"));
#endif
    QMessageBox::about(
        this, tr("About MIDDEN"),
        tr("<h3>MIDDEN %1</h3>"
           "<p>Margins, Interviews, Drafts, Data, Evidence, Notes.<br/>A writing environment for the humanities.</p>"
           "<p>Licensed under the Mozilla Public License 2.0. The vi mode is MIT-licensed.<br/>"
           "Uses Qt (LGPL 3), KSyntaxHighlighting (MIT), md4c (MIT), MicroTeX (MIT) and Snowball (BSD).</p>"
           "<p>%2</p>")
            .arg(QApplication::applicationVersion(), tools));
}

// --- sources and citations ---------------------------------------------------

QString MainWindow::bibliographyPath() const
{
    return m_project.isOpen() ? m_project.root() + QStringLiteral("/bibliography.bib") : QString();
}

QStringList MainWindow::bibliographyPaths() const
{
    if (!m_project.isOpen())
        return {};
    return {bibliographyPath(), m_project.root() + QStringLiteral("/zotero.bib")};
}

QString MainWindow::textLanguage() const
{
    return m_data && m_data->isOpen() ? m_data->setting(QStringLiteral("language"), QStringLiteral("en"))
                                      : QStringLiteral("en");
}

void MainWindow::buildProjectMenu(QMenu *menu)
{
    QAction *import = menu->addAction(tr("&Import a source (PDF, ODT, DOCX)…"), this, &MainWindow::importPdf);
    import->setObjectName(QStringLiteral("project.import"));
    import->setShortcut(QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_I));
    menu->addSeparator();
    m_languageMenu = menu->addMenu(tr("Text &language"));
    auto *group = new QActionGroup(this);
    const QList<QPair<QString, QString>> languages = {
        {QStringLiteral("pl"), QStringLiteral("Polski")},   {QStringLiteral("en"), QStringLiteral("English")},
        {QStringLiteral("ru"), QStringLiteral("Русский")}, {QStringLiteral("da"), QStringLiteral("Dansk")},
        {QStringLiteral("zh_CN"), QStringLiteral("简体中文")}, {QStringLiteral("ja"), QStringLiteral("日本語")},
        {QStringLiteral("de"), QStringLiteral("Deutsch")}, {QStringLiteral("fr"), QStringLiteral("Français")},
    };
    for (const auto &[code, label] : languages) {
        QAction *a = m_languageMenu->addAction(label);
        a->setCheckable(true);
        a->setData(code);
        group->addAction(a);
    }
    m_languageMenu->setToolTip(tr("Used for quotation marks, OCR and citation formatting in exports"));
    connect(group, &QActionGroup::triggered, this, [this](QAction *a) {
        m_data->setSetting(QStringLiteral("language"), a->data().toString());
        m_spell->setLanguage(textLanguage());
        explainSpelling();
        m_indexTimer.start();
    });
    menu->addSeparator();
    QAction *bib = menu->addAction(tr("Open &bibliography.bib"), this, [this] {
        if (!QFileInfo::exists(bibliographyPath())) {
            QFile f(bibliographyPath());
            if (f.open(QIODevice::WriteOnly))
                f.write("% Bibliography for MIDDEN: entries added in MIDDEN go here.\n"
                        "% Zotero with Better BibTeX: point its auto-export at zotero.bib next to this file\n"
                        "% (not at this one, or entries added in MIDDEN would be overwritten).\n");
        }
        QDesktopServices::openUrl(QUrl::fromLocalFile(bibliographyPath()));
    });
    QAction *zotero = menu->addAction(tr("Cite from &Zotero…"), this, &MainWindow::citeFromZotero);
    zotero->setObjectName(QStringLiteral("project.zotero"));
    zotero->setShortcut(QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_B));
    QAction *style = menu->addAction(tr("Citation &style (CSL)…"), this, &MainWindow::chooseCitationStyle);
    m_projectActions << import << m_languageMenu->menuAction() << bib << zotero << style;
}

void MainWindow::citeFromZotero()
{
    if (m_file.isEmpty())
        return;
    ZoteroDialog dialog(this);
    const QString selected = m_editor->textCursor().selectedText().trimmed();
    if (!selected.isEmpty() && selected.size() < 80)
        dialog.setQuery(selected);
    if (dialog.exec() != QDialog::Accepted || !dialog.hasChoice())
        return;
    citeZoteroItem(dialog.chosen());
}

QString MainWindow::citeZoteroItem(const QJsonObject &data)
{
    if (m_file.isEmpty())
        return {};
    // The same work may already be there: under Zotero's own key (zotero.bib) or added earlier.
    const Bibliography::Entry natural = Zotero::toEntry(data, {});
    const QString title = natural.field(QStringLiteral("title"));
    QString key = m_bib.findKey(title, natural.field(QStringLiteral("year")));
    if (m_bib.contains(natural.key) && m_bib.findKey(title, QString()) == natural.key)
        key = natural.key;
    const Bibliography::Entry entry = Zotero::toEntry(data, m_bib.keys());
    if (key.isEmpty()) {
        QString error;
        if (!Bibliography::append(bibliographyPath(), entry, &error)) {
            QMessageBox::warning(this, tr("Cite from Zotero"), error);
            return {};
        }
        key = entry.key;
        reloadBibliography();
        statusBar()->showMessage(tr("@%1 added to bibliography.bib").arg(key), 6000);
    }
    m_editor->insertAtCursor(QStringLiteral("[@%1]").arg(key));
    m_editor->setFocus();
    return key;
}

void MainWindow::chooseCitationStyle()
{
    const QString file = QFileDialog::getOpenFileName(this, tr("Choose a citation style"), QString(),
                                                      tr("Citation styles (*.csl)"));
    if (file.isEmpty())
        return;
    const QString target = m_project.root() + QStringLiteral("/style.csl");
    QFile::remove(target);
    if (!QFile::copy(file, target)) {
        QMessageBox::warning(this, tr("Citation style"), tr("Cannot copy %1").arg(file));
        return;
    }
    statusBar()->showMessage(tr("Exports will use %1").arg(QFileInfo(file).fileName()), 6000);
}

void MainWindow::reloadBibliography()
{
    QString error;
    if (!m_bib.load(bibliographyPaths(), &error))
        statusBar()->showMessage(error, 6000);
    // Another project's bibliographies and folder are not watched any more.
    const QStringList current = bibliographyPaths();
    for (const QString &watched : m_watcher->files()) {
        const QString name = QFileInfo(watched).fileName();
        if ((name == QLatin1String("bibliography.bib") || name == QLatin1String("zotero.bib")) && !current.contains(watched))
            m_watcher->removePath(watched);
    }
    for (const QString &dir : m_watcher->directories())
        if (!m_project.isOpen() || dir != m_project.root())
            m_watcher->removePath(dir);
    for (const QString &path : current)
        if (QFileInfo::exists(path) && !m_watcher->files().contains(path))
            m_watcher->addPath(path);
    if (m_project.isOpen() && !m_watcher->directories().contains(m_project.root()))
        m_watcher->addPath(m_project.root());
    m_sources->refresh();
    updateCitationContext();
}

void MainWindow::updateCitationContext()
{
    const QStringList bibKeys = m_bib.keys();
    QSet<QString> known(bibKeys.begin(), bibKeys.end());
    if (m_data->isOpen())
        for (const ProjectData::Source &s : m_data->sources())
            known.insert(s.key);
    m_editor->setKnownKeys(known);
    m_preview->refresh();
}

QString MainWindow::citationLabel(const Citations::Item &item) const
{
    QString label = item.key;
    if (m_bib.contains(item.key))
        label = m_bib.entry(item.key).shortLabel(tr("and"), tr("et al."));
    else if (m_data->isOpen() && m_data->hasSource(item.key)) {
        const ProjectData::Source s = m_data->source(item.key);
        if (s.isInterview() && !s.label.isEmpty())
            label = s.label;
    }
    if (!item.locator.isEmpty())
        label += QStringLiteral(", ") + item.locator;
    return label;
}

QString MainWindow::citationTooltip(const Citations::Item &item) const
{
    QString html;
    if (m_data->hasSource(item.key) && m_data->source(item.key).isInterview()) {
        // The words said at that moment.
        const ProjectData::Source src = m_data->source(item.key);
        html = QStringLiteral("<b>%1</b>").arg((src.label.isEmpty() ? src.key : src.key + QStringLiteral(" · ") + src.label).toHtmlEscaped());
        QFile f(m_project.root() + u'/' + src.textFile);
        if (item.time >= 0 && f.open(QIODevice::ReadOnly)) {
            const QString text = QString::fromUtf8(f.readAll());
            const QList<Transcript::Segment> segs = Transcript::parse(text);
            const int si = Transcript::segmentAtTime(segs, item.time);
            if (si >= 0) {
                const auto &seg = segs.at(si);
                html += QStringLiteral(" %1<br/>").arg(Transcript::formatShort(seg.time));
                if (!seg.speaker.isEmpty())
                    html += QStringLiteral("<b>%1:</b> ").arg(seg.speaker.toHtmlEscaped());
                html += text.mid(seg.textStart, qMin<qsizetype>(400, seg.end - seg.textStart)).toHtmlEscaped();
            }
        }
        html += QStringLiteral("<br/><i>%1</i>").arg(tr("Interview recording. Ctrl+click opens that moment."));
        return html;
    }
    if (m_bib.contains(item.key)) {
        const auto e = m_bib.entry(item.key);
        html = QStringLiteral("<b>%1</b><br/>%2").arg(e.shortLabel(tr("and"), tr("et al.")).toHtmlEscaped(),
                                                     e.field(QStringLiteral("title")).toHtmlEscaped());
        const QString publisher = e.field(QStringLiteral("publisher"));
        if (!publisher.isEmpty())
            html += QStringLiteral("<br/>") + publisher.toHtmlEscaped();
    } else {
        html = tr("<b>@%1</b> is not in the bibliography (bibliography.bib, zotero.bib)").arg(item.key.toHtmlEscaped());
    }
    if (m_data->hasSource(item.key)) {
        const int fragments = int(m_data->fragments(item.key).size());
        html += QStringLiteral("<br/><i>%1</i>").arg(tr("PDF in the project, %n fragment(s). Ctrl+click opens the page.",
                                                        nullptr, fragments));
    } else {
        html += QStringLiteral("<br/><i>%1</i>").arg(tr("No PDF imported for this key."));
    }
    return html;
}

void MainWindow::openCitation(const QString &key, int page, const QString &quote, qint64 time)
{
    if (m_data->hasSource(key) && m_data->source(key).isInterview()) {
        m_previewAction->setChecked(true);
        m_rightTabs->setCurrentWidget(m_sourceView);
        m_sourceView->showTime(key, qMax<qint64>(0, time), quote);
        return;
    }
    if (!m_data->hasSource(key)) {
        statusBar()->showMessage(m_bib.contains(key) ? tr("@%1 has no imported PDF yet (Project → Import a source)").arg(key)
                                                     : tr("Unknown citation key: @%1").arg(key),
                                 6000);
        return;
    }
    m_previewAction->setChecked(true);
    m_rightTabs->setCurrentWidget(m_sourceView);
    m_sourceView->showPage(key, page, quote);
}

bool MainWindow::openNthCitation(int n)
{
    const QString text = m_editor->toPlainText();
    const QList<Citations::Citation> all = Citations::parse(text);
    if (n < 0 || n >= all.size())
        return false;
    const Citations::Citation &c = all.at(n);
    m_leftTabs->setCurrentWidget(m_sources);
    QTextCursor cur = m_editor->textCursor();
    cur.setPosition(int(c.start));
    m_editor->setTextCursor(cur);
    openCitation(c.items.first().key, c.items.first().page, Citations::quoteBefore(text, c.start), c.items.first().time);
    return true;
}

void MainWindow::insertQuote(const QString &fragmentId)
{
    const ProjectData::Fragment f = m_data->fragment(fragmentId);
    if (f.id.isEmpty() || m_file.isEmpty())
        return;
    const QString lang = textLanguage();
    const auto [open, close] = Citations::quoteMarks(lang);
    if (f.timeStart >= 0) { // an interview: the moment in the recording
        m_editor->insertAtCursor(QStringLiteral("%1%2%3%4[@%5 %6]").arg(open, f.quote, close, Citations::gap(lang), f.source,
                                                                          Transcript::formatShort(f.timeStart)));
        m_editor->setFocus();
        return;
    }
    m_editor->insertAtCursor(QStringLiteral("%1%2%3%4[@%5, %6]")
                                 .arg(open, f.quote, close, Citations::gap(lang), f.source, Citations::pageLocator(lang, f.page)));
    m_editor->setFocus();
}

void MainWindow::removeSource(const QString &key)
{
    const auto answer = QMessageBox::question(
        this, tr("Remove source"),
        tr("Remove @%1 from the project? Its fragments are deleted. The PDF and text files stay in sources/, "
           "and bibliography.bib is not changed.").arg(key));
    if (answer != QMessageBox::Yes)
        return;
    QString error;
    if (!m_data->removeSource(key, &error))
        QMessageBox::warning(this, tr("Remove source"), error);
    if (m_sourceView->currentKey() == key)
        m_sourceView->clear();
}

void MainWindow::importPdf()
{
    if (!m_project.isOpen())
        return;
    QStringList patterns = {QStringLiteral("*.pdf")};
    for (const QString &suffix : DocumentConvert::suffixes())
        patterns << QStringLiteral("*.") + suffix;
    const QString file = QFileDialog::getOpenFileName(
        this, tr("Import a source"), QString(),
        tr("PDFs and texts (%1)").arg(patterns.join(u' ')) + QStringLiteral(";;") + tr("PDF files (*.pdf)"));
    if (!file.isEmpty())
        importSourceFile(file);
}

void MainWindow::importSourceFile(const QString &file)
{
    if (!m_project.isOpen())
        return;
    // ODT, DOCX and plain text are printed to PDF first, so citations get real pages.
    QTemporaryDir printed;
    QString pdf = file;
    if (DocumentConvert::canConvert(file)) {
        statusBar()->showMessage(tr("Printing %1 to PDF…").arg(QFileInfo(file).fileName()));
        m_progress->setRange(0, 0);
        m_progress->setVisible(true);
        QFutureWatcher<DocumentConvert::Result> watcher;
        QEventLoop loop;
        connect(&watcher, &QFutureWatcher<DocumentConvert::Result>::finished, &loop, &QEventLoop::quit);
        const QString outDir = printed.path();
        watcher.setFuture(QtConcurrent::run([file, outDir] { return DocumentConvert::toPdf(file, outDir); }));
        loop.exec(QEventLoop::ExcludeUserInputEvents);
        m_progress->setVisible(false);
        statusBar()->clearMessage();
        const DocumentConvert::Result converted = watcher.result();
        if (!converted.ok) {
            QMessageBox::warning(this, tr("Import a source"), converted.error);
            return;
        }
        pdf = converted.pdf;
    }
    QStringList taken;
    for (const ProjectData::Source &s : m_data->sources())
        taken << s.key;
    QString missing;
    const QString ocrLanguages = PdfImport::ocrLanguagesFor(textLanguage(), &missing);
    QString ocrNote;
    if (PdfImport::tesseract().isEmpty())
        ocrNote = tr("Tesseract is not installed: pages without a text layer (scans) will stay empty.");
    else if (!missing.isEmpty())
        ocrNote = tr("Tesseract has no data for this text language (%1). Scanned pages will be read as %2; "
                     "install the language data for better results.").arg(missing, ocrLanguages);
    ImportDialog dialog(pdf, m_bib, taken, ocrNote, this);
    if (dialog.exec() != QDialog::Accepted)
        return;

    const QString key = dialog.key();
    const QString safe = QString(key).replace(QRegularExpression(QStringLiteral("[^\\w.-]")), QStringLiteral("_"));
    QDir().mkpath(m_project.root() + QStringLiteral("/sources"));
    const QString relPdf = QStringLiteral("sources/%1.pdf").arg(safe);
    const QString relTxt = QStringLiteral("sources/%1.txt").arg(safe);
    const QString absPdf = m_project.root() + u'/' + relPdf;
    if (QFileInfo(pdf).absoluteFilePath() != QFileInfo(absPdf).absoluteFilePath()) {
        QFile::remove(absPdf);
        if (!QFile::copy(pdf, absPdf)) {
            QMessageBox::warning(this, tr("Import a source"), tr("Cannot copy %1 into the project").arg(pdf));
            return;
        }
    }
    if (!dialog.keyInBibliography()) {
        QString error;
        if (!Bibliography::append(bibliographyPath(), dialog.entry(), &error))
            QMessageBox::warning(this, tr("Import a source"), error);
    }

    ProjectData::Source source;
    source.key = key;
    source.kind = QStringLiteral("pdf");
    source.file = relPdf;
    source.textFile = relTxt;
    source.pageShift = dialog.pageShift();

    m_progress->setRange(0, 0);
    m_progress->setVisible(true);
    statusBar()->showMessage(tr("Reading %1…").arg(QFileInfo(pdf).fileName()));
    const QString absTxt = m_project.root() + u'/' + relTxt;
    auto *watcher = new QFutureWatcher<PdfImport::Result>(this);
    connect(watcher, &QFutureWatcher<PdfImport::Result>::finished, this, [this, watcher, source]() mutable {
        const PdfImport::Result r = watcher->result();
        watcher->deleteLater();
        m_progress->setVisible(false);
        if (!r.ok) {
            statusBar()->clearMessage();
            QMessageBox::warning(this, tr("Import a source"), r.error);
            return;
        }
        source.pageCount = r.pages;
        source.ocrPages = r.ocrPages;
        QString error;
        if (!m_data->saveSource(source, &error)) {
            QMessageBox::warning(this, tr("Import a source"), error);
            return;
        }
        reloadBibliography();
        QString summary = tr("Imported @%1: %n page(s)", nullptr, r.pages).arg(source.key);
        if (r.ocrPages > 0)
            summary += QStringLiteral(", ") + tr("%n read by OCR", nullptr, r.ocrPages);
        if (r.emptyPages > 0)
            summary += QStringLiteral(", ") + tr("%n without text", nullptr, r.emptyPages);
        statusBar()->showMessage(summary, 10000);
        if (!r.warnings.isEmpty())
            QMessageBox::information(this, tr("Import a source"), r.warnings.join(u'\n'));
        m_leftTabs->setCurrentWidget(m_sources);
        openCitation(source.key, -1, {});
    });
    QPointer<QProgressBar> bar = m_progress;
    watcher->setFuture(QtConcurrent::run([absPdf, absTxt, ocrLanguages, bar] {
        return PdfImport::extract(absPdf, absTxt, ocrLanguages, [bar](int done, int total) {
            QMetaObject::invokeMethod(bar, [bar, done, total] {
                if (bar) {
                    bar->setRange(0, total);
                    bar->setValue(done);
                }
            });
        });
    }));
}

// --- map ----------------------------------------------------------------------

void MainWindow::rebuildMap()
{
    m_mapTimer.stop();
    if (!m_project.isOpen())
        return;
    m_indexTimer.start();
    const QString textDir = m_project.textDir();
    m_editor->setKnownNotes(LinkGraph::noteNames(textDir));
    refreshClaims();
    m_preview->refresh();
    if (!m_map->isVisible() && m_rightTabs->currentWidget() != m_map) {
        m_mapStale = true;
        return;
    }
    QHash<QString, QString> overrides;
    if (!m_file.isEmpty())
        overrides.insert(m_file, m_editor->toPlainText());
    QSet<QString> imported;
    QHash<QString, QString> labels;
    if (m_data->isOpen())
        for (const ProjectData::Source &s : m_data->sources())
            imported.insert(s.key);
    for (const QString &key : m_bib.keys())
        labels.insert(key, m_bib.entry(key).shortLabel(tr("and"), tr("et al.")));
    QHash<QString, QString> claimTexts;
    if (m_data->isOpen())
        for (const ProjectData::Claim &c : m_data->claims())
            claimTexts.insert(c.id, c.text);
    m_map->setGraph(LinkGraph::build(textDir, overrides, imported, labels, claimTexts));
    m_map->setCurrentNote(m_file.isEmpty() ? QString() : LinkGraph::noteId(textDir, m_file));
    m_mapStale = false;
}

void MainWindow::showWelcome()
{
    m_welcome->setProjectOpen(m_project.isOpen());
    m_stack->setCurrentIndex(0);
}

void MainWindow::welcomeStep(StagesBar::Stage stage)
{
    if (!m_project.isOpen())
        openExampleProject();
    if (!m_project.isOpen()) // not copied, or the user thought better of it
        return;
    m_stack->setCurrentIndex(1);
    if (stage == StagesBar::Export)
        QTimer::singleShot(0, this, [this] { m_stagesBar->tile(StagesBar::Export)->showMenu(); });
    else
        goToStage(stage);
}

void MainWindow::goToStage(StagesBar::Stage stage)
{
    if (!m_project.isOpen())
        return;
    m_stack->setCurrentIndex(1);
    // Both side panels are part of every stage.
    m_treeAction->setChecked(true);
    m_previewAction->setChecked(true);
    m_leftCard->setVisible(true);
    m_rightCard->setVisible(true);
    switch (stage) {
    case StagesBar::Sources:
        m_leftTabs->setCurrentWidget(m_sources);
        m_rightTabs->setCurrentWidget(m_sourceView);
        break;
    case StagesBar::Coding:
        m_leftTabs->setCurrentWidget(m_codesPanel);
        m_rightTabs->setCurrentWidget(m_sourceView);
        break;
    case StagesBar::Conclusions:
        m_leftTabs->setCurrentWidget(m_sources);
        m_rightTabs->setCurrentWidget(m_claimsPanel);
        break;
    case StagesBar::Map:
        m_leftTabs->setCurrentWidget(m_tree);
        showMap();
        break;
    case StagesBar::Writing:
        m_leftTabs->setCurrentWidget(m_tree);
        m_rightTabs->setCurrentWidget(m_preview);
        m_editor->setFocus();
        break;
    case StagesBar::Export:
    case StagesBar::None:
        break;
    }
    m_stagesBar->setCurrent(stage);
}

StagesBar::Stage MainWindow::stageShown() const
{
    QWidget *left = m_leftTabs->currentWidget(), *right = m_rightTabs->currentWidget();
    if (right == m_map)
        return StagesBar::Map;
    if (right == m_claimsPanel)
        return StagesBar::Conclusions;
    if (right == m_sourceView)
        return left == m_codesPanel ? StagesBar::Coding : StagesBar::Sources;
    if (right == m_preview || right == m_remarksPanel)
        return StagesBar::Writing;
    return StagesBar::None;
}

void MainWindow::showMap(bool settle)
{
    m_previewAction->setChecked(true);
    m_rightTabs->setCurrentWidget(m_map);
    if (settle) // lay out at the final panel size
        QApplication::processEvents();
    rebuildMap();
    if (settle)
        m_map->view()->settle();
}

bool MainWindow::openNote(const QString &target)
{
    if (!m_project.isOpen() || target.trimmed().isEmpty())
        return false;
    const QString name = target.section(u'#', 0, 0).trimmed();
    const QString claim = Claims::idFromTarget(name);
    if (!claim.isEmpty()) {
        // A conclusion: shown on its map; one that does not exist yet is written, like a note.
        if (m_data->claim(claim).id.isEmpty()) {
            ProjectData::Claim c;
            c.id = claim;
            c.text = QString(claim).replace(u'-', u' ');
            if (!c.text.isEmpty())
                c.text[0] = c.text.at(0).toUpper();
            m_data->saveClaim(c);
            statusBar()->showMessage(tr("New conclusion: write it out in the Conclusions panel"), 5000);
        }
        showClaim(claim);
        return true;
    }
    QString path = LinkGraph::resolve(m_project.textDir(), name);
    if (path.isEmpty()) {
        // Like a wiki: following a link to a note that does not exist yet writes it.
        QString error;
        path = m_project.createFile(QFileInfo(name).fileName(), &error);
        if (path.isEmpty()) {
            QMessageBox::warning(this, tr("New note"), error);
            return false;
        }
        QFile f(path);
        if (f.size() == 0 && f.open(QIODevice::WriteOnly))
            f.write(QStringLiteral("# %1\n\n").arg(QFileInfo(name).completeBaseName()).toUtf8());
        f.close();
        statusBar()->showMessage(tr("Created %1").arg(QFileInfo(path).fileName()), 4000);
    }
    const bool ok = openFile(path);
    m_mapTimer.start();
    return ok;
}

// --- interviews and coding ------------------------------------------------------

void MainWindow::addInterviewDialog()
{
    if (!m_project.isOpen())
        return;
    const QString audio = QFileDialog::getOpenFileName(
        this, tr("Add an interview recording"), QString(),
        tr("Recordings (*.opus *.ogg *.oga *.mp3 *.m4a *.aac *.wav *.flac *.webm *.mp4 *.mkv);;All files (*)"));
    if (!audio.isEmpty())
        addRecording(audio);
}

void MainWindow::addRecording(const QString &audio)
{
    if (!m_project.isOpen())
        return;
    QStringList taken;
    for (const ProjectData::Source &s : m_data->sources())
        taken << s.key;
    InterviewDialog d(audio, taken, textLanguage(), this);
    if (d.exec() != QDialog::Accepted)
        return;
    addInterview(audio, d.key(), d.label(), d.language(), d.speakers(), d.transcribe() ? d.modelId() : QString());
}

bool MainWindow::addInterview(const QString &audio, const QString &key, const QString &label, const QString &language,
                              const QString &speakers, const QString &modelId)
{
    const QString safe = QString(key).replace(QRegularExpression(QStringLiteral("[^\\w.-]")), QStringLiteral("_"));
    QDir().mkpath(m_project.root() + QStringLiteral("/sources"));
    const QString suffix = QFileInfo(audio).suffix().toLower();
    const QString relAudio = QStringLiteral("sources/%1.%2").arg(safe, suffix.isEmpty() ? QStringLiteral("audio") : suffix);
    const QString relText = QStringLiteral("sources/%1.txt").arg(safe);
    const QString absAudio = m_project.root() + u'/' + relAudio;
    if (QFileInfo(audio).absoluteFilePath() != QFileInfo(absAudio).absoluteFilePath()) {
        QFile::remove(absAudio);
        if (!QFile::copy(audio, absAudio)) {
            QMessageBox::warning(this, tr("Add interview"), tr("Cannot copy %1 into the project").arg(audio));
            return false;
        }
    }
    const QString absText = m_project.root() + u'/' + relText;
    if (!QFileInfo::exists(absText)) {
        // Ready for typing by hand; a transcription replaces it.
        QFile t(absText);
        if (t.open(QIODevice::WriteOnly)) {
            const QString first = speakers.section(u';', 0, 0).section(u'=', 0, 0).trimmed();
            t.write((Transcript::line(0, first, QString()) + u'\n').toUtf8());
        }
    }
    ProjectData::Source s;
    s.key = key;
    s.kind = QStringLiteral("interview");
    s.file = relAudio;
    s.textFile = relText;
    s.label = label;
    s.language = language;
    s.speakers = speakers;
    s.duration = Whisper::duration(absAudio);
    QString error;
    if (!m_data->saveSource(s, &error)) {
        QMessageBox::warning(this, tr("Add interview"), error);
        return false;
    }
    m_leftTabs->setCurrentWidget(m_sources);
    openTranscript(key);
    if (!modelId.isEmpty())
        transcribe(key, modelId);
    return true;
}

bool MainWindow::openTranscript(const QString &key)
{
    const ProjectData::Source s = m_data->source(key);
    if (!s.isInterview())
        return false;
    return openFile(m_project.root() + u'/' + s.textFile);
}

void MainWindow::transcribeDialog(const QString &key)
{
    const QStringList models = Whisper::installedModels();
    if (Whisper::executable().isEmpty() || models.isEmpty()) {
        QMessageBox::information(this, tr("Transcribe"),
                                 Whisper::executable().isEmpty()
                                     ? tr("whisper.cpp is not installed. Install it (the whisper-cli program) to transcribe on this computer.")
                                     : tr("No speech model yet: Interview → Speech models… downloads one."));
        return;
    }
    bool ok = false;
    const int def = qMax(0, int(models.indexOf(Whisper::recommendedModel())));
    const QString id = QInputDialog::getItem(this, tr("Transcribe again"),
                                             tr("Model (the current transcript is replaced; corrections are lost):"), models,
                                             def, false, &ok);
    if (ok)
        transcribe(key, id);
}

void MainWindow::transcribe(const QString &key, const QString &modelId)
{
    if (m_transcribing) {
        statusBar()->showMessage(tr("A transcription is already running"), 5000);
        return;
    }
    const ProjectData::Source s = m_data->source(key);
    const Whisper::Model model = Whisper::model(modelId);
    const QString problem = Whisper::hardwareProblem(model);
    if (!problem.isEmpty()
        && QMessageBox::question(this, tr("Transcribe"), problem + u'\n' + u'\n' + tr("Try anyway?")) != QMessageBox::Yes)
        return;
    m_transcribing = true;
    m_cancelTranscription = std::make_shared<std::atomic_bool>(false);
    if (!m_transcribeBox) {
        m_transcribeBox = new QWidget;
        auto *l = new QHBoxLayout(m_transcribeBox);
        l->setContentsMargins(0, 0, 0, 0);
        auto *stop = new QToolButton;
        stop->setText(tr("Stop"));
        stop->setToolTip(tr("Stop the transcription"));
        connect(stop, &QToolButton::clicked, this, [this] {
            if (m_cancelTranscription)
                m_cancelTranscription->store(true);
        });
        l->addWidget(stop);
        statusBar()->addPermanentWidget(m_transcribeBox);
    }
    m_transcribeBox->setVisible(true);
    m_progress->setRange(0, 100);
    m_progress->setValue(0);
    m_progress->setVisible(true);
    statusBar()->showMessage(tr("Transcribing %1…").arg(key));
    const QString audio = m_project.root() + u'/' + s.file;
    const QString textPath = m_project.root() + u'/' + s.textFile;
    const QString modelFile = Whisper::modelPath(model);
    const QString lang = s.language.isEmpty() ? Whisper::languageCode(textLanguage()) : s.language;
    auto cancel = m_cancelTranscription;
    QPointer<QProgressBar> bar = m_progress;
    QPointer<QStatusBar> status = statusBar();
    auto *watcher = new QFutureWatcher<Whisper::Result>(this);
    connect(watcher, &QFutureWatcher<Whisper::Result>::finished, this, [this, watcher, key, textPath] {
        const Whisper::Result r = watcher->result();
        watcher->deleteLater();
        m_transcribing = false;
        m_progress->setVisible(false);
        m_transcribeBox->setVisible(false);
        if (!r.ok) {
            statusBar()->showMessage(r.error, 10000);
            if (!m_cancelTranscription || !m_cancelTranscription->load())
                QMessageBox::warning(this, tr("Transcribe"), r.error);
            return;
        }
        QSaveFile f(textPath);
        if (!f.open(QIODevice::WriteOnly)) {
            QMessageBox::warning(this, tr("Transcribe"), tr("Cannot write %1").arg(textPath));
            return;
        }
        f.write(r.recognised.text.toUtf8());
        f.commit();
        Transcript::saveWords(Transcript::wordsPath(textPath), r.recognised.words);
        ProjectData::Source s = m_data->source(key);
        if (r.recognised.duration > s.duration)
            s.duration = r.recognised.duration;
        m_data->saveSource(s);
        // Show the new text if the transcript is open.
        if (QFileInfo(textPath).absoluteFilePath() == m_file) {
            m_dirty = false;
            m_file.clear();
            openFile(textPath);
        }
        if (m_sourceView->currentKey() == key)
            m_sourceView->reload();
        statusBar()->showMessage(tr("%1 transcribed: %n line(s)", nullptr, int(Transcript::parse(r.recognised.text).size())).arg(key), 10000);
    });
    watcher->setFuture(QtConcurrent::run([audio, modelFile, lang, cancel, bar, status, key] {
        return Whisper::transcribe(audio, modelFile, lang, [bar, status, key](int percent, const QString &stage) {
            QMetaObject::invokeMethod(bar, [bar, status, key, percent, stage] {
                if (bar)
                    bar->setValue(percent);
                if (status)
                    status->showMessage(QStringLiteral("%1 %2: %3%").arg(stage, key).arg(percent));
            });
        }, cancel.get());
    }));
}

void MainWindow::updateTranscriptState()
{
    m_transcriptTimer.stop();
    if (m_transcriptKey.isEmpty())
        return;
    const QString text = m_editor->toPlainText();
    m_segments = Transcript::parse(text);
    // Coding stripes: each fragment found again in the current text.
    QList<Editor::Stripe> stripes;
    Anchors::Finder finder(text, true);
    for (const ProjectData::Fragment &f : m_data->fragments(m_transcriptKey)) {
        const QStringList codes = m_data->codesOf(f.id);
        if (codes.isEmpty())
            continue;
        const auto at = finder.locate(f.quote, f.start);
        if (at.first < 0)
            continue;
        for (const QString &c : codes) {
            const ProjectData::Code code = m_data->code(c);
            stripes << Editor::Stripe{at.first, at.second, QColor(code.color),
                                      code.name + QStringLiteral(": ") + f.quote.left(120), f.id};
        }
    }
    m_editor->setStripes(stripes);
}

void MainWindow::reanchorFragments()
{
    const QString text = m_editor->toPlainText();
    QList<ProjectData::Fragment> moved;
    Anchors::Finder finder(text, true);
    for (ProjectData::Fragment f : m_data->fragments(m_transcriptKey)) {
        const auto at = finder.locate(f.quote, f.start);
        if (at.first >= 0 && (at.first != f.start || at.second != f.end)) {
            f.start = at.first;
            f.end = at.second;
            moved << f;
        }
    }
    QString error;
    if (!m_data->saveFragments(moved, &error))
        statusBar()->showMessage(error, 6000);
}

QString MainWindow::transcriptFragmentFromSelection()
{
    const QTextCursor c = m_editor->textCursor();
    if (m_transcriptKey.isEmpty() || !c.hasSelection())
        return {};
    updateTranscriptState();
    const QString text = m_editor->toPlainText();
    ProjectData::Fragment f;
    f.source = m_transcriptKey;
    f.start = c.selectionStart();
    f.end = c.selectionEnd();
    f.quote = Anchors::quoteOf(text, f.start, f.end, true);
    if (f.quote.isEmpty())
        return {};
    const qint64 d = m_data->source(m_transcriptKey).duration;
    f.timeStart = Transcript::timeAt(text, m_segments, m_words, f.start, d);
    f.timeEnd = Transcript::timeAt(text, m_segments, m_words, f.end, d);
    Anchors::Finder finder(text, true);
    for (const ProjectData::Fragment &old : m_data->fragments(m_transcriptKey))
        if (old.quote == f.quote && finder.locate(old.quote, old.start).first == f.start)
            return old.id;
    QString error;
    if (!m_data->saveFragment(f, &error)) {
        statusBar()->showMessage(error, 6000);
        return {};
    }
    return f.id;
}

void MainWindow::codeSelection()
{
    if (!m_project.isOpen())
        return;
    QWidget *anchor = nullptr;
    QRect at;
    const QString fragment = fragmentFromSelection(&anchor, &at);
    if (fragment.isEmpty())
        return;
    CodePicker picker(m_data, m_data->codesOf(fragment), this);
    picker.move(anchor->mapToGlobal(at.bottomLeft() + QPoint(0, 6)));
    if (picker.exec() != QDialog::Accepted || picker.chosen().isEmpty())
        return;
    QString error;
    const bool ok = picker.removes() ? m_data->removeCoding(fragment, picker.chosen(), &error)
                                     : m_data->addCoding(fragment, picker.chosen(), &error);
    if (!ok) {
        statusBar()->showMessage(error, 6000);
        return;
    }
    // A fragment with no codes left and no other use is not kept.
    if (picker.removes() && m_data->codesOf(fragment).isEmpty() && m_data->claimsOfFragment(fragment).isEmpty())
        m_data->removeFragment(fragment);
    statusBar()->showMessage(picker.removes() ? tr("Code removed: %1").arg(m_data->code(picker.chosen()).name)
                                              : tr("Coded as %1").arg(m_data->code(picker.chosen()).name),
                             4000);
}

void MainWindow::setSpeaker(int index)
{
    if (m_transcriptKey.isEmpty())
        return;
    const QStringList labels = m_data->source(m_transcriptKey).speakerLabels();
    if (index < 0 || index >= labels.size()) {
        statusBar()->showMessage(tr("No speaker %1: Interview → Name the speakers…").arg(index + 1), 5000);
        return;
    }
    updateTranscriptState();
    const int si = Transcript::segmentAt(m_segments, m_editor->textCursor().position());
    if (si < 0)
        return;
    const Transcript::Segment &seg = m_segments.at(si);
    // Rewrite the stamp with the new label.
    const QString line = Transcript::line(seg.time, labels.at(index), QString());
    QTextCursor c(m_editor->document());
    c.beginEditBlock();
    c.setPosition(int(seg.lineStart));
    c.setPosition(int(seg.textStart), QTextCursor::KeepAnchor);
    c.insertText(line);
    c.endEditBlock();
    updateTranscriptState();
}

void MainWindow::insertTimedLine()
{
    if (m_transcriptKey.isEmpty())
        return;
    updateTranscriptState();
    QTextCursor c = m_editor->textCursor();
    const QString text = m_editor->toPlainText();
    const int si = Transcript::segmentAt(m_segments, c.position());
    // The playing moment if the player is at a sensible place, else where the cursor is.
    qint64 t = Transcript::timeAt(text, m_segments, m_words, c.position(), m_data->source(m_transcriptKey).duration);
    if (m_player->position() > 0 && si >= 0 && m_player->position() >= m_segments.at(si).time)
        t = m_player->position();
    const QString speaker = si >= 0 ? m_segments.at(si).speaker : QString();
    c.beginEditBlock();
    // Words after the cursor move to the new line.
    while (c.position() < text.size() && text.at(c.position()) == u' ')
        c.deleteChar();
    while (c.position() > 0 && text.at(c.position() - 1) == u' ')
        c.deletePreviousChar();
    c.insertText(u'\n' + Transcript::line(t, speaker, QString()));
    c.endEditBlock();
    m_editor->setTextCursor(c);
    updateTranscriptState();
}

void MainWindow::showFragment(const QString &id)
{
    const ProjectData::Fragment f = m_data->fragment(id);
    if (f.id.isEmpty())
        return;
    m_previewAction->setChecked(true);
    m_rightTabs->setCurrentWidget(m_sourceView);
    m_sourceView->showFragment(id);
}

// --- conclusions -----------------------------------------------------------------

void MainWindow::refreshClaims()
{
    if (!m_data->isOpen())
        return;
    QSet<QString> ids;
    for (const ProjectData::Claim &c : m_data->claims())
        ids.insert(c.id);
    m_editor->setKnownClaims(ids);
    QHash<QString, QString> overrides;
    if (!m_file.isEmpty())
        overrides.insert(m_file, m_editor->toPlainText());
    m_claimsPanel->refresh(Claims::usage(m_project.textDir(), overrides));
    updateParagraphClaims();
}

void MainWindow::updateParagraphClaims()
{
    // The paragraph: the lines around the cursor up to blank lines.
    QTextBlock first = m_editor->textCursor().block(), last = first;
    while (first.previous().isValid() && !first.previous().text().trimmed().isEmpty() && !first.text().trimmed().isEmpty())
        first = first.previous();
    while (last.next().isValid() && !last.next().text().trimmed().isEmpty() && !last.text().trimmed().isEmpty())
        last = last.next();
    QString text;
    for (QTextBlock b = first; b.isValid(); b = b.next()) {
        text += b.text() + u'\n';
        if (b == last)
            break;
    }
    m_claimsPanel->setParagraphClaims(Claims::referencedIn(text, 0, text.size()));
}

void MainWindow::showClaim(const QString &id)
{
    m_previewAction->setChecked(true);
    m_rightTabs->setCurrentWidget(m_claimsPanel);
    if (!id.isEmpty()) {
        m_claimsPanel->select(id);
        m_claimsPanel->map()->centerOn(id);
    }
}

void MainWindow::insertClaimReference(const QString &id)
{
    if (m_file.isEmpty() || id.isEmpty())
        return;
    const QTextCursor c = m_editor->textCursor();
    const QString before = c.block().text().left(c.positionInBlock());
    const bool space = !before.isEmpty() && !before.endsWith(u' ');
    m_editor->insertAtCursor((space ? QStringLiteral(" ") : QString()) + QStringLiteral("[[%1]]").arg(Claims::target(id)));
    m_editor->setFocus();
}

QString MainWindow::fragmentFromSelection(QWidget **anchor, QRect *at)
{
    QString fragment;
    QWidget *where = nullptr;
    QRect rect;
    if (!m_transcriptKey.isEmpty() && m_editor->textCursor().hasSelection()
        && (m_editor->hasFocus() || !m_sourceView->hasSelection())) {
        fragment = transcriptFragmentFromSelection();
        where = m_editor->viewport();
        rect = m_editor->cursorRect();
    } else if (m_sourceView->hasSelection()) {
        QString error;
        fragment = m_sourceView->fragmentFromSelection(&error);
        if (!error.isEmpty())
            statusBar()->showMessage(error, 6000);
        where = m_sourceView->textView()->viewport();
        rect = m_sourceView->textView()->cursorRect();
    } else {
        statusBar()->showMessage(tr("Select words in a transcript or in a source's text first"), 5000);
    }
    if (anchor)
        *anchor = where;
    if (at)
        *at = rect;
    return fragment;
}

void MainWindow::evidenceForSelection()
{
    if (!m_project.isOpen())
        return;
    const QString fragment = fragmentFromSelection();
    if (!fragment.isEmpty())
        addToClaim(fragment);
}

void MainWindow::addToClaim(const QString &fragmentId)
{
    if (fragmentId.isEmpty() || !m_data->isOpen())
        return;
    const QStringList current = m_data->claimsOfFragment(fragmentId);
    Picker picker(tr("Conclusion… (Enter adds the fragment, new text writes a new conclusion)"), this);
    QList<Picker::Item> items;
    const QColor color = Claims::color(palette().color(QPalette::Link));
    for (const ProjectData::Claim &c : m_data->claims())
        items << Picker::Item{c.id, c.text, color, current.contains(c.id), c.id,
                              tr("Already evidence for this conclusion; Enter removes it")};
    picker.setItems(items);
    picker.setCreateLabel(tr("New conclusion “%1”"));
    picker.move(mapToGlobal(QPoint(width() / 3, height() / 4)));
    if (picker.exec() != QDialog::Accepted)
        return;
    QString id = picker.chosen();
    if (!picker.createdText().isEmpty()) {
        ProjectData::Claim c;
        c.text = picker.createdText();
        QString error;
        if (!m_data->saveClaim(c, &error)) {
            statusBar()->showMessage(error, 6000);
            return;
        }
        id = c.id;
    }
    if (id.isEmpty())
        return;
    if (picker.chosenTicked()) {
        m_data->removeEvidence(id, fragmentId);
        if (m_data->claimsOfFragment(fragmentId).isEmpty() && m_data->codesOf(fragmentId).isEmpty())
            m_data->removeFragment(fragmentId);
        statusBar()->showMessage(tr("Removed from “%1”").arg(shortened(m_data->claim(id).text, 60)), 4000);
        return;
    }
    m_data->addEvidence(id, fragmentId);
    statusBar()->showMessage(tr("Evidence for “%1”").arg(shortened(m_data->claim(id).text, 60)), 4000);
    if (m_rightTabs->currentWidget() == m_claimsPanel)
        m_claimsPanel->select(id);
}

void MainWindow::quickInsert()
{
    if (m_file.isEmpty() || !m_data->isOpen())
        return;
    Picker picker(tr("Conclusion or fragment to insert…"), this);
    QList<Picker::Item> items;
    const QColor color = Claims::color(palette().color(QPalette::Link));
    for (const ProjectData::Claim &c : m_data->claims())
        items << Picker::Item{QStringLiteral("claim:") + c.id, QStringLiteral("◆ ") + c.text, color, false, c.id, {}};
    for (const ProjectData::Fragment &f : m_data->fragments())
        items << Picker::Item{QStringLiteral("fragment:") + f.id, ClaimsPanel::describe(m_data, f.id, 90), {}, false,
                              f.quote, {}};
    picker.setItems(items);
    picker.move(m_editor->viewport()->mapToGlobal(m_editor->cursorRect().bottomLeft() + QPoint(0, 6)));
    if (picker.exec() != QDialog::Accepted || picker.chosen().isEmpty())
        return;
    const QString chosen = picker.chosen();
    if (chosen.startsWith(QLatin1String("claim:")))
        insertClaimReference(chosen.mid(6));
    else
        insertQuote(chosen.mid(9));
}

// --- search -----------------------------------------------------------------------

void MainWindow::updateSearchIndex()
{
    m_indexTimer.stop();
    if (!m_project.isOpen() || !m_search)
        return;
    if (m_indexing) {
        m_indexAgain = true;
        return;
    }
    SearchIndex::Input in;
    in.root = m_project.root();
    in.language = textLanguage();
    m_search->setLanguage(in.language);
    if (m_data->isOpen()) {
        in.sources = m_data->sources();
        for (const ProjectData::Claim &c : m_data->claims())
            in.claims.append({c.id, c.text});
    }
    m_indexing = true;
    m_searchPanel->setIndexing(true);
    auto *watcher = new QFutureWatcher<bool>(this);
    m_indexWatcher = watcher;
    auto stats = std::make_shared<SearchIndex::Stats>();
    connect(watcher, &QFutureWatcher<bool>::finished, this, [this, watcher, stats] {
        watcher->deleteLater();
        if (m_indexWatcher == watcher)
            m_indexWatcher = nullptr;
        m_indexing = false;
        m_searchPanel->setIndexing(false, QString());
        if (stats->files > 0 || stats->removed > 0)
            m_searchPanel->indexChanged();
        else
            m_searchPanel->setIndexing(false, m_searchPanel->query().isEmpty() ? QString() : m_searchPanel->statusText());
        if (m_indexAgain) {
            m_indexAgain = false;
            updateSearchIndex();
        }
    });
    watcher->setFuture(QtConcurrent::run([in, stats] { return SearchIndex::update(in, stats.get()); }));
}

void MainWindow::waitForIndex()
{
    if (m_indexWatcher)
        m_indexWatcher->waitForFinished();
}

void MainWindow::showSearch(bool ask)
{
    m_treeAction->setChecked(true);
    m_leftTabs->setCurrentWidget(m_searchPanel);
    m_searchPanel->focusQuery();
    if (ask && !m_searchPanel->query().trimmed().isEmpty())
        m_searchPanel->ask();
}

QString MainWindow::searchFragment(const QString &key, int start, int end)
{
    // The source opens with the words selected; the selection becomes a fragment
    // the way a selection made by hand does (pages, times in the recording).
    m_previewAction->setChecked(true);
    m_rightTabs->setCurrentWidget(m_sourceView);
    if (!m_sourceView->selectRange(key, start, end) || !m_sourceView->hasSelection()) {
        statusBar()->showMessage(tr("The words could not be found in the source again"), 6000);
        return {};
    }
    QString error;
    const QString f = m_sourceView->fragmentFromSelection(&error);
    if (!error.isEmpty())
        statusBar()->showMessage(error, 6000);
    return f;
}

// ---- Version history (stage 6) ----

void MainWindow::buildVersionsMenu()
{
    QMenu *menu = menuBar()->addMenu(tr("Ve&rsions"));
    m_historyAction = menu->addAction(tr("&Keep version history"));
    m_historyAction->setObjectName(QStringLiteral("versions.keep"));
    m_historyAction->setCheckable(true);
    m_historyAction->setToolTip(tr("Save versions of the texts, transcripts and project data in the project folder"));
    connect(m_historyAction, &QAction::toggled, this, [this](bool on) {
        if (m_history && on != m_history->isOn())
            setHistoryOn(on);
    });
    menu->addSeparator();
    QAction *saveAct = menu->addAction(tr("&Save version…"), this, [this] {
        bool ok = false;
        const QString text = QInputDialog::getText(this, tr("Save version"),
                                                   tr("What is in this version? (may stay empty)"), QLineEdit::Normal,
                                                   {}, &ok);
        if (ok)
            saveVersion(text.isEmpty() ? tr("Version") : text);
    });
    saveAct->setObjectName(QStringLiteral("versions.save"));
    saveAct->setShortcut(QKeySequence(Qt::CTRL | Qt::ALT | Qt::Key_S));
    QAction *historyAct = menu->addAction(tr("Version &history…"), this, &MainWindow::showHistory);
    historyAct->setObjectName(QStringLiteral("versions.history"));
    historyAct->setShortcut(QKeySequence(Qt::CTRL | Qt::ALT | Qt::Key_H));
    QAction *markAct = menu->addAction(tr("&Mark this version…"), this, [this] {
        bool ok = false;
        const QString label = QInputDialog::getText(this, tr("Mark this version"),
                                                    tr("Name of the mark, e.g. \"For the supervisor, chapter 2\":"),
                                                    QLineEdit::Normal, {}, &ok)
                                  .trimmed();
        if (!ok || label.isEmpty())
            return;
        save();
        QString error;
        if (!m_history->mark(label, &error))
            QMessageBox::warning(this, tr("Mark this version"), error);
        else
            statusBar()->showMessage(tr("Version marked: %1").arg(label), 5000);
    });
    markAct->setObjectName(QStringLiteral("versions.mark"));
    m_variantsMenu = menu->addMenu(tr("&Variants"));
    connect(m_variantsMenu, &QMenu::aboutToShow, this, &MainWindow::fillVariantsMenu);
    m_versionActions = {saveAct, historyAct, markAct, m_variantsMenu->menuAction()};
    m_projectActions << menu->menuAction();

    // Automatic versions while working: every ten minutes, when anything changed.
    m_historyTimer.setInterval(10 * 60 * 1000);
    connect(&m_historyTimer, &QTimer::timeout, this, &MainWindow::autoVersion);
    m_historyTimer.start();
    updateVersionActions();
}

void MainWindow::updateVersionActions()
{
    const bool on = m_history && m_history->isOn();
    if (m_historyAction) {
        const QSignalBlocker block(m_historyAction);
        m_historyAction->setChecked(on);
        m_historyAction->setEnabled(m_history != nullptr);
    }
    for (QAction *a : m_versionActions)
        a->setEnabled(on);
}

void MainWindow::fillVariantsMenu()
{
    m_variantsMenu->clear();
    m_variantsMenu->addAction(tr("&New variant…"), this, [this] {
        bool ok = false;
        const QString label = QInputDialog::getText(
                                  this, tr("New variant"),
                                  tr("A variant is a separate copy of the texts to try another version of a "
                                     "chapter. Name:"),
                                  QLineEdit::Normal, {}, &ok)
                                  .trimmed();
        if (!ok || label.isEmpty())
            return;
        save();
        QString error;
        if (!m_history->newVariant(label, &error))
            QMessageBox::warning(this, tr("New variant"), error);
        else
            statusBar()->showMessage(tr("Now writing in the variant %1").arg(label), 5000);
    });
    m_variantsMenu->addSeparator();
    auto *group = new QActionGroup(m_variantsMenu);
    for (const History::Variant &v : m_history->variants()) {
        QAction *a = m_variantsMenu->addAction(v.label);
        a->setCheckable(true);
        a->setChecked(v.current);
        group->addAction(a);
        const QString name = v.name;
        connect(a, &QAction::triggered, this, [this, name] { switchVariant(name); });
    }
}

bool MainWindow::setHistoryOn(bool on)
{
    if (!m_history)
        return false;
    if (!on) {
        m_history->turnOff();
        statusBar()->showMessage(tr("Version history is off; the versions saved so far stay in the project folder."), 6000);
        updateVersionActions();
        return true;
    }
    save();
    QString error;
    const bool ok = m_history->turnOn(&error);
    if (!ok)
        QMessageBox::warning(this, tr("Version history"), tr("The version history could not be started: %1").arg(error));
    else
        statusBar()->showMessage(tr("Version history is on: a version is saved every ten minutes and when the project closes."), 6000);
    updateVersionActions();
    return ok;
}

bool MainWindow::saveVersion(const QString &message, bool automatic)
{
    if (!m_history || !m_history->isOn())
        return automatic; // nothing to do when the history is off
    if (m_dirty && !save())
        return false;
    if (automatic && !m_history->hasChanges())
        return true;
    QString error;
    if (m_history->saveVersion(message, automatic, &error).isEmpty()) {
        if (automatic)
            statusBar()->showMessage(tr("The automatic version could not be saved: %1").arg(error), 8000);
        else
            QMessageBox::warning(this, tr("Save version"), error);
        return false;
    }
    if (!automatic)
        statusBar()->showMessage(tr("Version saved"), 4000);
    return true;
}

bool MainWindow::switchVariant(const QString &name)
{
    if (!m_history || name == m_history->currentVariant())
        return true;
    if (m_dirty && !save())
        return false;
    QString error;
    if (!m_history->switchVariant(name, &error)) {
        QMessageBox::warning(this, tr("Variants"), tr("The variant could not be opened: %1").arg(error));
        return false;
    }
    // Every file may be different now: open the project again at the same file.
    const QString file = m_file;
    if (!m_file.isEmpty())
        m_watcher->removePath(m_file);
    m_file.clear();
    openProject(m_project.root(), file);
    for (const History::Variant &v : m_history->variants())
        if (v.current)
            statusBar()->showMessage(tr("Now writing in the variant %1").arg(v.label), 5000);
    return true;
}

// --- remarks from a reviewed DOCX ---------------------------------------------

QList<Remarks::Chapter> MainWindow::chaptersForRemarks() const
{
    QList<Remarks::Chapter> out;
    const QDir root(m_project.root());
    QDirIterator it(m_project.textDir(), {QStringLiteral("*.md"), QStringLiteral("*.txt")}, QDir::Files,
                    QDirIterator::Subdirectories);
    QStringList files;
    while (it.hasNext())
        files << root.relativeFilePath(it.next());
    files.sort();
    // Files in folders under text/ are notes: the export leaves them out, so a remark goes
    // there only when no chapter has its place.
    for (const QString &rel : std::as_const(files))
        out << Remarks::Chapter{rel, currentText(rel), rel.count(u'/') > 1};
    return out;
}

void MainWindow::locateRemarks()
{
    if (!m_data || !m_data->isOpen())
        return;
    const QList<ProjectData::Remark> remarks = m_data->remarks();
    QSet<QString> unplaced;
    bool open = false;
    for (const ProjectData::Remark &r : remarks)
        open = open || !r.done;
    if (open) {
        const Remarks::Index index(chaptersForRemarks());
        for (const ProjectData::Remark &r : remarks)
            if (!r.done && !index.locate(r).found())
                unplaced << r.id;
    }
    m_remarksPanel->setUnplaced(unplaced);
}

bool MainWindow::readRemarks(const QString &docx)
{
    QString path = docx;
    if (path.isEmpty())
        path = QFileDialog::getOpenFileName(this, tr("Read remarks from a reviewed DOCX"), m_project.exportDir(),
                                            tr("DOCX documents (*.docx)"));
    if (path.isEmpty())
        return false;
    QString error;
    QList<ProjectData::Remark> list = Remarks::readDocx(path, &error);
    if (!error.isEmpty()) {
        QMessageBox::warning(this, tr("Remarks"), error);
        return false;
    }
    if (list.isEmpty()) {
        QMessageBox::information(this, tr("Remarks"),
                                 tr("%1 has no comments or tracked changes.").arg(QFileInfo(path).fileName()));
        return false;
    }
    const QString document = m_data->addRemarks(list, QFileInfo(path).fileName(), &error);
    if (document.isEmpty() || !error.isEmpty()) {
        QMessageBox::warning(this, tr("Remarks"), error);
        if (document.isEmpty())
            return false;
    }
    m_previewAction->setChecked(true);
    m_rightTabs->setCurrentWidget(m_remarksPanel);
    locateRemarks();
    statusBar()->showMessage(tr("%n remark(s) read from %1", nullptr, int(list.size())).arg(document),
                             8000);
    return true;
}

static ProjectData::Remark remarkById(ProjectData *data, const QString &id)
{
    for (const ProjectData::Remark &r : data->remarks())
        if (r.id == id)
            return r;
    return {};
}

bool MainWindow::showRemark(const QString &id)
{
    const ProjectData::Remark r = remarkById(m_data, id);
    if (r.id.isEmpty())
        return false;
    Remarks::Place place = Remarks::locate(r, chaptersForRemarks());
    if (place.found() && openFile(QDir(m_project.root()).filePath(place.file))) {
        // Again in the editor's own text: a file on disk may have \r\n line ends, which the
        // editor counts as one character.
        const QString rel = currentRelativeFile();
        place = Remarks::locate(r, {{rel, m_editor->toPlainText(), rel.count(u'/') > 1}});
    }
    if (!place.found()) {
        statusBar()->showMessage(tr("The place of this remark is not in the chapters any more."), 6000);
        return false;
    }
    QTextCursor c(m_editor->document());
    c.setPosition(place.start);
    c.setPosition(place.end, QTextCursor::KeepAnchor);
    m_editor->setTextCursor(c);
    m_editor->centerCursor();
    return true;
}

bool MainWindow::applyRemark(const QString &id)
{
    const ProjectData::Remark r = remarkById(m_data, id);
    // Done already (applied once): applying again would change some other place.
    if (r.id.isEmpty() || r.done || r.kind == QLatin1String("comment") || !showRemark(id))
        return false;
    const QString rel = currentRelativeFile();
    const Remarks::Place place = Remarks::locate(r, {{rel, m_editor->toPlainText(), rel.count(u'/') > 1}});
    const Remarks::Edit edit = Remarks::editFor(m_editor->toPlainText(), r, place);
    if (edit.position < 0)
        return false;
    // In the editor, so Ctrl+Z takes it back.
    QTextCursor c(m_editor->document());
    c.setPosition(edit.position);
    c.setPosition(edit.position + edit.length, QTextCursor::KeepAnchor);
    c.insertText(edit.text);
    c.setPosition(edit.position);
    c.setPosition(edit.position + int(edit.text.size()), QTextCursor::KeepAnchor);
    m_editor->setTextCursor(c);
    if (!save()) // the change stays in the editor (Ctrl+Z), but the remark is not done yet
        return false;
    m_data->setRemarkDone(id, true);
    statusBar()->showMessage(r.kind == QLatin1String("insertion") ? tr("Inserted: %1").arg(r.body)
                                                                  : tr("Deleted: %1").arg(r.anchor),
                             6000);
    return true;
}

QString MainWindow::currentText(const QString &relativePath) const
{
    const QString path = QFileInfo(QDir(m_project.root()).filePath(relativePath)).absoluteFilePath();
    if (path == m_file)
        return m_editor->toPlainText();
    QFile f(path);
    return f.open(QIODevice::ReadOnly) ? QString::fromUtf8(f.readAll()) : QString();
}

void MainWindow::applyRestore(const QString &relativePath, qsizetype position, qsizetype length, const QString &text)
{
    const QString path = QFileInfo(QDir(m_project.root()).filePath(relativePath)).absoluteFilePath();
    if (path == m_file) {
        // In the editor, so Ctrl+Z takes it back again.
        QTextCursor c(m_editor->document());
        c.setPosition(int(position));
        c.setPosition(int(position + length), QTextCursor::KeepAnchor);
        c.insertText(text);
        m_editor->setTextCursor(c);
        save();
    } else {
        QString now = currentText(relativePath);
        now.replace(position, length, text);
        QDir().mkpath(QFileInfo(path).absolutePath());
        QSaveFile f(path);
        if (!f.open(QIODevice::WriteOnly)) {
            QMessageBox::warning(this, tr("Version history"), tr("Cannot write %1").arg(relativePath));
            return;
        }
        f.write(now.toUtf8());
        f.commit();
        m_indexTimer.start();
        m_mapTimer.start();
    }
    statusBar()->showMessage(tr("Taken back from the version: %1").arg(relativePath), 5000);
}

QString MainWindow::currentRelativeFile() const
{
    return m_file.isEmpty() ? QString() : QDir(m_project.root()).relativeFilePath(m_file);
}

void MainWindow::showHistory()
{
    if (!m_history || !m_history->isOn())
        return;
    save();
    HistoryDialog dialog(m_history.get(), currentRelativeFile(), [this](const QString &f) { return currentText(f); }, this);
    connect(&dialog, &HistoryDialog::restoreRequested, this, &MainWindow::applyRestore);
    dialog.exec();
}

// --- edit menu, recent projects, help (usability pass) --------------------------

QWidget *MainWindow::editTarget() const
{
    // The focused text field when there is one, else the open text.
    QWidget *w = QApplication::focusWidget();
    if (qobject_cast<QLineEdit *>(w) || qobject_cast<QPlainTextEdit *>(w) || qobject_cast<QTextEdit *>(w))
        return w;
    return m_editor;
}

void MainWindow::buildEditMenu()
{
    QMenu *edit = menuBar()->addMenu(tr("&Edit"));
    auto add = [&](const QString &text, QKeySequence::StandardKey key, const char *slot) {
        QAction *a = edit->addAction(text, this, [this, slot] { QMetaObject::invokeMethod(editTarget(), slot); });
        a->setObjectName(QStringLiteral("edit.") + QLatin1String(slot));
        a->setShortcut(key);
    };
    add(tr("&Undo"), QKeySequence::Undo, "undo");
    add(tr("&Redo"), QKeySequence::Redo, "redo");
    edit->addSeparator();
    add(tr("Cu&t"), QKeySequence::Cut, "cut");
    add(tr("&Copy"), QKeySequence::Copy, "copy");
    add(tr("&Paste"), QKeySequence::Paste, "paste");
    add(tr("Select &all"), QKeySequence::SelectAll, "selectAll");
    edit->addSeparator();
    QAction *find = edit->addAction(tr("&Find…"), this, [this] { m_findBar->showFind(); });
    find->setObjectName(QStringLiteral("edit.find"));
    find->setShortcut(QKeySequence::Find);
    QAction *next = edit->addAction(tr("Find &next"), this, [this] {
        if (m_findBar->findEdit()->text().isEmpty())
            m_findBar->showFind();
        else
            m_findBar->findNext();
    });
    next->setObjectName(QStringLiteral("edit.findNext"));
    next->setShortcut(QKeySequence::FindNext);
    QAction *previous = edit->addAction(tr("Find pre&vious"), this, [this] {
        if (m_findBar->findEdit()->text().isEmpty())
            m_findBar->showFind();
        else
            m_findBar->findPrevious();
    });
    previous->setObjectName(QStringLiteral("edit.findPrevious"));
    previous->setShortcut(QKeySequence::FindPrevious);
    QAction *replace = edit->addAction(tr("R&eplace…"), this, [this] { m_findBar->showReplace(); });
    replace->setObjectName(QStringLiteral("edit.replace"));
    replace->setShortcut(QKeySequence::Replace);
    edit->addSeparator();
    m_spellAction = edit->addAction(tr("Check &spelling"));
    m_spellAction->setObjectName(QStringLiteral("edit.spelling"));
    m_spellAction->setCheckable(true);
    connect(m_spellAction, &QAction::toggled, this, &MainWindow::setSpelling);
    connect(m_spellAction, &QAction::triggered, this, [this](bool on) {
        m_spellExplained.clear();
        if (on)
            explainSpelling();
    });
    m_projectActions << find << next << previous << replace;
}

QStringList MainWindow::recentProjects()
{
    QStringList out;
    for (const QString &p : QSettings().value(QStringLiteral("project/recent")).toStringList())
        if (QFileInfo(p).isDir() && Project::looksLikeProject(p) && !out.contains(p))
            out << p;
    return out;
}

void MainWindow::rememberProject(const QString &root)
{
    QStringList list = QSettings().value(QStringLiteral("project/recent")).toStringList();
    const QString path = QFileInfo(root).absoluteFilePath();
    list.removeAll(path);
    list.prepend(path);
    while (list.size() > 10)
        list.removeLast();
    QSettings().setValue(QStringLiteral("project/recent"), list);
    fillWelcomeRecent();
}

static QString shortPath(const QString &path)
{
    const QString home = QDir::homePath();
    return path.startsWith(home + u'/') ? u'~' + path.mid(home.size()) : path;
}

void MainWindow::fillRecentMenu()
{
    if (!m_recentMenu)
        return;
    m_recentMenu->clear();
    const QStringList list = recentProjects();
    int n = 0;
    for (const QString &path : list) {
        ++n;
        QString name = QFileInfo(path).fileName();
        name.replace(u'&', QStringLiteral("&&"));
        const QString text = n < 10 ? QStringLiteral("&%1  %2").arg(n).arg(name) : name;
        QAction *a = m_recentMenu->addAction(text, this, [this, path] { openProject(path); });
        a->setToolTip(path);
        a->setStatusTip(shortPath(path));
    }
    if (list.isEmpty()) {
        m_recentMenu->addAction(tr("No projects yet"))->setEnabled(false);
        return;
    }
    m_recentMenu->addSeparator();
    m_recentMenu->addAction(tr("&Clear the list"), this, [this] {
        QSettings().remove(QStringLiteral("project/recent"));
        fillWelcomeRecent();
    });
}

void MainWindow::fillWelcomeRecent()
{
    if (!m_welcomeRecent)
        return;
    while (QLayoutItem *item = m_welcomeRecent->takeAt(0)) {
        delete item->widget();
        delete item;
    }
    const QStringList list = recentProjects().mid(0, 6);
    m_welcomeRecentBox->setVisible(!list.isEmpty());
    if (list.isEmpty())
        return;
    auto *label = new QLabel(tr("Recent projects"));
    label->setForegroundRole(QPalette::PlaceholderText);
    m_welcomeRecent->addWidget(label);
    for (const QString &path : list) {
        // The name, then the folder in a quieter colour.
        auto *b = new QPushButton;
        b->setFlat(true);
        b->setToolTip(path);
        b->setAccessibleName(QFileInfo(path).fileName() + QStringLiteral(", ") + shortPath(path));
        auto *row = new QHBoxLayout(b);
        row->setContentsMargins(8, 4, 8, 4);
        row->setSpacing(12);
        auto *name = new QLabel(QFileInfo(path).fileName());
        auto *where = new QLabel(shortPath(path));
        where->setForegroundRole(QPalette::PlaceholderText);
        for (QLabel *l : {name, where}) {
            l->setAttribute(Qt::WA_TransparentForMouseEvents);
            row->addWidget(l);
        }
        row->addStretch();
        b->setMinimumSize(qMax(360, row->sizeHint().width()), row->sizeHint().height());
        connect(b, &QPushButton::clicked, this, [this, path] { openProject(path); });
        m_welcomeRecent->addWidget(b);
    }
}

bool MainWindow::openLastProject()
{
    const QString last = QSettings().value(QStringLiteral("project/last")).toString();
    if (last.isEmpty())
        return false;
    if (!QFileInfo(last).isDir() || !Project::looksLikeProject(last)) {
        statusBar()->showMessage(tr("The last project is no longer at %1").arg(shortPath(last)), 15000);
        return false;
    }
    return openProject(last, QSettings().value(QStringLiteral("project/lastFile")).toString());
}

void MainWindow::rebalanceSplitter()
{
    QList<int> s = m_splitter->sizes();
    if (s.size() != 3 || !m_splitter->isVisible())
        return;
    const int total = s[0] + s[1] + s[2];
    const int want = qMin(560, total * 45 / 100);
    int need = want - s[1];
    if (need <= 0)
        return;
    auto take = [&](int i, int floor) {
        if (s[i] == 0) // hidden
            return;
        const int t = qMin(qMax(0, s[i] - floor), need);
        s[i] -= t;
        s[1] += t;
        need -= t;
    };
    take(0, 240);
    take(2, 300);
    m_splitter->setSizes(s);
}

bool MainWindow::isPrivateFile() const
{
    return m_project.isOpen() && !m_file.isEmpty()
        && m_file.startsWith(QDir(m_project.root()).absoluteFilePath(QStringLiteral("private")) + u'/');
}

void MainWindow::updatePreview(const QString &text)
{
    if (isPrivateFile())
        m_preview->setText(tr("*The preview is off for private files.*"), false);
    else
        m_preview->setText(text, Project::isPlainText(m_file));
}

void MainWindow::showShortcuts()
{
    ShortcutsDialog d(m_shortcuts, m_viAction->isChecked(), this);
    d.exec();
}

void MainWindow::showKeysInTexts()
{
    // What to do in an empty text, shown until the first letter.
    m_editor->setPlaceholderText(Shortcuts::inText(
        tr("Write here. A line starting with # is a heading.\n\n"
           "[@key, p. 12] cites a source, [[name]] links a note, [[w/…]] a conclusion.\n"
           "Ctrl+Shift+I imports a PDF source, Ctrl+Shift+R adds an interview.\n\n"
           "Help → First steps tells more.")));
    m_codesPanel->showKeys();
    m_claimsPanel->showKeys();
    const auto keys = [this](const char *id) { return Shortcuts::shown(m_shortcuts->command(QLatin1String(id))->action->shortcuts()); };
    m_player->showKeys(keys("interview.play"), keys("interview.back"), keys("interview.forward"));
}

void MainWindow::showFirstSteps()
{
    QDialog d(this);
    d.setWindowTitle(tr("First steps"));
    auto *layout = new QVBoxLayout(&d);
    auto *text = new QTextBrowser;
    text->setOpenExternalLinks(false);
    text->setHtml(Shortcuts::inText(tr(
        "<h3>First steps</h3><ol>"
        "<li><b>A project is a folder.</b> Your texts are in text/, sources in sources/; everything is plain files "
        "you can copy and back up.</li>"
        "<li><b>Write</b> in the middle. Markdown: # heading, *italics*. The preview on the right shows how it will "
        "look.</li>"
        "<li><b>Add sources:</b> Project → Import a source (Ctrl+Shift+I) or Interview → Add interview "
        "(Ctrl+Shift+R). Their entries go into bibliography.bib. Project → Cite from Zotero (Ctrl+Shift+B) "
        "takes a book or an article from your Zotero library.</li>"
        "<li><b>Mark fragments:</b> select words in a source and press Ctrl+K to code them or Ctrl+L to make them "
        "evidence for a conclusion.</li>"
        "<li><b>Cite:</b> [@key, p. 12] in the text; Ctrl+click opens the source at that page. "
        "A right click on a quotation you selected finds its page. Ctrl+Shift+L "
        "inserts a conclusion or a fragment.</li>"
        "<li><b>Link notes:</b> [[name]] opens or creates a note; the Map tab shows how the notes connect.</li>"
        "<li><b>Keep versions:</b> Versions → Keep version history; Ctrl+Alt+S then saves a version with a "
        "description.</li>"
        "<li><b>Export:</b> File → Export to DOCX (Ctrl+E); quotations get their page numbers and the bibliography "
        "is added.</li></ol>"
        "<p>All the shortcuts: Help → Keyboard shortcuts (Ctrl+/).</p>")));
    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Close);
    connect(buttons, &QDialogButtonBox::rejected, &d, &QDialog::reject);
    layout->addWidget(text, 1);
    layout->addWidget(buttons);
    d.resize(560, 560);
    d.exec();
}
