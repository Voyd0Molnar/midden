// SPDX-License-Identifier: MPL-2.0
#include "ModelDownload.h"

#include <QDir>
#include <QFileInfo>
#include <QLocale>
#include <QNetworkAccessManager>
#include <QStorageInfo>

QString modelSize(qint64 bytes)
{
    // The units people see on download pages and disks: 1000, not 1024.
    return QLocale().formattedDataSize(bytes, bytes < 1000 * 1000 * 1000 ? 0 : 1, QLocale::DataSizeSIFormat);
}

ModelDownload::ModelDownload(QObject *parent)
    : QObject(parent)
    , m_net(new QNetworkAccessManager(this))
{
}

ModelDownload::~ModelDownload()
{
    // Quietly: whoever listened may be half gone.
    if (m_reply) {
        m_reply->disconnect(this);
        m_reply->abort();
        m_file.remove();
    }
}

bool ModelDownload::start(const QUrl &url, const QString &path, qint64 bytes, QString *error)
{
    if (m_reply)
        return false;
    const QString dir = QFileInfo(path).absolutePath();
    QDir().mkpath(dir);
    const QStorageInfo disk(dir);
    if (disk.isValid() && disk.bytesAvailable() >= 0 && disk.bytesAvailable() < bytes) {
        *error = tr("There is not enough room on the disk: the download takes %1 and %2 are free.")
                     .arg(modelSize(bytes), modelSize(disk.bytesAvailable()));
        return false;
    }
    m_file.setFileName(path + QStringLiteral(".part"));
    if (!m_file.open(QIODevice::WriteOnly)) {
        *error = tr("Cannot write %1").arg(m_file.fileName());
        return false;
    }
    m_path = path;
    m_bytes = bytes;
    m_diskFull = false;
    QNetworkRequest req(url);
    req.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::NoLessSafeRedirectPolicy);
    m_reply = m_net->get(req);
    connect(m_reply, &QNetworkReply::readyRead, this, [this] {
        const QByteArray data = m_reply->readAll();
        if (m_file.write(data) != data.size()) {
            m_diskFull = true;
            m_reply->abort();
        }
    });
    connect(m_reply, &QNetworkReply::downloadProgress, this, [this](qint64 got, qint64 total) {
        emit progress(got, total > 0 ? total : m_bytes);
    });
    connect(m_reply, &QNetworkReply::finished, this, &ModelDownload::end);
    return true;
}

void ModelDownload::cancel()
{
    if (m_reply)
        m_reply->abort();
}

void ModelDownload::end()
{
    QNetworkReply *reply = m_reply;
    m_reply = nullptr;
    reply->deleteLater();
    const bool ok = reply->error() == QNetworkReply::NoError;
    if (ok && reply->isOpen()) {
        const QByteArray rest = reply->readAll();
        m_diskFull = m_diskFull || m_file.write(rest) != rest.size();
    }
    m_diskFull = !m_file.flush() || m_diskFull;
    m_file.close();
    const qint64 size = QFileInfo(m_file.fileName()).size();
    // A cut connection can leave a short file without an error.
    const bool whole = size > 0 && (m_bytes <= 0 || size == m_bytes);
    QString problem;
    if (m_diskFull)
        problem = tr("Download failed: the disk is full.");
    else if (reply->error() == QNetworkReply::OperationCanceledError)
        problem = tr("Download stopped.");
    else if (!ok)
        problem = tr("Download failed: %1").arg(reply->errorString());
    else if (!whole)
        problem = tr("Download failed: the file is incomplete. Try again.");
    if (problem.isEmpty()) {
        QFile::remove(m_path);
        if (!m_file.rename(m_path))
            problem = tr("Cannot write %1").arg(m_path);
    }
    if (!problem.isEmpty())
        QFile::remove(m_path + QStringLiteral(".part"));
    emit finished(problem.isEmpty(), problem);
}
