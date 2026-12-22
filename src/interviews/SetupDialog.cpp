// SPDX-License-Identifier: MPL-2.0
#include "SetupDialog.h"

#include "ModelDownload.h"

#include <QApplication>
#include <QClipboard>
#include <QComboBox>
#include <QDesktopServices>
#include <QFileDialog>
#include <QFileInfo>
#include <QFontDatabase>
#include <QGridLayout>
#include <QLabel>
#include <QLineEdit>
#include <QProgressBar>
#include <QPushButton>
#include <QStandardPaths>
#include <QVBoxLayout>
#include <QtConcurrentRun>

#include <utility>

namespace {
QLabel *mark()
{
    auto *l = new QLabel;
    QFont f = l->font();
    f.setPointSizeF(f.pointSizeF() * 1.6);
    f.setBold(true);
    l->setFont(f);
    l->setAlignment(Qt::AlignHCenter | Qt::AlignTop);
    l->setMinimumWidth(36);
    return l;
}
QLabel *words()
{
    auto *l = new QLabel;
    l->setWordWrap(true);
    l->setTextFormat(Qt::PlainText);
    return l;
}
} // namespace

SetupDialog::SetupDialog(QWidget *parent)
    : QDialog(parent)
    , m_programMark(mark())
    , m_program(words())
    , m_command(new QLineEdit(Whisper::installCommand()))
    , m_programTools(new QWidget)
    , m_modelMark(mark())
    , m_modelText(words())
    , m_model(new QComboBox)
    , m_download(new QPushButton)
    , m_progress(new QProgressBar)
    , m_note(words())
    , m_net(new ModelDownload(this))
    , m_archive(Whisper::programArchive())
{
    setWindowTitle(tr("Before the first transcription"));
    auto *intro = words();
    intro->setText(tr("Two things are needed, once for all projects. Then every recording you drop on the window is "
                      "transcribed by itself. It happens on this computer; recordings are not sent anywhere."));

    m_command->setReadOnly(true);
    m_command->setFont(QFontDatabase::systemFont(QFontDatabase::FixedFont));
    auto *tools = new QHBoxLayout(m_programTools);
    tools->setContentsMargins(0, 0, 0, 0);
    tools->setSpacing(8);
    if (m_command->text().isEmpty()) {
        m_command->hide();
        m_page = new QPushButton(tr("Open the download page"));
        m_page->setToolTip(Whisper::downloadPage().toString());
        connect(m_page, &QPushButton::clicked, this, [] { QDesktopServices::openUrl(Whisper::downloadPage()); });
        tools->addWidget(m_page);
    } else {
        auto *copy = new QPushButton(tr("Copy"));
        connect(copy, &QPushButton::clicked, this, [this, copy] {
            QApplication::clipboard()->setText(m_command->text());
            copy->setText(tr("Copied"));
        });
        tools->addWidget(m_command, 1);
        tools->addWidget(copy);
    }
    auto *choose = new QPushButton(tr("I have it: show where…"));
    connect(choose, &QPushButton::clicked, this, &SetupDialog::chooseProgram);
    tools->addWidget(choose);
    tools->addStretch(m_command->text().isEmpty() ? 1 : 0);

    const QString best = Whisper::recommendedModel();
    for (const Whisper::Model &m : Whisper::catalogue()) {
        const QString size = modelSize(m.bytes);
        m_model->addItem(m.id == best ? tr("%1 (%2, recommended)").arg(m.id, size) : tr("%1 (%2)").arg(m.id, size), m.id);
    }
    m_model->setCurrentIndex(m_model->findData(best));
    connect(m_model, &QComboBox::currentIndexChanged, this, &SetupDialog::describeModel);
    connect(m_download, &QPushButton::clicked, this, &SetupDialog::toggleDownload);
    m_download->setDefault(true);
    m_progress->setVisible(false);
    auto *modelRow = new QHBoxLayout;
    modelRow->setSpacing(8);
    modelRow->addWidget(m_model, 1);
    modelRow->addWidget(m_download);
    modelRow->addStretch(); // keeps the button small when the models are hidden

    auto *later = new QPushButton(tr("Not now"));
    later->setToolTip(tr("The recording stays in the project; its transcript can be typed by hand or made later"));
    later->setAutoDefault(false);
    connect(later, &QPushButton::clicked, this, &QDialog::reject);
    auto *bottom = new QHBoxLayout;
    bottom->addStretch();
    bottom->addWidget(later);

    auto *grid = new QGridLayout;
    grid->setColumnStretch(1, 1);
    grid->setHorizontalSpacing(12);
    grid->addWidget(m_programMark, 0, 0, 2, 1);
    grid->addWidget(m_program, 0, 1);
    grid->addWidget(m_programTools, 1, 1);
    grid->setRowMinimumHeight(2, 14);
    grid->addWidget(m_modelMark, 3, 0, 4, 1);
    grid->addWidget(m_modelText, 3, 1);
    grid->addLayout(modelRow, 4, 1);
    grid->addWidget(m_progress, 5, 1);
    grid->addWidget(m_note, 6, 1);
    auto *l = new QVBoxLayout(this);
    l->setContentsMargins(20, 18, 20, 16);
    l->setSpacing(16);
    l->addWidget(intro);
    l->addLayout(grid);
    l->addStretch();
    l->addLayout(bottom);
    setMinimumWidth(600);

    connect(m_net, &ModelDownload::progress, this, [this](qint64 got, qint64 total) {
        m_progress->setRange(0, 1000);
        m_progress->setValue(int(got * 1000 / qMax<qint64>(1, total)));
        m_note->setText(tr("%1 of %2").arg(modelSize(got), modelSize(total)));
    });
    connect(m_net, &ModelDownload::finished, this, &SetupDialog::fetched);
    connect(&m_install, &QFutureWatcher<QString>::finished, this, [this] {
        QFile::remove(m_zip);
        m_unpacking = false;
        QString error = m_install.result();
        if (error.isEmpty() && Whisper::installedModels().isEmpty())
            fetchNext(&error);
        if (error.isEmpty() && m_net->isRunning())
            refresh();
        else
            stopped(error);
    });
    // The program is installed outside MIDDEN: look for it while the window is open.
    connect(&m_look, &QTimer::timeout, this, &SetupDialog::refresh);
    m_look.start(1500);
    describeModel();
    refresh();
}

SetupDialog::~SetupDialog()
{
    m_install.disconnect(this);
    if (m_install.isRunning()) {
        m_install.waitForFinished(); // seconds; it writes files that must not be left half done
        QFile::remove(m_zip);
    }
}

void SetupDialog::setArchiveOverride(const Whisper::Archive &a)
{
    m_archive = a;
    refresh();
}

bool SetupDialog::isNeeded()
{
    return Whisper::executable().isEmpty() || Whisper::installedModels().isEmpty();
}

void SetupDialog::refresh()
{
    const bool program = !Whisper::executable().isEmpty();
    const bool model = !Whisper::installedModels().isEmpty();
    m_programMark->setText(program ? QStringLiteral("✓") : QStringLiteral("1"));
    m_modelMark->setText(model ? QStringLiteral("✓") : QStringLiteral("2"));
    m_programTools->setVisible(!program);
    if (m_page)
        m_page->setVisible(!canFetchProgram());
    if (program)
        m_program->setText(tr("The whisper.cpp program is there."));
    else if (canFetchProgram())
        m_program->setText(tr("The whisper.cpp program, which turns speech into text. MIDDEN downloads it from its "
                              "makers on GitHub (%1).").arg(modelSize(m_archive.bytes)));
    else if (!m_command->text().isEmpty())
        m_program->setText(tr("The whisper.cpp program. Paste this command into a terminal; MIDDEN notices by itself when it is done."));
    else
        m_program->setText(tr("The whisper.cpp program. Download the archive for your system, unpack it and show MIDDEN "
                              "the whisper-cli file inside."));
    m_modelText->setText(model ? tr("A speech model is there.")
                               : tr("A speech model: what the program knows about speech. The recommended one is chosen "
                                    "for this computer."));
    const bool busy = m_net->isRunning() || m_unpacking;
    m_programTools->setEnabled(!busy);
    m_model->setVisible(!model);
    m_model->setEnabled(!busy);
    const bool both = !model && !program && canFetchProgram();
    m_download->setVisible(!model || (!program && canFetchProgram()));
    m_download->setEnabled(!m_unpacking);
    m_download->setText(busy ? tr("Stop download") : both ? tr("Download both") : tr("Download"));
    m_note->setVisible(m_download->isVisibleTo(this));
    fit();
    if (program && model && !busy)
        accept();
}

void SetupDialog::describeModel()
{
    const Whisper::Model m = Whisper::model(m_model->currentData().toString());
    const QString problem = Whisper::hardwareProblem(m);
    m_note->setText(problem.isEmpty() ? m.note : problem);
}

void SetupDialog::toggleDownload()
{
    if (m_net->isRunning()) {
        m_net->cancel();
        return;
    }
    QString error;
    if (!fetchNext(&error))
        stopped(error);
}

bool SetupDialog::fetchNext(QString *error)
{
    if (canFetchProgram() && Whisper::executable().isEmpty()) {
        m_downloading.clear();
        m_zip = Whisper::programDir() + QStringLiteral(".zip");
        if (!m_net->start(m_archive.url, m_zip, m_archive.bytes, error))
            return false;
    } else {
        const Whisper::Model m = Whisper::model(m_model->currentData().toString());
        if (!m_net->start(m_url.isEmpty() ? QUrl(m.url()) : m_url, Whisper::modelPath(m), m_url.isEmpty() ? m.bytes : 0, error))
            return false;
        m_downloading = m.id;
    }
    m_progress->setRange(0, 0);
    m_progress->setVisible(true);
    refresh();
    return true;
}

void SetupDialog::fetched(bool ok, const QString &problem)
{
    const QString id = std::exchange(m_downloading, QString());
    if (!ok) {
        stopped(problem);
        return;
    }
    if (!id.isEmpty()) {
        Whisper::chooseModel(id);
        stopped({});
        return;
    }
    m_progress->setRange(0, 0);
    m_note->setText(tr("Setting up the program…"));
    m_unpacking = true;
    m_install.setFuture(QtConcurrent::run([zip = m_zip, sum = m_archive.sha256] {
        QString error;
        Whisper::installProgram(zip, sum, &error);
        return error;
    }));
    refresh();
}

void SetupDialog::stopped(const QString &problem)
{
    m_progress->setVisible(false);
    describeModel();
    refresh();
    if (!problem.isEmpty())
        m_note->setText(problem);
    fit();
}

void SetupDialog::fit()
{
    // Wrapped text must not be cut off: the window grows to hold it.
    layout()->activate();
    const int needed = layout()->totalHeightForWidth(width());
    if (height() < needed)
        resize(width(), needed);
}

void SetupDialog::showEvent(QShowEvent *e)
{
    QDialog::showEvent(e);
    fit();
}

void SetupDialog::chooseProgram()
{
#ifdef Q_OS_WIN
    const QString filter = QStringLiteral("whisper-cli (whisper-cli.exe)");
#else
    const QString filter = QStringLiteral("whisper-cli (whisper-cli*)");
#endif
    const QString file = QFileDialog::getOpenFileName(this, tr("Where is whisper-cli?"),
                                                      QStandardPaths::writableLocation(QStandardPaths::DownloadLocation), filter);
    if (file.isEmpty())
        return;
    if (!QFileInfo(file).isExecutable()) {
        m_program->setText(tr("%1 is not a program that can be run.").arg(QFileInfo(file).fileName()));
        return;
    }
    Whisper::setExecutable(file);
    refresh();
}
