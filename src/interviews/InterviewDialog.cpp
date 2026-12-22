// SPDX-License-Identifier: MPL-2.0
#include "InterviewDialog.h"

#include "ModelsDialog.h"
#include "SetupDialog.h"
#include "Whisper.h"

#include <QCheckBox>
#include <QComboBox>
#include <QDialogButtonBox>
#include <QFileInfo>
#include <QFormLayout>
#include <QLabel>
#include <QLineEdit>
#include <QLocale>
#include <QPushButton>
#include <QRegularExpressionValidator>
#include <QVBoxLayout>

InterviewDialog::InterviewDialog(const QString &audio, const QStringList &takenKeys, QWidget *parent)
    : QDialog(parent)
    , m_taken(takenKeys)
{
    build(QFileInfo(audio).fileName(), QString());
    m_key->setText(suggestKey(takenKeys));
    m_speakers->setText(defaultSpeakers());
    updateState();
}

InterviewDialog::InterviewDialog(const ProjectData::Source &source, const QString &recording, QWidget *parent)
    : QDialog(parent)
    , m_adding(false)
{
    build(recording, source.language);
    m_key->setText(source.key);
    m_key->setEnabled(false); // citations in the texts use it
    m_label->setText(source.label);
    m_speakers->setText(QString(source.speakers).replace(u';', QStringLiteral("; ")));
    updateState();
}

QString InterviewDialog::defaultSpeakers() { return tr("Researcher; Interviewee"); }

void InterviewDialog::build(const QString &recording, const QString &language)
{
    m_key = new QLineEdit;
    m_label = new QLineEdit;
    m_language = new QComboBox;
    m_speakers = new QLineEdit;
    m_transcribe = new QCheckBox(tr("Transcribe now"));
    m_model = new QComboBox;
    m_models = new QPushButton(tr("Models…"));
    m_note = new QLabel;
    setWindowTitle(m_adding ? tr("Add interview") : tr("Interview details"));
    auto *file = new QLabel(recording);
    file->setForegroundRole(QPalette::PlaceholderText);
    m_key->setValidator(new QRegularExpressionValidator(QRegularExpression(QStringLiteral("[A-Za-z0-9_:.-]+")), this));
    m_label->setPlaceholderText(tr("pseudonym, e.g. Anna"));
    m_label->setToolTip(tr("Shown in citations instead of the key. Use a pseudonym, never the real name."));
    m_speakers->setToolTip(tr("Speaker labels in order, separated by semicolons; Alt+1, Alt+2… assign them while correcting"));
    const QList<QPair<QString, QString>> langs = {
        {QStringLiteral("pl"), QStringLiteral("Polski")},   {QStringLiteral("en"), QStringLiteral("English")},
        {QStringLiteral("ru"), QStringLiteral("Русский")}, {QStringLiteral("da"), QStringLiteral("Dansk")},
        {QStringLiteral("de"), QStringLiteral("Deutsch")}, {QStringLiteral("fr"), QStringLiteral("Français")},
        {QStringLiteral("es"), QStringLiteral("Español")},  {QStringLiteral("it"), QStringLiteral("Italiano")},
        {QStringLiteral("uk"), QStringLiteral("Українська")}, {QStringLiteral("cs"), QStringLiteral("Čeština")},
        {QStringLiteral("zh"), QStringLiteral("中文")},     {QStringLiteral("ja"), QStringLiteral("日本語")},
    };
    m_language->addItem(tr("Recognise from the recording"), QString());
    for (const auto &[code, name] : langs)
        m_language->addItem(name, code);
    if (!language.isEmpty() && m_language->findData(language) < 0) // another of Whisper's languages
        m_language->addItem(QLocale(language).nativeLanguageName(), language);
    m_language->setCurrentIndex(m_language->findData(language));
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
    if (m_adding) {
        form->addRow(QString(), m_transcribe);
        form->addRow(tr("Model:"), modelRow);
    } else {
        for (QWidget *w : std::initializer_list<QWidget *>{m_transcribe, m_model, m_models}) {
            w->setParent(this);
            w->hide();
        }
    }

    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    m_ok = buttons->button(QDialogButtonBox::Ok);
    m_ok->setText(m_adding ? tr("Add") : tr("Save"));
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
    m_transcribe->setChecked(m_adding);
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
    const int i = m_model->findData(keep.isEmpty() ? Whisper::defaultModel() : keep);
    if (i >= 0)
        m_model->setCurrentIndex(i);
}

void InterviewDialog::updateState()
{
    QStringList notes;
    m_model->setEnabled(m_transcribe->isChecked() && m_model->count() > 0);
    if (m_adding && m_transcribe->isChecked()) {
        const QString problem = m_model->count() ? Whisper::hardwareProblem(Whisper::model(modelId())) : QString();
        if (SetupDialog::isNeeded())
            notes << tr("The next window helps with what transcription still needs on this computer.");
        else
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
