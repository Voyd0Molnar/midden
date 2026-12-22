// SPDX-License-Identifier: MPL-2.0
// Recordings: into the project, and to their transcripts one after another.
#include "MainWindow.h"

#include "editor/Editor.h"
#include "interviews/InterviewDialog.h"
#include "interviews/PlayerBar.h"
#include "interviews/SetupDialog.h"
#include "sources/SourceView.h"
#include "sources/SourcesPanel.h"

#include <QDir>
#include <QFileDialog>
#include <QFileInfo>
#include <QFutureWatcher>
#include <QInputDialog>
#include <QLabel>
#include <QMessageBox>
#include <QProgressBar>
#include <QPushButton>
#include <QRegularExpression>
#include <QSaveFile>
#include <QStackedWidget>
#include <QStandardPaths>
#include <QStatusBar>
#include <QTabWidget>
#include <QtConcurrent>

namespace {

QString readText(const QString &path)
{
    QFile f(path);
    return f.open(QIODevice::ReadOnly) ? QString::fromUtf8(f.readAll()) : QString();
}

bool writeText(const QString &path, const QString &text)
{
    QSaveFile f(path);
    return f.open(QIODevice::WriteOnly) && f.write(text.toUtf8()) >= 0 && f.commit();
}

// Whose recording is which. File names often hold real names, so this stays in private/.
QString namesPath(const QString &root) { return root + QStringLiteral("/private/recordings.txt"); }

QHash<QString, QString> recordingNames(const QString &root)
{
    QHash<QString, QString> out;
    for (const QString &line : readText(namesPath(root)).split(u'\n', Qt::SkipEmptyParts))
        out.insert(line.section(u'\t', 0, 0), line.section(u'\t', 1));
    return out;
}

} // namespace

void MainWindow::addInterviewDialog()
{
    if (!m_project.isOpen())
        return;
    const QStringList files = QFileDialog::getOpenFileNames(
        this, tr("Add interview recordings"), QString(),
        tr("Recordings (%1)").arg(Whisper::recordingPatterns()) + QStringLiteral(";;") + tr("All files (*)"));
    if (files.size() == 1)
        addRecording(files.first());
    else if (!files.isEmpty())
        addRecordings(files);
}

void MainWindow::addRecording(const QString &audio)
{
    if (!m_project.isOpen())
        return;
    QStringList taken;
    for (const ProjectData::Source &s : m_data->sources())
        taken << s.key;
    InterviewDialog d(audio, taken, this);
    if (d.exec() != QDialog::Accepted)
        return;
    if (addInterview(audio, d.key(), d.label(), d.language(), d.speakers(), QString()) && d.transcribe())
        transcribeWhenReady({d.key()}, d.modelId());
}

bool MainWindow::openInterviewsProject()
{
    const QString base = QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation) + QStringLiteral("/MIDDEN/")
                         + tr("Interviews", "folder name");
    QString root = base;
    // Someone else's folder of that name is left alone.
    for (int n = 2; QFileInfo::exists(root) && !Project::looksLikeProject(root); ++n)
        root = base + u' ' + QString::number(n);
    QString error;
    if (!Project::looksLikeProject(root) && !Project::create(root, &error)) {
        QMessageBox::warning(this, tr("New project"), error);
        return false;
    }
    return openProject(root);
}

void MainWindow::addRecordings(const QStringList &files)
{
    if (!m_project.isOpen() && !openInterviewsProject())
        return;
    m_stack->setCurrentIndex(1);
    const QString speakers = InterviewDialog::defaultSpeakers().replace(QStringLiteral("; "), QStringLiteral(";"));
    QStringList added;
    for (const QString &file : files) {
        // A free key, whose files are not left from a source removed before.
        QStringList taken;
        for (const ProjectData::Source &s : m_data->sources())
            taken << s.key;
        QString key = InterviewDialog::suggestKey(taken);
        const QDir sources(m_project.root() + QStringLiteral("/sources"));
        while (taken.size() < 990 && !sources.entryList({key + QStringLiteral(".*")}, QDir::Files).isEmpty()) {
            taken << key;
            key = InterviewDialog::suggestKey(taken);
        }
        if (addInterview(file, key, QString(), QString(), speakers, QString()))
            added << key;
    }
    if (added.isEmpty())
        return;
    if (added.size() > 1)
        openTranscript(added.first());
    transcribeWhenReady(added);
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
    rememberRecording(key, QFileInfo(audio).fileName());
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

void MainWindow::loadRecordingNames() { m_sources->setRecordingNames(recordingNames(m_project.root())); }

void MainWindow::rememberRecording(const QString &key, const QString &fileName)
{
    QHash<QString, QString> names = recordingNames(m_project.root());
    if (fileName.isEmpty() ? !names.remove(key) : names.value(key) == fileName)
        return;
    if (!fileName.isEmpty())
        names.insert(key, fileName);
    QStringList lines;
    for (auto it = names.cbegin(); it != names.cend(); ++it)
        lines << it.key() + u'\t' + it.value();
    lines.sort();
    QDir().mkpath(m_project.root() + QStringLiteral("/private"));
    Project::ensureIgnored(m_project.root(), {QStringLiteral("private/")});
    writeText(namesPath(m_project.root()), lines.isEmpty() ? QString() : lines.join(u'\n') + u'\n');
    m_sources->setRecordingNames(names);
}

void MainWindow::interviewDetails(const QString &key)
{
    ProjectData::Source s = m_data->source(key);
    if (!s.isInterview())
        return;
    InterviewDialog d(s, recordingNames(m_project.root()).value(key, QFileInfo(s.file).fileName()), this);
    if (d.exec() != QDialog::Accepted)
        return;
    s = m_data->source(key); // its length may have come meanwhile
    s.label = d.label();
    s.language = d.language();
    s.speakers = d.speakers();
    QString error;
    if (!m_data->saveSource(s, &error)) {
        QMessageBox::warning(this, tr("Interview details"), error);
        return;
    }
    if (m_transcriptKey == key)
        m_editor->setSpeakers(s.speakerLabels());
    if (m_sourceView->currentKey() == key)
        m_sourceView->reload();
}

void MainWindow::transcribeDialog(const QString &key)
{
    const ProjectData::Source s = m_data->source(key);
    if (!s.isInterview())
        return;
    const QString path = m_project.root() + u'/' + s.textFile;
    const bool open = QFileInfo(path).absoluteFilePath() == m_file;
    if (SetupDialog::isNeeded() || Transcript::isBlank(open ? m_editor->toPlainText() : readText(path))) {
        transcribeWhenReady({key});
        return;
    }
    const QStringList models = Whisper::installedModels();
    bool ok = false;
    const int def = qMax(0, int(models.indexOf(Whisper::defaultModel(s.language))));
    const QString id = QInputDialog::getItem(this, tr("Transcribe again"),
                                             tr("Model (the current transcript is replaced; corrections are lost):"), models,
                                             def, false, &ok);
    if (ok)
        transcribe(key, id);
}

void MainWindow::transcribeWhenReady(const QStringList &keys, const QString &modelId)
{
    if (SetupDialog::isNeeded()) {
        SetupDialog d(this);
        if (d.exec() != QDialog::Accepted) {
            updateTranscribeStrip();
            return;
        }
    }
    for (const QString &key : keys)
        transcribe(key, modelId);
}

void MainWindow::transcribe(const QString &key, const QString &modelId)
{
    const ProjectData::Source s = m_data->source(key);
    if (!s.isInterview())
        return;
    for (const TranscriptionJob &j : std::as_const(m_transcriptionJobs))
        if (j.key == key && j.root == m_project.root()) {
            statusBar()->showMessage(tr("%1 is already being transcribed").arg(key), 5000);
            return;
        }
    const QString id = modelId.isEmpty() ? Whisper::defaultModel(s.language) : modelId;
    if (id.isEmpty()) {
        QMessageBox::information(this, tr("Transcribe"),
                                 tr("The speech models on this computer know only English. Interview → Speech models… "
                                    "downloads one for all languages."));
        return;
    }
    // One question for a whole row of recordings.
    const QString problem = Whisper::hardwareProblem(Whisper::model(id));
    if (!problem.isEmpty() && m_transcriptionJobs.isEmpty()
        && QMessageBox::question(this, tr("Transcribe"), problem + u'\n' + u'\n' + tr("Try anyway?")) != QMessageBox::Yes)
        return;
    m_transcriptionJobs.append({m_project.root(), key, m_project.root() + u'/' + s.file,
                                m_project.root() + u'/' + s.textFile, id, s.language, QString()});
    if (!m_transcribing)
        startNextTranscription();
    updateTranscribeStrip();
}

void MainWindow::stopTranscription(const QString &key)
{
    for (int i = 0; i < m_transcriptionJobs.size(); ++i) {
        if (m_transcriptionJobs.at(i).key != key || m_transcriptionJobs.at(i).root != m_project.root())
            continue;
        if (i == 0)
            m_cancelTranscription->store(true); // it leaves the row when it has really stopped
        else
            m_transcriptionJobs.removeAt(i);
        break;
    }
    updateTranscribeStrip();
}

void MainWindow::startNextTranscription()
{
    m_transcribing = !m_transcriptionJobs.isEmpty();
    if (!m_transcribing)
        return;
    TranscriptionJob &job = m_transcriptionJobs.first();
    job.before = QFileInfo(job.textPath).absoluteFilePath() == m_file ? m_editor->toPlainText() : readText(job.textPath);
    m_cancelTranscription = std::make_shared<std::atomic_bool>(false);
    m_transcribeProgress->setRange(0, 100);
    m_transcribeProgress->setValue(0);
    m_transcriptionStage.clear();
    m_transcriptionTime.start();
    m_transcriptionWatcher = new QFutureWatcher<Whisper::Result>(this);
    connect(m_transcriptionWatcher, &QFutureWatcher<Whisper::Result>::finished, this, [this] {
        const Whisper::Result r = m_transcriptionWatcher->result();
        m_transcriptionWatcher->deleteLater();
        m_transcriptionWatcher = nullptr;
        transcriptionFinished(r);
    });
    // The window waits for the end of this work before it goes, so `this` is there all the time.
    m_transcriptionWatcher->setFuture(QtConcurrent::run([this, cancel = m_cancelTranscription, audio = job.audio,
                                                         model = Whisper::modelPath(Whisper::model(job.model)),
                                                         language = job.language] {
        return Whisper::transcribe(audio, model, language, [this](int percent, const QString &stage) {
            QMetaObject::invokeMethod(this, [this, percent, stage] {
                if (!m_transcriptionWatcher)
                    return;
                m_transcribeProgress->setValue(percent);
                m_transcriptionStage = stage;
                updateTranscribeStrip();
            });
        }, cancel.get());
    }));
}

void MainWindow::transcriptionFinished(const Whisper::Result &r)
{
    const TranscriptionJob job = m_transcriptionJobs.takeFirst();
    const bool stopped = m_cancelTranscription->load();
    // The next one starts at once: a message about this one must not hold it up.
    startNextTranscription();
    updateTranscribeStrip();
    if (stopped) {
        statusBar()->showMessage(tr("Transcription of %1 stopped").arg(job.key), 8000);
        return;
    }
    if (!r.ok) {
        statusBar()->showMessage(r.error, 10000);
        QMessageBox::warning(this, tr("Transcribe"), tr("%1 could not be transcribed.").arg(job.key) + u'\n' + u'\n' + r.error);
        return;
    }
    if (Transcript::isBlank(r.recognised.text)) {
        statusBar()->showMessage(tr("No speech was recognised in %1").arg(job.key), 15000);
        return;
    }
    const bool open = QFileInfo(job.textPath).absoluteFilePath() == m_file;
    const QString now = open ? m_editor->toPlainText() : readText(job.textPath);
    QString kept;
    if (now != job.before && !Transcript::isBlank(now)) {
        // Typed while the recording was being transcribed: it is not thrown away.
        const QString base = job.textPath.chopped(4) + QStringLiteral("-typed");
        kept = base + QStringLiteral(".txt");
        for (int n = 2; QFileInfo::exists(kept); ++n)
            kept = base + QString::number(n) + QStringLiteral(".txt");
        if (!writeText(kept, now)) {
            QMessageBox::warning(this, tr("Transcribe"), tr("Cannot write %1").arg(kept));
            return;
        }
    }
    if (!writeText(job.textPath, r.recognised.text)) {
        QMessageBox::warning(this, tr("Transcribe"), tr("Cannot write %1").arg(job.textPath));
        return;
    }
    Transcript::saveWords(Transcript::wordsPath(job.textPath), r.recognised.words);
    const bool here = m_project.isOpen() && m_project.root() == job.root;
    if (here) {
        ProjectData::Source s = m_data->source(job.key);
        if (s.isInterview()) {
            s.duration = qMax(s.duration, r.recognised.duration);
            if (s.language.isEmpty())
                s.language = r.recognised.language;
            m_data->saveSource(s);
        }
    }
    if (open) {
        m_dirty = false;
        m_file.clear();
        openFile(job.textPath);
    }
    if (here && m_sourceView->currentKey() == job.key)
        m_sourceView->reload();
    QString message = tr("%1 transcribed: %n line(s)", nullptr, int(Transcript::parse(r.recognised.text).size())).arg(job.key);
    if (!kept.isEmpty())
        message += QStringLiteral(". ") + tr("What you typed meanwhile is in %1").arg(QFileInfo(kept).fileName());
    statusBar()->showMessage(message, 15000);
}

void MainWindow::updateTranscribeStrip()
{
    int place = -1;
    for (int i = 0; i < m_transcriptionJobs.size() && !m_transcriptKey.isEmpty(); ++i)
        if (m_transcriptionJobs.at(i).key == m_transcriptKey && m_transcriptionJobs.at(i).root == m_project.root())
            place = i;
    // How far it is, for whatever is on the screen: in the strip, or in the status bar.
    QString running;
    if (m_transcribing) {
        const int percent = m_transcribeProgress->value();
        running = m_transcriptionStage.isEmpty() ? tr("Preparing the recording…") : m_transcriptionStage;
        const qint64 spent = m_transcriptionTime.elapsed();
        if (percent >= 5 && spent > 5000) {
            const int minutes = int((spent * (100 - percent) / percent + 59999) / 60000);
            running += u' ' + tr("About %n minute(s) left.", nullptr, minutes);
        }
        if (m_transcriptionJobs.size() > 1)
            running += u' ' + tr("%n more waiting.", nullptr, int(m_transcriptionJobs.size()) - 1);
        if (place != 0)
            statusBar()->showMessage(QStringLiteral("%1: %2% · %3").arg(m_transcriptionJobs.first().key).arg(percent).arg(running));
    }
    const bool blank = place < 0 && !m_transcriptKey.isEmpty() && Transcript::isBlank(m_editor->toPlainText());
    m_transcribeStrip->setVisible(place >= 0 || blank);
    m_transcribeProgress->setVisible(place == 0);
    m_transcribeButton->setEnabled(place != 0 || !m_cancelTranscription->load());
    if (place == 0) {
        m_transcribeText->setText(running);
        m_transcribeButton->setText(tr("Stop"));
    } else if (place > 0) {
        m_transcribeText->setText(tr("Waiting its turn to be transcribed."));
        m_transcribeButton->setText(tr("Do not transcribe"));
    } else if (blank) {
        m_transcribeText->setText(tr("This recording is not transcribed yet. You can also type while you listen."));
        m_transcribeButton->setText(tr("Transcribe now"));
    }
}
