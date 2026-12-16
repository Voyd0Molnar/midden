// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <QDialog>
#include <QNetworkReply>
#include <QPointer>

class QNetworkAccessManager;
class QNetworkReply;
class QTreeWidget;
class QProgressBar;
class QPushButton;
class QLabel;
class QFile;

// Speech models: what each costs in disk and memory, its licence, and a
// download the user starts. Models are kept outside projects and shared by all.
class ModelsDialog : public QDialog
{
    Q_OBJECT
public:
    explicit ModelsDialog(QWidget *parent = nullptr);
    ~ModelsDialog() override;

    // For tests: where downloads come from (default: the model's own URL).
    void setUrlOverride(const QString &id, const QUrl &url);
    bool isDownloading() const { return m_reply; }

public slots:
    void download(const QString &id);
    void cancelDownload();

signals:
    void modelsChanged();
    void downloadFinished(const QString &id, bool ok);

private:
    void refresh();
    QString selectedId() const;

    QTreeWidget *m_list;
    QProgressBar *m_progress;
    QLabel *m_status;
    QPushButton *m_download;
    QPushButton *m_remove;
    QPushButton *m_cancel;
    QNetworkAccessManager *m_net;
    QPointer<QNetworkReply> m_reply;
    QFile *m_file = nullptr;
    QString m_downloading;
    QHash<QString, QUrl> m_overrides;
};
