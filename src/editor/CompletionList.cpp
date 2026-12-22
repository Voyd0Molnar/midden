// SPDX-License-Identifier: MPL-2.0
#include "CompletionList.h"

#include <QKeyEvent>
#include <QPainter>
#include <QStyledItemDelegate>

namespace {

constexpr int kKeyRole = Qt::UserRole;

// "Żółw" is found by "zolw".
QString folded(const QString &s)
{
    QString out;
    for (const QChar c : s.normalized(QString::NormalizationForm_D))
        if (!c.isMark())
            out += c == u'ł' || c == u'Ł' ? QChar(u'l') : c == u'ø' || c == u'Ø' ? QChar(u'o') : c.toLower();
    return out;
}

// The label, and the key in a quieter colour at the right edge.
class RowDelegate : public QStyledItemDelegate
{
public:
    using QStyledItemDelegate::QStyledItemDelegate;

    QSize sizeHint(const QStyleOptionViewItem &option, const QModelIndex &) const override
    {
        return QSize(100, option.fontMetrics.height() + 10);
    }
    void paint(QPainter *p, const QStyleOptionViewItem &option, const QModelIndex &index) const override
    {
        const bool on = option.state & QStyle::State_Selected;
        p->save();
        p->setRenderHint(QPainter::Antialiasing);
        if (on) {
            p->setPen(Qt::NoPen);
            p->setBrush(option.palette.color(QPalette::Highlight));
            p->drawRoundedRect(QRectF(option.rect).adjusted(2, 1, -2, -1), 5, 5);
        }
        const QRect r = option.rect.adjusted(10, 0, -10, 0);
        QColor ink = option.palette.color(on ? QPalette::HighlightedText : QPalette::Text);
        const QString key = option.fontMetrics.elidedText(index.data(kKeyRole).toString(), Qt::ElideRight, r.width() * 2 / 5);
        const int keyWidth = option.fontMetrics.horizontalAdvance(key);
        p->setFont(option.font);
        p->setPen(ink);
        p->drawText(r.adjusted(0, 0, -keyWidth - 14, 0), Qt::AlignVCenter | Qt::AlignLeft,
                    option.fontMetrics.elidedText(index.data(Qt::DisplayRole).toString(), Qt::ElideRight, r.width() - keyWidth - 14));
        ink.setAlphaF(0.65f);
        p->setPen(ink);
        p->drawText(r, Qt::AlignVCenter | Qt::AlignRight, key);
        p->restore();
    }
};

} // namespace

CompletionList::CompletionList(QWidget *editor)
    : QListWidget(editor)
    , m_editor(editor)
{
    setObjectName(QStringLiteral("completionList"));
    setFocusPolicy(Qt::NoFocus);
    setItemDelegate(new RowDelegate(this));
    setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    setCursor(Qt::ArrowCursor);
    setFrameShape(QFrame::StyledPanel);
    setAutoFillBackground(true);
    setStyleSheet(QStringLiteral("#completionList { background: palette(base); border: 1px solid palette(mid); "
                                 "border-radius: 8px; padding: 3px; }"));
    hide();
    connect(this, &QListWidget::itemClicked, this, [this](QListWidgetItem *item) { emit accepted(item->data(kKeyRole).toString()); });
}

void CompletionList::filter(const QString &typed)
{
    const QString all = folded(typed).trimmed();
    const QStringList words = all.split(u' ', Qt::SkipEmptyParts);
    QList<const Completion *> first, rest;
    for (const Completion &c : std::as_const(m_items)) {
        const QString key = folded(c.insert), label = folded(c.label);
        bool has = true;
        for (const QString &w : words)
            has = has && (key.contains(w) || label.contains(w));
        if (has)
            (key.startsWith(all) || label.startsWith(all) ? first : rest) << &c;
    }
    first += rest;
    clear();
    // Written out in full already: Enter is a new line again.
    if (first.isEmpty() || (first.size() == 1 && first.first()->insert == typed)) {
        hide();
        return;
    }
    for (const Completion *c : std::as_const(first)) {
        auto *item = new QListWidgetItem(c->label.isEmpty() ? c->insert : c->label, this);
        item->setData(kKeyRole, c->insert);
        item->setData(Qt::AccessibleTextRole, c->label + QStringLiteral(", ") + c->insert);
    }
    setCurrentRow(0);
}

void CompletionList::placeAt(const QRect &cursor)
{
    if (count() == 0)
        return;
    const int height = qMin(count(), 8) * sizeHintForRow(0) + 2 * frameWidth() + 8;
    const int width = qMin(m_editor->width() - 16, 520);
    const bool above = cursor.bottom() + 4 + height > m_editor->height() && cursor.top() - 4 - height >= 0;
    setGeometry(qBound(8, cursor.left() - 10, qMax(8, m_editor->width() - width - 8)),
                above ? cursor.top() - 4 - height : cursor.bottom() + 4, width, height);
    // First in line for the keys, also when the vi mode was turned on after this list was made.
    m_editor->removeEventFilter(this);
    m_editor->installEventFilter(this);
    show();
    raise();
}

QString CompletionList::current() const
{
    return currentItem() ? currentItem()->data(kKeyRole).toString() : QString();
}

bool CompletionList::eventFilter(QObject *watched, QEvent *event)
{
    if (watched != m_editor || isHidden())
        return QListWidget::eventFilter(watched, event);
    if (event->type() == QEvent::FocusOut) {
        hide();
    } else if (event->type() == QEvent::ShortcutOverride) {
        if (static_cast<QKeyEvent *>(event)->key() == Qt::Key_Escape)
            event->accept();
    } else if (event->type() == QEvent::KeyPress) {
        auto *key = static_cast<QKeyEvent *>(event);
        if (key->modifiers() & ~Qt::KeypadModifier)
            return false;
        const int n = count(), row = currentRow();
        switch (key->key()) {
        case Qt::Key_Down:
            setCurrentRow((row + 1) % n);
            return true;
        case Qt::Key_Up:
            setCurrentRow((row + n - 1) % n);
            return true;
        case Qt::Key_PageDown:
            setCurrentRow(qMin(n - 1, row + 8));
            return true;
        case Qt::Key_PageUp:
            setCurrentRow(qMax(0, row - 8));
            return true;
        case Qt::Key_Return:
        case Qt::Key_Enter:
        case Qt::Key_Tab:
            emit accepted(current());
            return true;
        case Qt::Key_Escape:
            hide();
            emit dismissed();
            return true;
        default:
            break;
        }
    }
    return QListWidget::eventFilter(watched, event);
}
