// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <QPlainTextEdit>

namespace KSyntaxHighlighting {
class Repository;
class SyntaxHighlighter;
}
class ViMode;

// The writing pane: plain text or markdown in a centred column, with an
// optional vi mode.
class Editor : public QPlainTextEdit
{
    Q_OBJECT
public:
    explicit Editor(QWidget *parent = nullptr);
    ~Editor() override;

    void setMarkdown(bool markdown);
    void setMonospace(bool mono);
    ViMode *vi() const { return m_vi; }
    int wordCount() const;

protected:
    void resizeEvent(QResizeEvent *event) override;
    void changeEvent(QEvent *event) override;

private:
    void updateMargins();
    void applyTheme();

    KSyntaxHighlighting::Repository *m_repository;
    KSyntaxHighlighting::SyntaxHighlighter *m_highlighter;
    ViMode *m_vi;
    bool m_markdown = true;
    int m_columnChars = 76;
};
