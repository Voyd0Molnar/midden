// SPDX-License-Identifier: MPL-2.0
#pragma once

#include "sources/Citations.h"

#include <QTextBrowser>
#include <QTimer>

#include <functional>

class LatexBlocks;

// The right-hand panel: the text as it will read, with math and LaTeX blocks.
class PreviewPanel : public QTextBrowser
{
    Q_OBJECT
public:
    explicit PreviewPanel(LatexBlocks *blocks, QWidget *parent = nullptr);

    void setText(const QString &text, bool plain);
    bool hasPendingBlocks() const { return m_pendingBlocks > 0; }

    // How citation items are shown ("Kowalski 2019, s. 45") and whether a key resolves.
    void setCitationLabels(std::function<QString(const Citations::Item &)> label,
                           std::function<bool(const QString &)> known);
    void refresh() { rebuild(); }
    // Turns [@key, s. 45] in rendered HTML into links; public for tests.
    QString linkCitations(const QString &html) const;
    // Whether a [[note]] link target exists in the project.
    void setNoteResolver(std::function<bool(const QString &)> exists) { m_noteExists = std::move(exists); }
    void setClaimResolver(std::function<bool(const QString &)> exists) { m_claimExists = std::move(exists); }
    // Turns md4c's <x-wikilink> into links; public for tests.
    QString linkNotes(const QString &html) const;

signals:
    void rendered();
    // `time` is a moment in an interview recording (ms), -1 for books.
    void citationClicked(const QString &key, int page, const QString &quote, qint64 time);
    void noteLinkClicked(const QString &target);

protected:
    void changeEvent(QEvent *event) override;
    QVariant loadResource(int type, const QUrl &name) override;

private:
    void rebuild();
    void applyStyle();
    bool isDark() const;

    LatexBlocks *m_blocks;
    QString m_text;
    bool m_plain = false;
    int m_pendingBlocks = 0;
    QTimer m_refresh;
    std::function<QString(const Citations::Item &)> m_citationLabel;
    std::function<bool(const QString &)> m_citationKnown;
    std::function<bool(const QString &)> m_noteExists;
    std::function<bool(const QString &)> m_claimExists;
};
