// SPDX-License-Identifier: MPL-2.0
#include "WelcomePage.h"

#include "Tools.h"
#include "claims/Claims.h"

#include <QEvent>
#include <QGridLayout>
#include <QIcon>
#include <QLabel>
#include <QPainter>
#include <QPainterPath>
#include <QPushButton>
#include <QScrollArea>
#include <QVBoxLayout>

namespace {

constexpr int kPictureHeight = 132;
constexpr int kMargin = 14;

QColor mix(const QColor &a, const QColor &b, qreal part)
{
    return QColor::fromRgbF(float(a.redF() * part + b.redF() * (1 - part)), float(a.greenF() * part + b.greenF() * (1 - part)),
                            float(a.blueF() * part + b.blueF() * (1 - part)));
}

// The gold of the monocle's chain in the program's icon.
QColor threadColor(const QPalette &pal)
{
    return pal.color(QPalette::Base).lightness() < 128 ? QColor(0xe0, 0xb8, 0x5a) : QColor(0xb8, 0x86, 0x1f);
}

// A page of a panel: the cards stand on one sheet, so the thread is not broken between them.
class Sheet : public QWidget
{
public:
    using QWidget::QWidget;

protected:
    void paintEvent(QPaintEvent *) override
    {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        const QColor base = palette().color(QPalette::Base);
        p.setPen(QPen(mix(palette().color(QPalette::Text), base, 0.12), 1));
        p.setBrush(base);
        p.drawRoundedRect(QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5), 14, 14);
    }
};

} // namespace

// --- one step --------------------------------------------------------------------

StepCard::StepCard(StagesBar::Stage stage, QWidget *parent)
    : QAbstractButton(parent)
    , m_stage(stage)
{
    setText(StagesBar::name(stage));
    setAccessibleName(text());
    setAccessibleDescription(explanation(stage));
    setCursor(Qt::PointingHandCursor);
    setFocusPolicy(Qt::TabFocus);
    QSizePolicy policy(QSizePolicy::Expanding, QSizePolicy::Preferred);
    policy.setHeightForWidth(true);
    setSizePolicy(policy);
    setMinimumWidth(150);
}

QString StepCard::explanation(StagesBar::Stage stage)
{
    switch (stage) {
    case StagesBar::Sources:
        return tr("Bring in a PDF, a document or a recorded interview. It all stays in your own folder.");
    case StagesBar::Coding:
        return tr("Mark the words that matter and give them a code.");
    case StagesBar::Conclusions:
        return tr("Write down what follows. The marked words become its evidence.");
    case StagesBar::Map:
        return tr("See what supports a conclusion and what speaks against it.");
    case StagesBar::Writing:
        return tr("Quote with a right click. The page number comes along.");
    case StagesBar::Export:
        return tr("Get a DOCX or ODT with the citations and the bibliography in place.");
    case StagesBar::None:
        break;
    }
    return {};
}

void StepCard::setThread(bool in, bool out)
{
    m_in = in;
    m_out = out;
    update();
}

int StepCard::heightForWidth(int width) const
{
    QFont bold = font();
    bold.setWeight(QFont::DemiBold);
    const int w = qMax(60, width - 2 * kMargin);
    const int text = QFontMetrics(font()).boundingRect(QRect(0, 0, w, 1000), Qt::TextWordWrap | Qt::AlignHCenter, explanation(m_stage)).height();
    return kMargin + kPictureHeight + 12 + QFontMetrics(bold).height() + 6 + text + kMargin + 2;
}

QSize StepCard::sizeHint() const
{
    return QSize(184, heightForWidth(184));
}

void StepCard::enterEvent(QEnterEvent *event)
{
    QAbstractButton::enterEvent(event);
    update();
}

void StepCard::leaveEvent(QEvent *event)
{
    QAbstractButton::leaveEvent(event);
    update();
}

void StepCard::paintEvent(QPaintEvent *)
{
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    const QColor ink = palette().color(QPalette::Text), base = palette().color(QPalette::Base);
    if (underMouse() || hasFocus() || isDown()) {
        QColor over = threadColor(palette());
        over.setAlphaF(isDown() ? 0.18f : 0.10f);
        p.setPen(Qt::NoPen);
        p.setBrush(over);
        p.drawRoundedRect(QRectF(rect()).adjusted(4, 4, -4, -4), 10, 10);
    }
    drawPicture(p, QRectF(0, kMargin, width(), kPictureHeight));

    QFont bold = font();
    bold.setWeight(QFont::DemiBold);
    int y = kMargin + kPictureHeight + 12;
    p.setFont(bold);
    p.setPen(ink);
    const int line = QFontMetrics(bold).height();
    p.drawText(QRect(kMargin, y, width() - 2 * kMargin, line), Qt::AlignHCenter | Qt::AlignVCenter, text());
    y += line + 6;
    p.setFont(font());
    p.setPen(mix(ink, base, 0.72));
    p.drawText(QRect(kMargin, y, width() - 2 * kMargin, height() - y), Qt::TextWordWrap | Qt::AlignHCenter | Qt::AlignTop,
               explanation(m_stage));
}

void StepCard::drawPicture(QPainter &p, const QRectF &r) const
{
    const QColor ink = palette().color(QPalette::Text), base = palette().color(QPalette::Base);
    const QColor gold = threadColor(palette());
    const QColor line = mix(ink, base, 0.24), edge = mix(ink, base, 0.42), paper = mix(ink, base, 0.035);
    const QColor claim = Claims::color(palette().color(QPalette::Link));
    QColor marked = gold;
    marked.setAlphaF(0.38f);
    const qreal cx = r.center().x(), cy = r.center().y();

    const auto bar = [&](qreal x, qreal y, qreal w, const QColor &c, qreal h = 4) {
        p.setPen(Qt::NoPen);
        p.setBrush(c);
        p.drawRoundedRect(QRectF(x, y - h / 2, w, h), qMin(w, h) / 2, qMin(w, h) / 2);
    };
    const auto mark = [&](qreal x, qreal y, qreal w) { // the words that travel
        p.setPen(Qt::NoPen);
        p.setBrush(marked);
        p.drawRoundedRect(QRectF(x - 4, y - 7, w + 8, 14), 4, 4);
        bar(x, y, w, gold);
    };
    const auto sheet = [&](const QRectF &s) {
        p.setPen(QPen(edge, 1.3));
        p.setBrush(paper);
        p.drawRoundedRect(s, 5, 5);
    };
    const auto pull = [&](const QPointF &from, const QPointF &to) {
        QPainterPath path(from);
        const qreal dx = (to.x() - from.x()) / 2;
        path.cubicTo(from + QPointF(dx, 0), to - QPointF(dx, 0), to);
        p.setBrush(Qt::NoBrush);
        p.setPen(QPen(gold, 1.8, Qt::SolidLine, Qt::RoundCap));
        p.drawPath(path);
    };
    // The thread reaches the mark from the left edge and leaves it for the right one.
    const auto through = [&](const QPointF &left, const QPointF &right) {
        if (m_in)
            pull(QPointF(r.left(), cy), left);
        if (m_out)
            pull(right, QPointF(r.right(), cy));
    };

    switch (m_stage) {
    case StagesBar::Sources: {
        // A recording and a second book behind the open page.
        sheet(QRectF(cx - 54, cy - 46, 74, 100));
        const QRectF s(cx - 40, cy - 60, 86, 116);
        p.fillRect(s.adjusted(1, 1, -1, -1), base);
        sheet(s);
        for (int i = 0; i < 9; ++i) {
            const qreal y = s.top() + 15 + i * 11;
            if (i != 4)
                bar(s.left() + 11, y, i == 3 || i == 8 ? 40 : 64, line);
        }
        const qreal y = s.top() + 15 + 4 * 11;
        mark(s.left() + 17, y, 54);
        through({}, QPointF(s.left() + 17 + 58, y));
        break;
    }
    case StagesBar::Coding: {
        const QRectF s(cx - 58, cy - 52, 116, 104);
        sheet(s);
        for (int i = 0; i < 7; ++i)
            if (i != 3)
                bar(s.left() + 20, cy - 36 + i * 12, i == 2 || i == 6 ? 52 : 82, line);
        // Coloured bars in the margin and the name of the code on a tag.
        bar(s.left() + 10, cy - 24, 4, claim, 26);
        p.setBrush(gold);
        p.drawRoundedRect(QRectF(s.left() + 8, cy - 9, 4, 30), 2, 2);
        mark(s.left() + 24, cy, 46);
        const QRectF tag(s.right() - 30, cy + 10, 48, 20);
        p.setPen(QPen(gold, 1.3));
        p.setBrush(base);
        p.drawRoundedRect(tag, 10, 10);
        p.setPen(Qt::NoPen);
        p.setBrush(gold);
        p.drawEllipse(QPointF(tag.left() + 11, tag.center().y()), 3.4, 3.4);
        bar(tag.left() + 19, tag.center().y(), 20, edge);
        through(QPointF(s.left() + 20, cy), QPointF(s.left() + 74, cy));
        break;
    }
    case StagesBar::Conclusions: {
        const QRectF s(cx - 60, cy - 44, 120, 58);
        p.setPen(QPen(claim, 1.6));
        p.setBrush(paper);
        p.drawRoundedRect(s, 9, 9);
        QPainterPath diamond;
        const QPointF d(s.left() + 17, s.top() + 18);
        diamond.moveTo(d + QPointF(0, -7));
        diamond.lineTo(d + QPointF(7, 0));
        diamond.lineTo(d + QPointF(0, 7));
        diamond.lineTo(d + QPointF(-7, 0));
        diamond.closeSubpath();
        p.fillPath(diamond, claim);
        bar(s.left() + 32, s.top() + 18, 74, edge, 5);
        bar(s.left() + 32, s.top() + 31, 60, edge, 5);
        bar(s.left() + 32, s.top() + 44, 38, edge, 5);
        // The evidence under it: the marked words, and room for more.
        p.setPen(QPen(claim, 1.3));
        p.drawLine(QPointF(cx - 24, s.bottom()), QPointF(cx - 24, cy + 30));
        p.drawLine(QPointF(cx + 34, s.bottom()), QPointF(cx + 34, cy + 30));
        mark(cx - 48, cy + 37, 44);
        bar(cx + 16, cy + 37, 36, line);
        // On past the other evidence, below the card, and only then up.
        p.setPen(QPen(gold, 1.8));
        p.drawLine(QPointF(cx, cy + 37), QPointF(cx + 12, cy + 37));
        through(QPointF(cx - 52, cy + 37), QPointF(cx + 56, cy + 37));
        break;
    }
    case StagesBar::Map: {
        const QPointF c(cx, cy - 4), a(cx - 46, cy + 34), b(cx + 44, cy + 36), n(cx - 44, cy - 40), o(cx + 48, cy - 38);
        p.setPen(QPen(edge, 1.4));
        p.drawLine(c, b);
        p.drawLine(c, n);
        p.setPen(QPen(QColor(0xc8, 0x50, 0x46), 1.6, Qt::DashLine)); // speaks against
        p.drawLine(c, o);
        p.setPen(QPen(gold, 1.8));
        p.drawLine(a, c);
        const auto node = [&](const QPointF &at, qreal size, const QColor &fill, bool square) {
            p.setPen(QPen(base, 3));
            p.setBrush(fill);
            if (square)
                p.drawRoundedRect(QRectF(at.x() - size, at.y() - size, 2 * size, 2 * size), 3, 3);
            else
                p.drawEllipse(at, size, size);
        };
        node(n, 9, edge, false);
        node(b, 9, edge, true);
        node(o, 10, claim, false);
        node(a, 10, gold, true);
        node(c, 15, claim, false);
        through(QPointF(a.x() - 10, a.y()), QPointF(c.x() + 15, c.y()));
        break;
    }
    case StagesBar::Writing: {
        const QRectF s(cx - 66, cy - 54, 132, 108);
        sheet(s);
        bar(s.left() + 13, s.top() + 17, 58, edge, 7); // a heading
        for (int i = 0; i < 2; ++i)
            bar(s.left() + 13, s.top() + 33 + i * 11, i ? 88 : 104, line);
        const qreal y = cy + 3;
        mark(s.left() + 17, y, 66);
        // The citation behind the quotation, as it is written.
        QFont f = font();
        f.setPixelSize(10);
        p.setFont(f);
        p.setPen(palette().color(QPalette::Link));
        p.drawText(QRectF(s.left() + 6, y + 9, s.width() - 12, 15), Qt::AlignCenter, tr("[@mill1859, p. 2]", "a citation, as in the example project"));
        bar(s.left() + 13, cy + 37, 104, line);
        // The caret.
        p.setPen(QPen(ink, 1.4));
        p.drawLine(QPointF(s.left() + 124, cy + 31), QPointF(s.left() + 124, cy + 43));
        through(QPointF(s.left() + 13, y), QPointF(s.left() + 87, y));
        break;
    }
    case StagesBar::Export: {
        const QRectF s(cx - 44, cy - 60, 88, 118);
        sheet(s);
        bar(cx - 24, s.top() + 16, 48, edge, 6);
        for (int i = 0; i < 5; ++i)
            bar(s.left() + 11, s.top() + 31 + i * 10, i == 4 ? 36 : 66, line);
        // The number in the text, the note under the rule: where the words come from.
        p.setPen(Qt::NoPen);
        p.setBrush(gold);
        p.drawEllipse(QPointF(s.left() + 53, s.top() + 68), 2.6, 2.6);
        p.setPen(QPen(edge, 1));
        p.drawLine(QPointF(s.left() + 11, s.top() + 84), QPointF(s.left() + 40, s.top() + 84));
        const qreal y = s.top() + 97;
        mark(s.left() + 17, y, 54);
        // A tick: done.
        const QPointF t(s.right(), s.top() + 4);
        p.setPen(QPen(base, 3));
        p.setBrush(gold);
        p.drawEllipse(t, 12, 12);
        p.setBrush(Qt::NoBrush);
        p.setPen(QPen(base, 2.4, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        p.drawPolyline(QPolygonF({t + QPointF(-4.5, 0.5), t + QPointF(-1, 4), t + QPointF(5, -3.5)}));
        through(QPointF(s.left() + 13, y), {});
        break;
    }
    case StagesBar::None:
        break;
    }
}

// --- the page --------------------------------------------------------------------

WelcomePage::WelcomePage(QWidget *parent)
    : QWidget(parent)
{
    auto *outer = new QVBoxLayout(this);
    outer->setContentsMargins(0, 0, 0, 0);
    auto *scroll = new QScrollArea;
    scroll->setWidgetResizable(true);
    scroll->setFrameShape(QFrame::NoFrame);
    scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    outer->addWidget(scroll);
    auto *field = new QWidget;
    scroll->setWidget(field);
    scroll->viewport()->setAutoFillBackground(false);
    field->setAutoFillBackground(false);
    auto *centre = new QHBoxLayout(field);
    centre->setContentsMargins(24, 16, 24, 16);
    m_content = new QWidget;
    m_content->setMaximumWidth(1160);
    centre->addStretch(1);
    centre->addWidget(m_content, 100);
    centre->addStretch(1);

    auto *page = new QVBoxLayout(m_content);
    page->setContentsMargins(0, 0, 0, 0);
    page->setSpacing(0);
    page->addStretch(2);

    // The name and what the program is for.
    auto *head = new QHBoxLayout;
    head->setSpacing(22);
    auto *logo = new QLabel;
    const QPixmap icon = QIcon(QStringLiteral(":/icons/midden.svg")).pixmap(QSize(96, 96), devicePixelRatioF());
    if (!icon.isNull()) {
        QPixmap rounded(icon.size());
        rounded.setDevicePixelRatio(icon.devicePixelRatio());
        rounded.fill(Qt::transparent);
        QPainter painter(&rounded);
        painter.setRenderHint(QPainter::Antialiasing);
        QPainterPath clip;
        clip.addRoundedRect(QRectF(0, 0, 96, 96), 20, 20);
        painter.setClipPath(clip);
        painter.drawPixmap(0, 0, icon);
        painter.end();
        logo->setPixmap(rounded);
    }
    logo->setAccessibleName(QStringLiteral("MIDDEN"));
    head->addWidget(logo, 0, Qt::AlignVCenter);
    auto *names = new QVBoxLayout;
    names->setSpacing(4);
    auto *title = new QLabel(QStringLiteral("MIDDEN"));
    QFont small = title->font();
    small.setWeight(QFont::DemiBold);
    small.setLetterSpacing(QFont::AbsoluteSpacing, 2);
    title->setFont(small);
    m_name = title;
    title->setToolTip(tr("Margins, Interviews, Drafts, Data, Evidence, Notes"));
    m_headline = new QLabel(tr("From a source to a finished text, and every quotation knows its way back."));
    QFont big = m_headline->font();
    big.setFamilies({QStringLiteral("Noto Serif"), QStringLiteral("Source Serif 4"), QStringLiteral("Georgia"),
                     QStringLiteral("Times New Roman"), QStringLiteral("serif")});
    big.setStyleHint(QFont::Serif);
    big.setPointSizeF(big.pointSizeF() * 1.9);
    m_headline->setFont(big);
    m_headline->setWordWrap(true);
    names->addStretch();
    names->addWidget(title);
    names->addWidget(m_headline);
    names->addStretch();
    head->addLayout(names, 1);
    page->addLayout(head);
    page->addSpacing(24);

    // The six steps on one sheet.
    auto *sheet = new Sheet;
    m_grid = new QGridLayout(sheet);
    m_grid->setContentsMargins(6, 8, 6, 6);
    m_grid->setHorizontalSpacing(0);
    m_grid->setVerticalSpacing(4);
    for (int s = StagesBar::Sources; s <= StagesBar::Export; ++s) {
        auto *card = new StepCard(StagesBar::Stage(s));
        connect(card, &QAbstractButton::clicked, this, [this, s] { emit stepChosen(StagesBar::Stage(s)); });
        m_steps << card;
    }
    page->addWidget(sheet);
    m_sheet = sheet;
    m_hint = new QLabel;
    m_hint->setAlignment(Qt::AlignHCenter);
    m_hint->setWordWrap(true);
    m_hint->setContentsMargins(0, 8, 0, 20);
    page->addWidget(m_hint);

    // Ways to begin, and the projects opened lately beside them.
    m_begin = new QWidget;
    auto *begin = new QHBoxLayout(m_begin);
    begin->setContentsMargins(0, 0, 0, 20);
    begin->setSpacing(40);
    auto *buttons = new QVBoxLayout;
    buttons->setSpacing(8);
    m_back = new QPushButton(tr("Back to the project"));
    connect(m_back, &QPushButton::clicked, this, &WelcomePage::backRequested);
    auto *create = new QPushButton(tr("New project…"));
    connect(create, &QPushButton::clicked, this, &WelcomePage::newRequested);
    auto *open = new QPushButton(tr("Open project…"));
    connect(open, &QPushButton::clicked, this, &WelcomePage::openRequested);
    for (QPushButton *b : {m_back, create, open}) {
        b->setMinimumWidth(240);
        buttons->addWidget(b);
    }
    if (!Tools::exampleProject().isEmpty()) {
        m_example = new QPushButton(tr("Try the example project"));
        m_example->setToolTip(tr("A short project on a classic of philosophy, with a source, codes, conclusions "
                                 "and chapters, copied into Documents/MIDDEN"));
        m_example->setMinimumWidth(240);
        connect(m_example, &QPushButton::clicked, this, &WelcomePage::exampleRequested);
        buttons->addWidget(m_example);
    }
    buttons->addStretch();
    m_recentBox = new QWidget;
    m_recent = new QVBoxLayout(m_recentBox);
    m_recent->setContentsMargins(0, 0, 0, 0);
    m_recent->setSpacing(2);
    begin->addStretch();
    begin->addLayout(buttons);
    begin->addWidget(m_recentBox, 0, Qt::AlignTop);
    begin->addStretch();
    page->addWidget(m_begin);
    m_drop = new QLabel(tr("Have a recording to transcribe? Drop it anywhere in this window."));
    m_drop->setAlignment(Qt::AlignHCenter);
    m_drop->setWordWrap(true);
    m_drop->setContentsMargins(0, 0, 0, 16);
    page->addWidget(m_drop);
    page->addStretch(3);

    setProjectOpen(false);
    arrange();
    tint();
}

void WelcomePage::tint()
{
    // Quieter than the text, but readable: some themes' placeholder colour is not.
    QPalette pal = palette();
    pal.setColor(QPalette::WindowText, mix(pal.color(QPalette::WindowText), pal.color(QPalette::Window), 0.68));
    for (QLabel *l : {m_name, m_hint, m_drop})
        l->setPalette(pal);
}

void WelcomePage::changeEvent(QEvent *event)
{
    QWidget::changeEvent(event);
    if (event->type() == QEvent::PaletteChange)
        tint();
}

void WelcomePage::setProjectOpen(bool open)
{
    m_back->setVisible(open);
    // Without the example a step has nowhere to lead.
    const bool leads = open || m_example;
    for (StepCard *card : std::as_const(m_steps))
        card->setEnabled(leads);
    m_hint->setVisible(leads);
    m_hint->setText(open ? tr("Click a step to go there in your project.")
                         : tr("Click a step to see it in the example project."));
}

void WelcomePage::resizeEvent(QResizeEvent *event)
{
    QWidget::resizeEvent(event);
    arrange();
}

void WelcomePage::arrange()
{
    // Six in a row, or three, or two, as the width allows.
    const int room = qMin(width() - 48, m_content->maximumWidth()) - 12;
    const int columns = room >= 6 * 160 ? 6 : room >= 3 * 160 ? 3 : 2;
    if (columns == m_columns)
        return;
    m_columns = columns;
    // In a small window the ways to begin come first, so they are in view without scrolling.
    auto *page = static_cast<QVBoxLayout *>(m_content->layout());
    page->removeWidget(m_begin);
    page->insertWidget(page->indexOf(columns == 6 ? m_hint : m_sheet) + (columns == 6 ? 1 : 0), m_begin);
    for (StepCard *card : std::as_const(m_steps))
        m_grid->removeWidget(card);
    for (int c = 0; c < 6; ++c)
        m_grid->setColumnStretch(c, c < columns ? 1 : 0);
    for (int i = 0; i < m_steps.size(); ++i) {
        m_grid->addWidget(m_steps.at(i), i / columns, i % columns);
        m_steps.at(i)->setThread(i > 0, i + 1 < m_steps.size());
    }
}
