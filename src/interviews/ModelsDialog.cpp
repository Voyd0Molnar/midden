// SPDX-License-Identifier: MPL-2.0
#include "ModelsDialog.h"

#include "ModelDownload.h"
#include "Whisper.h"

#include <QDialogButtonBox>
#include <QDir>
#include <QFile>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QMessageBox>
#include <QProgressBar>
#include <QPushButton>
#include <QTreeWidget>
#include <QVBoxLayout>

#include <utility>

namespace {
ModelCatalogue speechCatalogue()
{
    ModelCatalogue c;
    c.title = ModelsDialog::tr("Speech models");
    c.intro = ModelsDialog::tr("Transcription runs on this computer with whisper.cpp. A model is downloaded once and "
                               "used for all projects. The models are OpenAI's Whisper weights, MIT licence, "
                               "converted by the whisper.cpp project; they come from huggingface.co.");
    c.dir = Whisper::modelsDir();
    c.recommended = Whisper::recommendedModel();
    for (const Whisper::Model &m : Whisper::catalogue())
        c.models.append({m.id, m.file, m.url(), m.bytes, m.memoryMb, m.note,
                         m.englishOnly ? ModelsDialog::tr("English only") : ModelsDialog::tr("all languages")});
    c.hardwareProblem = [](const ModelCatalogue::Entry &e) { return Whisper::hardwareProblem(Whisper::model(e.id)); };
    c.inUse = [](const ModelCatalogue::Entry &e) { return Whisper::defaultModel() == e.id; };
    c.use = [](const ModelCatalogue::Entry &e) { Whisper::chooseModel(e.id); };
    return c;
}
} // namespace

ModelsDialog::ModelsDialog(QWidget *parent)
    : ModelsDialog(speechCatalogue(), parent)
{
}

ModelsDialog::ModelsDialog(const ModelCatalogue &catalogue, QWidget *parent)
    : QDialog(parent)
    , m_catalogue(catalogue)
    , m_list(new QTreeWidget)
    , m_progress(new QProgressBar)
    , m_status(new QLabel)
    , m_download(new QPushButton(tr("Download")))
    , m_remove(new QPushButton(tr("Delete")))
    , m_cancel(new QPushButton(tr("Stop download")))
    , m_net(new ModelDownload(this))
{
    setWindowTitle(m_catalogue.title);
    auto *intro = new QLabel(m_catalogue.intro);
    intro->setWordWrap(true);
    bool purposes = false;
    for (const ModelCatalogue::Entry &e : m_catalogue.models)
        purposes = purposes || !e.purpose.isEmpty();
    m_list->setColumnCount(5);
    m_list->setHeaderLabels({tr("Model"), tr("Purpose"), tr("Download"), tr("Memory"), QString()});
    m_list->setColumnHidden(1, !purposes);
    m_list->setRootIsDecorated(false);
    m_list->header()->setStretchLastSection(true);
    m_list->setMinimumSize(760, 200);
    resize(860, m_catalogue.models.size() > 8 ? 640 : 460);
    m_status->setWordWrap(true);
    m_progress->setVisible(false);
    m_cancel->setVisible(false);
    auto *where = new QLabel(tr("Folder: %1").arg(QDir::toNativeSeparators(m_catalogue.dir)));
    where->setTextInteractionFlags(Qt::TextSelectableByMouse);
    where->setForegroundRole(QPalette::PlaceholderText);

    auto *buttons = new QHBoxLayout;
    if (m_catalogue.use) {
        m_use = new QPushButton(tr("Use"));
        m_use->setToolTip(tr("Use this model for its purpose"));
        buttons->addWidget(m_use);
        connect(m_use, &QPushButton::clicked, this, [this] {
            const ModelCatalogue::Entry e = entry(selectedId());
            if (!e.id.isEmpty() && installed(e)) {
                m_catalogue.use(e);
                refresh();
                emit modelsChanged();
            }
        });
    }
    buttons->addWidget(m_download);
    buttons->addWidget(m_remove);
    buttons->addWidget(m_cancel);
    buttons->addStretch();
    auto *close = new QDialogButtonBox(QDialogButtonBox::Close);
    buttons->addWidget(close);

    auto *l = new QVBoxLayout(this);
    l->addWidget(intro);
    l->addWidget(m_list, 1);
    l->addWidget(where);
    l->addWidget(m_progress);
    l->addWidget(m_status);
    l->addLayout(buttons);

    connect(close, &QDialogButtonBox::rejected, this, &QDialog::reject);
    connect(m_download, &QPushButton::clicked, this, [this] { download(selectedId()); });
    connect(m_cancel, &QPushButton::clicked, this, &ModelsDialog::cancelDownload);
    connect(m_net, &ModelDownload::progress, this, [this](qint64 got, qint64 total) {
        m_progress->setRange(0, 1000);
        m_progress->setValue(int(got * 1000 / qMax<qint64>(1, total)));
        m_status->setText(tr("Downloading %1: %2 of %3")
                              .arg(m_downloading, modelSize(got), modelSize(total)));
    });
    connect(m_net, &ModelDownload::finished, this, [this](bool ok, const QString &problem) {
        const QString id = std::exchange(m_downloading, QString());
        m_progress->setVisible(false);
        refresh();
        m_status->setText(ok ? tr("%1 is ready.").arg(id) : problem);
        emit modelsChanged();
        emit downloadFinished(id, ok);
    });
    connect(m_remove, &QPushButton::clicked, this, [this] {
        const ModelCatalogue::Entry m = entry(selectedId());
        if (m.id.isEmpty())
            return;
        if (QMessageBox::question(this, tr("Delete model"), tr("Delete the %1 model from this computer?").arg(m.id))
            != QMessageBox::Yes)
            return;
        QFile::remove(pathOf(m));
        refresh();
        emit modelsChanged();
    });
    connect(m_list, &QTreeWidget::currentItemChanged, this, &ModelsDialog::refresh);
    refresh();
    for (int i = 0; i < m_list->topLevelItemCount(); ++i)
        if (m_list->topLevelItem(i)->data(0, Qt::UserRole).toString() == m_catalogue.recommended)
            m_list->setCurrentItem(m_list->topLevelItem(i));
}

ModelsDialog::~ModelsDialog() = default; // a download under way stops with the window

void ModelsDialog::setUrlOverride(const QString &id, const QUrl &url)
{
    m_overrides.insert(id, url);
}

ModelCatalogue::Entry ModelsDialog::entry(const QString &id) const
{
    for (const ModelCatalogue::Entry &e : m_catalogue.models)
        if (e.id == id)
            return e;
    return {};
}

QString ModelsDialog::pathOf(const ModelCatalogue::Entry &e) const
{
    return m_catalogue.dir + u'/' + e.file;
}

bool ModelsDialog::installed(const ModelCatalogue::Entry &e) const
{
    return !e.id.isEmpty() && QFileInfo(pathOf(e)).size() > 0;
}

QString ModelsDialog::selectedId() const
{
    return m_list->currentItem() ? m_list->currentItem()->data(0, Qt::UserRole).toString() : QString();
}

void ModelsDialog::refresh()
{
    const QString keep = selectedId();
    m_list->blockSignals(true);
    m_list->clear();
    for (const ModelCatalogue::Entry &m : m_catalogue.models) {
        auto *item = new QTreeWidgetItem(m_list);
        item->setText(0, m.id);
        item->setData(0, Qt::UserRole, m.id);
        item->setText(1, m.purpose);
        item->setText(2, modelSize(m.bytes));
        item->setText(3, tr("about %1").arg(modelSize(qint64(m.memoryMb) * 1000 * 1000)));
        QString state = installed(m) ? tr("installed") : m.note;
        if (installed(m) && m_catalogue.inUse && m_catalogue.inUse(m))
            state = tr("in use");
        if (m.id == m_downloading)
            state = tr("downloading…");
        item->setText(4, state);
        item->setToolTip(4, m.note);
        if (m.id == keep)
            m_list->setCurrentItem(item);
    }
    for (int c = 0; c < 4; ++c)
        m_list->resizeColumnToContents(c);
    m_list->blockSignals(false);
    const QString id = selectedId();
    const bool busy = isDownloading();
    const ModelCatalogue::Entry e = entry(id);
    m_download->setEnabled(!busy && !id.isEmpty() && !installed(e));
    m_remove->setEnabled(!busy && installed(e));
    if (m_use)
        m_use->setEnabled(installed(e) && !(m_catalogue.inUse && m_catalogue.inUse(e)));
    m_cancel->setVisible(busy);
    if (!busy) {
        const QString problem = id.isEmpty() || !m_catalogue.hardwareProblem ? QString() : m_catalogue.hardwareProblem(e);
        m_status->setText(problem);
    }
}

bool ModelsDialog::isDownloading() const { return m_net->isRunning(); }

void ModelsDialog::download(const QString &id)
{
    const ModelCatalogue::Entry m = entry(id);
    if (m.id.isEmpty() || isDownloading())
        return;
    QString error;
    // A model from its own address must be whole.
    if (!m_net->start(m_overrides.value(id, QUrl(m.url)), pathOf(m), m_overrides.contains(id) ? 0 : m.bytes, &error)) {
        m_status->setText(error);
        return;
    }
    m_downloading = id;
    m_progress->setVisible(true);
    m_progress->setRange(0, 0);
    refresh();
}

void ModelsDialog::cancelDownload() { m_net->cancel(); }
