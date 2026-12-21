// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <QPlainTextEdit>

#include "sources/Citations.h"

#include <QSet>
#include <functional>

namespace KSyntaxHighlighting {
class Repository;
}
class CitationHighlighter;
class ViMode;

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

private:
    void updateMargins();
    void fixStaleLayout();
    bool itemAt(const QPoint &viewportPos, Citations::Item *item, QString *quote) const;
    bool noteLinkAt(const QPoint &viewportPos, QString *target) const;
    void applyTheme();
    void paintStripes(QPaintEvent *event);
    void updateExtraSelections();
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
    int m_playStart = -1;
    int m_playEnd = -1;
};
