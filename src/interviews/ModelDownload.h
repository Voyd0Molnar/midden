// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <QFile>
#include <QNetworkReply>
#include <QObject>
#include <QPointer>
#include <QUrl>

class QNetworkAccessManager;

// "547 MB", "1.6 GB": enough digits to tell two models apart, and no more.
QString modelSize(qint64 bytes);

// One file fetched to its place: written beside it as .part and renamed only when whole.
class ModelDownload : public QObject
{
    Q_OBJECT
public:
    explicit ModelDownload(QObject *parent = nullptr);
    ~ModelDownload() override;

    // bytes: the size the file must have; 0 when it is not known. False (and `error`) when
    // it cannot begin.
    bool start(const QUrl &url, const QString &path, qint64 bytes, QString *error);
    void cancel();
    bool isRunning() const { return m_reply; }

signals:
    void progress(qint64 got, qint64 total);
    void finished(bool ok, const QString &problem);

private:
    void end();

    QNetworkAccessManager *m_net;
    QPointer<QNetworkReply> m_reply;
    QFile m_file;
    QString m_path;
    qint64 m_bytes = 0;
    bool m_diskFull = false;
};
