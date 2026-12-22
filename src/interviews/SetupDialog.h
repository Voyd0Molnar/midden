// SPDX-License-Identifier: MPL-2.0
#pragma once

#include "Whisper.h"

#include <QDialog>
#include <QFutureWatcher>
#include <QTimer>
#include <QUrl>

class ModelDownload;
class QComboBox;
class QLabel;
class QLineEdit;
class QProgressBar;
class QPushButton;

// What transcription needs, asked for once: the whisper.cpp program and a speech model.
// Each part that is there gets its tick; with both the window closes by itself and the
// transcription that was waiting begins.
class SetupDialog : public QDialog
{
    Q_OBJECT
public:
    explicit SetupDialog(QWidget *parent = nullptr);
    ~SetupDialog() override;

    static bool isNeeded();

    // For tests: where the model comes from.
    void setUrlOverride(const QUrl &url) { m_url = url; }
    void setArchiveOverride(const Whisper::Archive &a);
    QPushButton *downloadButton() const { return m_download; }
    QComboBox *models() const { return m_model; }

protected:
    void showEvent(QShowEvent *e) override;

private:
    void fit();
    void refresh();
    void describeModel();
    void toggleDownload();
    // The next missing part: the program where MIDDEN can fetch it, then the model.
    bool fetchNext(QString *error);
    void fetched(bool ok, const QString &problem);
    void stopped(const QString &problem);
    bool canFetchProgram() const { return !m_archive.url.isEmpty(); }
    void chooseProgram();

    QLabel *m_programMark;
    QLabel *m_program;
    QLineEdit *m_command;
    QWidget *m_programTools;
    QPushButton *m_page = nullptr;
    QLabel *m_modelMark;
    QLabel *m_modelText;
    QComboBox *m_model;
    QPushButton *m_download;
    QProgressBar *m_progress;
    QLabel *m_note;
    ModelDownload *m_net;
    QString m_downloading; // a model's id; empty while the program comes
    Whisper::Archive m_archive;
    QString m_zip;
    QFutureWatcher<QString> m_install; // its result: what went wrong
    bool m_unpacking = false;          // until that result has been dealt with
    QUrl m_url;
    QTimer m_look;
};
