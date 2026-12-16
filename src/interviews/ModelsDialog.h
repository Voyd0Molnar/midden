// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <QDialog>
#include <QNetworkReply>
#include <QPointer>

#include <functional>

class QNetworkAccessManager;
class QNetworkReply;
class QTreeWidget;
class QProgressBar;
class QPushButton;
class QLabel;
class QFile;

// A set of downloadable models: speech models for whisper.cpp, language models for llama.cpp.
struct ModelCatalogue {
    struct Entry {
        QString id;
        QString file;    // in `dir`
        QString url;
        qint64 bytes = 0;
        int memoryMb = 0;
        QString note;
        QString purpose; // shown in its own column when any entry has one
    };
    QString title;
    QString intro;
    QString dir;
    QString recommended;
    QList<Entry> models;
    std::function<QString(const Entry &)> hardwareProblem;
    // When set, a "Use" button picks the model for its purpose.
    std::function<bool(const Entry &)> inUse;
    std::function<void(const Entry &)> use;
};

// Models: what each costs in disk and memory, its licence, and a download the
// user starts. Models are kept outside projects and shared by all.
class ModelsDialog : public QDialog
{
    Q_OBJECT
public:
    explicit ModelsDialog(QWidget *parent = nullptr); // speech models
    explicit ModelsDialog(const ModelCatalogue &catalogue, QWidget *parent = nullptr);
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
    ModelCatalogue::Entry entry(const QString &id) const;
    QString pathOf(const ModelCatalogue::Entry &e) const;
    bool installed(const ModelCatalogue::Entry &e) const;

    ModelCatalogue m_catalogue;
    QPushButton *m_use = nullptr;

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
