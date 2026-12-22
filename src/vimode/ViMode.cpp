// SPDX-License-Identifier: MIT
// Copyright (c) 2026 MIDDEN contributors
#include "ViMode.h"

#include <QClipboard>
#include <QGuiApplication>
#include <QKeyEvent>
#include <QPlainTextEdit>
#include <QRegularExpression>
#include <QScrollBar>
#include <QTextBlock>
#include <QTextCursor>
#include <QTextDocument>

#include <climits>

namespace {

bool isWordChar(QChar c) { return c.isLetterOrNumber() || c == u'_'; }
bool isBlank(QChar c) { return c == u' ' || c == u'\t'; }
const QString kClosers = QStringLiteral(")]\"'”»’");

QString transformCase(const QString &op, const QString &s)
{
    if (op == QLatin1String("gu") || op == QLatin1String("u"))
        return s.toLower();
    if (op == QLatin1String("gU") || op == QLatin1String("U"))
        return s.toUpper();
    QString out = s; // toggle
    for (QChar &c : out)
        c = c.isUpper() ? c.toLower() : c.toUpper();
    return out;
}

bool isCaseOp(const QString &op)
{
    return op == QLatin1String("gu") || op == QLatin1String("gU") || op == QLatin1String("g~");
}

} // namespace

ViMode::ViMode(QPlainTextEdit *edit, QObject *parent)
    : QObject(parent)
    , m_edit(edit)
{
    connect(edit->document(), &QTextDocument::contentsChanged, this, [this] { m_textValid = false; });
    connect(edit, &QPlainTextEdit::cursorPositionChanged, this, [this] {
        // A mouse click may put the cursor after the last character; vi never does.
        if (!m_enabled || m_adjusting || m_mode != Normal)
            return;
        QTextCursor c = m_edit->textCursor();
        if (c.hasSelection())
            return;
        const int q = clampNormal(c.position());
        if (q != c.position()) {
            m_adjusting = true;
            c.setPosition(q);
            m_edit->setTextCursor(c);
            m_adjusting = false;
        }
    });
}

ViMode::~ViMode() = default;

void ViMode::setEnabled(bool on)
{
    if (on == m_enabled)
        return;
    m_enabled = on;
    m_pending.clear();
    m_commandLine.clear();
    if (on) {
        m_edit->installEventFilter(this);
        setMode(Normal);
        setPosition(position());
    } else {
        m_edit->removeEventFilter(this);
        m_edit->setCursorWidth(1);
        emit commandLineChanged(QString());
        emit pendingKeysChanged(QString());
        emit modeChanged(Insert);
    }
}

// ---------------------------------------------------------------- keys

QStringList ViMode::tokenize(const QString &keys)
{
    static const QStringList known = {
        QStringLiteral("<Esc>"), QStringLiteral("<CR>"), QStringLiteral("<BS>"), QStringLiteral("<Del>"),
        QStringLiteral("<Tab>"), QStringLiteral("<Left>"), QStringLiteral("<Right>"), QStringLiteral("<Up>"),
        QStringLiteral("<Down>"), QStringLiteral("<Home>"), QStringLiteral("<End>"),
        QStringLiteral("<PageUp>"), QStringLiteral("<PageDown>"), QStringLiteral("<lt>")};
    static const QRegularExpression ctrl(QStringLiteral("^<C-[a-z\\[]>$"));
    QStringList out;
    for (int i = 0; i < keys.size();) {
        if (keys.at(i) == u'<') {
            const int j = keys.indexOf(u'>', i);
            if (j > i) {
                const QString name = keys.mid(i, j - i + 1);
                if (known.contains(name) || ctrl.match(name).hasMatch()) {
                    if (name == QLatin1String("<lt>"))
                        out << QStringLiteral("<");
                    else if (name == QLatin1String("<C-[>"))
                        out << QStringLiteral("<Esc>");
                    else
                        out << name;
                    i = j + 1;
                    continue;
                }
            }
        }
        out << QString(keys.at(i));
        ++i;
    }
    return out;
}

QString ViMode::tokenFor(QKeyEvent *e)
{
    const int key = e->key();
#ifdef Q_OS_MACOS
    const bool ctrl = e->modifiers() & Qt::MetaModifier; // the physical Control key
#else
    const bool ctrl = e->modifiers() & Qt::ControlModifier;
#endif
    if (key == Qt::Key_Escape)
        return QStringLiteral("<Esc>");
    if (ctrl) {
        if (key == Qt::Key_BracketLeft)
            return QStringLiteral("<Esc>");
        if (key >= Qt::Key_A && key <= Qt::Key_Z)
            return QStringLiteral("<C-%1>").arg(QChar(u'a' + (key - Qt::Key_A)));
        return {};
    }
    switch (key) {
    case Qt::Key_Return:
    case Qt::Key_Enter: return QStringLiteral("<CR>");
    case Qt::Key_Backspace: return QStringLiteral("<BS>");
    case Qt::Key_Delete: return QStringLiteral("<Del>");
    case Qt::Key_Tab: return QStringLiteral("<Tab>");
    case Qt::Key_Left: return QStringLiteral("<Left>");
    case Qt::Key_Right: return QStringLiteral("<Right>");
    case Qt::Key_Up: return QStringLiteral("<Up>");
    case Qt::Key_Down: return QStringLiteral("<Down>");
    case Qt::Key_Home: return QStringLiteral("<Home>");
    case Qt::Key_End: return QStringLiteral("<End>");
    case Qt::Key_PageUp: return QStringLiteral("<PageUp>");
    case Qt::Key_PageDown: return QStringLiteral("<PageDown>");
    default: break;
    }
    const QString t = e->text();
    if (!t.isEmpty() && t.at(0).isPrint())
        return t;
    return {};
}

const QStringList &ViMode::controlKeys()
{
    static const QStringList keys = {QStringLiteral("<C-r>"), QStringLiteral("<C-d>"),
                                     QStringLiteral("<C-u>"), QStringLiteral("<C-f>"),
                                     QStringLiteral("<C-b>"), QStringLiteral("<C-e>"),
                                     QStringLiteral("<C-y>")};
    return keys;
}

bool ViMode::takes(const QKeySequence &key)
{
    if (key.isEmpty())
        return false;
    QKeyEvent e(QEvent::KeyPress, key[0].key(), key[0].keyboardModifiers());
    const QString t = tokenFor(&e);
    return controlKeys().contains(t) || t == QLatin1String("<Esc>");
}

bool ViMode::eventFilter(QObject *watched, QEvent *event)
{
    if (!m_enabled || watched != m_edit)
        return false;
    const QStringList &ctrlKeys = controlKeys();
    switch (event->type()) {
    case QEvent::ShortcutOverride: {
        auto *ke = static_cast<QKeyEvent *>(event);
        const QString t = tokenFor(ke);
        if (t.isEmpty())
            return false;
        const bool claim = m_mode == Insert
            ? t == QLatin1String("<Esc>")
            : (t == QLatin1String("<Esc>") || ctrlKeys.contains(t) || !t.startsWith(QLatin1String("<C-")));
        if (claim) {
            ke->accept();
            return true;
        }
        return false;
    }
    case QEvent::KeyPress: {
        auto *ke = static_cast<QKeyEvent *>(event);
        const QString t = tokenFor(ke);
        if (t.isEmpty())
            return false;
        if (m_mode == Insert) {
            if (t == QLatin1String("<Esc>")) {
                processToken(t, false);
                return true;
            }
            m_changeTokens << t; // the widget inserts it; we remember it for '.' and counts
            return false;
        }
        if (t.startsWith(QLatin1String("<C-")) && !ctrlKeys.contains(t))
            return false;
        processToken(t, false);
        return true;
    }
    case QEvent::InputMethod:
        return m_mode != Insert; // no composed text outside insert mode
    default:
        return false;
    }
}

void ViMode::feed(const QString &keys)
{
    for (const QString &t : tokenize(keys))
        processToken(t, true);
}

void ViMode::processToken(const QString &token, bool synthetic)
{
    if (m_mode == Insert) {
        if (token == QLatin1String("<Esc>")) {
            leaveInsert();
            return;
        }
        if (synthetic) {
            m_changeTokens << token;
            handleInsertToken(token);
        }
        return;
    }
    if (m_mode == CommandLine) {
        handleCommandLineToken(token);
        return;
    }

    m_pending << token;
    const QStringList keys = m_pending;
    const bool visual = m_mode == Visual || m_mode == VisualLine;
    m_commandIsChange = false;
    const Result r = visual ? executeVisual(keys) : executePending();
    if (r != Result::More)
        m_pending.clear();
    if (r == Result::Done && !visual) {
        if (m_mode == Insert) {
            m_changeRepeatable = m_commandIsChange && !m_replaying;
            m_changeTokens = m_changeRepeatable ? keys : QStringList();
            m_insertStartToken = m_changeTokens.size();
        } else if (m_commandIsChange && !m_replaying) {
            m_lastChange = keys;
        }
    } else if (r == Result::Done && m_mode == Insert) {
        m_changeRepeatable = false; // visual changes are not repeatable with '.'
        m_changeTokens.clear();
        m_insertStartToken = 0;
    }
    emit pendingKeysChanged(m_pending.join(QString()));
    updateCursorShape();
}

void ViMode::handleInsertToken(const QString &token)
{
    QTextCursor c = m_edit->textCursor();
    if (token == QLatin1String("<BS>"))
        c.deletePreviousChar();
    else if (token == QLatin1String("<Del>"))
        c.deleteChar();
    else if (token == QLatin1String("<CR>"))
        c.insertText(QStringLiteral("\n"));
    else if (token == QLatin1String("<Tab>"))
        c.insertText(QStringLiteral("\t"));
    else if (token == QLatin1String("<Left>"))
        c.movePosition(QTextCursor::Left);
    else if (token == QLatin1String("<Right>"))
        c.movePosition(QTextCursor::Right);
    else if (token == QLatin1String("<Up>"))
        c.movePosition(QTextCursor::Up);
    else if (token == QLatin1String("<Down>"))
        c.movePosition(QTextCursor::Down);
    else if (token.size() == 1 || !token.startsWith(u'<'))
        c.insertText(token);
    m_textValid = false;
    m_adjusting = true;
    m_edit->setTextCursor(c);
    m_adjusting = false;
}

void ViMode::handleCommandLineToken(const QString &token)
{
    auto finish = [this] {
        setMode(Normal);
        emit commandLineChanged(QString());
    };
    if (token == QLatin1String("<Esc>")) {
        m_commandLine.clear();
        finish();
        setPosition(position());
        return;
    }
    if (token == QLatin1String("<CR>")) {
        const QString cmd = m_commandLine;
        const QChar prefix = m_commandPrefix;
        m_commandLine.clear();
        finish();
        if (prefix == u':') {
            runExCommand(cmd);
        } else {
            if (!cmd.isEmpty()) {
                m_lastSearch = cmd;
                m_lastSearchForward = prefix == u'/';
            }
            search(m_lastSearch, m_lastSearchForward, position());
        }
        return;
    }
    if (token == QLatin1String("<BS>")) {
        if (m_commandLine.isEmpty()) {
            finish();
            setPosition(position());
            return;
        }
        m_commandLine.chop(1);
    } else if (token == QLatin1String("<C-u>")) {
        m_commandLine.clear();
    } else if (token.size() == 1 || !token.startsWith(u'<')) {
        m_commandLine += token;
    }
    emit commandLineChanged(m_commandPrefix + m_commandLine);
}

// ---------------------------------------------------------------- normal mode

bool ViMode::parseCount(const QStringList &keys, int &i, int &count)
{
    const int start = i;
    count = 0;
    while (i < keys.size() && keys.at(i).size() == 1 && keys.at(i).at(0).isDigit()
           && keys.at(i).at(0).unicode() < 128 && !(i == start && keys.at(i) == QLatin1String("0"))) {
        count = qMin(count * 10 + keys.at(i).at(0).digitValue(), 100000);
        ++i;
    }
    return i > start;
}

ViMode::Result ViMode::executePending()
{
    const QStringList k = m_pending;
    int i = 0;
    QString reg;
    if (k.at(0) == QLatin1String("\"")) {
        if (k.size() < 3)
            return Result::More;
        reg = k.at(1);
        i = 2;
    }
    int count1 = 0;
    const bool hasCount1 = parseCount(k, i, count1);
    if (i >= k.size())
        return Result::More;
    const int count = hasCount1 ? qMax(1, count1) : 1;
    const QString c = k.at(i);
    const int pos = position();
    const QString t = text();
    const int n = t.size();
    QTextDocument *doc = m_edit->document();
    const auto change = [this] { m_commandIsChange = true; };

    // --- entering insert mode
    if (c == QLatin1String("i")) {
        change();
        enterInsert(pos, count);
        return Result::Done;
    }
    if (c == QLatin1String("a")) {
        change();
        enterInsert(isBlankLine(pos) ? pos : qMin(pos + 1, blockEnd(pos)), count);
        return Result::Done;
    }
    if (c == QLatin1String("I")) {
        change();
        int p = blockStart(pos);
        while (p < blockEnd(pos) && isBlank(t.at(p)))
            ++p;
        enterInsert(p, count);
        return Result::Done;
    }
    if (c == QLatin1String("A")) {
        change();
        enterInsert(blockEnd(pos), count);
        return Result::Done;
    }
    if (c == QLatin1String("o") || c == QLatin1String("O")) {
        change();
        const int at = c == QLatin1String("o") ? blockEnd(pos) : blockStart(pos);
        QTextCursor cur(doc);
        cur.setPosition(at);
        cur.insertText(QStringLiteral("\n"));
        m_textValid = false;
        enterInsert(c == QLatin1String("o") ? at + 1 : at, count);
        m_insertRepeatPrefix = {QStringLiteral("<CR>")};
        return Result::Done;
    }

    // --- small edits
    if (c == QLatin1String("x") || c == QLatin1String("s")) {
        change();
        const int e = qMin(pos + count, blockEnd(pos));
        if (e > pos)
            applyOperator(c == QLatin1String("x") ? QStringLiteral("d") : QStringLiteral("c"), pos, e, false, reg);
        else if (c == QLatin1String("s"))
            enterInsert(pos);
        return Result::Done;
    }
    if (c == QLatin1String("X")) {
        change();
        const int s = qMax(blockStart(pos), pos - count);
        if (s < pos)
            applyOperator(QStringLiteral("d"), s, pos, false, reg);
        return Result::Done;
    }
    if (c == QLatin1String("D") || c == QLatin1String("C")) {
        change();
        int p = pos;
        for (int j = 1; j < count; ++j) {
            const int e = blockEnd(p);
            if (e >= n)
                break;
            p = e + 1;
        }
        const int e = blockEnd(p);
        if (e > pos)
            applyOperator(c == QLatin1String("D") ? QStringLiteral("d") : QStringLiteral("c"), pos, e, false, reg);
        else if (c == QLatin1String("C"))
            enterInsert(pos);
        if (c == QLatin1String("D"))
            setPosition(position());
        return Result::Done;
    }
    if (c == QLatin1String("S") || c == QLatin1String("Y")) {
        if (c == QLatin1String("S"))
            change();
        int p = pos;
        for (int j = 1; j < count; ++j) {
            const int e = blockEnd(p);
            if (e >= n)
                break;
            p = e + 1;
        }
        applyOperator(c == QLatin1String("S") ? QStringLiteral("c") : QStringLiteral("y"), pos, p, true, reg);
        return Result::Done;
    }
    if (c == QLatin1String("r")) {
        if (i + 1 >= k.size())
            return Result::More;
        const QString ch = k.at(i + 1);
        if (ch == QLatin1String("<Esc>"))
            return Result::Done;
        if (pos + count > blockEnd(pos))
            return Result::Fail;
        change();
        QTextCursor cur(doc);
        cur.beginEditBlock();
        cur.setPosition(pos);
        cur.setPosition(pos + count, QTextCursor::KeepAnchor);
        if (ch == QLatin1String("<CR>"))
            cur.insertText(QStringLiteral("\n"));
        else if (ch.size() == 1)
            cur.insertText(ch.repeated(count));
        cur.endEditBlock();
        m_textValid = false;
        setPosition(ch == QLatin1String("<CR>") ? pos + 1 : pos + count - 1);
        return Result::Done;
    }
    if (c == QLatin1String("J")) {
        change();
        const int lines = qMax(2, count);
        QTextCursor cur(doc);
        cur.beginEditBlock();
        int p = pos;
        int joinAt = -1;
        for (int j = 1; j < lines; ++j) {
            const QString tt = text();
            const int e = blockEnd(p);
            if (e >= tt.size())
                break;
            int q = e + 1;
            while (q < tt.size() && isBlank(tt.at(q)))
                ++q;
            const bool nextEmpty = q >= tt.size() || tt.at(q) == u'\n';
            const bool endsSpace = e > blockStart(e) && isBlank(tt.at(e - 1));
            const QString sep = (nextEmpty || endsSpace || (q < tt.size() && tt.at(q) == u')'))
                ? QString() : QStringLiteral(" ");
            cur.setPosition(e);
            cur.setPosition(q, QTextCursor::KeepAnchor);
            cur.insertText(sep);
            m_textValid = false;
            joinAt = e;
            p = e;
        }
        cur.endEditBlock();
        if (joinAt >= 0)
            setPosition(joinAt);
        return Result::Done;
    }
    if (c == QLatin1String("~")) {
        const int e = qMin(pos + count, blockEnd(pos));
        if (e <= pos)
            return Result::Done;
        change();
        QTextCursor cur(doc);
        cur.setPosition(pos);
        cur.setPosition(e, QTextCursor::KeepAnchor);
        cur.insertText(transformCase(QStringLiteral("~"), t.mid(pos, e - pos)));
        m_textValid = false;
        setPosition(qMin(e, blockEnd(e) - 1));
        return Result::Done;
    }
    if (c == QLatin1String("p") || c == QLatin1String("P")) {
        change();
        paste(c == QLatin1String("P"), count, reg);
        return Result::Done;
    }

    // --- history
    if (c == QLatin1String("u") || c == QLatin1String("<C-r>")) {
        for (int j = 0; j < count; ++j) {
            if (c == QLatin1String("u")) {
                if (!doc->isUndoAvailable())
                    break;
                m_edit->undo();
            } else {
                if (!doc->isRedoAvailable())
                    break;
                m_edit->redo();
            }
        }
        m_textValid = false;
        QTextCursor cur = m_edit->textCursor();
        cur.clearSelection();
        m_adjusting = true;
        m_edit->setTextCursor(cur);
        m_adjusting = false;
        setPosition(cur.position());
        return Result::Done;
    }
    if (c == QLatin1String(".")) {
        if (m_lastChange.isEmpty() || m_replaying)
            return Result::Done;
        const QStringList saved = m_pending;
        const QStringList change = m_lastChange;
        m_pending.clear();
        m_replaying = true;
        for (int j = 0; j < count; ++j)
            for (const QString &tok : change)
                processToken(tok, true);
        m_replaying = false;
        m_pending = saved;
        return Result::Done;
    }

    // --- modes
    if (c == QLatin1String("v")) {
        enterVisual(Visual);
        return Result::Done;
    }
    if (c == QLatin1String("V")) {
        enterVisual(VisualLine);
        return Result::Done;
    }
    if (c == QLatin1String(":") || c == QLatin1String("/") || c == QLatin1String("?")) {
        m_commandPrefix = c.at(0);
        m_commandLine.clear();
        setMode(CommandLine);
        emit commandLineChanged(c);
        return Result::Done;
    }

    // --- search
    if (c == QLatin1String("n") || c == QLatin1String("N")) {
        const bool forward = (c == QLatin1String("n")) == m_lastSearchForward;
        for (int j = 0; j < count; ++j)
            if (!search(m_lastSearch, forward, position()))
                break;
        return Result::Done;
    }
    if (c == QLatin1String("*") || c == QLatin1String("#")) {
        if (n == 0 || !isWordChar(t.at(qMin(pos, n - 1))))
            return Result::Fail;
        int s = pos, e = pos;
        while (s > 0 && isWordChar(t.at(s - 1)))
            --s;
        while (e < n && isWordChar(t.at(e)))
            ++e;
        m_lastSearch = QStringLiteral("\\b%1\\b").arg(QRegularExpression::escape(t.mid(s, e - s)));
        m_lastSearchForward = c == QLatin1String("*");
        search(m_lastSearch, m_lastSearchForward, m_lastSearchForward ? pos : s);
        return Result::Done;
    }

    // --- scrolling
    if (c == QLatin1String("z")) {
        if (i + 1 >= k.size())
            return Result::More;
        const QString z = k.at(i + 1);
        if (z == QLatin1String("z") || z == QLatin1String("."))
            m_edit->centerCursor();
        else if (z == QLatin1String("t") || z == QLatin1String("<CR>") || z == QLatin1String("b")
                 || z == QLatin1String("-"))
            m_edit->ensureCursorVisible();
        else
            return Result::Fail;
        return Result::Done;
    }
    if (c == QLatin1String("<C-d>") || c == QLatin1String("<C-u>") || c == QLatin1String("<C-f>")
        || c == QLatin1String("<C-b>") || c == QLatin1String("<PageDown>") || c == QLatin1String("<PageUp>")) {
        const int pageLines = qMax(1, m_edit->viewport()->height() / qMax(1, m_edit->fontMetrics().lineSpacing()));
        const bool half = c == QLatin1String("<C-d>") || c == QLatin1String("<C-u>");
        const bool down = c == QLatin1String("<C-d>") || c == QLatin1String("<C-f>") || c == QLatin1String("<PageDown>");
        const int lines = (half ? qMax(1, pageLines / 2) : pageLines) * (down ? 1 : -1);
        setPosition(verticalMove(pos, lines, true));
        return Result::Done;
    }
    if (c == QLatin1String("<C-e>") || c == QLatin1String("<C-y>")) {
        auto *bar = m_edit->verticalScrollBar();
        bar->setValue(bar->value() + (c == QLatin1String("<C-e>") ? count : -count));
        return Result::Done;
    }

    // --- operators
    QString op;
    int j = i + 1;
    if (c == QLatin1String("d") || c == QLatin1String("c") || c == QLatin1String("y")) {
        op = c;
    } else if (c == QLatin1String("g")) {
        if (i + 1 >= k.size())
            return Result::More;
        const QString g2 = k.at(i + 1);
        if (g2 == QLatin1String("u") || g2 == QLatin1String("U") || g2 == QLatin1String("~")) {
            op = c + g2;
            j = i + 2;
        }
    }
    if (!op.isEmpty()) {
        if (j >= k.size())
            return Result::More;
        int count2 = 0;
        const bool hasCount2 = parseCount(k, j, count2);
        if (j >= k.size())
            return Result::More;
        const int total = count * (hasCount2 ? qMax(1, count2) : 1);
        const bool hasCount = hasCount1 || hasCount2;
        if (op != QLatin1String("y"))
            change();

        // doubled operator: dd, cc, yy, guu, gUU, g~~ (and gugu ...)
        const QString last = op.right(1);
        bool linewiseDouble = k.at(j) == last;
        if (!linewiseDouble && op.size() == 2 && k.at(j) == QLatin1String("g")) {
            if (j + 1 >= k.size())
                return Result::More;
            linewiseDouble = k.at(j + 1) == last;
        }
        if (linewiseDouble) {
            int p = pos;
            for (int l = 1; l < total; ++l) {
                const int e = blockEnd(p);
                if (e >= n)
                    break;
                p = e + 1;
            }
            applyOperator(op, pos, p, true, reg);
            return Result::Done;
        }
        if (k.at(j) == QLatin1String("i") || k.at(j) == QLatin1String("a")) {
            int s = 0, e = 0;
            bool lw = false;
            const Result r = parseTextObject(k, j, total, s, e, lw);
            if (r != Result::Done)
                return r;
            applyOperator(op, s, e, lw, reg);
            return Result::Done;
        }
        Motion m;
        const Result r = parseMotion(k, j, total, hasCount, true, op, m);
        if (r != Result::Done)
            return r;
        if (m.kind == MotionKind::Exclusive && m.target > pos && m.target == blockStart(m.target)
            && lineNumber(m.target) > lineNumber(pos)) {
            // vim's rule for exclusive motions ending in column 0 (":help o_v"):
            // the end moves back to the previous line, and the motion becomes
            // linewise when it started at or before the first non-blank.
            if (pos <= firstNonBlank(pos))
                applyOperator(op, pos, m.target - 1, true, reg);
            else
                applyOperator(op, pos, m.target - 1, false, reg);
        } else if (m.kind == MotionKind::Linewise) {
            applyOperator(op, qMin(pos, m.target), qMax(pos, m.target), true, reg);
        } else {
            const int s = qMin(pos, m.target);
            int e = qMax(pos, m.target);
            if (m.kind == MotionKind::Inclusive)
                e = qMin(e + 1, n);
            if (e > s)
                applyOperator(op, s, e, false, reg);
            else if (op == QLatin1String("c"))
                enterInsert(s);
        }
        return Result::Done;
    }

    // --- plain motion
    Motion m;
    const Result r = parseMotion(k, i, count, hasCount1, false, QString(), m);
    if (r != Result::Done)
        return r;
    setPosition(m.target);
    return Result::Done;
}

ViMode::Result ViMode::parseMotion(const QStringList &keys, int &i, int count, bool hasCount, bool forOperator,
                                   const QString &op, Motion &out)
{
    const QString c = keys.at(i);
    const int pos = position();
    const QString t = text();
    const int n = t.size();
    QTextDocument *doc = m_edit->document();
    bool keepColumn = false;
    auto done = [&](int target, MotionKind kind) {
        out.target = qBound(0, target, n);
        out.kind = kind;
        ++i;
        if (!keepColumn)
            m_desiredColumn = -1;
        return Result::Done;
    };
    auto lineFirst = [&](int line) {
        line = qBound(0, line, doc->blockCount() - 1);
        return firstNonBlank(lineStartByNumber(line));
    };

    if (c == QLatin1String("h") || c == QLatin1String("<Left>") || c == QLatin1String("<BS>"))
        return done(qMax(blockStart(pos), pos - count), MotionKind::Exclusive);
    if (c == QLatin1String("l") || c == QLatin1String("<Right>") || c == QLatin1String(" ")) {
        const int e = blockEnd(pos);
        const int limit = forOperator ? e : qMax(blockStart(pos), e - 1);
        return done(qMin(limit, pos + count), MotionKind::Exclusive);
    }
    if (c == QLatin1String("j") || c == QLatin1String("<Down>") || c == QLatin1String("k")
        || c == QLatin1String("<Up>")) {
        const bool down = c == QLatin1String("j") || c == QLatin1String("<Down>");
        const int line = lineNumber(pos);
        if (forOperator && ((down && line + count >= doc->blockCount()) || (!down && line - count < 0)))
            return Result::Fail;
        keepColumn = true;
        return done(verticalMove(pos, down ? count : -count, false), MotionKind::Linewise);
    }
    if (c == QLatin1String("<CR>") || c == QLatin1String("+") || c == QLatin1String("-")) {
        const int line = lineNumber(pos) + (c == QLatin1String("-") ? -count : count);
        return done(lineFirst(line), MotionKind::Linewise);
    }
    if (c == QLatin1String("0") || c == QLatin1String("<Home>"))
        return done(blockStart(pos), MotionKind::Exclusive);
    if (c == QLatin1String("^"))
        return done(firstNonBlank(pos), MotionKind::Exclusive);
    if (c == QLatin1String("$") || c == QLatin1String("<End>")) {
        int p = pos;
        for (int j = 1; j < count; ++j) {
            const int e = blockEnd(p);
            if (e >= n)
                break;
            p = e + 1;
        }
        const int s = blockStart(p), e = blockEnd(p);
        const Result r = e > s ? done(e - 1, MotionKind::Inclusive) : done(e, MotionKind::Exclusive);
        m_desiredColumn = INT_MAX;
        return r;
    }
    if (c == QLatin1String("w") || c == QLatin1String("W")) {
        const bool big = c == QLatin1String("W");
        if (op == QLatin1String("c") && pos < n && charClass(pos, big) != 0) {
            // "cw" changes to the end of the word, like "ce"
            int p = pos;
            for (int j = 0; j < count; ++j) {
                if (j == 0) {
                    const int cls = charClass(p, big);
                    while (p + 1 < n && charClass(p + 1, big) == cls)
                        ++p;
                } else {
                    p = wordEndForward(p, big);
                }
            }
            return done(p, MotionKind::Inclusive);
        }
        int p = pos;
        for (int j = 0; j < count; ++j)
            p = wordForward(p, big, forOperator && j == count - 1);
        return done(p, MotionKind::Exclusive);
    }
    if (c == QLatin1String("e") || c == QLatin1String("E")) {
        int p = pos;
        for (int j = 0; j < count; ++j)
            p = wordEndForward(p, c == QLatin1String("E"));
        return done(p, MotionKind::Inclusive);
    }
    if (c == QLatin1String("b") || c == QLatin1String("B")) {
        int p = pos;
        for (int j = 0; j < count; ++j)
            p = wordBackward(p, c == QLatin1String("B"));
        return done(p, MotionKind::Exclusive);
    }
    if (c == QLatin1String("g")) {
        if (i + 1 >= keys.size())
            return Result::More;
        const QString g2 = keys.at(i + 1);
        ++i;
        if (g2 == QLatin1String("g"))
            return done(lineFirst(hasCount ? count - 1 : 0), MotionKind::Linewise);
        if (g2 == QLatin1String("e") || g2 == QLatin1String("E")) {
            int p = pos;
            for (int j = 0; j < count; ++j)
                p = wordEndBackward(p, g2 == QLatin1String("E"));
            return done(p, MotionKind::Inclusive);
        }
        if (g2 == QLatin1String("j") || g2 == QLatin1String("k") || g2 == QLatin1String("<Down>")
            || g2 == QLatin1String("<Up>")) {
            const bool down = g2 == QLatin1String("j") || g2 == QLatin1String("<Down>");
            return done(verticalMove(pos, down ? count : -count, true), MotionKind::Exclusive);
        }
        if (g2 == QLatin1String("_")) {
            int e = blockEnd(pos);
            const int s = blockStart(pos);
            while (e > s && t.at(e - 1).isSpace())
                --e;
            return done(qMax(s, e - 1), MotionKind::Inclusive);
        }
        return Result::Fail;
    }
    if (c == QLatin1String("G"))
        return done(lineFirst(hasCount ? count - 1 : doc->blockCount() - 1), MotionKind::Linewise);
    if (c == QLatin1String("H") || c == QLatin1String("M") || c == QLatin1String("L")) {
        const int h = m_edit->viewport()->height();
        const int y = c == QLatin1String("H") ? 1 : c == QLatin1String("M") ? h / 2 : h - 2;
        return done(firstNonBlank(m_edit->cursorForPosition(QPoint(1, y)).position()), MotionKind::Linewise);
    }

    // f/t/F/T, ; and ,
    QString findCmd;
    QString findChar;
    bool repeat = false;
    if (c == QLatin1String("f") || c == QLatin1String("F") || c == QLatin1String("t") || c == QLatin1String("T")) {
        if (i + 1 >= keys.size())
            return Result::More;
        findChar = keys.at(i + 1);
        if (findChar.size() != 1)
            return Result::Fail;
        findCmd = c;
        m_lastFind = c + findChar;
        ++i;
    } else if (c == QLatin1String(";") || c == QLatin1String(",")) {
        if (m_lastFind.size() != 2)
            return Result::Fail;
        findCmd = m_lastFind.left(1);
        findChar = m_lastFind.mid(1);
        repeat = true;
        if (c == QLatin1String(",")) {
            static const QHash<QString, QString> flip = {{QStringLiteral("f"), QStringLiteral("F")},
                                                         {QStringLiteral("F"), QStringLiteral("f")},
                                                         {QStringLiteral("t"), QStringLiteral("T")},
                                                         {QStringLiteral("T"), QStringLiteral("t")}};
            findCmd = flip.value(findCmd);
        }
    }
    if (!findCmd.isEmpty()) {
        const QChar ch = findChar.at(0);
        const int s = blockStart(pos), e = blockEnd(pos);
        const bool forward = findCmd == QLatin1String("f") || findCmd == QLatin1String("t");
        const bool till = findCmd == QLatin1String("t") || findCmd == QLatin1String("T");
        int p = pos;
        for (int j = 0; j < count; ++j) {
            int q = p + (forward ? 1 : -1);
            if (till && repeat && j == 0)
                q += forward ? 1 : -1; // don't get stuck right before the same character
            while (q >= s && q < e && t.at(q) != ch)
                q += forward ? 1 : -1;
            if (q < s || q >= e)
                return Result::Fail;
            p = q;
        }
        if (till)
            p += forward ? -1 : 1;
        return done(p, forward ? MotionKind::Inclusive : MotionKind::Exclusive);
    }

    if (c == QLatin1String("%")) {
        if (hasCount) {
            const int line = (count * doc->blockCount() + 99) / 100 - 1;
            return done(lineFirst(line), MotionKind::Linewise);
        }
        const int p = matchBracket(pos);
        if (p < 0)
            return Result::Fail;
        return done(p, MotionKind::Inclusive);
    }
    if (c == QLatin1String("}") || c == QLatin1String("{")) {
        int p = pos;
        for (int j = 0; j < count; ++j)
            p = c == QLatin1String("}") ? paragraphForward(p) : paragraphBackward(p);
        return done(p, MotionKind::Exclusive);
    }
    if (c == QLatin1String(")") || c == QLatin1String("(")) {
        int p = pos;
        for (int j = 0; j < count; ++j) {
            if (c == QLatin1String(")")) {
                const QList<int> starts = sentenceStarts(blockStart(p), n);
                int next = n;
                for (int s : starts)
                    if (s > p) {
                        next = s;
                        break;
                    }
                p = next;
            } else {
                const int from = paragraphBackward(paragraphBackward(p));
                const QList<int> starts = sentenceStarts(from, p);
                int prev = 0;
                for (int s : starts)
                    if (s < p)
                        prev = s;
                p = prev;
            }
        }
        return done(p, MotionKind::Exclusive);
    }
    return Result::Fail;
}

ViMode::Result ViMode::parseTextObject(const QStringList &keys, int &i, int count, int &start, int &end,
                                       bool &linewise)
{
    if (i + 1 >= keys.size())
        return Result::More;
    const bool inner = keys.at(i) == QLatin1String("i");
    const QString obj = keys.at(i + 1);
    const int pos = position();
    const QString t = text();
    const int n = t.size();
    linewise = false;
    i += 2;
    if (n == 0)
        return Result::Fail;

    if (obj == QLatin1String("w") || obj == QLatin1String("W")) {
        const bool big = obj == QLatin1String("W");
        const int bs = blockStart(pos), be = blockEnd(pos);
        if (be == bs)
            return Result::Fail;
        const int p = qMin(pos, be - 1);
        int s = p, e = p;
        for (int j = 0; j < count; ++j) {
            if (e >= be)
                break;
            const int cls = charClass(e, big);
            if (j == 0)
                while (s > bs && charClass(s - 1, big) == cls)
                    --s;
            while (e < be && charClass(e, big) == cls)
                ++e;
            if (!inner && cls != 0) {
                // "aw": take the trailing blanks too
                while (e < be && isBlank(t.at(e)))
                    ++e;
            }
        }
        if (!inner && e > s && !isBlank(t.at(e - 1))) {
            // no trailing blanks: take the leading ones instead
            while (s > bs && isBlank(t.at(s - 1)))
                --s;
        }
        start = s;
        end = e;
        return Result::Done;
    }
    if (obj == QLatin1String("s")) {
        int ps = t.lastIndexOf(QStringLiteral("\n\n"), qMax(0, pos - 1));
        ps = ps < 0 ? 0 : ps + 2;
        int pe = t.indexOf(QStringLiteral("\n\n"), pos);
        pe = pe < 0 ? n : pe;
        const QList<int> starts = sentenceStarts(ps, pe);
        if (starts.isEmpty())
            return Result::Fail;
        int k = 0;
        for (int j = 0; j < starts.size(); ++j)
            if (starts.at(j) <= pos)
                k = j;
        const int last = qMin(k + count - 1, int(starts.size()) - 1);
        start = starts.at(k);
        int e = last + 1 < starts.size() ? starts.at(last + 1) : pe;
        if (inner)
            while (e > start && t.at(e - 1).isSpace())
                --e;
        end = e;
        return Result::Done;
    }
    if (obj == QLatin1String("p")) {
        linewise = true;
        const int s0 = blockStart(pos);
        const bool blank = isBlankLine(s0);
        int a = s0;
        while (a > 0 && isBlankLine(blockStart(a - 1)) == blank)
            a = blockStart(a - 1);
        auto runEnd = [&](int from, bool wantBlank) {
            int b = from; // start of a line inside the run; returns the start of its last line
            while (true) {
                const int e = blockEnd(b);
                if (e >= n)
                    return b;
                const int next = e + 1;
                if (next >= n && !wantBlank)
                    return b;
                if (isBlankLine(next) != wantBlank)
                    return b;
                b = next;
            }
        };
        int b = runEnd(s0, blank);
        for (int j = 1; j < count; ++j) {
            const int e = blockEnd(b);
            if (e >= n)
                break;
            b = runEnd(e + 1, isBlankLine(e + 1));
        }
        if (!inner) {
            const int e = blockEnd(b);
            if (e < n && isBlankLine(e + 1) != blank) {
                b = runEnd(e + 1, !blank);
            } else {
                while (a > 0 && isBlankLine(blockStart(a - 1)) != blank)
                    a = blockStart(a - 1);
            }
        }
        start = a;
        end = b;
        return Result::Done;
    }
    if (obj == QLatin1String("\"") || obj == QLatin1String("'") || obj == QLatin1String("`")) {
        const QChar q = obj.at(0);
        const int bs = blockStart(pos), be = blockEnd(pos);
        QList<int> quotes;
        for (int p = bs; p < be; ++p)
            if (t.at(p) == q && (p == bs || t.at(p - 1) != u'\\'))
                quotes << p;
        for (int j = 0; j + 1 < quotes.size(); j += 2) {
            if (pos <= quotes.at(j + 1)) {
                start = inner ? quotes.at(j) + 1 : quotes.at(j);
                end = inner ? quotes.at(j + 1) : quotes.at(j + 1) + 1;
                return Result::Done;
            }
        }
        return Result::Fail;
    }
    static const QHash<QString, QPair<QChar, QChar>> brackets = {
        {QStringLiteral("("), {u'(', u')'}}, {QStringLiteral(")"), {u'(', u')'}}, {QStringLiteral("b"), {u'(', u')'}},
        {QStringLiteral("["), {u'[', u']'}}, {QStringLiteral("]"), {u'[', u']'}},
        {QStringLiteral("{"), {u'{', u'}'}}, {QStringLiteral("}"), {u'{', u'}'}}, {QStringLiteral("B"), {u'{', u'}'}},
        {QStringLiteral("<"), {u'<', u'>'}}, {QStringLiteral(">"), {u'<', u'>'}}};
    if (brackets.contains(obj)) {
        const auto pair = brackets.value(obj);
        int o = 0, cl = 0;
        int p = pos;
        for (int j = 0; j < count; ++j) {
            if (!findEnclosing(p, pair.first, pair.second, o, cl))
                return Result::Fail;
            p = o > 0 ? o - 1 : -1;
            if (j + 1 < count && p < 0)
                return Result::Fail;
        }
        start = inner ? o + 1 : o;
        end = inner ? cl : cl + 1;
        return Result::Done;
    }
    return Result::Fail;
}

// ---------------------------------------------------------------- visual mode

ViMode::Result ViMode::executeVisual(const QStringList &k)
{
    int i = 0;
    QString reg;
    if (k.at(0) == QLatin1String("\"")) {
        if (k.size() < 3)
            return Result::More;
        reg = k.at(1);
        i = 2;
    }
    int count = 0;
    const bool hasCount = parseCount(k, i, count);
    if (i >= k.size())
        return Result::More;
    count = hasCount ? qMax(1, count) : 1;
    const QString c = k.at(i);
    const int n = text().size();

    if (c == QLatin1String("<Esc>") || (c == QLatin1String("v") && m_mode == Visual)
        || (c == QLatin1String("V") && m_mode == VisualLine)) {
        leaveVisual();
        return Result::Done;
    }
    if (c == QLatin1String("v") || c == QLatin1String("V")) {
        setMode(c == QLatin1String("v") ? Visual : VisualLine);
        updateVisualSelection();
        return Result::Done;
    }
    if (c == QLatin1String("o")) {
        std::swap(m_visualAnchor, m_visualCursor);
        updateVisualSelection();
        return Result::Done;
    }

    const int lo = qMin(m_visualAnchor, m_visualCursor);
    const int hi = qMax(m_visualAnchor, m_visualCursor);
    const bool lw = m_mode == VisualLine;
    const int charEnd = qMin(hi + 1, n);

    auto apply = [&](const QString &op, bool forceLinewise) {
        leaveVisual();
        if (lw || forceLinewise)
            applyOperator(op, lo, hi, true, reg);
        else
            applyOperator(op, lo, charEnd, false, reg);
    };
    if (c == QLatin1String("d") || c == QLatin1String("x") || c == QLatin1String("<Del>")) {
        apply(QStringLiteral("d"), false);
        return Result::Done;
    }
    if (c == QLatin1String("X") || c == QLatin1String("D")) {
        apply(QStringLiteral("d"), true);
        return Result::Done;
    }
    if (c == QLatin1String("c") || c == QLatin1String("s")) {
        apply(QStringLiteral("c"), false);
        return Result::Done;
    }
    if (c == QLatin1String("C") || c == QLatin1String("S") || c == QLatin1String("R")) {
        apply(QStringLiteral("c"), true);
        return Result::Done;
    }
    if (c == QLatin1String("y")) {
        apply(QStringLiteral("y"), false);
        return Result::Done;
    }
    if (c == QLatin1String("Y")) {
        apply(QStringLiteral("y"), true);
        return Result::Done;
    }
    if (c == QLatin1String("~") || c == QLatin1String("u") || c == QLatin1String("U")) {
        apply(c == QLatin1String("~") ? QStringLiteral("g~") : QStringLiteral("g") + c, false);
        return Result::Done;
    }
    if (c == QLatin1String("J")) {
        const int lines = qMax(2, lineNumber(hi) - lineNumber(lo) + 1);
        leaveVisual();
        setPosition(lo);
        m_pending = {QString::number(lines), QStringLiteral("J")};
        executePending();
        m_pending.clear();
        return Result::Done;
    }
    if (c == QLatin1String("p") || c == QLatin1String("P")) {
        const Register saved = readRegister(reg);
        apply(QStringLiteral("d"), false);
        const Register deleted = m_register;
        m_register = saved;
        paste(!(lw && position() >= text().size()), 1, QString());
        m_register = deleted;
        return Result::Done;
    }
    if (c == QLatin1String(":")) {
        leaveVisual();
        m_commandPrefix = u':';
        m_commandLine.clear();
        setMode(CommandLine);
        emit commandLineChanged(c);
        return Result::Done;
    }
    if (c == QLatin1String("i") || c == QLatin1String("a")) {
        int s = 0, e = 0;
        bool tlw = false;
        const Result r = parseTextObject(k, i, count, s, e, tlw);
        if (r != Result::Done)
            return r;
        if (e <= s)
            return Result::Fail;
        m_visualAnchor = s;
        m_visualCursor = e - 1;
        if (tlw && m_mode == Visual)
            setMode(VisualLine);
        updateVisualSelection();
        return Result::Done;
    }
    Motion m;
    const Result r = parseMotion(k, i, count, hasCount, false, QString(), m);
    if (r != Result::Done)
        return r;
    m_visualCursor = qMin(m.target, qMax(0, n - 1));
    updateVisualSelection();
    return Result::Done;
}

void ViMode::enterVisual(Mode visualMode)
{
    m_visualAnchor = m_visualCursor = position();
    setMode(visualMode);
    updateVisualSelection();
}

void ViMode::leaveVisual()
{
    const int p = m_visualCursor;
    setMode(Normal);
    QTextCursor cur = m_edit->textCursor();
    cur.setPosition(qBound(0, p, text().size()));
    m_adjusting = true;
    m_edit->setTextCursor(cur);
    m_adjusting = false;
}

void ViMode::updateVisualSelection()
{
    const int n = text().size();
    const int a = m_visualAnchor, c = m_visualCursor;
    int s = qMin(a, c), e = qMax(a, c) + 1;
    if (m_mode == VisualLine) {
        s = blockStart(s);
        e = blockEnd(qMax(a, c));
        if (e < n)
            e += 1;
    }
    e = qMin(e, n);
    QTextCursor cur = m_edit->textCursor();
    if (c >= a) {
        cur.setPosition(s);
        cur.setPosition(e, QTextCursor::KeepAnchor);
    } else {
        cur.setPosition(e);
        cur.setPosition(s, QTextCursor::KeepAnchor);
    }
    m_adjusting = true;
    m_edit->setTextCursor(cur);
    m_adjusting = false;
    m_edit->ensureCursorVisible();
}

// ---------------------------------------------------------------- actions

void ViMode::applyOperator(const QString &op, int start, int end, bool linewise, const QString &reg)
{
    const QString t = text();
    const int n = t.size();
    QTextCursor cur(m_edit->document());

    if (linewise) {
        const int s = blockStart(start);
        const int e = blockEnd(end);
        const QString content = t.mid(s, e - s) + QStringLiteral("\n");
        if (op == QLatin1String("y")) {
            writeRegister(reg, content, true);
            if (blockStart(position()) != s)
                setPosition(firstNonBlank(s));
            return;
        }
        if (op == QLatin1String("d")) {
            writeRegister(reg, content, true);
            int ds = s, de = e;
            if (de < n)
                de += 1;
            else if (ds > 0)
                ds -= 1;
            cur.beginEditBlock();
            cur.setPosition(ds);
            cur.setPosition(de, QTextCursor::KeepAnchor);
            cur.removeSelectedText();
            cur.endEditBlock();
            m_textValid = false;
            setPosition(firstNonBlank(qMin(ds, text().size())));
            return;
        }
        if (op == QLatin1String("c")) {
            writeRegister(reg, content, true);
            cur.setPosition(s);
            cur.setPosition(e, QTextCursor::KeepAnchor);
            cur.removeSelectedText();
            m_textValid = false;
            enterInsert(s);
            return;
        }
        if (isCaseOp(op)) {
            cur.setPosition(s);
            cur.setPosition(e, QTextCursor::KeepAnchor);
            cur.insertText(transformCase(op, t.mid(s, e - s)));
            m_textValid = false;
            setPosition(firstNonBlank(s));
        }
        return;
    }

    if (end <= start)
        return;
    const QString content = t.mid(start, end - start);
    if (op == QLatin1String("y")) {
        writeRegister(reg, content, false);
        setPosition(start);
        return;
    }
    if (op == QLatin1String("d") || op == QLatin1String("c")) {
        writeRegister(reg, content, false);
        cur.setPosition(start);
        cur.setPosition(end, QTextCursor::KeepAnchor);
        cur.removeSelectedText();
        m_textValid = false;
        if (op == QLatin1String("c"))
            enterInsert(start);
        else
            setPosition(start);
        return;
    }
    if (isCaseOp(op)) {
        cur.setPosition(start);
        cur.setPosition(end, QTextCursor::KeepAnchor);
        cur.insertText(transformCase(op, content));
        m_textValid = false;
        setPosition(start);
    }
}

void ViMode::enterInsert(int pos, int count)
{
    setMode(Insert);
    m_insertCount = qMax(1, count);
    m_insertRepeatPrefix.clear();
    QTextCursor cur = m_edit->textCursor();
    cur.clearSelection();
    cur.setPosition(qBound(0, pos, text().size()));
    m_adjusting = true;
    m_edit->setTextCursor(cur);
    m_adjusting = false;
}

void ViMode::leaveInsert()
{
    const QStringList inserted = m_changeTokens.mid(m_insertStartToken);
    for (int j = 1; j < m_insertCount; ++j) {
        for (const QString &t : m_insertRepeatPrefix)
            handleInsertToken(t);
        for (const QString &t : inserted)
            handleInsertToken(t);
    }
    m_insertCount = 1;
    m_insertRepeatPrefix.clear();
    if (m_changeRepeatable && !m_replaying)
        m_lastChange = m_changeTokens + QStringList{QStringLiteral("<Esc>")};
    m_changeRepeatable = false;
    m_changeTokens.clear();
    m_insertStartToken = 0;

    int p = m_edit->textCursor().position();
    if (p > blockStart(p))
        --p;
    setMode(Normal);
    setPosition(p);
}

void ViMode::paste(bool before, int count, const QString &reg)
{
    const Register r = readRegister(reg);
    if (r.text.isEmpty())
        return;
    QString payload;
    for (int j = 0; j < count; ++j)
        payload += r.text;
    const int pos = position();
    QTextCursor cur(m_edit->document());
    cur.beginEditBlock();
    if (r.linewise) {
        if (!payload.endsWith(u'\n'))
            payload += u'\n';
        if (before) {
            const int s = blockStart(pos);
            cur.setPosition(s);
            cur.insertText(payload);
            cur.endEditBlock();
            m_textValid = false;
            setPosition(firstNonBlank(s));
        } else {
            const int e = blockEnd(pos);
            if (e >= text().size()) {
                cur.setPosition(e);
                cur.insertText(QStringLiteral("\n") + payload.chopped(1));
            } else {
                cur.setPosition(e + 1);
                cur.insertText(payload);
            }
            cur.endEditBlock();
            m_textValid = false;
            setPosition(firstNonBlank(e + 1));
        }
        return;
    }
    const int at = before ? pos : (isBlankLine(pos) ? pos : qMin(pos + 1, blockEnd(pos)));
    cur.setPosition(at);
    cur.insertText(payload);
    cur.endEditBlock();
    m_textValid = false;
    setPosition(at + payload.size() - 1);
}

void ViMode::writeRegister(const QString &reg, const QString &text, bool linewise)
{
    if (reg == QLatin1String("_"))
        return;
    m_register = {text, linewise};
    if (reg == QLatin1String("+") || reg == QLatin1String("*")) {
        if (auto *cb = QGuiApplication::clipboard())
            cb->setText(text);
    }
}

ViMode::Register ViMode::readRegister(const QString &reg) const
{
    if (reg == QLatin1String("+") || reg == QLatin1String("*")) {
        const QString s = QGuiApplication::clipboard() ? QGuiApplication::clipboard()->text() : QString();
        return {s, s.endsWith(u'\n')};
    }
    return m_register;
}

void ViMode::runExCommand(const QString &cmd)
{
    const QString c = cmd.trimmed();
    if (c.isEmpty())
        return;
    static const QRegularExpression lineRe(QStringLiteral("^\\d+$"));
    if (lineRe.match(c).hasMatch()) {
        const int line = qBound(0, c.toInt() - 1, m_edit->document()->blockCount() - 1);
        setPosition(firstNonBlank(lineStartByNumber(line)));
        return;
    }
    if (c == QLatin1String("w") || c == QLatin1String("write")) {
        emit writeRequested();
        return;
    }
    if (c == QLatin1String("q") || c == QLatin1String("quit") || c == QLatin1String("q!")
        || c == QLatin1String("quit!")) {
        emit quitRequested();
        return;
    }
    if (c == QLatin1String("wq") || c == QLatin1String("x") || c == QLatin1String("wq!") || c == QLatin1String("x!")) {
        emit writeRequested();
        emit quitRequested();
        return;
    }
    if (c == QLatin1String("noh") || c == QLatin1String("nohlsearch"))
        return;

    // :s/pattern/replacement/flags and :%s/...
    const bool whole = c.startsWith(QLatin1String("%s"));
    if ((whole || c.startsWith(u's')) && c.size() > (whole ? 2 : 1)) {
        const int at = whole ? 2 : 1;
        const QChar delim = c.at(at);
        if (!delim.isLetterOrNumber() && !delim.isSpace()) {
            QStringList parts{QString()};
            for (int p = at + 1; p < c.size(); ++p) {
                const QChar ch = c.at(p);
                if (ch == u'\\' && p + 1 < c.size() && c.at(p + 1) == delim) {
                    parts.last() += delim;
                    ++p;
                } else if (ch == delim) {
                    parts << QString();
                } else {
                    parts.last() += ch;
                }
            }
            const QString pattern = parts.value(0).isEmpty() ? m_lastSearch : parts.value(0);
            const QString replacement = parts.value(1);
            const QString flags = parts.value(2);
            if (pattern.isEmpty()) {
                emit message(tr("No previous search pattern"));
                return;
            }
            QRegularExpression::PatternOptions opts = QRegularExpression::UseUnicodePropertiesOption;
            if (flags.contains(u'i'))
                opts |= QRegularExpression::CaseInsensitiveOption;
            QRegularExpression re(pattern, opts);
            if (!re.isValid())
                re = QRegularExpression(QRegularExpression::escape(pattern), opts);
            const bool global = flags.contains(u'g');

            const QString t = text();
            const int pos = position();
            const int s = whole ? 0 : blockStart(pos);
            const int e = whole ? t.size() : blockEnd(pos);
            const QString region = t.mid(s, e - s);

            auto expand = [&](const QRegularExpressionMatch &m) {
                QString out;
                for (int p = 0; p < replacement.size(); ++p) {
                    const QChar ch = replacement.at(p);
                    if (ch == u'\\' && p + 1 < replacement.size()) {
                        const QChar nx = replacement.at(++p);
                        if (nx.isDigit())
                            out += m.captured(nx.digitValue());
                        else if (nx == u'n')
                            out += u'\n';
                        else if (nx == u't')
                            out += u'\t';
                        else
                            out += nx;
                    } else if (ch == u'&') {
                        out += m.captured(0);
                    } else {
                        out += ch;
                    }
                }
                return out;
            };

            QString result;
            int last = 0;
            int replaced = 0;
            // line by line, so that without 'g' only the first match per line changes
            int lineStart = 0;
            while (lineStart <= region.size()) {
                int lineEnd = region.indexOf(u'\n', lineStart);
                if (lineEnd < 0)
                    lineEnd = region.size();
                int from = lineStart;
                while (from <= lineEnd) {
                    const QRegularExpressionMatch m = re.match(region, from);
                    if (!m.hasMatch() || m.capturedStart() > lineEnd
                        || (m.capturedEnd() > lineEnd && m.capturedStart() == lineEnd))
                        break;
                    result += region.mid(last, m.capturedStart() - last) + expand(m);
                    last = m.capturedEnd();
                    ++replaced;
                    from = m.capturedLength() == 0 ? m.capturedEnd() + 1 : m.capturedEnd();
                    if (!global)
                        break;
                }
                lineStart = lineEnd + 1;
            }
            result += region.mid(last);
            if (replaced == 0) {
                emit message(tr("Pattern not found: %1").arg(pattern));
                return;
            }
            QTextCursor cur(m_edit->document());
            cur.beginEditBlock();
            cur.setPosition(s);
            cur.setPosition(e, QTextCursor::KeepAnchor);
            cur.insertText(result);
            cur.endEditBlock();
            m_textValid = false;
            setPosition(firstNonBlank(qMin(s, text().size())));
            emit message(tr("%n substitution(s)", nullptr, replaced));
            return;
        }
    }
    emit message(tr("Not an editor command: %1").arg(c));
}

bool ViMode::search(const QString &pattern, bool forward, int from, bool moveCursor)
{
    if (pattern.isEmpty()) {
        emit message(tr("No previous search pattern"));
        return false;
    }
    QRegularExpression::PatternOptions opts = QRegularExpression::UseUnicodePropertiesOption;
    bool hasUpper = false;
    for (QChar ch : pattern)
        if (ch.isUpper())
            hasUpper = true;
    if (!hasUpper)
        opts |= QRegularExpression::CaseInsensitiveOption; // smartcase
    QRegularExpression re(pattern, opts);
    if (!re.isValid())
        re = QRegularExpression(QRegularExpression::escape(pattern), opts);

    const QString t = text();
    int found = -1;
    bool wrapped = false;
    if (forward) {
        QRegularExpressionMatch m = re.match(t, qMin(from + 1, int(t.size())));
        if (m.hasMatch()) {
            found = m.capturedStart();
        } else {
            m = re.match(t, 0);
            if (m.hasMatch()) {
                found = m.capturedStart();
                wrapped = true;
            }
        }
    } else {
        int lastBefore = -1, lastAll = -1;
        auto it = re.globalMatch(t);
        while (it.hasNext()) {
            const int s = it.next().capturedStart();
            if (s < from)
                lastBefore = s;
            lastAll = s;
        }
        found = lastBefore >= 0 ? lastBefore : lastAll;
        wrapped = lastBefore < 0 && lastAll >= 0;
    }
    if (found < 0) {
        emit message(tr("Pattern not found: %1").arg(pattern));
        return false;
    }
    if (wrapped)
        emit message(forward ? tr("Search hit the end, continuing at the top")
                             : tr("Search hit the top, continuing at the end"));
    if (moveCursor)
        setPosition(found);
    return true;
}

void ViMode::setMode(Mode m)
{
    if (m_mode == m)
        return;
    m_mode = m;
    updateCursorShape();
    emit modeChanged(m);
}

void ViMode::updateCursorShape()
{
    if (!m_enabled || m_mode == Insert) {
        m_edit->setCursorWidth(1);
        return;
    }
    m_edit->setCursorWidth(qMax(2, m_edit->fontMetrics().horizontalAdvance(u'M')));
}

int ViMode::position() const
{
    if (m_mode == Visual || m_mode == VisualLine)
        return m_visualCursor;
    return m_edit->textCursor().position();
}

void ViMode::setPosition(int pos, bool clamp)
{
    const int n = text().size();
    pos = qBound(0, pos, n);
    if (m_mode == Visual || m_mode == VisualLine) {
        m_visualCursor = qMin(pos, qMax(0, n - 1));
        updateVisualSelection();
        return;
    }
    if (clamp && m_mode == Normal)
        pos = clampNormal(pos);
    QTextCursor cur = m_edit->textCursor();
    cur.clearSelection();
    cur.setPosition(pos);
    m_adjusting = true;
    m_edit->setTextCursor(cur);
    m_adjusting = false;
    m_edit->ensureCursorVisible();
}

// ---------------------------------------------------------------- text queries

QString ViMode::text() const
{
    if (!m_textValid) {
        m_textCache = m_edit->document()->toPlainText();
        m_textValid = true;
    }
    return m_textCache;
}

int ViMode::blockStart(int pos) const
{
    if (pos <= 0)
        return 0;
    const QString t = text();
    return t.lastIndexOf(u'\n', qMin(pos, int(t.size())) - 1) + 1;
}

int ViMode::blockEnd(int pos) const
{
    const QString t = text();
    const int i = t.indexOf(u'\n', qMax(0, pos));
    return i < 0 ? t.size() : i;
}

int ViMode::firstNonBlank(int pos) const
{
    const QString t = text();
    const int s = blockStart(pos), e = blockEnd(pos);
    int i = s;
    while (i < e && isBlank(t.at(i)))
        ++i;
    return (i == e && e > s) ? e - 1 : i;
}

int ViMode::clampNormal(int pos) const
{
    const int n = text().size();
    if (n == 0)
        return 0;
    pos = qBound(0, pos, n);
    const int s = blockStart(pos), e = blockEnd(pos);
    if (pos >= e && e > s)
        return e - 1;
    return pos;
}

int ViMode::lineNumber(int pos) const
{
    return m_edit->document()->findBlock(qBound(0, pos, text().size())).blockNumber();
}

int ViMode::lineStartByNumber(int line) const
{
    return m_edit->document()->findBlockByNumber(line).position();
}

int ViMode::charClass(int pos, bool bigWord) const
{
    const QString t = text();
    if (pos < 0 || pos >= t.size())
        return 0;
    const QChar c = t.at(pos);
    if (c.isSpace())
        return 0;
    if (bigWord)
        return 1;
    return isWordChar(c) ? 1 : 2;
}

bool ViMode::isBlankLine(int pos) const
{
    return blockStart(pos) == blockEnd(pos);
}

int ViMode::wordForward(int pos, bool big, bool stopAtLineEnd) const
{
    const QString t = text();
    const int n = t.size();
    if (pos >= n)
        return n;
    int p = pos;
    const int cls = charClass(p, big);
    if (cls != 0)
        while (p < n && charClass(p, big) == cls)
            ++p;
    while (p < n && t.at(p).isSpace()) {
        if (t.at(p) == u'\n') {
            if (stopAtLineEnd)
                return p;
            if (p + 1 < n && t.at(p + 1) == u'\n')
                return p + 1; // an empty line counts as a word
        }
        ++p;
    }
    return p;
}

int ViMode::wordEndForward(int pos, bool big) const
{
    const QString t = text();
    const int n = t.size();
    int p = pos + 1;
    while (p < n && t.at(p).isSpace())
        ++p;
    if (p >= n)
        return qMax(0, n - 1);
    const int cls = charClass(p, big);
    while (p + 1 < n && charClass(p + 1, big) == cls)
        ++p;
    return p;
}

int ViMode::wordBackward(int pos, bool big) const
{
    const QString t = text();
    int p = pos - 1;
    while (p > 0 && t.at(p).isSpace()) {
        if (t.at(p) == u'\n' && t.at(p - 1) == u'\n')
            return p; // empty line
        --p;
    }
    if (p <= 0)
        return 0;
    const int cls = charClass(p, big);
    while (p > 0 && charClass(p - 1, big) == cls)
        --p;
    return p;
}

int ViMode::wordEndBackward(int pos, bool big) const
{
    const QString t = text();
    int p = pos;
    const int cls = charClass(p, big);
    while (p > 0 && cls != 0 && charClass(p, big) == cls)
        --p;
    while (p > 0 && t.at(p).isSpace())
        --p;
    return p;
}

QList<int> ViMode::sentenceStarts(int from, int to) const
{
    const QString t = text();
    to = qMin(to, int(t.size()));
    QList<int> starts;
    int p = qMax(0, from);
    while (p < to && t.at(p).isSpace())
        ++p;
    if (p < to)
        starts << p;
    for (int i = p; i < to; ++i) {
        const QChar c = t.at(i);
        if (c == u'.' || c == u'!' || c == u'?' || c == u'…') {
            int q = i + 1;
            while (q < to && kClosers.contains(t.at(q)))
                ++q;
            if (q < to && t.at(q).isSpace()) {
                while (q < to && t.at(q).isSpace())
                    ++q;
                if (q < to)
                    starts << q;
                i = q - 1;
            }
        } else if (c == u'\n' && i + 1 < to && t.at(i + 1) == u'\n') {
            int q = i;
            while (q < to && t.at(q).isSpace())
                ++q;
            if (q < to && (starts.isEmpty() || starts.last() != q))
                starts << q;
            i = q - 1;
        }
    }
    return starts;
}

int ViMode::paragraphForward(int pos) const
{
    const int n = text().size();
    auto nextLine = [&](int q) {
        const int e = blockEnd(q);
        return e >= n ? -1 : e + 1;
    };
    int p = blockStart(pos);
    if (isBlankLine(p)) {
        while (p >= 0 && p < n && isBlankLine(p))
            p = nextLine(p);
        if (p < 0 || p >= n)
            return n;
    }
    while (true) {
        const int q = nextLine(p);
        if (q < 0)
            return n;
        p = q;
        if (isBlankLine(p))
            return p;
    }
}

int ViMode::paragraphBackward(int pos) const
{
    auto prevLine = [&](int q) { return q == 0 ? -1 : blockStart(q - 1); };
    int p = blockStart(pos);
    if (isBlankLine(p)) {
        while (p >= 0 && isBlankLine(p))
            p = prevLine(p);
        if (p < 0)
            return 0;
    }
    while (true) {
        const int q = prevLine(p);
        if (q < 0)
            return 0;
        p = q;
        if (isBlankLine(p))
            return p;
    }
}

int ViMode::matchBracket(int pos) const
{
    const QString t = text();
    static const QString opens = QStringLiteral("([{"), closes = QStringLiteral(")]}");
    int p = pos;
    const int e = blockEnd(pos);
    while (p < e && !opens.contains(t.at(p)) && !closes.contains(t.at(p)))
        ++p;
    if (p >= e)
        return -1;
    const QChar c = t.at(p);
    const int oi = opens.indexOf(c);
    if (oi >= 0) {
        const QChar close = closes.at(oi);
        int depth = 0;
        for (int i = p + 1; i < t.size(); ++i) {
            if (t.at(i) == c)
                ++depth;
            else if (t.at(i) == close && depth-- == 0)
                return i;
        }
    } else {
        const QChar open = opens.at(closes.indexOf(c));
        int depth = 0;
        for (int i = p - 1; i >= 0; --i) {
            if (t.at(i) == c)
                ++depth;
            else if (t.at(i) == open && depth-- == 0)
                return i;
        }
    }
    return -1;
}

bool ViMode::findEnclosing(int pos, QChar open, QChar close, int &openPos, int &closePos) const
{
    const QString t = text();
    if (pos < 0 || t.isEmpty())
        return false;
    pos = qMin(pos, int(t.size()) - 1);
    openPos = -1;
    if (t.at(pos) == open) {
        openPos = pos;
    } else {
        int depth = 0;
        for (int i = (t.at(pos) == close ? pos - 1 : pos - 1); i >= 0; --i) {
            if (t.at(i) == close)
                ++depth;
            else if (t.at(i) == open && depth-- == 0) {
                openPos = i;
                break;
            }
        }
    }
    if (openPos < 0)
        return false;
    int depth = 0;
    for (int i = openPos + 1; i < t.size(); ++i) {
        if (t.at(i) == open)
            ++depth;
        else if (t.at(i) == close && depth-- == 0) {
            closePos = i;
            return true;
        }
    }
    return false;
}

int ViMode::verticalMove(int pos, int lines, bool visual)
{
    if (visual) {
        QTextCursor c = m_edit->textCursor();
        c.setPosition(pos);
        c.movePosition(lines > 0 ? QTextCursor::Down : QTextCursor::Up, QTextCursor::MoveAnchor, qAbs(lines));
        return c.position();
    }
    QTextDocument *doc = m_edit->document();
    const int line = qBound(0, lineNumber(pos) + lines, doc->blockCount() - 1);
    if (m_desiredColumn < 0)
        m_desiredColumn = pos - blockStart(pos);
    const QTextBlock b = doc->findBlockByNumber(line);
    const int len = b.length() - 1;
    int col = qMin(m_desiredColumn, len);
    if (m_mode == Normal && len > 0)
        col = qMin(col, len - 1);
    return b.position() + col;
}
