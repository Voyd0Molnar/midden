// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <QDialog>

class QLineEdit;
class QComboBox;
class QCheckBox;
class QLabel;
class QPushButton;

// Adding a recorded interview: its key (W01…), the name shown in citations,
// the spoken language and whether to transcribe it now.
class InterviewDialog : public QDialog
{
    Q_OBJECT
public:
    InterviewDialog(const QString &audio, const QStringList &takenKeys, const QString &language,
                    QWidget *parent = nullptr);

    QString key() const;
    QString label() const;
    QString language() const;
    QString speakers() const; // "A;B" style list
    bool transcribe() const;
    QString modelId() const;

    static QString suggestKey(const QStringList &taken);

private:
    void updateState();
    void fillModels();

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
