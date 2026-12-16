// SPDX-License-Identifier: MPL-2.0
#pragma once

#include "Diff.h"
#include "History.h"

#include <QDialog>

#include <functional>

class QComboBox;
class QLabel;
class QListWidget;
class QPushButton;
class QTextBrowser;

// Versions of one file, compared word by word with the text as it is now. A changed
// paragraph, or the whole file, can be taken back from a version — of this variant
// or of another one.
class HistoryDialog : public QDialog
{
    Q_OBJECT
public:
    // currentText gives a file's text as it is now (from the editor when it is open).
    HistoryDialog(History *history, const QString &file, std::function<QString(const QString &)> currentText,
                  QWidget *parent = nullptr);

    QListWidget *versionList() const { return m_versions; }
    QTextBrowser *browser() const { return m_browser; }
    // The changed paragraphs shown (not Same).
    const QList<Diff::Block> &blocks() const { return m_blocks; }
    void restoreBlock(int index);
    void restoreFile();

signals:
    // Replace text in a file (relative path), as one undoable edit when it is open.
    void restoreRequested(const QString &file, qsizetype position, qsizetype length, const QString &text);

private:
    void fillFiles();
    void fillVersions();
    void showVersion();
    QString selectedVersion() const;

    History *m_history;
    std::function<QString(const QString &)> m_currentText;
    QComboBox *m_variant;
    QComboBox *m_file;
    QListWidget *m_versions;
    QTextBrowser *m_browser;
    QLabel *m_summary;
    QPushButton *m_restoreFile;
    QString m_old, m_now;
    QList<Diff::Block> m_blocks;
};
