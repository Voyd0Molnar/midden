// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <QDialog>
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

    static bool isNeeded();

    // For tests: where the model comes from.
    void setUrlOverride(const QUrl &url) { m_url = url; }
    QPushButton *downloadButton() const { return m_download; }
    QComboBox *models() const { return m_model; }

private:
    void refresh();
    void describeModel();
    void toggleDownload();
    void chooseProgram();

    QLabel *m_programMark;
    QLabel *m_program;
    QLineEdit *m_command;
    QWidget *m_programTools;
    QLabel *m_modelMark;
    QLabel *m_modelText;
    QComboBox *m_model;
    QPushButton *m_download;
    QProgressBar *m_progress;
    QLabel *m_note;
    ModelDownload *m_net;
    QString m_downloading;
    QUrl m_url;
    QTimer m_look;
};
