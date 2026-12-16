// SPDX-License-Identifier: MPL-2.0
#pragma once

#include "sources/Bibliography.h"

#include <QDialog>

class QLabel;
class QLineEdit;
class QSpinBox;
class QDialogButtonBox;

// Asks for the citation key and page numbering of a PDF being imported.
class ImportDialog : public QDialog
{
    Q_OBJECT
public:
    ImportDialog(const QString &pdfPath, const Bibliography &bib, const QStringList &takenKeys,
                 const QString &ocrNote, QWidget *parent = nullptr);

    QString key() const;
    int pageShift() const; // printed = pdf page + shift
    bool keyInBibliography() const;
    Bibliography::Entry entry() const; // for a new .bib entry

private:
    void keyChanged();

    const Bibliography &m_bib;
    QStringList m_taken;
    QLineEdit *m_key;
    QLineEdit *m_author;
    QLineEdit *m_title;
    QLineEdit *m_year;
    QSpinBox *m_firstPage;
    QLabel *m_keyNote;
    QDialogButtonBox *m_buttons;
};
