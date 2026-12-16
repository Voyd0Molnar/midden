// SPDX-License-Identifier: MPL-2.0
#include "InterviewDialog.h"

#include "ModelsDialog.h"
#include "Whisper.h"

#include <QCheckBox>
#include <QComboBox>
#include <QDialogButtonBox>
#include <QFileInfo>
#include <QFormLayout>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QRegularExpressionValidator>
#include <QVBoxLayout>

InterviewDialog::InterviewDialog(const QString &audio, const QStringList &takenKeys, const QString &language,
                                 QWidget *parent)
    : QDialog(parent)
    , m_taken(takenKeys)
    , m_key(new QLineEdit(suggestKey(takenKeys)))
    , m_label(new QLineEdit)
    , m_language(new QComboBox)
    , m_speakers(new QLineEdit(tr("Researcher; Interviewee")))
    , m_transcribe(new QCheckBox(tr("Transcribe now with whisper.cpp")))
    , m_model(new QComboBox)
    , m_models(new QPushButton(tr("Models…")))
    , m_note(new QLabel)
{
    setWindowTitle(tr("Add interview"));
    auto *file = new QLabel(QFileInfo(audio).fileName());
    file->setForegroundRole(QPalette::PlaceholderText);
    m_key->setValidator(new QRegularExpressionValidator(QRegularExpression(QStringLiteral("[A-Za-z0-9_:.-]+")), this));
    m_label->setPlaceholderText(tr("pseudonym, e.g. Anna"));
    m_label->setToolTip(tr("Shown in citations instead of the key. Use a pseudonym, never the real name."));
    m_speakers->setToolTip(tr("Speaker labels in order, separated by semicolons; Alt+1, Alt+2… assign them while correcting"));
    const QList<QPair<QString, QString>> langs = {
        {QStringLiteral("pl"), QStringLiteral("Polski")},   {QStringLiteral("en"), QStringLiteral("English")},
        {QStringLiteral("ru"), QStringLiteral("Русский")}, {QStringLiteral("da"), QStringLiteral("Dansk")},
        {QStringLiteral("de"), QStringLiteral("Deutsch")}, {QStringLiteral("fr"), QStringLiteral("Français")},
        {QStringLiteral("zh"), QStringLiteral("中文")},     {QStringLiteral("ja"), QStringLiteral("日本語")},
    };
    for (const auto &[code, name] : langs)
        m_language->addItem(name, code);
    const int li = m_language->findData(Whisper::languageCode(language));
    m_language->setCurrentIndex(li < 0 ? 0 : li);
    m_note->setWordWrap(true);
    m_note->setMinimumWidth(420);

    auto *modelRow = new QHBoxLayout;
    modelRow->addWidget(m_model, 1);
    modelRow->addWidget(m_models);

    auto *form = new QFormLayout;
    form->addRow(tr("Recording:"), file);
    form->addRow(tr("Key:"), m_key);
    form->addRow(tr("Shown as:"), m_label);
    form->addRow(tr("Spoken language:"), m_language);
    form->addRow(tr("Speakers:"), m_speakers);
    form->addRow(QString(), m_transcribe);
    form->addRow(tr("Model:"), modelRow);

    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    m_ok = buttons->button(QDialogButtonBox::Ok);
    m_ok->setText(tr("Add"));
    auto *l = new QVBoxLayout(this);
    l->addLayout(form);
    l->addWidget(m_note);
    l->addWidget(buttons);

    connect(buttons, &QDialogButtonBox::accepted, this, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    connect(m_key, &QLineEdit::textChanged, this, &InterviewDialog::updateState);
    connect(m_transcribe, &QCheckBox::toggled, this, &InterviewDialog::updateState);
    connect(m_model, &QComboBox::currentIndexChanged, this, &InterviewDialog::updateState);
    connect(m_models, &QPushButton::clicked, this, [this] {
        ModelsDialog d(this);
        d.exec();
        fillModels();
        updateState();
    });
    fillModels();
    m_transcribe->setChecked(!Whisper::executable().isEmpty() && m_model->count() > 0);
    updateState();
}

QString InterviewDialog::suggestKey(const QStringList &taken)
{
    for (int i = 1; i < 1000; ++i) {
        const QString k = QStringLiteral("W%1").arg(i, 2, 10, QLatin1Char('0'));
        if (!taken.contains(k, Qt::CaseInsensitive))
            return k;
    }
    return QStringLiteral("W");
}

void InterviewDialog::fillModels()
{
    const QString keep = modelId();
    m_model->clear();
    for (const QString &id : Whisper::installedModels())
        m_model->addItem(id, id);
    const int i = m_model->findData(keep.isEmpty() ? Whisper::recommendedModel() : keep);
    if (i >= 0)
        m_model->setCurrentIndex(i);
}

void InterviewDialog::updateState()
{
    const bool haveWhisper = !Whisper::executable().isEmpty();
    const bool haveModel = m_model->count() > 0;
    m_transcribe->setEnabled(haveWhisper && haveModel);
    if (!m_transcribe->isEnabled())
        m_transcribe->setChecked(false);
    m_model->setEnabled(m_transcribe->isChecked());
    QStringList notes;
    if (!haveWhisper)
        notes << tr("whisper.cpp is not installed, so the transcript starts empty and you can type it while "
                    "listening. Install whisper.cpp to transcribe automatically.");
    else if (!haveModel)
        notes << tr("No speech model yet: open Models… to download one (once, for all projects).");
    else if (m_transcribe->isChecked()) {
        const QString problem = Whisper::hardwareProblem(Whisper::model(modelId()));
        notes << (problem.isEmpty() ? tr("Transcription runs in the background on this computer; you can keep working.")
                                    : problem);
    }
    const QString k = key();
    const bool taken = m_taken.contains(k, Qt::CaseInsensitive);
    if (taken)
        notes.prepend(tr("This key is already used in the project."));
    m_note->setText(notes.join(QStringLiteral("\n\n")));
    m_ok->setEnabled(!k.isEmpty() && !taken);
}

QString InterviewDialog::key() const { return m_key->text().trimmed(); }
QString InterviewDialog::label() const { return m_label->text().trimmed(); }
QString InterviewDialog::language() const { return m_language->currentData().toString(); }
bool InterviewDialog::transcribe() const { return m_transcribe->isChecked(); }
QString InterviewDialog::modelId() const { return m_model->currentData().toString(); }

QString InterviewDialog::speakers() const
{
    QStringList out;
    for (const QString &s : m_speakers->text().split(u';', Qt::SkipEmptyParts))
        if (!s.trimmed().isEmpty())
            out << s.trimmed();
    return out.join(u';');
}
