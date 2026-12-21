// SPDX-License-Identifier: MPL-2.0
#include "ImportDialog.h"

#include "sources/PdfImport.h"

#include <QDialogButtonBox>
#include <QFileInfo>
#include <QFormLayout>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QRegularExpressionValidator>
#include <QSpinBox>
#include <QVBoxLayout>

ImportDialog::ImportDialog(const QString &pdfPath, const Bibliography &bib, const QStringList &takenKeys,
                           const QString &ocrNote, QWidget *parent)
    : QDialog(parent)
    , m_bib(bib)
    , m_taken(takenKeys)
{
    setWindowTitle(tr("Import a source"));
    const PdfImport::Info info = PdfImport::inspect(pdfPath);

    m_author = new QLineEdit(info.author);
    m_title = new QLineEdit(info.title.isEmpty() ? QFileInfo(pdfPath).completeBaseName() : info.title);
    m_year = new QLineEdit(info.year);
    m_key = new QLineEdit;
    m_key->setValidator(new QRegularExpressionValidator(
        QRegularExpression(QStringLiteral("[\\w][\\w:.#$%&+?<>~/-]*")), m_key));
    m_key->setPlaceholderText(QStringLiteral("kowalski2019"));
    m_keyNote = new QLabel;
    m_keyNote->setWordWrap(true);
    m_keyNote->setForegroundRole(QPalette::PlaceholderText);

    m_firstPage = new QSpinBox;
    m_firstPage->setRange(-9999, 99999);
    bool numeric = false;
    const int label = info.firstPageLabel.toInt(&numeric);
    m_firstPage->setValue(numeric ? label : 1);
    m_firstPage->setToolTip(tr("Citations use printed page numbers. If the PDF starts at page 45 of the book, enter 45."));

    // Suggest a key from the bibliography (same title) or from author and year.
    QString suggested;
    for (const QString &k : bib.keys()) {
        if (!m_title->text().isEmpty()
            && bib.entry(k).field(QStringLiteral("title")).compare(m_title->text(), Qt::CaseInsensitive) == 0) {
            suggested = k;
            break;
        }
    }
    if (suggested.isEmpty())
        suggested = Bibliography::suggestKey(m_author->text(), m_year->text(), m_taken + bib.keys());
    m_key->setText(suggested);

    auto *form = new QFormLayout;
    form->addRow(tr("Citation key:"), m_key);
    form->addRow(QString(), m_keyNote);
    form->addRow(tr("Author(s):"), m_author);
    form->addRow(tr("Title:"), m_title);
    form->addRow(tr("Year:"), m_year);
    form->addRow(tr("Printed number of PDF page 1:"), m_firstPage);

    auto *about = new QLabel(tr("%1 · %n page(s)", nullptr, info.pages).arg(QFileInfo(pdfPath).fileName()));
    about->setWordWrap(true);
    auto *ocr = new QLabel(ocrNote);
    ocr->setWordWrap(true);
    ocr->setVisible(!ocrNote.isEmpty());

    m_buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    m_buttons->button(QDialogButtonBox::Ok)->setText(tr("Import"));
    connect(m_buttons, &QDialogButtonBox::accepted, this, &QDialog::accept);
    connect(m_buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    connect(m_key, &QLineEdit::textChanged, this, &ImportDialog::keyChanged);

    auto *layout = new QVBoxLayout(this);
    layout->addWidget(about);
    layout->addLayout(form);
    layout->addWidget(ocr);
    layout->addWidget(m_buttons);
    keyChanged();
    resize(520, sizeHint().height());
}

void ImportDialog::keyChanged()
{
    const QString k = key();
    QString note;
    bool ok = !k.isEmpty();
    if (m_taken.contains(k)) {
        note = tr("This key already has a source in the project.");
        ok = false;
    } else if (m_bib.contains(k)) {
        const auto e = m_bib.entry(k);
        note = tr("In bibliography.bib: %1").arg(e.shortLabel() + QStringLiteral(", ") + e.field(QStringLiteral("title")));
    } else if (ok) {
        note = tr("Not in bibliography.bib yet; an entry will be added from the fields below.");
    }
    const bool fromBib = m_bib.contains(k);
    for (QLineEdit *e : {m_author, m_title, m_year})
        e->setEnabled(!fromBib);
    m_keyNote->setText(note);
    m_buttons->button(QDialogButtonBox::Ok)->setEnabled(ok);
}

QString ImportDialog::key() const { return m_key->text().trimmed(); }
int ImportDialog::pageShift() const { return m_firstPage->value() - 1; }
bool ImportDialog::keyInBibliography() const { return m_bib.contains(key()); }

Bibliography::Entry ImportDialog::entry() const
{
    Bibliography::Entry e;
    e.key = key();
    e.type = QStringLiteral("book");
    e.fields.insert(QStringLiteral("author"), m_author->text().trimmed());
    e.fields.insert(QStringLiteral("title"), m_title->text().trimmed());
    e.fields.insert(QStringLiteral("year"), m_year->text().trimmed());
    return e;
}
