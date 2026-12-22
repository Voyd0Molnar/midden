// SPDX-License-Identifier: MPL-2.0
#pragma once

#include "export/Exporter.h"

#include "project/Project.h"
#include "project/ProjectData.h"
#include "sources/Bibliography.h"
#include "sources/Citations.h"
#include "interviews/Transcript.h"
#include "interviews/Whisper.h"
#include "review/Remarks.h"

#include <atomic>
#include <memory>

#include "StagesBar.h"
#include "check/WorkCheck.h"
#include "editor/CompletionList.h"

#include <QElapsedTimer>
#include <QFutureWatcher>
#include <QJsonObject>
#include <QMainWindow>
#include <QTimer>

class Editor;
class PreviewPanel;
class LatexBlocks;
class ProjectData;
class SourcesPanel;
class SourceView;
class MapPanel;
class PlayerBar;
class CodesPanel;
class ClaimsPanel;
class SearchPanel;
class RemarksPanel;
class SearchIndex;
class LocalModels;
class QProgressBar;
class QPushButton;
class QTabWidget;
class QFileSystemModel;
class QFileSystemWatcher;
class QLabel;
class QSplitter;
class QStackedWidget;
class QTreeView;
class QAction;
class QMenu;

class History;
class FindBar;
class SpellChecker;
class Shortcuts;
class WelcomePage;
class CheckWindow;
class QVBoxLayout;

class MainWindow : public QMainWindow
{
    Q_OBJECT
public:
    explicit MainWindow(QWidget *parent = nullptr);
    ~MainWindow() override;

    bool openProject(const QString &root, const QString &file = QString());
    // Puts [@key] for a Zotero item at the cursor, adding its entry to bibliography.bib
    // unless the work is already in the bibliography. Returns the key.
    QString citeZoteroItem(const QJsonObject &zoteroData);
    bool isCitationKnown(const QString &key) const { return m_bib.contains(key); } // in either .bib file
    // Remarks from a reviewed DOCX: read (a file dialog when no path), show the place, apply.
    bool readRemarks(const QString &docx = QString());
    bool showRemark(const QString &id);
    bool applyRemark(const QString &id);
    RemarksPanel *remarksPanel() const { return m_remarksPanel; }
    // At start: the project open last time, if it is still there.
    bool openLastProject();
    // Project folders opened lately, newest first, only those that still exist.
    static QStringList recentProjects();
    FindBar *findBar() const { return m_findBar; }
    // Lists every menu command with its shortcut (Help).
    void showShortcuts();
    Shortcuts *shortcuts() const { return m_shortcuts; }
    void showFirstSteps();
    // Copies the example project into Documents/MIDDEN (once) and opens it. Returns false
    // when it is not installed or could not be copied (with a message to the user).
    bool openExampleProject();
    // Version history (stage 6). Null without an open project.
    History *history() const { return m_history.get(); }
    // Turns the project's version history on or off.
    bool setHistoryOn(bool on);
    // Saves the text and a version when anything changed. Returns false on error.
    bool saveVersion(const QString &message, bool automatic = false);
    void autoVersion() { saveVersion({}, true); }
    bool switchVariant(const QString &name);
    // A file's text as it is now: the editor's when it is open.
    QString currentText(const QString &relativePath) const;
    // The open file relative to the project folder.
    QString currentRelativeFile() const;
    // Replaces part of a file as one undoable edit in the editor when it is open.
    void applyRestore(const QString &relativePath, qsizetype position, qsizetype length, const QString &text);
    void showHistory();
    // Exports the open text ("docx", "odt") into the project's export folder, in the background.
    void exportTo(const QString &format);
    void exportWork(const QString &format); // all chapters in text/, chosen in a dialog
    QStringList chapterFiles() const;
    bool openFile(const QString &path);
    bool save();
    // Before another text or project takes the editor: saves, and when that fails asks
    // whether to give the unsaved text up. False: stay.
    bool leaveText();
    void insertQuote(const QString &fragmentId);
    QString citationLabel(const Citations::Item &item) const;
    QString citationTooltip(const Citations::Item &item) const;
    void setViMode(bool on);
    PreviewPanel *preview() const { return m_preview; }
    Editor *editor() const { return m_editor; }
    SourceView *sourceView() const { return m_sourceView; }
    ProjectData *data() const { return m_data; }
    void openCitation(const QString &key, int page, const QString &quote, qint64 time = -1);
    // Opens the n-th citation (0-based) of the current text in the source panel.
    bool openNthCitation(int n);
    QString textLanguage() const;
    MapPanel *map() const { return m_map; }
    // Shows the map tab and lays the graph out at once (screenshots, tests).
    void showMap(bool settle = false);
    // Arranges the side panels for a stage of the work (the tiles above the panels).
    void goToStage(StagesBar::Stage stage);
    // The stage the side panels show now, or None.
    StagesBar::Stage stageShown() const;
    StagesBar *stagesBar() const { return m_stagesBar; }
    // Follows a [[target]]: opens the note, creating it in text/ if needed.
    bool openNote(const QString &target);
    void rebuildMap();

    // Interviews
    PlayerBar *player() const { return m_player; }
    CodesPanel *codes() const { return m_codesPanel; }
    QString transcriptKey() const { return m_transcriptKey; }
    // Adds a recording as a source; transcribes it in the background when asked.
    bool addInterview(const QString &audio, const QString &key, const QString &label, const QString &language,
                      const QString &speakers, const QString &modelId);
    bool openTranscript(const QString &key);
    // Recordings into the project under the next free keys, without questions, and to transcription.
    // Without a project they go to one for interviews, made in Documents/MIDDEN.
    void addRecordings(const QStringList &files);
    // Waits its turn when another is running. An empty model means the usual one.
    void transcribe(const QString &key, const QString &modelId = QString());
    // The same, helping first with whatever transcription still needs on this computer.
    void transcribeWhenReady(const QStringList &keys, const QString &modelId = QString());
    void stopTranscription(const QString &key);
    bool isTranscribing() const { return m_transcribing; }
    // Ctrl+K: codes the selection in the transcript, a source's text or the source panel.
    void codeSelection();
    // The fragment for the editor's selection in a transcript (created if new).
    QString transcriptFragmentFromSelection();
    void setSpeaker(int index); // of the current transcript line, 0-based
    void insertTimedLine();
    void showFragment(const QString &id);

    // Conclusions
    ClaimsPanel *claims() const { return m_claimsPanel; }

    // Search
    SearchPanel *searchPanel() const { return m_searchPanel; }
    SearchIndex *searchIndex() const { return m_search.get(); }
    LocalModels *localModels() const { return m_models; }
    void showSearch(bool ask = false);
    void updateSearchIndex();
    bool isIndexing() const { return m_indexing; }
    // The first screen again, as a reminder of how the steps go together.
    void showWelcome();
    // Looks through all chapters for quotations without a source, wrong pages and dead links,
    // in the background; the list stays open beside the window while they are put right.
    void checkWork();
    CheckWindow *checkWindow() const { return m_checkWindow; }
    // What can be written after "@" (false) or "[[" (true).
    QList<Completion> completions(bool links) const;
    // Files dropped on the window: sources and recordings to import, or a project to open.
    void openDropped(const QStringList &files);
    SpellChecker *spelling() const { return m_spell; }
    // Finds where the words in this range of the text come from and cites the place after
    // them; a citation of the same source that is there already gets its page.
    bool citeQuotation(int start, int end);
    // The menu of the source panel: for the selected words, or the page in view.
    QMenu *buildSourceMenu();
    void showClaim(const QString &id);
    // Ctrl+L: the selection becomes evidence for a conclusion (chosen or new).
    void evidenceForSelection();
    void addToClaim(const QString &fragmentId);
    // Ctrl+Shift+L: a conclusion or a fragment into the text, found by typing.
    void quickInsert();
    void insertClaimReference(const QString &id);
    // The fragment for the selection in a transcript or a source's text, created if new.
    QString fragmentFromSelection(QWidget **anchor = nullptr, QRect *at = nullptr);

protected:
    void dragEnterEvent(QDragEnterEvent *event) override;
    void dragLeaveEvent(QDragLeaveEvent *event) override;
    void dropEvent(QDropEvent *event) override;
    void closeEvent(QCloseEvent *event) override;
    bool eventFilter(QObject *watched, QEvent *event) override;

private:
    Exporter::Options exportOptions() const;
    void startExport(const QString &file, const QString &text, const QString &format);
    void buildUi();
    void buildMenus();
    void buildThemeMenu(QMenu *menu);
    void buildProjectMenu(QMenu *menu);
    void importPdf();
    void importSourceFile(const QString &file);
    void addRecording(const QString &audio);
    void addInterviewDialog();
    void transcribeDialog(const QString &key);
    void interviewDetails(const QString &key);
    bool openInterviewsProject();
    void startNextTranscription();
    void transcriptionFinished(const Whisper::Result &r);
    void updateTranscribeStrip();
    void loadRecordingNames();
    void rememberRecording(const QString &key, const QString &fileName);
    void updateTranscriptState();
    void reanchorFragments();
    QString interviewQuoteCitation(const ProjectData::Fragment &f) const;
    void removeSource(const QString &key);
    void reloadBibliography();
    void updateCitationContext();
    void chooseCitationStyle();
    void citeFromZotero();
    QString bibliographyPath() const;
    QStringList bibliographyPaths() const; // bibliography.bib, then zotero.bib
    QList<Remarks::Chapter> chaptersForRemarks() const;
    void locateRemarks();
    void buildLanguageMenu(QMenu *menu);
    void restoreSettings();
    void showKeysInTexts();
    void newProject();
    void chooseProject();
    void newFile();
    void closeText(); // an empty editor with no file
    void documentChanged();
    void updateStatus(bool countWords = true);
    void updateTitle();
    void fileChangedOnDisk(const QString &path);
    void showAbout();
    void buildEditMenu();
    void addEditorMenu(QMenu *menu, const QPoint &viewportPos);
    void searchFor(const QString &words);
    void setSpelling(bool on);
    void welcomeStep(StagesBar::Stage stage);
    void goToProblem(const WorkCheck::Problem &problem);
    void fixProblem(const WorkCheck::Problem &problem);
    void explainSpelling(); // why nothing is underlined, when there is no dictionary
    void rememberProject(const QString &root);
    void fillRecentMenu();
    void fillWelcomeRecent();
    void rebalanceSplitter();
    bool isPrivateFile() const;
    void updatePreview(const QString &text);
    QWidget *editTarget() const;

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
    ProjectData *m_data = nullptr;
    Bibliography m_bib;
    QTabWidget *m_leftTabs = nullptr;
    QTabWidget *m_rightTabs = nullptr;
    StagesBar *m_stagesBar = nullptr;
    QAction *m_stagesAction = nullptr;
    QAction *m_menuBarAction = nullptr;
    SourcesPanel *m_sources = nullptr;
    SourceView *m_sourceView = nullptr;
    QProgressBar *m_progress = nullptr;
    QMenu *m_languageMenu = nullptr;
    MapPanel *m_map = nullptr;
    QWidget *m_leftCard = nullptr;
    QWidget *m_rightCard = nullptr;
    QTimer m_mapTimer;
    PlayerBar *m_player = nullptr;
    ClaimsPanel *m_claimsPanel = nullptr;
    SearchPanel *m_searchPanel = nullptr;
    RemarksPanel *m_remarksPanel = nullptr;
    std::unique_ptr<SearchIndex> m_search;
    LocalModels *m_models = nullptr;
    QTimer m_indexTimer;
    bool m_indexing = false;
    bool m_indexAgain = false;
    class QFutureWatcherBase *m_indexWatcher = nullptr;
    void waitForIndex();
    QString searchFragment(const QString &key, int start, int end);
    QAction *m_claimNotesAction = nullptr;
    void updateParagraphClaims();
    void refreshClaims();
    CodesPanel *m_codesPanel = nullptr;
    QString m_transcriptKey;
    QList<Transcript::Segment> m_segments;
    QList<Transcript::Word> m_words;
    QTimer m_transcriptTimer;
    QList<QAction *> m_transcriptActions;
    bool m_transcribing = false;
    std::shared_ptr<std::atomic_bool> m_cancelTranscription;
    // Paths are whole: a transcription goes on when another project is opened.
    struct TranscriptionJob {
        QString root, key, audio, textPath, model, language;
        QString before; // the transcript when it began
    };
    QList<TranscriptionJob> m_transcriptionJobs; // the first one is running
    QFutureWatcher<Whisper::Result> *m_transcriptionWatcher = nullptr;
    QElapsedTimer m_transcriptionTime;
    QString m_transcriptionStage;
    // Over a transcript that is still empty, waiting or being made.
    QWidget *m_transcribeStrip = nullptr;
    QLabel *m_transcribeText = nullptr;
    QProgressBar *m_transcribeProgress = nullptr;
    QPushButton *m_transcribeButton = nullptr;
    QWidget *m_dropHint = nullptr;
    bool m_mapStale = true;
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
    WelcomePage *m_welcome = nullptr;
    CheckWindow *m_checkWindow = nullptr;
    int m_checkRun = 0;
    SpellChecker *m_spell = nullptr;
    Shortcuts *m_shortcuts = nullptr;
    QAction *m_spellAction = nullptr;
    QSet<QString> m_spellExplained;
    FindBar *m_findBar = nullptr;
    QLabel *m_privateBanner = nullptr;
    QMenu *m_recentMenu = nullptr;
    QVBoxLayout *m_welcomeRecent = nullptr;
    QWidget *m_welcomeRecentBox = nullptr;

    QTimer m_previewTimer;
    QTimer m_autosaveTimer;

    std::unique_ptr<History> m_history;
    QTimer m_historyTimer;
    QAction *m_historyAction = nullptr;
    QList<QAction *> m_versionActions;
    QMenu *m_variantsMenu = nullptr;
    void buildVersionsMenu();
    void updateVersionActions();
    void fillVariantsMenu();
};
