// SPDX-License-Identifier: MPL-2.0
// Small helps around the writing: what "@" and "[[" offer, the check of the whole work,
// and files dropped on the window.
#include "MainWindow.h"

#include "check/CheckWindow.h"
#include "claims/Claims.h"
#include "editor/Editor.h"
#include "interviews/Whisper.h"
#include "map/LinkGraph.h"
#include "sources/DocumentConvert.h"

#include <QDir>
#include <QDirIterator>
#include <QDragEnterEvent>
#include <QDropEvent>
#include <QFileInfo>
#include <QFutureWatcher>
#include <QMimeData>
#include <QPainter>
#include <QStackedWidget>
#include <QStatusBar>
#include <QTimer>
#include <QtConcurrent>

// --- completion ------------------------------------------------------------------

QList<Completion> MainWindow::completions(bool links) const
{
    QList<Completion> out;
    if (!m_project.isOpen())
        return out;
    if (!links) {
        // Sources in the project first: those have pages to open.
        QStringList keys;
        for (const ProjectData::Source &s : m_data->sources()) {
            keys << s.key;
            if (!m_bib.contains(s.key))
                out << Completion{s.key, s.label};
        }
        for (const QString &k : m_bib.keys())
            if (!keys.contains(k))
                keys << k;
        for (const QString &k : std::as_const(keys)) {
            if (!m_bib.contains(k))
                continue;
            const Bibliography::Entry e = m_bib.entry(k);
            const QString who = e.shortLabel(tr("and"), tr("et al.")), title = e.field(QStringLiteral("title"));
            out << Completion{k, who.isEmpty() || title.isEmpty() ? who + title : who + QStringLiteral(" · ") + title};
        }
        return out;
    }
    const QDir text(m_project.textDir());
    const QHash<QString, QString> titles = LinkGraph::noteTitles(m_project.textDir());
    QStringList notes;
    QDirIterator it(text.path(), {QStringLiteral("*.md"), QStringLiteral("*.txt")}, QDir::Files, QDirIterator::Subdirectories);
    while (it.hasNext())
        notes << it.next();
    notes.sort();
    for (const QString &path : std::as_const(notes)) {
        if (QFileInfo(path) == QFileInfo(m_file))
            continue;
        // The bare name when it leads there, else the path that does.
        QString name = QFileInfo(path).completeBaseName();
        if (QFileInfo(LinkGraph::resolve(text.path(), name)) != QFileInfo(path)) {
            name = text.relativeFilePath(path);
            name.chop(QFileInfo(path).suffix().size() + 1);
        }
        out << Completion{name, titles.value(name.toLower(), name)};
    }
    for (const ProjectData::Claim &c : m_data->claims())
        out << Completion{Claims::target(c.id), QStringLiteral("◆ ") + c.text};
    return out;
}

// --- the check of the whole work ----------------------------------------------------

void MainWindow::checkWork()
{
    if (!m_project.isOpen() || !save())
        return;
    if (!m_checkWindow) {
        m_checkWindow = new CheckWindow(this);
        connect(m_checkWindow, &CheckWindow::againRequested, this, &MainWindow::checkWork);
        connect(m_checkWindow, &CheckWindow::openRequested, this, &MainWindow::goToProblem);
        connect(m_checkWindow, &CheckWindow::fixRequested, this, &MainWindow::fixProblem);
    }
    WorkCheck::Input input;
    const QStringList skipped = m_data->setting(QStringLiteral("export/skip")).split(u'\n', Qt::SkipEmptyParts);
    for (const QString &path : chapterFiles()) {
        QFile f(path);
        // The chapters that are exported; one left out of the work is not checked.
        if (skipped.contains(QFileInfo(path).fileName()) || !f.open(QIODevice::ReadOnly))
            continue;
        input.texts << WorkCheck::Text{path, QString::fromUtf8(f.readAll()).replace(QLatin1String("\r\n"), QLatin1String("\n"))};
    }
    input.sources = m_data->sources();
    const QStringList keys = m_bib.keys();
    input.keys = QSet<QString>(keys.begin(), keys.end());
    for (const ProjectData::Claim &c : m_data->claims())
        input.claims.insert(c.id);
    input.root = m_project.root();
    input.textDir = m_project.textDir();
    input.language = textLanguage();

    m_checkWindow->setRunning();
    m_checkWindow->show();
    m_checkWindow->raise();
    const int run = ++m_checkRun, texts = int(input.texts.size());
    auto *watcher = new QFutureWatcher<QList<WorkCheck::Problem>>(this);
    connect(watcher, &QFutureWatcherBase::finished, this, [this, watcher, run, texts] {
        watcher->deleteLater();
        if (run == m_checkRun)
            m_checkWindow->setProblems(watcher->result(), texts);
    });
    watcher->setFuture(QtConcurrent::run([input] { return WorkCheck::run(input); }));
}

void MainWindow::goToProblem(const WorkCheck::Problem &problem)
{
    if (!openFile(problem.file))
        return;
    const int at = WorkCheck::locate(problem, m_editor->toPlainText());
    if (at < 0) {
        statusBar()->showMessage(tr("This place has changed since the check"), 5000);
        return;
    }
    QTextCursor c(m_editor->document());
    c.setPosition(at);
    c.setPosition(at + int(problem.passage.size()), QTextCursor::KeepAnchor);
    m_editor->setTextCursor(c);
    m_editor->centerCursor();
}

void MainWindow::fixProblem(const WorkCheck::Problem &problem)
{
    if (!openFile(problem.file))
        return;
    const QString text = m_editor->toPlainText();
    const int at = WorkCheck::locate(problem, text);
    if (at < 0) {
        statusBar()->showMessage(tr("This place has changed since the check"), 5000);
        return;
    }
    // Only the quotation, without the citation behind it.
    int end = at + int(problem.passage.size());
    if (problem.kind != WorkCheck::NoCitation) {
        const qsizetype open = text.lastIndexOf(u'[', end - 1);
        if (open > at)
            end = int(open);
    }
    if (citeQuotation(at, end))
        checkWork();
}

// --- files dropped on the window ------------------------------------------------------

namespace {

QStringList localFiles(const QMimeData *data)
{
    QStringList out;
    for (const QUrl &u : data->urls())
        if (u.isLocalFile())
            out << u.toLocalFile();
    return out;
}

bool isProject(const QString &path)
{
    return QFileInfo(path).isDir() && QFileInfo::exists(path + QStringLiteral("/project.sql"));
}

// Over the whole window while a file is held above it: what letting go will do.
class DropHint : public QWidget
{
public:
    explicit DropHint(QWidget *parent) : QWidget(parent) { setAttribute(Qt::WA_TransparentForMouseEvents); }
    void showOver(QWidget *area, const QString &title, const QString &note)
    {
        m_title = title;
        m_note = note;
        setGeometry(QRect(area->mapTo(parentWidget(), QPoint(0, 0)), area->size()));
        raise();
        show();
        update();
    }

protected:
    void paintEvent(QPaintEvent *) override
    {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        QColor veil = palette().color(QPalette::Window);
        veil.setAlphaF(0.92f);
        p.fillRect(rect(), veil);
        QPen pen(palette().color(QPalette::Highlight), 3, Qt::DashLine, Qt::RoundCap);
        p.setPen(pen);
        p.drawRoundedRect(QRectF(rect()).adjusted(24, 24, -24, -24), 18, 18);
        p.setPen(palette().color(QPalette::WindowText));
        QFont f = font();
        f.setPointSizeF(f.pointSizeF() * 2);
        p.setFont(f);
        const QRect text = rect().adjusted(60, 60, -60, -60);
        const QRect at = p.boundingRect(text, Qt::AlignCenter | Qt::TextWordWrap, m_title);
        p.drawText(text, Qt::AlignCenter | Qt::TextWordWrap, m_title);
        p.setFont(font());
        p.drawText(QRect(text.left(), at.bottom() + 12, text.width(), 60), Qt::AlignHCenter | Qt::AlignTop, m_note);
    }

private:
    QString m_title;
    QString m_note;
};

} // namespace

void MainWindow::dragEnterEvent(QDragEnterEvent *event)
{
    for (const QString &f : localFiles(event->mimeData())) {
        const bool recording = Whisper::isRecording(f), project = isProject(f);
        if (project || recording || QFileInfo(f).suffix().toLower() == QLatin1String("pdf") || DocumentConvert::canConvert(f)) {
            event->setDropAction(Qt::CopyAction);
            event->accept();
            if (!m_dropHint)
                m_dropHint = new DropHint(this);
            static_cast<DropHint *>(m_dropHint)
                ->showOver(centralWidget(),
                           project     ? tr("Drop to open the project")
                           : recording ? tr("Drop to transcribe the recording")
                                       : tr("Drop to add the source"),
                           recording && !project ? tr("It stays on this computer") : QString());
            return;
        }
    }
    event->ignore();
}

void MainWindow::dragLeaveEvent(QDragLeaveEvent *event)
{
    if (m_dropHint)
        m_dropHint->hide();
    QMainWindow::dragLeaveEvent(event);
}

void MainWindow::dropEvent(QDropEvent *event)
{
    if (m_dropHint)
        m_dropHint->hide();
    const QStringList files = localFiles(event->mimeData());
    event->setDropAction(Qt::CopyAction); // never a move: the file stays where it was
    event->accept();
    // After the drop is over: the program the file comes from waits for its end, and the
    // import asks questions.
    QTimer::singleShot(0, this, [this, files] { openDropped(files); });
}

void MainWindow::openDropped(const QStringList &files)
{
    for (const QString &f : files)
        if (isProject(f)) {
            openProject(f);
            return;
        }
    QStringList recordings, others;
    for (const QString &f : files) {
        if (Whisper::isRecording(f))
            recordings << f;
        else if (QFileInfo(f).suffix().toLower() == QLatin1String("pdf") || DocumentConvert::canConvert(f))
            others << f;
    }
    if (!recordings.isEmpty())
        addRecordings(recordings);
    if (others.isEmpty())
        return;
    if (!m_project.isOpen()) {
        statusBar()->showMessage(tr("Open or create a project first, then drop the source on it"), 8000);
        return;
    }
    m_stack->setCurrentIndex(1);
    for (const QString &f : std::as_const(others))
        importSourceFile(f);
}
