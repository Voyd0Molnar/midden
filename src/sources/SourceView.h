// SPDX-License-Identifier: MPL-2.0
#pragma once

#include "interviews/Transcript.h"
#include "project/ProjectData.h"

#include <QWidget>

class QLabel;
class QPdfDocument;
class QPdfSearchModel;
class QPdfView;
class QPlainTextEdit;
class QPushButton;
class QSpinBox;
class QStackedWidget;
class QToolButton;
class PlayerBar;

// The source panel on the right: the PDF page or the extracted text of one
// source. Fragments are made by selecting text in the text view.
class SourceView : public QWidget
{
    Q_OBJECT
public:
    explicit SourceView(QWidget *parent = nullptr);

    void setProject(ProjectData *data, const QString &root);
    void clear();
    QString currentKey() const { return m_key; }
    // Shows a printed page; `quote` is searched for and highlighted.
    bool showPage(const QString &key, int printedPage, const QString &quote = QString());
    bool showFragment(const QString &fragmentId);
    void showText(bool text);
    int currentPdfPage() const;
    bool lastQuoteFound() const { return m_lastQuoteFound; }
    // Interviews: the transcript at a time in the recording, with the quote selected if found.
    bool showTime(const QString &key, qint64 ms, const QString &quote = QString());
    PlayerBar *player() const { return m_player; }
    bool isInterview() const { return m_source.isInterview(); }
    bool hasSelection() const;
    // Shows the source's text with exactly these characters of its text file selected.
    bool selectRange(const QString &key, int start, int end);
    // A fragment for the selected text (an existing one if it is the same passage); empty if none.
    QString fragmentFromSelection(QString *error = nullptr);
    // Re-reads the transcript after it was corrected in the editor.
    void reload();
    QPlainTextEdit *textView() const { return m_textView; }
    // What a citation of this place says: the printed page in view or selected; for an
    // interview the moment (page is 0 then).
    void citedPlace(int *page, qint64 *time) const;
    // The selected words, as a quotation has them.
    QString selectedQuote() const;

protected:
    bool eventFilter(QObject *watched, QEvent *event) override;

signals:
    void fragmentCreated(const QString &id);
    void message(const QString &text);
    // A right click on the page or the text.
    void menuRequested(const QPoint &globalPos);

private:
    bool load(const QString &key);
    void goToPdfPage(int page);
    void updateHeader();
    void createFragment();
    void selectTextRange(int start, int end);
    void followPlayback(qint64 ms);
    ProjectData::Fragment fragmentForSelection() const;

    ProjectData *m_data = nullptr;
    QString m_root;
    QString m_key;
    ProjectData::Source m_source;
    QString m_text; // the text file as on disk (with \f page breaks)
    QList<Transcript::Segment> m_segments;
    QList<Transcript::Word> m_words;
    int m_playingSegment = -1;
    bool m_lastQuoteFound = false;

    QLabel *m_title;
    QSpinBox *m_page;
    QToolButton *m_pdfButton;
    QToolButton *m_textButton;
    QPushButton *m_fragmentButton;
    QStackedWidget *m_stack;
    QLabel *m_empty;
    QPdfView *m_pdfView;
    QPlainTextEdit *m_textView;
    QPdfDocument *m_pdf;
    QPdfSearchModel *m_search;
    PlayerBar *m_player;
    TranscriptHighlighter *m_highlighter;
};
