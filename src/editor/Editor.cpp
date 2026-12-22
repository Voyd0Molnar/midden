// SPDX-License-Identifier: MPL-2.0
#include "Editor.h"
#include "claims/Claims.h"
#include "interviews/Transcript.h"

#include "ViMode.h"
#include "map/LinkGraph.h"
#include "spell/SpellChecker.h"

#include <KSyntaxHighlighting/Definition>
#include <KSyntaxHighlighting/Repository>
#include <KSyntaxHighlighting/SyntaxHighlighter>
#include <KSyntaxHighlighting/Theme>

#include <QMimeData>
#include <QApplication>
#include <QFontDatabase>
#include <QContextMenuEvent>
#include <QHelpEvent>
#include <QInputMethodEvent>
#include <QKeyEvent>
#include <QMenu>
#include <QMouseEvent>
#include <QPainter>
#include <QRegularExpression>
#include <QAbstractTextDocumentLayout>
#include <QTextBlock>
#include <QTimer>
#include <QToolTip>

#include <memory>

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
    m_spellTimer.setSingleShot(true);
    m_spellTimer.setInterval(200);
    connect(&m_spellTimer, &QTimer::timeout, this, &Editor::updateSpelling);
    connect(document(), &QTextDocument::contentsChange, this, [this](int position, int, int added) {
        m_typedAt = position + added;
        m_spellTimer.start();
    });
    connect(this, &QPlainTextEdit::cursorPositionChanged, this, [this] {
        if (textCursor().position() != m_typedAt) { // the word is left: it can be checked
            m_typedAt = -1;
            m_spellTimer.start();
        }
    });
    m_completion = new CompletionList(this);
    connect(m_completion, &CompletionList::accepted, this, &Editor::complete);
    connect(m_completion, &CompletionList::dismissed, this, [this] { m_completionDismissed = m_completionStart; });
    connect(this, &QPlainTextEdit::cursorPositionChanged, this, [this] { updateCompletion(false); });
    connect(m_vi, &ViMode::modeChanged, this, [this] { updateCompletion(false); });
    applyTheme();
    setMarkdown(true);
}

void Editor::setTextSize(int steps)
{
    steps = qBound(-4, steps, 24);
    if (steps == m_textSize)
        return;
    m_textSize = steps;
    setMonospace(m_mono);
}

void Editor::wheelEvent(QWheelEvent *event)
{
    if (event->modifiers() == Qt::ControlModifier && event->angleDelta().y() != 0) {
        setTextSize(m_textSize + (event->angleDelta().y() > 0 ? 1 : -1));
        event->accept();
        return;
    }
    QPlainTextEdit::wheelEvent(event);
}

void Editor::dragEnterEvent(QDragEnterEvent *event)
{
    if (event->mimeData()->hasUrls())
        event->ignore();
    else
        QPlainTextEdit::dragEnterEvent(event);
}

void Editor::dragMoveEvent(QDragMoveEvent *event)
{
    if (event->mimeData()->hasUrls())
        event->ignore();
    else
        QPlainTextEdit::dragMoveEvent(event);
}

void Editor::dropEvent(QDropEvent *event)
{
    if (event->mimeData()->hasUrls())
        event->ignore();
    else
        QPlainTextEdit::dropEvent(event);
}

void Editor::keyPressEvent(QKeyEvent *event)
{
    const int revision = document()->revision();
    QPlainTextEdit::keyPressEvent(event);
    if (document()->revision() != revision)
        updateCompletion(true);
}

void Editor::inputMethodEvent(QInputMethodEvent *event)
{
    QPlainTextEdit::inputMethodEvent(event);
    if (!event->commitString().isEmpty())
        updateCompletion(true);
}

void Editor::updateCompletion(bool typed)
{
    if (!typed && m_completion->isHidden())
        return;
    const QTextCursor c = textCursor();
    const bool writing = m_completions && m_markdown && !m_transcript && !isReadOnly() && !c.hasSelection()
        && (!m_vi->isEnabled() || m_vi->mode() == ViMode::Insert);
    static const QRegularExpression key(QStringLiteral("(?:^|[^\\p{L}\\p{N}.@/\\\\])@([\\p{L}\\p{N}_][\\p{L}\\p{N}_:.#$%&+?<>~/-]*|)$"));
    static const QRegularExpression link(QStringLiteral("\\[\\[([^\\[\\]|#]*)$"));
    const QString before = writing ? c.block().text().left(c.positionInBlock()) : QString();
    auto m = link.match(before);
    const bool links = m.hasMatch();
    if (!links)
        m = key.match(before);
    if (!m.hasMatch()) {
        m_completion->hide();
        m_completionStart = m_completionDismissed = -1;
        return;
    }
    const int start = c.block().position() + int(m.capturedStart(1));
    if (start == m_completionDismissed)
        return;
    m_completionDismissed = -1;
    if (start != m_completionStart || links != m_completionLinks || m_completion->isHidden()) {
        m_completionStart = start;
        m_completionLinks = links;
        m_completion->setItems(m_completions(links));
    }
    m_completion->filter(m.captured(1));
    QRect at = cursorRect();
    at.translate(viewport()->pos());
    m_completion->placeAt(at);
}

void Editor::complete(const QString &insert)
{
    m_completion->hide();
    QTextCursor c = textCursor();
    if (m_completionStart < 0 || insert.isEmpty() || c.position() < m_completionStart)
        return;
    const QTextBlock block = c.block();
    const QString line = block.text();
    int end = c.positionInBlock();
    // The rest of a name that is being changed goes too.
    const auto part = [&](QChar ch) {
        return m_completionLinks ? ch != u'[' && ch != u']' && ch != u'|' && ch != u'#'
                                 : ch.isLetterOrNumber() || QStringLiteral("_:.#$%&+?<>~/-").contains(ch);
    };
    int rest = end;
    while (rest < line.size() && part(line.at(rest)))
        ++rest;
    const qsizetype open = line.lastIndexOf(u'[', qMax(0, end - 1)), closed = line.lastIndexOf(u']', qMax(0, end - 1));
    const QString after = line.mid(rest);
    QString text = insert;
    int back = 0;
    int start = m_completionStart;
    if (m_completionLinks) {
        // Without its end the link runs to the end of the line: only what was typed is replaced.
        const bool ended = after.startsWith(QLatin1String("]]")) || after.startsWith(u'|') || after.startsWith(u'#');
        if (ended)
            end = rest;
        else
            text += QLatin1String("]]");
    } else {
        const bool inside = open >= 0 && open > closed;
        const qsizetype nextOpen = after.indexOf(u'['), nextClose = after.indexOf(u']');
        const bool ended = inside && nextClose >= 0 && (nextOpen < 0 || nextClose < nextOpen);
        // In closed brackets the letters after the cursor are the old key; in open ones they
        // are the text the citation is being written in front of.
        if (ended)
            end = rest;
        else { // "[@key|]": a page can be written at once
            text += u']';
            back = 1;
        }
        if (!inside) {
            text.prepend(QLatin1String("[@"));
            --start; // the "@" typed
        }
    }
    c.setPosition(start);
    c.setPosition(block.position() + end, QTextCursor::KeepAnchor);
    c.insertText(text);
    if (back)
        c.movePosition(QTextCursor::Left, QTextCursor::MoveAnchor, back);
    m_completionStart = -1;
    m_completionDismissed = -1;
    setTextCursor(c);
}

void Editor::setSpelling(SpellChecker *checker)
{
    if (m_spelling == checker)
        return;
    if (m_spelling)
        disconnect(m_spelling, nullptr, this, nullptr);
    m_spelling = checker;
    if (m_spelling)
        connect(m_spelling, &SpellChecker::changed, this, [this] { m_spellTimer.start(); });
    updateSpelling();
}

void Editor::updateSpelling()
{
    m_misspelled.clear();
    if (m_spelling && m_spelling->isAvailable()) {
        const auto kind = m_transcript ? Prose::Kind::Transcript : m_markdown ? Prose::Kind::Markdown : Prose::Kind::Plain;
        const int first = firstVisibleBlock().blockNumber();
        const int bottom = cursorForPosition(QPoint(viewport()->width(), viewport()->height())).position();
        // A paragraph longer than the screen: only its part in view.
        const int top = cursorForPosition(QPoint(0, 0)).position();
        const int typed = hasFocus() && textCursor().position() == m_typedAt ? m_typedAt : -1;
        Prose::State state;
        for (QTextBlock b = document()->begin(); b.isValid() && b.position() <= bottom; b = b.next()) {
            if (b.blockNumber() < first || b.length() > 100000) {
                Prose::skipLine(b.text(), &state, kind);
                continue;
            }
            for (const Prose::Word &w : m_spelling->mistakes(b.text(), &state, kind)) {
                const int start = b.position() + w.start, end = start + w.length;
                if (end >= top && start <= bottom && end != typed)
                    m_misspelled << QPair<int, int>{start, end};
            }
        }
    }
    updateExtraSelections();
}

void Editor::scrollContentsBy(int dx, int dy)
{
    QPlainTextEdit::scrollContentsBy(dx, dy);
    if (dy && m_spelling)
        m_spellTimer.start();
    if (dy && m_completion)
        m_completion->hide();
}

QMenu *Editor::buildMenu(const QPoint &viewportPos)
{
    QMenu *standard = createStandardContextMenu(viewportPos);
    auto *menu = new QMenu(this);
    const int at = cursorForPosition(viewportPos).position();
    if (m_spelling) {
        for (const auto &[start, end] : std::as_const(m_misspelled)) {
            if (at < start || at > end || end >= document()->characterCount())
                continue;
            QTextCursor c(document());
            c.setPosition(start);
            c.setPosition(end, QTextCursor::KeepAnchor);
            const QString word = c.selectedText();
            const QStringList words = m_spelling->suggestions(word);
            for (const QString &s : words) {
                QAction *a = menu->addAction(QString(s).replace(u'&', QLatin1String("&&")), this, [this, c, s]() mutable {
                    c.insertText(s);
                    setTextCursor(c);
                });
                QFont f = a->font();
                f.setBold(true);
                a->setFont(f);
            }
            if (words.isEmpty())
                menu->addAction(tr("No suggestions"))->setEnabled(false);
            menu->addAction(tr("Add “%1” to the project’s dictionary").arg(word), this, [this, word] { m_spelling->addWord(word); });
            menu->addSeparator();
            break;
        }
        QTextCursor c = cursorForPosition(viewportPos);
        c.select(QTextCursor::WordUnderCursor);
        const QString own = c.selectedText();
        if (!own.isEmpty() && m_spelling->isOwnWord(own)) {
            menu->addAction(tr("Remove “%1” from the project’s dictionary").arg(own), this,
                            [this, own] { m_spelling->removeWord(own); });
            menu->addSeparator();
        }
    }
    if (m_menuProvider) {
        const qsizetype before = menu->actions().size();
        m_menuProvider(menu, viewportPos);
        if (menu->actions().size() != before)
            menu->addSeparator();
    }
    const QList<QAction *> actions = standard->actions();
    for (QAction *a : actions) {
        a->setParent(menu);
        menu->addAction(a);
    }
    delete standard;
    return menu;
}

void Editor::contextMenuEvent(QContextMenuEvent *event)
{
    // Asked for with the keyboard: at the cursor, not where the mouse happens to be.
    const bool keyboard = event->reason() == QContextMenuEvent::Keyboard;
    const QPoint pos = keyboard ? cursorRect().center() : viewport()->mapFromGlobal(event->globalPos());
    if (!textCursor().hasSelection()) // what the menu inserts goes where it was opened
        setTextCursor(cursorForPosition(pos));
    std::unique_ptr<QMenu> menu(buildMenu(pos));
    menu->exec(keyboard ? viewport()->mapToGlobal(cursorRect().bottomLeft()) : event->globalPos());
    event->accept();
}

void Editor::toggleAround(const QString &before, const QString &after)
{
    QTextCursor c = textCursor();
    if (!c.hasSelection())
        return;
    const int start = c.selectionStart(), end = c.selectionEnd();
    QTextCursor around(document());
    around.setPosition(qMax<int>(0, start - int(before.size())));
    around.setPosition(qMin<int>(document()->characterCount() - 1, end + int(after.size())), QTextCursor::KeepAnchor);
    const QString inside = c.selectedText();
    int from = start + int(before.size());
    // "**bold**" is not italics with one mark taken away.
    const bool there = start >= before.size() && around.selectedText() == before + inside + after
        && !(before == QLatin1String("*") && around.selectionStart() > 0
             && document()->characterAt(around.selectionStart() - 1) == u'*');
    if (there) {
        around.insertText(inside);
        from = start - int(before.size());
    } else {
        c.insertText(before + inside + after);
    }
    c.setPosition(from);
    c.setPosition(from + int(inside.size()), QTextCursor::KeepAnchor);
    setTextCursor(c);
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
    const bool dark = palette().color(QPalette::Base).lightness() < 128;
    for (const auto &[start, end] : std::as_const(m_misspelled)) {
        if (end >= document()->characterCount())
            continue;
        QTextEdit::ExtraSelection sel;
        sel.format.setUnderlineStyle(QTextCharFormat::WaveUnderline);
        sel.format.setUnderlineColor(dark ? QColor(0xe0, 0x6c, 0x5c) : QColor(0xc0, 0x39, 0x2b));
        sel.cursor = QTextCursor(document());
        sel.cursor.setPosition(start);
        sel.cursor.setPosition(end, QTextCursor::KeepAnchor);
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
    m_mono = mono;
    QFont f = mono ? QFontDatabase::systemFont(QFontDatabase::FixedFont) : QApplication::font();
    if (f.pointSizeF() > 0)
        f.setPointSizeF(qMax(6.0, qMax(11.0, f.pointSizeF() * 1.15) + m_textSize));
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
    if (m_spelling)
        m_spellTimer.start();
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
