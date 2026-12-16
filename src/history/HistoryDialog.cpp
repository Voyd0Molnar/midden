// SPDX-License-Identifier: MPL-2.0
#include "HistoryDialog.h"

#include <QComboBox>
#include <QDialogButtonBox>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QListWidget>
#include <QLocale>
#include <QPushButton>
#include <QSplitter>
#include <QTextBrowser>
#include <QVBoxLayout>

namespace {

// What can be taken back here: the writing and the bibliography. Source texts carry
// fragment offsets and project.sql is the program's own data.
bool isText(const QString &path)
{
    return (path.startsWith(QLatin1String("text/"))
            && (path.endsWith(QLatin1String(".md")) || path.endsWith(QLatin1String(".txt"))))
        || path.endsWith(QLatin1String(".bib"));
}

QString esc(const QString &s)
{
    return s.toHtmlEscaped().replace(u'\n', QLatin1String("<br/>"));
}

} // namespace

HistoryDialog::HistoryDialog(History *history, const QString &file,
                             std::function<QString(const QString &)> currentText, QWidget *parent)
    : QDialog(parent)
    , m_history(history)
    , m_currentText(std::move(currentText))
{
    setWindowTitle(tr("Version history"));
    resize(1000, 640);

    m_variant = new QComboBox;
    for (const History::Variant &v : history->variants())
        m_variant->addItem(v.current ? tr("%1 (this variant)").arg(v.label) : v.label, v.name);
    m_variant->setCurrentIndex(qMax(0, m_variant->findData(history->currentVariant())));
    m_file = new QComboBox;
    m_file->setEditable(false);

    auto *top = new QFormLayout;
    top->addRow(tr("Variant"), m_variant);
    top->addRow(tr("File"), m_file);

    m_versions = new QListWidget;
    m_browser = new QTextBrowser;
    m_browser->setOpenLinks(false);
    m_summary = new QLabel;
    m_summary->setWordWrap(true);
    auto *right = new QWidget;
    auto *rightLayout = new QVBoxLayout(right);
    rightLayout->setContentsMargins(0, 0, 0, 0);
    rightLayout->addWidget(m_summary);
    rightLayout->addWidget(m_browser, 1);
    auto *split = new QSplitter;
    split->addWidget(m_versions);
    split->addWidget(right);
    split->setStretchFactor(1, 3);
    split->setSizes({280, 720});

    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Close);
    // Qt 6.12 asks for "&Close", which several of its own translations lack.
    buttons->button(QDialogButtonBox::Close)->setText(tr("&Close"));
    m_restoreFile = buttons->addButton(tr("Take back the whole file"), QDialogButtonBox::ActionRole);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    connect(m_restoreFile, &QPushButton::clicked, this, &HistoryDialog::restoreFile);

    auto *layout = new QVBoxLayout(this);
    layout->addLayout(top);
    layout->addWidget(split, 1);
    layout->addWidget(buttons);

    fillFiles();
    const int at = m_file->findData(file);
    if (at >= 0)
        m_file->setCurrentIndex(at);
    connect(m_variant, &QComboBox::currentIndexChanged, this, [this] {
        const QString f = m_file->currentData().toString();
        fillFiles();
        const int i = m_file->findData(f);
        if (i >= 0)
            m_file->setCurrentIndex(i);
        fillVersions();
    });
    connect(m_file, &QComboBox::currentIndexChanged, this, &HistoryDialog::fillVersions);
    connect(m_versions, &QListWidget::currentRowChanged, this, &HistoryDialog::showVersion);
    connect(m_browser, &QTextBrowser::anchorClicked, this, [this](const QUrl &url) {
        if (url.scheme() == QLatin1String("restore"))
            restoreBlock(url.path().toInt());
    });
    fillVersions();
}

void HistoryDialog::fillFiles()
{
    const QSignalBlocker block(m_file);
    m_file->clear();
    const QList<History::Version> tip = m_history->versions(m_variant->currentData().toString(), {}, 1);
    if (tip.isEmpty())
        return;
    for (const QString &f : m_history->filesAt(tip.first().id))
        if (isText(f))
            m_file->addItem(f, f);
}

void HistoryDialog::fillVersions()
{
    const QSignalBlocker block(m_versions);
    m_versions->clear();
    const QString file = m_file->currentData().toString();
    const QLocale locale;
    for (const History::Version &v : m_history->versions(m_variant->currentData().toString(), file)) {
        QString text = locale.toString(v.when, QLocale::ShortFormat);
        text += QStringLiteral("\n") + v.message;
        for (const QString &mark : v.marks)
            text += QStringLiteral("\n◆ ") + mark;
        auto *item = new QListWidgetItem(text, m_versions);
        item->setData(Qt::UserRole, v.id);
        if (v.automatic)
            item->setForeground(palette().placeholderText());
        if (!v.marks.isEmpty()) {
            QFont f = item->font();
            f.setBold(true);
            item->setFont(f);
        }
    }
    if (m_versions->count() > 0)
        m_versions->setCurrentRow(0);
    showVersion();
}

QString HistoryDialog::selectedVersion() const
{
    const QListWidgetItem *item = m_versions->currentItem();
    return item ? item->data(Qt::UserRole).toString() : QString();
}

void HistoryDialog::showVersion()
{
    m_blocks.clear();
    const QString file = m_file->currentData().toString();
    const QString id = selectedVersion();
    m_restoreFile->setEnabled(!id.isEmpty());
    if (id.isEmpty()) {
        m_summary->setText(tr("No versions of this file yet."));
        m_browser->clear();
        return;
    }
    m_old = QString::fromUtf8(m_history->fileAt(id, file));
    m_now = m_currentText(file);
    const QList<Diff::Block> all = Diff::paragraphs(m_old, m_now);
    // Colours that read on light and dark themes.
    const QString removed = QStringLiteral("background:rgba(220,60,60,0.28);text-decoration:line-through");
    const QString added = QStringLiteral("background:rgba(60,170,90,0.30)");
    QString html;
    for (const Diff::Block &b : all) {
        if (b.kind == Diff::Block::Same)
            continue;
        const int n = int(m_blocks.size());
        m_blocks.append(b);
        QString body;
        switch (b.kind) {
        case Diff::Block::Changed:
            for (const Diff::Piece &p : Diff::words(m_old.mid(b.oldStart, b.oldEnd - b.oldStart),
                                                    m_now.mid(b.newStart, b.newEnd - b.newStart))) {
                // The version's words that are gone now, and the words added since.
                if (p.kind == Diff::Piece::Same)
                    body += esc(p.text);
                else
                    body += QStringLiteral("<span style=\"%1\">%2</span>")
                                .arg(p.kind == Diff::Piece::Removed ? removed : added, esc(p.text));
            }
            break;
        case Diff::Block::Removed:
            body = QStringLiteral("<span style=\"%1\">%2</span>").arg(removed, esc(m_old.mid(b.oldStart, b.oldEnd - b.oldStart)));
            break;
        case Diff::Block::Added:
            body = QStringLiteral("<span style=\"%1\">%2</span>").arg(added, esc(m_now.mid(b.newStart, b.newEnd - b.newStart)));
            break;
        case Diff::Block::Same:
            break;
        }
        const QString action = b.kind == Diff::Block::Added ? tr("Remove, as in this version") : tr("Take back this paragraph");
        html += QStringLiteral("<p>%1</p><p style=\"margin-bottom:18px\"><a href=\"restore:%2\">%3</a></p>")
                    .arg(body)
                    .arg(n)
                    .arg(action.toHtmlEscaped());
    }
    m_summary->setText(m_blocks.isEmpty() ? tr("The file is the same now as in this version.")
                                          : tr("%n paragraph(s) changed since this version. Struck out: words of the "
                                               "version that are gone now; marked: words added since.",
                                               nullptr, int(m_blocks.size())));
    m_browser->setHtml(html);
}

void HistoryDialog::restoreBlock(int index)
{
    if (index < 0 || index >= m_blocks.size())
        return;
    const Diff::Edit e = Diff::restore(m_old, m_now, m_blocks.at(index));
    emit restoreRequested(m_file->currentData().toString(), e.position, e.length, e.text);
    showVersion();
}

void HistoryDialog::restoreFile()
{
    if (selectedVersion().isEmpty())
        return;
    emit restoreRequested(m_file->currentData().toString(), 0, m_now.size(), m_old);
    showVersion();
}
