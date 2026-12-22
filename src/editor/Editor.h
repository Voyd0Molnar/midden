// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <QPlainTextEdit>

#include "CompletionList.h"
#include "sources/Citations.h"

#include <QSet>
#include <QTimer>
#include <functional>

namespace KSyntaxHighlighting {
class Repository;
}
class CitationHighlighter;
class ViMode;
class SpellChecker;
class QMenu;

// The writing pane: plain text or markdown in a centred column, with an
// optional vi mode.
class Editor : public QPlainTextEdit
{
    Q_OBJECT
public:
    // A coded passage, drawn as a coloured bar beside the text.
    struct Stripe {
        int start = 0;
        int end = 0;
        QColor color;
        QString label;
        QString id; // fragment id
    };

    explicit Editor(QWidget *parent = nullptr);
    ~Editor() override;

    void setMarkdown(bool markdown);
    void setMonospace(bool mono);
    // Points added to the usual size of the text.
    void setTextSize(int steps);
    int textSize() const { return m_textSize; }
    ViMode *vi() const { return m_vi; }
    int wordCount() const;
    // The text as it is. Hides QPlainTextEdit's, which turns no-break spaces into
    // ordinary ones, so saving a file lost every one of them.
    QString toPlainText() const;

    // Keys that resolve (in the bibliography or as imported sources); others are underlined.
    void setKnownKeys(const QSet<QString> &keys);
    // Lower-cased note names and relative paths that [[links]] can reach.
    void setKnownNotes(const QSet<QString> &names);
    // Conclusions referenced as [[w/id]]: known ones in their colour, others faded.
    void setKnownClaims(const QSet<QString> &ids);
    // Text for the tooltip over a [[link]] (notes and conclusions); empty for none.
    void setLinkTooltip(std::function<QString(const QString &target)> provider) { m_linkTooltip = std::move(provider); }
    // Text for the tooltip over a citation item.
    void setCitationTooltip(std::function<QString(const Citations::Item &)> provider);
    // What can be written after "@" (sources) or "[[" (notes and conclusions); asked once
    // each time such a place is begun.
    void setCompletionProvider(std::function<QList<Completion>(bool links)> provider) { m_completions = std::move(provider); }
    CompletionList *completionList() const { return m_completion; }
    // Underlines misspelled words in the part of the text that is on screen; null for none.
    void setSpelling(SpellChecker *checker);
    // The words underlined now, as ranges of the document.
    QList<QPair<int, int>> misspelled() const { return m_misspelled; }
    void updateSpelling();
    // The menu for a place in the text: spelling, the program's own commands (the provider
    // adds them), then cut, copy and paste. The caller deletes it.
    void setMenuProvider(std::function<void(QMenu *, const QPoint &viewportPos)> provider) { m_menuProvider = std::move(provider); }
    QMenu *buildMenu(const QPoint &viewportPos);
    // The citation or the note link at a place, if any; `start` and `end` its range in the text.
    bool citationAt(const QPoint &viewportPos, Citations::Item *item, QString *quote) const { return itemAt(viewportPos, item, quote); }
    bool linkAt(const QPoint &viewportPos, QString *target) const { return noteLinkAt(viewportPos, target); }
    // Puts text before and after the selection, or takes it away when it is there already.
    void toggleAround(const QString &before, const QString &after);
    // Inserts text at the cursor as one undo step.
    void insertAtCursor(const QString &text);

    // Interview transcripts: stamps and speakers are marked, Ctrl+click asks to
    // play from that word, and the line being played is highlighted.
    void setTranscriptMode(bool on);
    bool transcriptMode() const { return m_transcript; }
    void setPlayingRange(int start, int end); // -1 clears
    void setSpeakers(const QStringList &speakers); // their order gives their colours
    void setStripes(const QList<Stripe> &stripes);
    const QList<Stripe> &stripes() const { return m_stripes; }
    int stripeAt(const QPoint &areaPos) const;

signals:
    // Ctrl+click on a citation; `quote` is the quotation right before it, if any.
    void citationActivated(const Citations::Item &item, const QString &quote);
    // Ctrl+click on a [[note]] link.
    void noteLinkActivated(const QString &target);
    // Ctrl+click in a transcript.
    void transcriptClicked(int position);
    void stripeClicked(const QString &fragmentId);

protected:
    QMimeData *createMimeDataFromSelection() const override; // keeps no-break spaces too
    bool event(QEvent *event) override;
    bool eventFilter(QObject *watched, QEvent *event) override;
    void mousePressEvent(QMouseEvent *event) override;
    void mouseMoveEvent(QMouseEvent *event) override;
    void resizeEvent(QResizeEvent *event) override;
    void showEvent(QShowEvent *event) override;
    void changeEvent(QEvent *event) override;
    void keyPressEvent(QKeyEvent *event) override;
    void inputMethodEvent(QInputMethodEvent *event) override;
    void contextMenuEvent(QContextMenuEvent *event) override;
    // Files dropped here are the window's business (sources to import), not text to insert.
    void dragEnterEvent(QDragEnterEvent *event) override;
    void dragMoveEvent(QDragMoveEvent *event) override;
    void dropEvent(QDropEvent *event) override;
    void wheelEvent(QWheelEvent *event) override;
    void scrollContentsBy(int dx, int dy) override;

private:
    void updateMargins();
    void fixStaleLayout();
    bool itemAt(const QPoint &viewportPos, Citations::Item *item, QString *quote) const;
    bool noteLinkAt(const QPoint &viewportPos, QString *target) const;
    void applyTheme();
    void paintStripes(QPaintEvent *event);
    void updateExtraSelections();
    void updateCompletion(bool typed);
    void complete(const QString &insert);
    QList<int> stripeColumns() const;

    KSyntaxHighlighting::Repository *m_repository;
    CitationHighlighter *m_highlighter;
    std::function<QString(const Citations::Item &)> m_tooltip;
    std::function<QString(const QString &)> m_linkTooltip;
    ViMode *m_vi;
    bool m_markdown = true;
    int m_columnChars = 76;
    bool m_relayingOut = false;
    int m_relaidWidth = -1;
    int m_relaidBlocks = -1;
    bool m_transcript = false;
    QWidget *m_stripeArea = nullptr;
    QList<Stripe> m_stripes;
    bool m_mono = false;
    int m_textSize = 0;
    std::function<QList<Completion>(bool)> m_completions;
    CompletionList *m_completion = nullptr;
    int m_completionStart = -1; // where the key or the name being typed begins
    int m_completionDismissed = -1;
    bool m_completionLinks = false;
    SpellChecker *m_spelling = nullptr;
    QTimer m_spellTimer;
    QList<QPair<int, int>> m_misspelled;
    int m_typedAt = -1; // where the last typing ended: that word is not finished yet
    std::function<void(QMenu *, const QPoint &)> m_menuProvider;
    int m_playStart = -1;
    int m_playEnd = -1;
};
