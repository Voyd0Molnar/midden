// SPDX-License-Identifier: MPL-2.0
#include "SourceView.h"

#include "coding/Anchors.h"
#include "interviews/PlayerBar.h"
#include "sources/PdfImport.h"
#include "sources/SourceLocator.h"

#include <QButtonGroup>
#include <QFile>
#include <QHBoxLayout>
#include <QMouseEvent>
#include <QLabel>
#include <QPdfDocument>
#include <QPdfPageNavigator>
#include <QPdfSearchModel>
#include <QPdfView>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QSpinBox>
#include <QStackedWidget>
#include <QTextBlock>
#include <QToolButton>
#include <QVBoxLayout>

SourceView::SourceView(QWidget *parent)
    : QWidget(parent)
    , m_pdf(new QPdfDocument(this))
    , m_search(new QPdfSearchModel(this))
    , m_player(new PlayerBar)
{
    m_player->setVisible(false);
    connect(m_player, &PlayerBar::positionChanged, this, &SourceView::followPlayback);
    m_title = new QLabel;
    m_title->setTextFormat(Qt::PlainText);
    QFont tf = m_title->font();
    tf.setWeight(QFont::DemiBold);
    m_title->setFont(tf);
    // A long key gives way to the button beside it (cut at its end; the tooltip has it whole).
    m_title->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);

    m_page = new QSpinBox;
    m_page->setPrefix(tr("p. "));
    m_page->setKeyboardTracking(false);
    m_page->setToolTip(tr("Printed page number"));
    connect(m_page, &QSpinBox::valueChanged, this, [this](int printed) {
        if (!m_key.isEmpty())
            goToPdfPage(SourceLocator::pdfPageFor(printed, m_source.pageShift, m_pdf->pageCount()));
    });

    m_pdfButton = new QToolButton;
    m_pdfButton->setText(tr("Page"));
    m_textButton = new QToolButton;
    m_textButton->setText(tr("Text"));
    for (QToolButton *b : {m_pdfButton, m_textButton}) {
        b->setCheckable(true);
        b->setAutoRaise(true);
    }
    auto *group = new QButtonGroup(this);
    group->addButton(m_pdfButton);
    group->addButton(m_textButton);
    m_pdfButton->setChecked(true);
    connect(m_pdfButton, &QToolButton::clicked, this, [this] { showText(false); });
    connect(m_textButton, &QToolButton::clicked, this, [this] { showText(true); });

    m_fragmentButton = new QPushButton(tr("New fragment"));
    m_fragmentButton->setToolTip(tr("Save the selected text as a fragment of this source"));
    m_fragmentButton->setEnabled(false);
    connect(m_fragmentButton, &QPushButton::clicked, this, &SourceView::createFragment);

    // Two rows, so nothing is cut off in a panel of the usual width in any language:
    // the key with the button that acts on the selection, then how the source is shown.
    auto *titleRow = new QHBoxLayout;
    titleRow->setContentsMargins(8, 4, 8, 0);
    titleRow->addWidget(m_title, 1);
    titleRow->addWidget(m_fragmentButton);
    auto *bar = new QHBoxLayout;
    bar->setContentsMargins(8, 2, 8, 4);
    bar->addWidget(m_page);
    bar->addWidget(m_pdfButton);
    bar->addWidget(m_textButton);
    bar->addStretch(1);

    m_pdfView = new QPdfView;
    m_pdfView->setDocument(m_pdf);
    m_pdfView->setSearchModel(m_search);
    m_pdfView->setPageMode(QPdfView::PageMode::SinglePage);
    m_pdfView->setZoomMode(QPdfView::ZoomMode::FitToWidth);
    // With the page fitted to the width, a scroll bar that comes and goes changes the
    // width, the page's height and so the scroll bar again, endlessly at some panel
    // heights. A scroll bar that stays keeps the width still.
    m_pdfView->setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOn);
    m_pdfView->setFrameShape(QFrame::NoFrame);
    connect(m_pdfView->pageNavigator(), &QPdfPageNavigator::currentPageChanged, this, &SourceView::updateHeader);

    m_textView = new QPlainTextEdit;
    m_textView->setReadOnly(true);
    m_textView->setFrameShape(QFrame::NoFrame);
    m_textView->setTextInteractionFlags(Qt::TextSelectableByMouse | Qt::TextSelectableByKeyboard);
    m_textView->viewport()->installEventFilter(this);
    m_highlighter = new TranscriptHighlighter(nullptr);
    m_highlighter->setParent(this);
    connect(m_textView, &QPlainTextEdit::selectionChanged, this, [this] {
        m_fragmentButton->setEnabled(m_textView->textCursor().hasSelection());
    });
    connect(m_textView, &QPlainTextEdit::cursorPositionChanged, this, &SourceView::updateHeader);

    for (QWidget *w : {static_cast<QWidget *>(m_pdfView), static_cast<QWidget *>(m_textView)}) {
        w->setContextMenuPolicy(Qt::CustomContextMenu);
        connect(w, &QWidget::customContextMenuRequested, this, [this, w](const QPoint &pos) {
            if (!m_key.isEmpty())
                emit menuRequested(w->mapToGlobal(pos));
        });
    }

    m_empty = new QLabel(tr("No source open.\nImport a PDF from the Sources tab, or Ctrl+click a citation in the text."));
    m_empty->setAlignment(Qt::AlignCenter);
    m_empty->setWordWrap(true);
    m_empty->setForegroundRole(QPalette::PlaceholderText);

    m_stack = new QStackedWidget;
    m_stack->addWidget(m_empty);
    m_stack->addWidget(m_pdfView);
    m_stack->addWidget(m_textView);

    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(0);
    layout->addLayout(titleRow);
    layout->addLayout(bar);
    layout->addWidget(m_player);
    layout->addWidget(m_stack, 1);
    clear();
}

void SourceView::setProject(ProjectData *data, const QString &root)
{
    m_data = data;
    m_root = root;
    clear();
}

void SourceView::clear()
{
    m_key.clear();
    m_source = {};
    m_text.clear();
    m_pdf->close();
    m_highlighter->setDocument(nullptr);
    m_textView->clear();
    m_segments.clear();
    m_words.clear();
    m_playingSegment = -1;
    m_player->clear();
    m_player->setVisible(false);
    m_page->setVisible(true);
    m_pdfButton->setVisible(true);
    m_textButton->setVisible(true);
    m_title->setText(QString());
    m_page->setEnabled(false);
    m_pdfButton->setEnabled(false);
    m_textButton->setEnabled(false);
    m_fragmentButton->setEnabled(false);
    m_stack->setCurrentWidget(m_empty);
}

bool SourceView::load(const QString &key)
{
    if (key == m_key)
        return true;
    if (!m_data || !m_data->hasSource(key)) {
        emit message(tr("No source file for @%1. Import its PDF first.").arg(key));
        return false;
    }
    m_source = m_data->source(key);
    if (m_source.isInterview()) {
        m_key = key;
        m_pdf->close();
        reload();
        m_title->setText(m_source.label.isEmpty() ? key : QStringLiteral("%1 · %2").arg(key, m_source.label));
        m_title->setToolTip(m_title->text());
        m_page->setVisible(false);
        m_pdfButton->setVisible(false);
        m_textButton->setVisible(false);
        m_player->setVisible(true);
        m_player->setSource(m_root + u'/' + m_source.file);
        m_stack->setCurrentWidget(m_textView);
        m_fragmentButton->setVisible(true);
        return true;
    }
    m_page->setVisible(true);
    m_pdfButton->setVisible(true);
    m_textButton->setVisible(true);
    m_player->clear();
    m_player->setVisible(false);
    const QString pdfPath = m_root + u'/' + m_source.file;
    if (m_pdf->load(pdfPath) != QPdfDocument::Error::None) {
        emit message(tr("Cannot open %1").arg(pdfPath));
        return false;
    }
    m_key = key;
    m_search->setDocument(m_pdf);
    QFile f(m_root + u'/' + m_source.textFile);
    m_text = f.open(QIODevice::ReadOnly) ? QString::fromUtf8(f.readAll()) : QString();
    // \f becomes a line break: one character for one, so offsets stay the file's.
    QString shown = m_text;
    shown.replace(u'\f', u'\n');
    m_highlighter->setDocument(nullptr);
    m_textView->setPlainText(shown);

    m_title->setText(key);
    m_title->setToolTip(key);
    m_page->blockSignals(true);
    m_page->setRange(1 + m_source.pageShift, m_pdf->pageCount() + m_source.pageShift);
    m_page->blockSignals(false);
    m_page->setEnabled(true);
    m_pdfButton->setEnabled(true);
    m_textButton->setEnabled(!m_text.isEmpty());
    showText(m_textButton->isChecked() && !m_text.isEmpty());
    return true;
}

void SourceView::reload()
{
    if (!m_source.isInterview())
        return;
    QFile f(m_root + u'/' + m_source.textFile);
    m_text = f.open(QIODevice::ReadOnly) ? QString::fromUtf8(f.readAll()) : QString();
    m_segments = Transcript::parse(m_text);
    m_highlighter->setSpeakers(m_source.speakerLabels());
    const QColor t = palette().color(QPalette::Text), b = palette().color(QPalette::Base);
    m_highlighter->setQuietColor(QColor((t.red() + b.red() * 2) / 3, (t.green() + b.green() * 2) / 3, (t.blue() + b.blue() * 2) / 3));
    m_highlighter->setDocument(m_textView->document());
    m_words = Transcript::loadWords(Transcript::wordsPath(m_root + u'/' + m_source.textFile));
    const int pos = m_textView->textCursor().position();
    m_textView->setPlainText(m_text);
    QTextCursor c(m_textView->document());
    c.setPosition(qMin(pos, m_textView->document()->characterCount() - 1));
    m_textView->setTextCursor(c);
    m_playingSegment = -1;
}

bool SourceView::showTime(const QString &key, qint64 ms, const QString &quote)
{
    if (!load(key))
        return false;
    if (!m_source.isInterview())
        return showPage(key, -1, quote);
    const int si = Transcript::segmentAtTime(m_segments, ms);
    m_lastQuoteFound = false;
    if (si >= 0) {
        const auto &seg = m_segments.at(si);
        // Look for the quote from a little before the segment to a little after it.
        int from = m_segments.at(qMax(0, si - 2)).lineStart;
        const auto at = quote.isEmpty() ? QPair<int, int>{-1, -1}
                                        : Anchors::locate(m_text, quote, int(seg.textStart), true);
        if (at.first >= 0 && qAbs(at.first - from) < 4000) {
            selectTextRange(at.first, at.second);
            m_lastQuoteFound = true;
        } else {
            selectTextRange(int(seg.textStart), int(seg.textStart));
            if (!quote.isEmpty())
                emit message(tr("The quotation was not found near %1; showing that moment.").arg(Transcript::formatShort(ms)));
        }
    }
    m_player->seek(ms);
    followPlayback(ms);
    return true;
}

void SourceView::followPlayback(qint64 ms)
{
    if (!m_source.isInterview() || m_segments.isEmpty())
        return;
    const int si = Transcript::segmentAtTime(m_segments, ms);
    if (si == m_playingSegment)
        return;
    m_playingSegment = si;
    QList<QTextEdit::ExtraSelection> list;
    if (si >= 0) {
        QTextEdit::ExtraSelection sel;
        QColor bg = palette().color(QPalette::Highlight);
        bg.setAlphaF(0.16);
        sel.format.setBackground(bg);
        sel.cursor = QTextCursor(m_textView->document());
        sel.cursor.setPosition(int(m_segments.at(si).lineStart));
        sel.cursor.setPosition(int(m_segments.at(si).end), QTextCursor::KeepAnchor);
        list << sel;
        if (m_player->isPlaying() && m_player->follow()) {
            QTextCursor c(m_textView->document());
            c.setPosition(int(m_segments.at(si).lineStart));
            const QRect r = m_textView->cursorRect(c);
            if (r.top() < 0 || r.bottom() > m_textView->viewport()->height()) {
                const QTextCursor keep = m_textView->textCursor();
                m_textView->setTextCursor(c);
                m_textView->centerCursor();
                m_textView->setTextCursor(keep);
            }
        }
    }
    m_textView->setExtraSelections(list);
}

bool SourceView::eventFilter(QObject *watched, QEvent *event)
{
    if (watched == m_textView->viewport() && event->type() == QEvent::MouseButtonPress && m_source.isInterview()) {
        auto *me = static_cast<QMouseEvent *>(event);
        if (me->button() == Qt::LeftButton && (me->modifiers() & Qt::ControlModifier)) {
            const int pos = m_textView->cursorForPosition(me->position().toPoint()).position();
            m_player->playFrom(Transcript::timeAt(m_text, m_segments, m_words, pos, m_source.duration));
            return true;
        }
    }
    return QWidget::eventFilter(watched, event);
}

bool SourceView::hasSelection() const
{
    return !m_key.isEmpty() && m_stack->currentWidget() == m_textView && m_textView->textCursor().hasSelection();
}

ProjectData::Fragment SourceView::fragmentForSelection() const
{
    ProjectData::Fragment f;
    const QTextCursor c = m_textView->textCursor();
    f.source = m_key;
    f.start = c.selectionStart();
    f.end = c.selectionEnd();
    if (m_source.isInterview()) {
        f.quote = Anchors::quoteOf(m_text, f.start, f.end, true);
        f.timeStart = Transcript::timeAt(m_text, m_segments, m_words, f.start, m_source.duration);
        f.timeEnd = Transcript::timeAt(m_text, m_segments, m_words, f.end, m_source.duration);
        f.page = 0;
    } else {
        f.quote = m_text.mid(f.start, f.end - f.start).replace(u'\f', u' ').simplified();
        f.page = PdfImport::pageForOffset(m_text, f.start) + m_source.pageShift;
    }
    return f;
}

void SourceView::citedPlace(int *page, qint64 *time) const
{
    *page = 0;
    *time = -1;
    if (m_source.isInterview())
        *time = Transcript::timeAt(m_text, m_segments, m_words, m_textView->textCursor().selectionStart(), m_source.duration);
    else
        *page = currentPdfPage() + 1 + m_source.pageShift;
}

QString SourceView::selectedQuote() const
{
    return hasSelection() ? fragmentForSelection().quote : QString();
}

QString SourceView::fragmentFromSelection(QString *error)
{
    if (!m_data || !hasSelection())
        return {};
    ProjectData::Fragment f = fragmentForSelection();
    if (f.quote.isEmpty())
        return {};
    for (const ProjectData::Fragment &old : m_data->fragments(m_key))
        if (old.start == f.start && old.end == f.end)
            return old.id;
    if (!m_data->saveFragment(f, error))
        return {};
    return f.id;
}

void SourceView::showText(bool text)
{
    if (m_key.isEmpty() || m_source.isInterview())
        return;
    (text ? m_textButton : m_pdfButton)->setChecked(true);
    if (text) {
        // Keep the page: jump to the start of the current PDF page in the text.
        const int page = currentPdfPage();
        qsizetype pos = 0;
        for (int i = 0; i < page && pos >= 0; ++i) {
            pos = m_text.indexOf(u'\f', pos);
            if (pos >= 0)
                ++pos;
        }
        if (pos >= 0 && m_stack->currentWidget() != m_textView)
            selectTextRange(int(pos), int(pos));
        m_stack->setCurrentWidget(m_textView);
    } else {
        m_stack->setCurrentWidget(m_pdfView);
    }
    m_fragmentButton->setVisible(text);
    updateHeader();
}

int SourceView::currentPdfPage() const
{
    if (m_stack->currentWidget() == m_textView && !m_text.isEmpty())
        return PdfImport::pageForOffset(m_text, m_textView->textCursor().selectionStart()) - 1;
    return m_pdfView->pageNavigator()->currentPage();
}

void SourceView::goToPdfPage(int page)
{
    if (page < 0)
        return;
    m_pdfView->pageNavigator()->jump(page, QPointF(), m_pdfView->pageNavigator()->currentZoom());
    updateHeader();
}

void SourceView::updateHeader()
{
    if (m_key.isEmpty())
        return;
    m_page->blockSignals(true);
    m_page->setValue(currentPdfPage() + 1 + m_source.pageShift);
    m_page->blockSignals(false);
}

bool SourceView::showPage(const QString &key, int printedPage, const QString &quote)
{
    if (!load(key))
        return false;
    const auto hit = SourceLocator::locate(m_pdf, m_search, printedPage, m_source.pageShift, quote);
    m_lastQuoteFound = hit.quoteFound;
    if (hit.quoteFound) {
        m_search->setSearchString(hit.searched);
        m_pdfView->pageNavigator()->jump(hit.link);
    } else {
        m_search->setSearchString(QString());
        goToPdfPage(hit.pdfPage < 0 ? 0 : hit.pdfPage);
        if (!quote.isEmpty())
            emit message(tr("The quotation was not found near p. %1; showing the page.").arg(printedPage));
    }
    if (m_stack->currentWidget() == m_textView) {
        // In the text view, select the quote if it is there.
        const QString words = SourceLocator::searchPhrases(quote).value(0);
        const qsizetype at = words.isEmpty() ? -1 : m_text.indexOf(words);
        if (at >= 0)
            selectTextRange(int(at), int(at + words.size()));
        else
            showText(true);
    }
    updateHeader();
    return true;
}

bool SourceView::showFragment(const QString &fragmentId)
{
    if (!m_data)
        return false;
    const ProjectData::Fragment f = m_data->fragment(fragmentId);
    if (f.id.isEmpty() || !load(f.source))
        return false;
    if (m_source.isInterview()) {
        const auto at = Anchors::locate(m_text, f.quote, f.start, true);
        if (at.first >= 0)
            selectTextRange(at.first, at.second);
        m_player->seek(f.timeStart);
        followPlayback(f.timeStart);
        return true;
    }
    showText(true);
    selectTextRange(f.start, f.end);
    const auto hit = SourceLocator::locate(m_pdf, m_search, f.page, m_source.pageShift, f.quote);
    if (hit.quoteFound) {
        m_search->setSearchString(hit.searched);
        m_pdfView->pageNavigator()->jump(hit.link);
    } else {
        goToPdfPage(hit.pdfPage);
    }
    updateHeader();
    return true;
}

bool SourceView::selectRange(const QString &key, int start, int end)
{
    if (!load(key))
        return false;
    if (!m_source.isInterview())
        showText(true);
    selectTextRange(start, end);
    updateHeader();
    return true;
}

void SourceView::selectTextRange(int start, int end)
{
    QTextCursor c(m_textView->document());
    c.setPosition(qBound(0, start, m_textView->document()->characterCount() - 1));
    c.setPosition(qBound(0, end, m_textView->document()->characterCount() - 1), QTextCursor::KeepAnchor);
    m_textView->setTextCursor(c);
    m_textView->centerCursor();
}

void SourceView::createFragment()
{
    if (!m_data || m_key.isEmpty())
        return;
    if (!m_textView->textCursor().hasSelection())
        return;
    ProjectData::Fragment f = fragmentForSelection();
    QString error;
    if (!m_data->saveFragment(f, &error)) {
        emit message(error);
        return;
    }
    emit fragmentCreated(f.id);
    emit message(f.timeStart >= 0 ? tr("Fragment saved (%1)").arg(Transcript::formatShort(f.timeStart))
                                  : tr("Fragment saved (p. %1)").arg(f.page));
}
