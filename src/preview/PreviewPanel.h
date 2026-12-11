// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <QTextBrowser>
#include <QTimer>

class LatexBlocks;

// The right-hand panel: the text as it will read, with math and LaTeX blocks.
class PreviewPanel : public QTextBrowser
{
    Q_OBJECT
public:
    explicit PreviewPanel(LatexBlocks *blocks, QWidget *parent = nullptr);

    void setText(const QString &text, bool plain);
    bool hasPendingBlocks() const { return m_pendingBlocks > 0; }

signals:
    void rendered();

protected:
    void changeEvent(QEvent *event) override;

private:
    void rebuild();
    void applyStyle();
    bool isDark() const;

    LatexBlocks *m_blocks;
    QString m_text;
    bool m_plain = false;
    int m_pendingBlocks = 0;
    QTimer m_refresh;
};
