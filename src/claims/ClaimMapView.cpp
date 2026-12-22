// SPDX-License-Identifier: MPL-2.0
#include "ClaimMapView.h"

#include "app/Shortcuts.h"
#include "claims/Claims.h"

#include <QContextMenuEvent>
#include <QFontMetricsF>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QtMath>

namespace {
constexpr qreal kBoxWidth = 158;
constexpr qreal kPad = 9;
constexpr qreal kGap = 26;     // free space kept around boxes
constexpr qreal kSpring = 200; // relation length
constexpr int kMaxLines = 4;

QColor mix(const QColor &a, const QColor &b, qreal t)
{
    return QColor::fromRgbF(a.redF() * (1 - t) + b.redF() * t, a.greenF() * (1 - t) + b.greenF() * t,
                            a.blueF() * (1 - t) + b.blueF() * t);
}

// Where the line from a box's centre towards `to` leaves the box.
QPointF borderPoint(const QRectF &r, const QPointF &to)
{
    const QPointF c = r.center();
    const QPointF d = to - c;
    if (qFuzzyIsNull(d.x()) && qFuzzyIsNull(d.y()))
        return c;
    const qreal sx = qFuzzyIsNull(d.x()) ? 1e9 : (r.width() / 2) / qAbs(d.x());
    const qreal sy = qFuzzyIsNull(d.y()) ? 1e9 : (r.height() / 2) / qAbs(d.y());
    return c + d * qMin(sx, sy);
}

qreal distanceToSegment(const QPointF &p, const QPointF &a, const QPointF &b)
{
    const QPointF ab = b - a;
    const qreal len2 = QPointF::dotProduct(ab, ab);
    const qreal t = len2 <= 0 ? 0 : qBound(0.0, QPointF::dotProduct(p - a, ab) / len2, 1.0);
    const QPointF q = a + ab * t;
    return qSqrt(QPointF::dotProduct(p - q, p - q));
}
} // namespace

ClaimMapView::ClaimMapView(QWidget *parent)
    : QWidget(parent)
{
    setMouseTracking(true);
    setFocusPolicy(Qt::ClickFocus);
    setMinimumSize(160, 120);
    m_timer.setInterval(16);
    connect(&m_timer, &QTimer::timeout, this, &ClaimMapView::tick);
}

int ClaimMapView::indexOf(const QString &id) const
{
    return m_index.value(id, -1);
}

void ClaimMapView::setContent(const QList<Node> &nodes, const QList<Edge> &edges, const QHash<QString, QPointF> &placed)
{
    // Boxes that stay keep where they were.
    QHash<QString, Box> old;
    for (int i = 0; i < m_nodes.size(); ++i)
        old.insert(m_nodes.at(i).id, m_boxes.at(i));
    const bool first = m_nodes.isEmpty();
    m_nodes = nodes;
    m_index.clear();
    for (int i = 0; i < m_nodes.size(); ++i)
        m_index.insert(m_nodes.at(i).id, i);
    m_edges.clear();
    for (const Edge &e : edges)
        if (m_index.contains(e.from) && m_index.contains(e.to))
            m_edges << e;
    m_boxes.clear();
    const int n = int(m_nodes.size());
    for (int i = 0; i < n; ++i) {
        Box b;
        const QString &id = m_nodes.at(i).id;
        if (placed.contains(id)) {
            b.pos = placed.value(id);
            b.pinned = true;
        } else if (old.contains(id)) {
            b.pos = old.value(id).pos;
            b.pinned = old.value(id).pinned;
        } else {
            // A new box starts next to one it is related to, else on a spiral.
            QPointF start;
            bool near = false;
            for (const Edge &e : m_edges) {
                const QString other = e.from == id ? e.to : e.to == id ? e.from : QString();
                if (!other.isEmpty() && old.contains(other)) {
                    start = old.value(other).pos + QPointF(40, 90);
                    near = true;
                    break;
                }
            }
            if (!near) {
                const qreal a = i * 2.39996;
                start = QPointF(qCos(a), qSin(a)) * (60 + 70 * qSqrt(qreal(i)));
            }
            b.pos = start;
        }
        m_boxes << b;
    }
    if (!m_index.contains(m_selected))
        m_selected.clear();
    layoutText();
    if (first)
        m_autoFit = true;
    restart(first ? 1.0 : 0.5);
}

QHash<QString, QPointF> ClaimMapView::placedPositions() const
{
    QHash<QString, QPointF> out;
    for (int i = 0; i < m_boxes.size(); ++i)
        if (m_boxes.at(i).pinned)
            out.insert(m_nodes.at(i).id, m_boxes.at(i).pos);
    return out;
}

void ClaimMapView::unpinAll()
{
    for (Box &b : m_boxes)
        b.pinned = false;
    m_autoFit = true;
    restart(1.0);
    emit placementChanged();
}

void ClaimMapView::layoutText()
{
    QFont f = font();
    f.setPointSizeF(f.pointSizeF() * 0.92);
    const QFontMetricsF fm(f);
    const qreal width = kBoxWidth - 2 * kPad;
    for (int i = 0; i < m_nodes.size(); ++i) {
        Box &b = m_boxes[i];
        b.lines.clear();
        QString line;
        const QStringList words = m_nodes.at(i).text.simplified().split(u' ', Qt::SkipEmptyParts);
        for (const QString &w : words) {
            const QString next = line.isEmpty() ? w : line + u' ' + w;
            if (fm.horizontalAdvance(next) <= width || line.isEmpty()) {
                line = next;
            } else {
                b.lines << line;
                line = w;
            }
        }
        if (!line.isEmpty())
            b.lines << line;
        if (b.lines.size() > kMaxLines) {
            b.lines = b.lines.mid(0, kMaxLines);
            b.lines.last() = fm.elidedText(b.lines.last() + QStringLiteral(" …"), Qt::ElideRight, width);
        }
        for (QString &l : b.lines)
            l = fm.elidedText(l, Qt::ElideRight, width);
        const qreal h = qMax<qsizetype>(1, b.lines.size()) * fm.height() + 2 * kPad;
        b.size = QSizeF(kBoxWidth, h);
    }
}

QRectF ClaimMapView::worldRect(int i) const
{
    const Box &b = m_boxes.at(i);
    return QRectF(b.pos - QPointF(b.size.width() / 2, b.size.height() / 2), b.size);
}

QPointF ClaimMapView::toScreen(const QPointF &world) const
{
    return (world - m_center) * m_scale + QPointF(width() / 2.0, height() / 2.0);
}

QPointF ClaimMapView::toWorld(const QPointF &screen) const
{
    return (screen - QPointF(width() / 2.0, height() / 2.0)) / m_scale + m_center;
}

QPointF ClaimMapView::screenPosition(const QString &id) const
{
    const int i = indexOf(id);
    return i < 0 ? QPointF() : toScreen(m_boxes.at(i).pos);
}

QRectF ClaimMapView::screenRect(const QString &id) const
{
    const int i = indexOf(id);
    if (i < 0)
        return {};
    const QRectF r = worldRect(i);
    return QRectF(toScreen(r.topLeft()), toScreen(r.bottomRight()));
}

void ClaimMapView::restart(qreal alpha)
{
    m_alpha = qMax(m_alpha, alpha);
    if (!m_timer.isActive() && !m_nodes.isEmpty())
        m_timer.start();
    update();
}

void ClaimMapView::step()
{
    const int n = int(m_boxes.size());
    QList<QPointF> force(n);
    // Boxes push each other apart: gently from afar, firmly when they would touch.
    for (int i = 0; i < n; ++i) {
        for (int j = i + 1; j < n; ++j) {
            QPointF d = m_boxes.at(i).pos - m_boxes.at(j).pos;
            if (qFuzzyIsNull(d.x()) && qFuzzyIsNull(d.y()))
                d = QPointF(i - j, 1);
            const qreal dist = qMax(1.0, qSqrt(QPointF::dotProduct(d, d)));
            QPointF f = d / dist * (9000.0 / (dist * dist + 400));
            const qreal ox = (m_boxes.at(i).size.width() + m_boxes.at(j).size.width()) / 2 + kGap - qAbs(d.x());
            const qreal oy = (m_boxes.at(i).size.height() + m_boxes.at(j).size.height()) / 2 + kGap - qAbs(d.y());
            if (ox > 0 && oy > 0) {
                // Overlap: separate along the shorter way out.
                if (ox < oy * 1.6)
                    f += QPointF(d.x() >= 0 ? ox : -ox, 0) * 0.5;
                else
                    f += QPointF(0, d.y() >= 0 ? oy : -oy) * 0.5;
            }
            force[i] += f;
            force[j] -= f;
        }
    }
    // Related boxes pull together; what backs a claim settles below it.
    for (const Edge &e : m_edges) {
        const int a = indexOf(e.from), b = indexOf(e.to);
        QPointF d = m_boxes.at(b).pos - m_boxes.at(a).pos;
        const qreal dist = qMax(1.0, qSqrt(QPointF::dotProduct(d, d)));
        const QPointF pull = d / dist * (dist - kSpring) * 0.05;
        force[a] += pull;
        force[b] -= pull;
        if (e.kind == ProjectData::Relation::Supports || e.kind == ProjectData::Relation::Premise) {
            const qreal want = 110 - (m_boxes.at(a).pos.y() - m_boxes.at(b).pos.y());
            if (want > 0) {
                force[a] += QPointF(0, want * 0.03);
                force[b] -= QPointF(0, want * 0.03);
            }
        }
    }
    // Everything drifts gently to the middle, wider than high for a wide panel.
    const qreal aspect = height() > 0 ? qBound(0.5, qreal(width()) / height(), 2.5) : 1.0;
    for (int i = 0; i < n; ++i) {
        const QPointF p = m_boxes.at(i).pos;
        force[i] -= QPointF(p.x() * 0.012 / aspect, p.y() * 0.012 * aspect);
    }
    for (int i = 0; i < n; ++i) {
        Box &b = m_boxes[i];
        if (b.pinned || i == m_drag) {
            b.vel = {};
            continue;
        }
        b.vel = (b.vel + force.at(i) * m_alpha) * 0.6;
        const qreal speed = qSqrt(QPointF::dotProduct(b.vel, b.vel));
        if (speed > 30)
            b.vel *= 30 / speed;
        b.pos += b.vel;
    }
}

void ClaimMapView::tick()
{
    step();
    m_alpha *= 0.975;
    if (m_autoFit)
        fitToView();
    if (m_alpha < 0.01 && m_drag < 0) {
        m_alpha = 0;
        m_timer.stop();
        // The forces leave a crowded map roughly apart; finish the job as settle() does.
        separate();
        if (m_autoFit)
            fitToView();
    }
    update();
}

void ClaimMapView::settle()
{
    m_alpha = qMax(m_alpha, 1.0);
    for (int k = 0; k < 400 && m_alpha >= 0.01; ++k) {
        step();
        m_alpha *= 0.975;
    }
    m_alpha = 0;
    m_timer.stop();
    separate();
    fitToView();
    update();
}

// The forces keep boxes apart only roughly; on a crowded map two could still end on
// top of each other. Push overlapping boxes apart along the shorter overlap, a box
// placed by hand staying where it is.
void ClaimMapView::separate()
{
    constexpr qreal gap = 8;
    for (int pass = 0; pass < 100; ++pass) {
        bool moved = false;
        for (int i = 0; i < m_boxes.size(); ++i) {
            for (int j = i + 1; j < m_boxes.size(); ++j) {
                Box &a = m_boxes[i];
                Box &b = m_boxes[j];
                if (a.pinned && b.pinned)
                    continue;
                const QRectF ra = worldRect(i).adjusted(-gap / 2, -gap / 2, gap / 2, gap / 2);
                const QRectF rb = worldRect(j).adjusted(-gap / 2, -gap / 2, gap / 2, gap / 2);
                if (!ra.intersects(rb))
                    continue;
                const QRectF o = ra.intersected(rb);
                QPointF push = o.width() < o.height()
                                   ? QPointF(b.pos.x() >= a.pos.x() ? o.width() : -o.width(), 0)
                                   : QPointF(0, b.pos.y() >= a.pos.y() ? o.height() : -o.height());
                push += push / qMax(1.0, qSqrt(QPointF::dotProduct(push, push))); // a pixel more
                if (a.pinned)
                    b.pos += push;
                else if (b.pinned)
                    a.pos -= push;
                else {
                    a.pos -= push / 2;
                    b.pos += push / 2;
                }
                moved = true;
            }
        }
        if (!moved)
            break;
    }
}

void ClaimMapView::fitToView()
{
    if (m_boxes.isEmpty() || width() < 10 || height() < 10)
        return;
    qreal x0 = 1e9, y0 = 1e9, x1 = -1e9, y1 = -1e9;
    for (int i = 0; i < m_boxes.size(); ++i) {
        const QRectF r = worldRect(i);
        x0 = qMin(x0, r.left());
        y0 = qMin(y0, r.top());
        x1 = qMax(x1, r.right());
        y1 = qMax(y1, r.bottom());
    }
    const qreal margin = 24;
    const qreal sx = (width() - 2 * margin) / qMax(1.0, x1 - x0);
    const qreal sy = (height() - 2 * margin - 22) / qMax(1.0, y1 - y0); // room for the legend
    m_scale = qBound(0.35, qMin(sx, sy), 1.25);
    m_center = QPointF((x0 + x1) / 2, (y0 + y1) / 2 + 11 / m_scale);
    update();
}

void ClaimMapView::centerOn(const QString &id)
{
    const int i = indexOf(id);
    if (i < 0)
        return;
    // A box already in view stays where it is: moving the map would cut off the rest.
    const QRectF view = QRectF(rect()).adjusted(8, 8, -8, -30); // the legend at the bottom
    const QRectF r = screenRect(id);
    if (view.contains(r))
        return;
    m_autoFit = false;
    // Pan only as far as needed when the box fits the panel, else put it in the middle.
    if (r.width() <= view.width() && r.height() <= view.height()) {
        QPointF d;
        if (r.left() < view.left())
            d.rx() = r.left() - view.left();
        else if (r.right() > view.right())
            d.rx() = r.right() - view.right();
        if (r.top() < view.top())
            d.ry() = r.top() - view.top();
        else if (r.bottom() > view.bottom())
            d.ry() = r.bottom() - view.bottom();
        m_center += d / m_scale;
    } else {
        m_center = m_boxes.at(i).pos;
    }
    update();
}

void ClaimMapView::setSelected(const QString &id)
{
    if (id == m_selected)
        return;
    m_selected = m_index.contains(id) ? id : QString();
    update();
}

void ClaimMapView::setHighlighted(const QSet<QString> &ids)
{
    if (ids == m_highlighted)
        return;
    m_highlighted = ids;
    update();
}

int ClaimMapView::nodeAt(const QPointF &screen) const
{
    const QPointF w = toWorld(screen);
    for (int i = int(m_boxes.size()) - 1; i >= 0; --i)
        if (worldRect(i).adjusted(-3, -3, 3, 3).contains(w))
            return i;
    return -1;
}

int ClaimMapView::edgeAt(const QPointF &screen) const
{
    for (int k = 0; k < m_edges.size(); ++k) {
        const int a = indexOf(m_edges.at(k).from), b = indexOf(m_edges.at(k).to);
        const QPointF pa = toScreen(m_boxes.at(a).pos), pb = toScreen(m_boxes.at(b).pos);
        if (distanceToSegment(screen, pa, pb) < 5)
            return k;
    }
    return -1;
}

void ClaimMapView::paintEvent(QPaintEvent *)
{
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    const QPalette pal = palette();
    const QColor base = pal.color(QPalette::Base);
    const QColor text = pal.color(QPalette::Text);
    const QColor link = pal.color(QPalette::Link);
    const QColor accent = pal.color(QPalette::Highlight);
    const QColor claim = Claims::color(link);
    const bool dark = base.lightnessF() < 0.5;
    const QColor good = dark ? QColor(0x7f, 0xc9, 0x7f) : QColor(0x2e, 0x8b, 0x57);
    const QColor bad = dark ? QColor(0xef, 0x76, 0x6c) : QColor(0xc0, 0x39, 0x2b);
    const QColor quiet = mix(text, base, 0.45);
    p.fillRect(rect(), base);

    if (m_nodes.isEmpty()) {
        p.setPen(quiet);
        p.drawText(rect().adjusted(24, 0, -24, 0), Qt::AlignCenter | Qt::TextWordWrap,
                   Shortcuts::inText(tr("No conclusions yet. Select words in a source or transcript and press Ctrl+L, "
                                        "or right-click here to write one.")));
        return;
    }

    auto edgePen = [&](const Edge &e) {
        QPen pen;
        pen.setWidthF(e.undiscussed ? 2.4 : 1.5);
        pen.setCapStyle(Qt::RoundCap);
        switch (e.kind) {
        case ProjectData::Relation::Supports:
            pen.setColor(good);
            break;
        case ProjectData::Relation::Premise:
            pen.setColor(mix(text, base, 0.25));
            break;
        case ProjectData::Relation::Contradicts:
            pen.setColor(bad);
            pen.setStyle(Qt::DashLine);
            break;
        case ProjectData::Relation::Specifies:
            pen.setColor(link);
            pen.setStyle(Qt::DotLine);
            break;
        }
        return pen;
    };
    auto arrow = [&](const QPointF &tip, const QPointF &from, const QColor &c) {
        const QPointF d = tip - from;
        const qreal len = qMax(1.0, qSqrt(QPointF::dotProduct(d, d)));
        const QPointF u = d / len, n(-u.y(), u.x());
        const qreal s = 8;
        p.setPen(Qt::NoPen);
        p.setBrush(c);
        p.drawPolygon(QPolygonF({tip, tip - u * s + n * s * 0.5, tip - u * s - n * s * 0.5}));
    };

    // Relations
    for (const Edge &e : m_edges) {
        const int a = indexOf(e.from), b = indexOf(e.to);
        const QRectF ra(toScreen(worldRect(a).topLeft()), toScreen(worldRect(a).bottomRight()));
        const QRectF rb(toScreen(worldRect(b).topLeft()), toScreen(worldRect(b).bottomRight()));
        const QPointF pa = borderPoint(ra, rb.center()), pb = borderPoint(rb, ra.center());
        const QPen pen = edgePen(e);
        p.setPen(pen);
        p.setBrush(Qt::NoBrush);
        p.drawLine(pa, pb);
        if (e.kind != ProjectData::Relation::Contradicts)
            arrow(pb, pa, pen.color());
        if (e.undiscussed) {
            const QPointF mid = (pa + pb) / 2;
            p.setPen(Qt::NoPen);
            p.setBrush(bad);
            p.drawEllipse(mid, 8, 8);
            p.setPen(base);
            QFont f = font();
            f.setBold(true);
            f.setPointSizeF(f.pointSizeF() * 0.8);
            p.setFont(f);
            p.drawText(QRectF(mid - QPointF(8, 8), QSizeF(16, 16)), Qt::AlignCenter, QStringLiteral("?"));
        }
    }
    if (m_linkFrom >= 0) {
        QPen pen(accent, 1.6, Qt::DashLine);
        p.setPen(pen);
        p.drawLine(toScreen(m_boxes.at(m_linkFrom).pos), m_linkTo);
    }

    // Claims
    QFont f = font();
    f.setPointSizeF(f.pointSizeF() * 0.92);
    const QFontMetricsF fm(f);
    QFont small = font();
    small.setPointSizeF(small.pointSizeF() * 0.74);
    small.setBold(true);
    const QColor card = dark ? base.lighter(125) : mix(base, text, 0.035);
    for (int i = 0; i < m_nodes.size(); ++i) {
        const Node &node = m_nodes.at(i);
        const QRectF r(toScreen(worldRect(i).topLeft()), toScreen(worldRect(i).bottomRight()));
        if (!r.intersects(rect()))
            continue;
        const bool sel = node.id == m_selected;
        const bool lit = m_highlighted.contains(node.id);
        if (sel) {
            p.setPen(Qt::NoPen);
            p.setBrush(QColor(accent.red(), accent.green(), accent.blue(), 70));
            p.drawRoundedRect(r.adjusted(-4, -4, 4, 4), 11, 11);
        }
        QPen border(node.bare ? bad : claim, sel ? 2.0 : 1.3);
        if (node.unused)
            border.setStyle(Qt::DashLine);
        p.setPen(border);
        p.setBrush(lit ? mix(card, claim, dark ? 0.30 : 0.18) : card);
        p.drawRoundedRect(r, 8, 8);
        // Text, scaled with the map.
        p.save();
        p.translate(r.topLeft());
        p.scale(m_scale, m_scale);
        p.setFont(f);
        p.setPen(node.unused ? mix(text, base, 0.2) : text);
        qreal y = kPad + fm.ascent();
        for (const QString &line : m_boxes.at(i).lines) {
            p.drawText(QPointF(kPad, y), line);
            y += fm.height();
        }
        p.restore();
        // Evidence count, or a warning when nothing backs the claim.
        p.setFont(small);
        const qreal br = 8.5;
        const QPointF badge = r.topRight() + QPointF(-2, 2);
        p.setPen(Qt::NoPen);
        if (node.bare) {
            p.setBrush(bad);
            p.drawEllipse(badge, br, br);
            p.setPen(base);
            p.drawText(QRectF(badge - QPointF(br, br), QSizeF(2 * br, 2 * br)), Qt::AlignCenter, QStringLiteral("!"));
        } else if (node.evidence > 0) {
            p.setBrush(claim);
            p.drawEllipse(badge, br, br);
            p.setPen(base);
            p.drawText(QRectF(badge - QPointF(br, br), QSizeF(2 * br, 2 * br)), Qt::AlignCenter,
                       QString::number(node.evidence));
        }
    }

    // Legend
    QFont lf = font();
    lf.setPointSizeF(lf.pointSizeF() * 0.78);
    p.setFont(lf);
    const QFontMetricsF lfm(lf);
    qreal x = 10;
    const qreal y = height() - 10;
    const QList<QPair<ProjectData::Relation, QString>> legend = {
        {ProjectData::Relation::Supports, tr("supports")},
        {ProjectData::Relation::Premise, tr("premise")},
        {ProjectData::Relation::Specifies, tr("specifies")},
        {ProjectData::Relation::Contradicts, tr("contradicts")}};
    for (const auto &[kind, label] : legend) {
        Edge e;
        e.kind = kind;
        p.setPen(edgePen(e));
        p.drawLine(QPointF(x, y - 4), QPointF(x + 18, y - 4));
        if (kind != ProjectData::Relation::Contradicts)
            arrow(QPointF(x + 20, y - 4), QPointF(x, y - 4), edgePen(e).color());
        p.setPen(quiet);
        p.drawText(QPointF(x + 25, y), label);
        x += 25 + lfm.horizontalAdvance(label) + 14;
    }
}

void ClaimMapView::mousePressEvent(QMouseEvent *event)
{
    m_pressPos = m_lastPos = event->position();
    m_moved = false;
    if (event->button() != Qt::LeftButton)
        return;
    const int i = nodeAt(event->position());
    if (i >= 0) {
        if (event->modifiers() & Qt::ShiftModifier) {
            m_linkFrom = i;
            m_linkTo = event->position();
        } else {
            m_drag = i;
        }
        if (m_nodes.at(i).id != m_selected) {
            m_selected = m_nodes.at(i).id;
            emit claimSelected(m_selected);
        }
        update();
        return;
    }
    m_panning = true;
    setCursor(Qt::ClosedHandCursor);
}

void ClaimMapView::mouseMoveEvent(QMouseEvent *event)
{
    const QPointF d = event->position() - m_lastPos;
    m_lastPos = event->position();
    if ((event->position() - m_pressPos).manhattanLength() > 4)
        m_moved = true;
    if (m_linkFrom >= 0) {
        m_linkTo = event->position();
        update();
        return;
    }
    if (m_drag >= 0 && m_moved) {
        m_autoFit = false;
        m_boxes[m_drag].pos = toWorld(event->position());
        restart(0.3);
        return;
    }
    if (m_panning) {
        m_autoFit = false;
        m_center -= d / m_scale;
        update();
        return;
    }
    const int i = nodeAt(event->position());
    setCursor(i >= 0 ? Qt::PointingHandCursor : Qt::ArrowCursor);
    if (i >= 0) {
        const Node &n = m_nodes.at(i);
        QString tip = n.text;
        if (n.bare)
            tip += u'\n' + tr("Nothing backs this conclusion yet: no fragment and no supporting conclusion.");
        if (n.unused)
            tip += u'\n' + tr("Not used in any text yet.");
        setToolTip(tip);
    } else {
        const int k = edgeAt(event->position());
        setToolTip(k >= 0 && m_edges.at(k).undiscussed
                       ? tr("These conclusions contradict each other and no text discusses both yet.")
                       : QString());
    }
}

void ClaimMapView::mouseReleaseEvent(QMouseEvent *event)
{
    if (m_linkFrom >= 0) {
        const int to = nodeAt(event->position());
        const int from = m_linkFrom;
        m_linkFrom = -1;
        update();
        if (to >= 0 && to != from)
            emit relationDrawn(m_nodes.at(from).id, m_nodes.at(to).id);
        return;
    }
    if (m_drag >= 0) {
        if (m_moved) {
            m_boxes[m_drag].pinned = true; // placed by hand: it stays
            emit placementChanged();
        }
        m_drag = -1;
        restart(0.15);
    }
    if (m_panning) {
        m_panning = false;
        setCursor(Qt::ArrowCursor);
    }
}

void ClaimMapView::mouseDoubleClickEvent(QMouseEvent *event)
{
    const int i = nodeAt(event->position());
    if (i >= 0) {
        emit claimActivated(m_nodes.at(i).id);
        return;
    }
    m_autoFit = true;
    fitToView();
}

void ClaimMapView::wheelEvent(QWheelEvent *event)
{
    const QPointF at = event->position();
    const QPointF before = toWorld(at);
    m_scale = qBound(0.25, m_scale * qPow(1.0015, event->angleDelta().y()), 2.5);
    m_center += before - toWorld(at);
    m_autoFit = false;
    update();
}

void ClaimMapView::contextMenuEvent(QContextMenuEvent *event)
{
    const int i = nodeAt(event->pos());
    if (i >= 0) {
        m_selected = m_nodes.at(i).id;
        emit claimSelected(m_selected);
        update();
        emit nodeMenuRequested(m_nodes.at(i).id, event->globalPos());
        return;
    }
    const int k = edgeAt(event->pos());
    if (k >= 0) {
        emit edgeMenuRequested(m_edges.at(k).from, m_edges.at(k).to, event->globalPos());
        return;
    }
    emit backgroundMenuRequested(event->globalPos());
}

void ClaimMapView::resizeEvent(QResizeEvent *)
{
    if (m_autoFit)
        fitToView();
}

void ClaimMapView::changeEvent(QEvent *event)
{
    QWidget::changeEvent(event);
    if (event->type() == QEvent::FontChange) {
        layoutText();
        update();
    }
}
