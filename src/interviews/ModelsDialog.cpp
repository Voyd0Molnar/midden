// SPDX-License-Identifier: MPL-2.0
#include "ModelsDialog.h"

#include "Whisper.h"

#include <QDialogButtonBox>
#include <QDir>
#include <QFile>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QLocale>
#include <QMessageBox>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QProgressBar>
#include <QPushButton>
#include <QTreeWidget>
#include <QVBoxLayout>

ModelsDialog::ModelsDialog(QWidget *parent)
    : QDialog(parent)
    , m_list(new QTreeWidget)
    , m_progress(new QProgressBar)
    , m_status(new QLabel)
    , m_download(new QPushButton(tr("Download")))
    , m_remove(new QPushButton(tr("Delete")))
    , m_cancel(new QPushButton(tr("Stop download")))
    , m_net(new QNetworkAccessManager(this))
{
    setWindowTitle(tr("Speech models"));
    auto *intro = new QLabel(tr("Transcription runs on this computer with whisper.cpp. A model is downloaded once and "
                                "used for all projects. The models are OpenAI's Whisper weights, MIT licence, "
                                "converted by the whisper.cpp project; they come from huggingface.co."));
    intro->setWordWrap(true);
    m_list->setColumnCount(4);
    m_list->setHeaderLabels({tr("Model"), tr("Download"), tr("Memory"), QString()});
    m_list->setRootIsDecorated(false);
    m_list->header()->setStretchLastSection(true);
    m_list->setMinimumWidth(640);
    m_status->setWordWrap(true);
    m_progress->setVisible(false);
    m_cancel->setVisible(false);
    auto *where = new QLabel(tr("Folder: %1").arg(QDir::toNativeSeparators(Whisper::modelsDir())));
    where->setTextInteractionFlags(Qt::TextSelectableByMouse);
    where->setForegroundRole(QPalette::PlaceholderText);

    auto *buttons = new QHBoxLayout;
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
    connect(m_remove, &QPushButton::clicked, this, [this] {
        const Whisper::Model m = Whisper::model(selectedId());
        if (m.id.isEmpty())
            return;
        if (QMessageBox::question(this, tr("Delete model"), tr("Delete the %1 model from this computer?").arg(m.id))
            != QMessageBox::Yes)
            return;
        QFile::remove(Whisper::modelPath(m));
        refresh();
        emit modelsChanged();
    });
    connect(m_list, &QTreeWidget::currentItemChanged, this, &ModelsDialog::refresh);
    refresh();
    for (int i = 0; i < m_list->topLevelItemCount(); ++i)
        if (m_list->topLevelItem(i)->data(0, Qt::UserRole).toString() == Whisper::recommendedModel())
            m_list->setCurrentItem(m_list->topLevelItem(i));
}

ModelsDialog::~ModelsDialog()
{
    cancelDownload();
}

void ModelsDialog::setUrlOverride(const QString &id, const QUrl &url)
{
    m_overrides.insert(id, url);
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
    const QLocale loc;
    for (const Whisper::Model &m : Whisper::catalogue()) {
        auto *item = new QTreeWidgetItem(m_list);
        item->setText(0, m.id);
        item->setData(0, Qt::UserRole, m.id);
        item->setText(1, loc.formattedDataSize(m.bytes, 0));
        item->setText(2, tr("about %1").arg(loc.formattedDataSize(qint64(m.memoryMb) * 1024 * 1024, 1)));
        QString state = Whisper::isInstalled(m.id) ? tr("installed") : m.note;
        if (m.id == m_downloading)
            state = tr("downloading…");
        item->setText(3, state);
        item->setToolTip(3, m.note);
        if (m.id == keep)
            m_list->setCurrentItem(item);
    }
    for (int c = 0; c < 3; ++c)
        m_list->resizeColumnToContents(c);
    m_list->blockSignals(false);
    const QString id = selectedId();
    const bool busy = m_reply;
    m_download->setEnabled(!busy && !id.isEmpty() && !Whisper::isInstalled(id));
    m_remove->setEnabled(!busy && Whisper::isInstalled(id));
    m_cancel->setVisible(busy);
    if (!busy) {
        const QString problem = id.isEmpty() ? QString() : Whisper::hardwareProblem(Whisper::model(id));
        m_status->setText(problem);
    }
}

void ModelsDialog::download(const QString &id)
{
    const Whisper::Model m = Whisper::model(id);
    if (m.id.isEmpty() || m_reply)
        return;
    QDir().mkpath(Whisper::modelsDir());
    const QString part = Whisper::modelPath(m) + QStringLiteral(".part");
    m_file = new QFile(part, this);
    if (!m_file->open(QIODevice::WriteOnly)) {
        m_status->setText(tr("Cannot write %1").arg(part));
        delete m_file;
        m_file = nullptr;
        return;
    }
    m_downloading = id;
    QNetworkRequest req(m_overrides.value(id, QUrl(m.url())));
    req.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::NoLessSafeRedirectPolicy);
    m_reply = m_net->get(req);
    m_progress->setVisible(true);
    m_progress->setRange(0, 0);
    const QLocale loc;
    connect(m_reply, &QNetworkReply::readyRead, this, [this] {
        if (m_file && m_reply)
            m_file->write(m_reply->readAll());
    });
    connect(m_reply, &QNetworkReply::downloadProgress, this, [this, loc, m](qint64 got, qint64 total) {
        if (total <= 0)
            total = m.bytes;
        m_progress->setRange(0, 1000);
        m_progress->setValue(int(got * 1000 / qMax<qint64>(1, total)));
        m_status->setText(tr("Downloading %1: %2 of %3").arg(m.id, loc.formattedDataSize(got, 1), loc.formattedDataSize(total, 1)));
    });
    connect(m_reply, &QNetworkReply::finished, this, [this, m, part] {
        QNetworkReply *reply = m_reply;
        const bool ok = reply->error() == QNetworkReply::NoError;
        if (m_file) {
            m_file->write(reply->readAll());
            m_file->close();
        }
        const QString err = reply->errorString();
        reply->deleteLater();
        m_reply = nullptr;
        delete m_file;
        m_file = nullptr;
        m_downloading.clear();
        m_progress->setVisible(false);
        QString message;
        // A model from its own address must be whole; a cut connection leaves a short file.
        const bool whole = m_overrides.contains(m.id) || QFileInfo(part).size() == m.bytes;
        if (ok && QFileInfo(part).size() > 0 && whole) {
            QFile::remove(Whisper::modelPath(m));
            QFile::rename(part, Whisper::modelPath(m));
            message = tr("%1 is ready.").arg(m.id);
        } else {
            QFile::remove(part);
            message = !ok ? (err.isEmpty() ? tr("Download stopped.") : tr("Download failed: %1").arg(err))
                          : tr("Download failed: the file is incomplete. Try again.");
        }
        refresh();
        m_status->setText(message);
        emit modelsChanged();
        emit downloadFinished(m.id, ok && Whisper::isInstalled(m.id));
    });
    refresh();
}

void ModelsDialog::cancelDownload()
{
    if (m_reply)
        m_reply->abort();
}
