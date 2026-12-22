// SPDX-License-Identifier: MPL-2.0
#pragma once

#include "project/ProjectData.h"

#include <QDialog>

class QLineEdit;
class QComboBox;
class QCheckBox;
class QLabel;
class QPushButton;

// A recorded interview: its key (W01…), the name shown in citations, the spoken
// language, and when it is being added whether to transcribe it now.
class InterviewDialog : public QDialog
{
    Q_OBJECT
public:
    InterviewDialog(const QString &audio, const QStringList &takenKeys, QWidget *parent = nullptr);
    // The same fields for an interview that is in the project already.
    InterviewDialog(const ProjectData::Source &source, const QString &recording, QWidget *parent = nullptr);

    QString key() const;
    QString label() const;
    QString language() const; // empty: recognised from the recording
    QString speakers() const; // "A;B" style list
    bool transcribe() const;
    QString modelId() const;

    static QString defaultSpeakers();
    static QString suggestKey(const QStringList &taken);

private:
    void build(const QString &recording, const QString &language);
    void updateState();
    void fillModels();

    bool m_adding = true;
    QStringList m_taken;
    QLineEdit *m_key;
    QLineEdit *m_label;
    QComboBox *m_language;
    QLineEdit *m_speakers;
    QCheckBox *m_transcribe;
    QComboBox *m_model;
    QPushButton *m_models;
    QLabel *m_note;
    QPushButton *m_ok;
};
