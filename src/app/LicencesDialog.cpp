// SPDX-License-Identifier: MPL-2.0
#include "LicencesDialog.h"

#include <QDialogButtonBox>
#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QFontDatabase>
#include <QLabel>
#include <QListWidget>
#include <QPlainTextEdit>
#include <QSplitter>
#include <QVBoxLayout>

LicencesDialog::LicencesDialog(const QString &folder, QWidget *parent)
    : QDialog(parent)
{
    setWindowTitle(tr("Licences"));
    auto *layout = new QVBoxLayout(this);
    auto *intro = new QLabel(tr("This copy of MIDDEN contains Qt, used under the GNU Lesser General Public License 3.0, "
                                "and other programs and libraries, each under its own licence."));
    intro->setWordWrap(true);
    layout->addWidget(intro);

    m_list = new QListWidget;
    m_text = new QPlainTextEdit;
    m_text->setReadOnly(true);
    m_text->setFont(QFontDatabase::systemFont(QFontDatabase::FixedFont));
    auto *split = new QSplitter;
    split->setChildrenCollapsible(false);
    split->addWidget(m_list);
    split->addWidget(m_text);
    split->setStretchFactor(1, 1);
    split->setSizes({230, 810});
    layout->addWidget(split, 1);

    // What is in the package first, then MIDDEN's own licence, then the others.
    const QDir dir(folder);
    QStringList files;
    QDirIterator it(dir.filePath(QStringLiteral("licenses")), QDir::Files, QDirIterator::Subdirectories);
    while (it.hasNext()) {
        const QString path = it.next();
        if (!path.endsWith(QLatin1String(".rtf"), Qt::CaseInsensitive)) // pandoc's: the same text is there as .txt
            files.append(path);
    }
    files.sort(Qt::CaseInsensitive);
    files.prepend(dir.filePath(QStringLiteral("LICENSE")));
    files.prepend(dir.filePath(QStringLiteral("THIRD-PARTY-NOTICES.txt")));
    for (const QString &path : std::as_const(files)) {
        if (!QFile::exists(path))
            continue;
        QString name = dir.relativeFilePath(path);
        if (name.startsWith(QLatin1String("licenses/")))
            name = name.mid(9);
        auto *item = new QListWidgetItem(name, m_list);
        item->setData(Qt::UserRole, path);
        item->setToolTip(QDir::toNativeSeparators(path));
    }
    connect(m_list, &QListWidget::currentRowChanged, this, &LicencesDialog::showText);
    m_list->setCurrentRow(0);

    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Close);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    layout->addWidget(buttons);
    resize(1040, 640);
}

void LicencesDialog::showText(int row)
{
    m_text->clear();
    const QListWidgetItem *item = m_list->item(row);
    if (!item)
        return;
    QFile file(item->data(Qt::UserRole).toString());
    if (file.open(QIODevice::ReadOnly | QIODevice::Text))
        m_text->setPlainText(QString::fromUtf8(file.readAll()));
}
