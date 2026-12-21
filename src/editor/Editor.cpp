// SPDX-License-Identifier: MPL-2.0
#include "Editor.h"
#include "claims/Claims.h"
#include "interviews/Transcript.h"

#include "ViMode.h"
#include "map/LinkGraph.h"

#include <KSyntaxHighlighting/Definition>
#include <KSyntaxHighlighting/Repository>
#include <KSyntaxHighlighting/SyntaxHighlighter>
#include <KSyntaxHighlighting/Theme>

#include <QMimeData>
#include <QApplication>
#include <QFontDatabase>
#include <QHelpEvent>
#include <QMouseEvent>
#include <QPainter>
#include <QRegularExpression>
#include <QAbstractTextDocumentLayout>
#include <QTextBlock>
#include <QTimer>
#include <QToolTip>

// Markdown highlighting plus citations: known keys in the link colour,
// unknown ones with a wavy underline.
class CitationHighlighter : public KSyntaxHighlighting::SyntaxHighlighter
{
public:
    using KSyntaxHighlighting::SyntaxHighlighter::SyntaxHighlighter;
    QSet<QString> knownKeys;
    QSet<QString> knownNotes;
    QSet<QString> knownClaims;
    QColor claimColor;
    bool transcript = false;
    QColor quiet;
    QStringList speakers;
    QColor linkColor;
    bool enabled = true;

protected:
    void highlightBlock(const QString &text) override
    {
        KSyntaxHighlighting::SyntaxHighlighter::highlightBlock(text);
        if (transcript) {
            TranscriptHighlighter::format(text, speakers, quiet,
                                          [this](int a, int n, const QTextCharFormat &f) { setFormat(a, n, f); });
            return;
        }
        if (!enabled)
            return;
        if (text.contains(QLatin1String("[["))) {
            for (const Links::WikiLink &l : Links::wikiLinks(text)) {
                static const QRegularExpression ext(QStringLiteral("\\.(md|markdown|txt)$"),
                                                    QRegularExpression::CaseInsensitiveOption);
                const QString claim = Claims::idFromTarget(l.target);
                if (!claim.isEmpty()) {
                    QTextCharFormat f;
                    QColor c = claimColor;
                    if (!knownClaims.contains(claim))
                        c.setAlphaF(0.55);
                    f.setForeground(c);
                    f.setFontWeight(QFont::DemiBold);
                    setFormat(int(l.start), int(l.end - l.start), f);
                    continue;
                }
                const QString name = QString(l.target).remove(ext).toLower();
                QTextCharFormat f;
                QColor c = linkColor;
                if (!knownNotes.contains(name))
                    c.setAlphaF(0.55); // not written yet: a click creates it
                f.setForeground(c);
                setFormat(int(l.start), int(l.end - l.start), f);
            }
        }
        if (!text.contains(u'@'))
            return;
        for (const Citations::Citation &c : Citations::parse(text)) {
            bool allKnown = true;
            for (const Citations::Item &i : c.items)
                allKnown = allKnown && knownKeys.contains(i.key);
            QTextCharFormat f;
            f.setForeground(linkColor);
            if (allKnown) {
                f.setFontUnderline(true);
                f.setUnderlineStyle(QTextCharFormat::DotLine);
            } else {
                f.setUnderlineStyle(QTextCharFormat::WaveUnderline);
                f.setUnderlineColor(QColor(0xc0, 0x39, 0x2b));
            }
            setFormat(int(c.start), int(c.end - c.start), f);
        }
    }
};

Editor::Editor(QWidget *parent)
    : QPlainTextEdit(parent)
    , m_repository(new KSyntaxHighlighting::Repository)
    , m_highlighter(new CitationHighlighter(document()))
    , m_vi(new ViMode(this, this))
{
    setFrameShape(QFrame::NoFrame);
    // A text loaded into a narrower editor than the last one may keep the old width.
    connect(document()->documentLayout(), &QAbstractTextDocumentLayout::documentSizeChanged, this,
            [this] { QTimer::singleShot(0, this, &Editor::fixStaleLayout); });
    setBackgroundRole(QPalette::Base); // the centring margins share the page colour
    setAutoFillBackground(true);
    setLineWrapMode(QPlainTextEdit::WidgetWidth);
    setTabStopDistance(fontMetrics().horizontalAdvance(QLatin1Char(' ')) * 4);
    setMonospace(false);
    setMouseTracking(true);
    m_stripeArea = new QWidget(this);
    m_stripeArea->setMouseTracking(true);
    m_stripeArea->installEventFilter(this);
    m_stripeArea->hide();
    connect(this, &QPlainTextEdit::updateRequest, m_stripeArea, [this] { m_stripeArea->update(); });
    applyTheme();
    setMarkdown(true);
}

void Editor::setTranscriptMode(bool on)
{
    if (m_transcript == on)
        return;
    m_transcript = on;
    m_highlighter->transcript = on;
    m_highlighter->rehighlight();
    if (!on) {
        m_stripes.clear();
        m_playStart = m_playEnd = -1;
        updateExtraSelections();
    }
    m_stripeArea->setVisible(on);
    updateMargins();
}

void Editor::setSpeakers(const QStringList &speakers)
{
    if (m_highlighter->speakers == speakers)
        return;
    m_highlighter->speakers = speakers;
    if (m_transcript)
        m_highlighter->rehighlight();
}

void Editor::setPlayingRange(int start, int end)
{
    if (start == m_playStart && end == m_playEnd)
        return;
    m_playStart = start;
    m_playEnd = end;
    updateExtraSelections();
}

void Editor::updateExtraSelections()
{
    QList<QTextEdit::ExtraSelection> list;
    if (m_playStart >= 0 && m_playEnd >= m_playStart) {
        QTextEdit::ExtraSelection sel;
        QColor bg = palette().color(QPalette::Highlight);
        bg.setAlphaF(0.16);
        sel.format.setBackground(bg);
        sel.cursor = QTextCursor(document());
        sel.cursor.setPosition(qMin(m_playStart, document()->characterCount() - 1));
        sel.cursor.setPosition(qMin(m_playEnd, document()->characterCount() - 1), QTextCursor::KeepAnchor);
        list << sel;
    }
    setExtraSelections(list);
}

void Editor::setStripes(const QList<Stripe> &stripes)
{
    m_stripes = stripes;
    std::stable_sort(m_stripes.begin(), m_stripes.end(), [](const Stripe &a, const Stripe &b) { return a.start < b.start; });
    m_stripeArea->update();
}

QList<int> Editor::stripeColumns() const
{
    // Overlapping passages go side by side.
    QList<int> column(m_stripes.size(), 0);
    QList<int> columnEnd;
    for (int i = 0; i < m_stripes.size(); ++i) {
        int c = 0;
        while (c < columnEnd.size() && columnEnd.at(c) > m_stripes.at(i).start)
            ++c;
        if (c == columnEnd.size())
            columnEnd << 0;
        columnEnd[c] = m_stripes.at(i).end;
        column[i] = c;
    }
    return column;
}

int Editor::stripeAt(const QPoint &areaPos) const
{
    const QList<int> columns = stripeColumns();
    const int w = m_stripeArea->width();
    for (int i = m_stripes.size() - 1; i >= 0; --i) {
        const Stripe &s = m_stripes.at(i);
        QTextCursor a(document()), b(document());
        a.setPosition(qBound(0, s.start, document()->characterCount() - 1));
        b.setPosition(qBound(0, s.end, document()->characterCount() - 1));
        const int top = cursorRect(a).top(), bottom = cursorRect(b).bottom();
        const int x = w - 6 - columns.at(i) * 7;
        if (areaPos.x() >= x - 6 && areaPos.x() <= x + 2 && areaPos.y() >= top && areaPos.y() <= bottom)
            return i;
    }
    return -1;
}

void Editor::paintStripes(QPaintEvent *)
{
    QPainter p(m_stripeArea);
    p.setRenderHint(QPainter::Antialiasing);
    const QList<int> columns = stripeColumns();
    const int w = m_stripeArea->width();
    const int h = m_stripeArea->height();
    for (int i = 0; i < m_stripes.size(); ++i) {
        const Stripe &s = m_stripes.at(i);
        QTextCursor a(document()), b(document());
        a.setPosition(qBound(0, s.start, document()->characterCount() - 1));
        b.setPosition(qBound(0, s.end, document()->characterCount() - 1));
        const int top = cursorRect(a).top() + 2, bottom = cursorRect(b).bottom() - 2;
        if (bottom < 0 || top > h)
            continue;
        const int x = w - 6 - columns.at(i) * 7;
        p.setPen(Qt::NoPen);
        p.setBrush(s.color);
        p.drawRoundedRect(QRectF(x - 4, top, 4, qMax(4, bottom - top)), 2, 2);
    }
}

bool Editor::eventFilter(QObject *watched, QEvent *event)
{
    if (watched == m_stripeArea) {
        switch (event->type()) {
        case QEvent::Paint:
            paintStripes(static_cast<QPaintEvent *>(event));
            return true;
        case QEvent::ToolTip: {
            auto *help = static_cast<QHelpEvent *>(event);
            const int i = stripeAt(help->pos());
            if (i >= 0)
                QToolTip::showText(help->globalPos(), m_stripes.at(i).label, m_stripeArea);
            else
                QToolTip::hideText();
            return true;
        }
        case QEvent::MouseButtonPress: {
            const int i = stripeAt(static_cast<QMouseEvent *>(event)->position().toPoint());
            if (i >= 0) {
                QTextCursor c(document());
                c.setPosition(m_stripes.at(i).start);
                c.setPosition(m_stripes.at(i).end, QTextCursor::KeepAnchor);
                setTextCursor(c);
                emit stripeClicked(m_stripes.at(i).id);
            }
            return true;
        }
        case QEvent::MouseMove: {
            const int i = stripeAt(static_cast<QMouseEvent *>(event)->position().toPoint());
            m_stripeArea->setCursor(i >= 0 ? Qt::PointingHandCursor : Qt::ArrowCursor);
            return false;
        }
        default:
            break;
        }
    }
    return QPlainTextEdit::eventFilter(watched, event);
}

Editor::~Editor()
{
    // Removing the highlighter re-lays out the document; nobody should hear about it now.
    document()->blockSignals(true);
    delete m_highlighter;
    delete m_repository;
}

void Editor::setMarkdown(bool markdown)
{
    m_markdown = markdown;
    m_highlighter->enabled = markdown;
    m_highlighter->setDefinition(markdown ? m_repository->definitionForName(QStringLiteral("Markdown"))
                                          : KSyntaxHighlighting::Definition());
    m_highlighter->rehighlight();
}

void Editor::setMonospace(bool mono)
{
    QFont f = mono ? QFontDatabase::systemFont(QFontDatabase::FixedFont) : QApplication::font();
    if (f.pointSizeF() > 0)
        f.setPointSizeF(qMax(11.0, f.pointSizeF() * 1.15));
    setFont(f);
    setTabStopDistance(fontMetrics().horizontalAdvance(QLatin1Char(' ')) * 4);
    updateMargins();
}

namespace {
QString withLineBreaks(QString raw)
{
    for (QChar &c : raw)
        if (c == QChar::ParagraphSeparator || c == QChar::LineSeparator || c == QChar(0xfdd0) || c == QChar(0xfdd1))
            c = u'\n';
    return raw;
}
} // namespace

QString Editor::toPlainText() const
{
    return withLineBreaks(document()->toRawText());
}

QMimeData *Editor::createMimeDataFromSelection() const
{
    auto *data = new QMimeData;
    data->setText(withLineBreaks(textCursor().selectedText()));
    return data;
}

int Editor::wordCount() const
{
    static const QRegularExpression word(QStringLiteral("[\\p{L}\\p{N}]+(?:['’-][\\p{L}\\p{N}]+)*"));
    int n = 0;
    auto it = word.globalMatch(toPlainText());
    while (it.hasNext()) {
        it.next();
        ++n;
    }
    return n;
}

void Editor::setKnownKeys(const QSet<QString> &keys)
{
    if (keys == m_highlighter->knownKeys)
        return;
    m_highlighter->knownKeys = keys;
    m_highlighter->rehighlight();
}

void Editor::setKnownNotes(const QSet<QString> &names)
{
    if (names == m_highlighter->knownNotes)
        return;
    m_highlighter->knownNotes = names;
    m_highlighter->rehighlight();
}

void Editor::setKnownClaims(const QSet<QString> &ids)
{
    if (ids == m_highlighter->knownClaims)
        return;
    m_highlighter->knownClaims = ids;
    m_highlighter->rehighlight();
}

bool Editor::noteLinkAt(const QPoint &viewportPos, QString *target) const
{
    if (!m_markdown)
        return false;
    const QTextCursor cur = cursorForPosition(viewportPos);
    const QTextBlock block = cur.block();
    Links::WikiLink l;
    if (!Links::wikiLinkAt(block.text(), cur.positionInBlock(), &l))
        return false;
    if (target)
        *target = l.target;
    return true;
}

void Editor::setCitationTooltip(std::function<QString(const Citations::Item &)> provider)
{
    m_tooltip = std::move(provider);
}

void Editor::insertAtCursor(const QString &text)
{
    QTextCursor c = textCursor();
    c.beginEditBlock();
    c.insertText(text);
    c.endEditBlock();
    setTextCursor(c);
}

bool Editor::itemAt(const QPoint &viewportPos, Citations::Item *item, QString *quote) const
{
    if (!m_markdown)
        return false;
    const QTextCursor cur = cursorForPosition(viewportPos);
    const QString text = toPlainText();
    const qsizetype pos = cur.position();
    Citations::Citation c;
    if (!Citations::citationAt(text, pos, &c))
        return false;
    // Which item: count the semicolons between the bracket and the position.
    const int index = int(text.mid(c.start, pos - c.start).count(u';'));
    *item = c.items.value(qMin(index, int(c.items.size()) - 1));
    if (quote)
        *quote = Citations::quoteBefore(text, c.start);
    return true;
}

bool Editor::event(QEvent *event)
{
    if (event->type() == QEvent::ToolTip && m_tooltip) {
        auto *help = static_cast<QHelpEvent *>(event);
        Citations::Item item;
        const QPoint vp = viewport()->mapFrom(this, help->pos());
        QString target;
        if (itemAt(vp, &item, nullptr)) {
            QToolTip::showText(help->globalPos(), m_tooltip(item), this);
        } else if (m_linkTooltip && noteLinkAt(vp, &target) && !m_linkTooltip(target).isEmpty()) {
            QToolTip::showText(help->globalPos(), m_linkTooltip(target), this);
        } else {
            QToolTip::hideText();
            event->ignore();
        }
        return true;
    }
    return QPlainTextEdit::event(event);
}

void Editor::mousePressEvent(QMouseEvent *event)
{
    if (event->button() == Qt::LeftButton && (event->modifiers() & Qt::ControlModifier)) {
        Citations::Item item;
        QString quote;
        QString note;
        if (m_transcript) {
            emit transcriptClicked(cursorForPosition(event->position().toPoint()).position());
            event->accept();
            return;
        }
        if (noteLinkAt(event->position().toPoint(), &note)) {
            emit noteLinkActivated(note);
            event->accept();
            return;
        }
        if (itemAt(event->position().toPoint(), &item, &quote)) {
            emit citationActivated(item, quote);
            event->accept();
            return;
        }
    }
    QPlainTextEdit::mousePressEvent(event);
}

void Editor::mouseMoveEvent(QMouseEvent *event)
{
    Citations::Item item;
    const bool over = (event->modifiers() & Qt::ControlModifier)
                      && (m_transcript || itemAt(event->position().toPoint(), &item, nullptr) || noteLinkAt(event->position().toPoint(), nullptr));
    viewport()->setCursor(over ? Qt::PointingHandCursor : Qt::IBeamCursor);
    QPlainTextEdit::mouseMoveEvent(event);
}

void Editor::resizeEvent(QResizeEvent *event)
{
    QPlainTextEdit::resizeEvent(event);
    updateMargins();
}

void Editor::changeEvent(QEvent *event)
{
    QPlainTextEdit::changeEvent(event);
    if (event->type() == QEvent::PaletteChange)
        applyTheme();
    if (event->type() == QEvent::FontChange)
        updateMargins();
}

void Editor::fixStaleLayout()
{
    // Text set while the editor was wider keeps that width in the layout (Qt only ever
    // grows it), so it would scroll sideways under the right margin. Lay it out again.
    if (lineWrapMode() != WidgetWidth || m_relayingOut)
        return;
    if (document()->documentLayout()->documentSize().width() <= viewport()->width() + 1)
        return;
    // Once per width: a word wider than a narrow editor stays wide whatever we do.
    if (m_relaidWidth == viewport()->width() && m_relaidBlocks == document()->blockCount())
        return;
    m_relaidWidth = viewport()->width();
    m_relaidBlocks = document()->blockCount();
    m_relayingOut = true;
    setLineWrapMode(NoWrap);
    setLineWrapMode(WidgetWidth);
    m_relayingOut = false;
}

void Editor::showEvent(QShowEvent *event)
{
    QPlainTextEdit::showEvent(event);
    fixStaleLayout();
}

void Editor::updateMargins()
{
    const int column = fontMetrics().averageCharWidth() * m_columnChars;
    const int side = qMax(24, (width() - column) / 2);
    if (viewportMargins().left() != side)
        setViewportMargins(side, 16, side, 16);
    fixStaleLayout();
    if (!m_stripeArea)
        return;
    const QRect cr = contentsRect();
    m_stripeArea->setGeometry(cr.left() + qMax(0, side - 40), cr.top() + 16, qMin(36, side), qMax(0, cr.height() - 32));
}

void Editor::applyTheme()
{
    const auto theme = m_repository->themeForPalette(palette());
    m_highlighter->setTheme(theme);
    m_highlighter->linkColor = palette().color(QPalette::Link);
    m_highlighter->claimColor = Claims::color(m_highlighter->linkColor);
    const QColor t = palette().color(QPalette::Text), b = palette().color(QPalette::Base);
    m_highlighter->quiet = QColor((t.red() + b.red() * 2) / 3, (t.green() + b.green() * 2) / 3, (t.blue() + b.blue() * 2) / 3);
    m_highlighter->rehighlight();
}
