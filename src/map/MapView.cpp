// SPDX-License-Identifier: MPL-2.0
#include "MapView.h"

#include "claims/Claims.h"

#include <QMouseEvent>
#include <QResizeEvent>
#include <QPainter>
#include <QPainterPath>
#include <QtMath>

#include <numeric>

namespace {
constexpr qreal kAlphaMin = 0.002;
constexpr qreal kAlphaDecay = 0.0228; // 1 - 0.001^(1/300)
constexpr qreal kVelocityDecay = 0.4;
constexpr qreal kCharge = -150;
constexpr qreal kMaxChargeDistance = 420;
constexpr qreal kLinkDistance = 42;
constexpr qreal kGravity = 0.06;

QColor mix(const QColor &a, const QColor &b, qreal t)
{
    return QColor::fromRgbF(a.redF() * (1 - t) + b.redF() * t, a.greenF() * (1 - t) + b.greenF() * t,
                            a.blueF() * (1 - t) + b.blueF() * t, a.alphaF() * (1 - t) + b.alphaF() * t);
}
QColor withAlpha(QColor c, qreal a)
{
    c.setAlphaF(qBound(0.0, a, 1.0));
    return c;
}
} // namespace

MapView::MapView(QWidget *parent)
    : QWidget(parent)
{
    setMouseTracking(true);
    setMinimumSize(120, 120);
    setAttribute(Qt::WA_OpaquePaintEvent, false);
    m_timer.setInterval(16);
    connect(&m_timer, &QTimer::timeout, this, &MapView::tick);
}

void MapView::setGraph(const LinkGraph &graph)
{
    QHash<QString, Body> old;
    for (int i = 0; i < m_graph.nodes.size(); ++i)
        old.insert(m_graph.nodes.at(i).id, m_bodies.at(i));
    const bool sameNodes = [&] {
        if (graph.nodes.size() != m_graph.nodes.size())
            return false;
        for (const auto &n : graph.nodes)
            if (!old.contains(n.id))
                return false;
        return graph.edges.size() == m_graph.edges.size();
    }();

    m_graph = graph;
    m_adj = QList<QList<int>>(graph.nodes.size());
    for (const auto &e : graph.edges) {
        m_adj[e.a] << e.b;
        m_adj[e.b] << e.a;
    }
    m_bodies = QList<Body>(graph.nodes.size());
    QList<bool> placed(graph.nodes.size(), false);
    for (int i = 0; i < graph.nodes.size(); ++i) {
        const auto it = old.constFind(graph.nodes.at(i).id);
        if (it != old.cend()) {
            m_bodies[i] = *it;
            m_bodies[i].fixed = false;
            placed[i] = true;
        }
    }
    // New nodes start next to a placed neighbour, or on a spiral.
    const qreal golden = M_PI * (3 - qSqrt(5));
    for (int i = 0; i < graph.nodes.size(); ++i) {
        if (placed[i])
            continue;
        QPointF p;
        bool near = false;
        for (int j : m_adj.at(i))
            if (placed[j]) {
                p = m_bodies.at(j).pos;
                near = true;
                break;
            }
        const qreal r = near ? 12 : 10 * qSqrt(0.5 + i);
        const qreal a = i * golden;
        m_bodies[i].pos = p + QPointF(r * qCos(a), r * qSin(a));
        placed[i] = true;
    }
    m_hover = -1;
    m_drag = -1;
    if (!sameNodes)
        restart(old.isEmpty() ? 1.0 : 0.6);
    update();
}

void MapView::setCurrent(const QString &id)
{
    if (m_current == id)
        return;
    m_current = id;
    update();
}

QPointF MapView::nodePosition(const QString &id) const
{
    const int i = m_graph.indexOf(id);
    return i < 0 ? QPointF() : m_bodies.at(i).pos;
}

void MapView::restart(qreal alpha)
{
    m_alpha = qMax(m_alpha, alpha);
    if (!m_timer.isActive())
        m_timer.start();
}

void MapView::settle()
{
    m_alpha = 1;
    m_alphaTarget = 0;
    while (m_alpha >= kAlphaMin)
        step();
    m_timer.stop();
    fitToView(false);
    update();
}

void MapView::step()
{
    const int n = int(m_bodies.size());
    m_alpha += (m_alphaTarget - m_alpha) * kAlphaDecay;
    // Repulsion between all nodes (n is small: a project's notes).
    for (int i = 0; i < n; ++i) {
        for (int j = i + 1; j < n; ++j) {
            QPointF d = m_bodies[j].pos - m_bodies[i].pos;
            qreal l2 = QPointF::dotProduct(d, d);
            if (l2 > kMaxChargeDistance * kMaxChargeDistance)
                continue;
            if (l2 < 1) {
                d = QPointF((i - j) * 0.37 + 0.1, (j - i) * 0.29 + 0.1);
                l2 = QPointF::dotProduct(d, d);
            }
            const QPointF f = d * (kCharge * m_alpha / l2);
            m_bodies[j].vel -= f;
            m_bodies[i].vel += f;
        }
    }
    // Links pull like springs.
    for (const auto &e : m_graph.edges) {
        Body &a = m_bodies[e.a];
        Body &b = m_bodies[e.b];
        QPointF d = (b.pos + b.vel) - (a.pos + a.vel);
        qreal l = qSqrt(QPointF::dotProduct(d, d));
        if (l < 1e-6)
            continue;
        const int da = m_adj.at(e.a).size(), db = m_adj.at(e.b).size();
        const qreal strength = 1.0 / qMin(da, db);
        const qreal k = (l - kLinkDistance) / l * m_alpha * strength;
        d *= k;
        const qreal bias = qreal(da) / (da + db);
        b.vel -= d * bias;
        a.vel += d * (1 - bias);
    }
    // Gentle pull to the centre keeps loose notes in view; it is stronger
    // across the short side, so a tall side panel gets a tall map.
    const qreal aspect = qBound(0.25, qreal(qMax(1, height())) / qMax(1, width()), 4.0);
    const QPointF gravity(kGravity * qPow(aspect, 1.5), kGravity / aspect);
    for (Body &b : m_bodies) {
        b.vel -= QPointF(b.pos.x() * gravity.x(), b.pos.y() * gravity.y()) * m_alpha;
        if (b.fixed) {
            b.vel = {};
            continue;
        }
        b.vel *= (1 - kVelocityDecay);
        b.pos += b.vel;
    }
}

void MapView::tick()
{
    bool busy = false;
    if (m_alpha >= kAlphaMin || m_alphaTarget > 0) {
        step();
        busy = true;
    }
    const qreal fadeTarget = m_hover >= 0 ? 1.0 : 0.0;
    if (!qFuzzyCompare(m_hoverFade + 1, fadeTarget + 1)) {
        m_hoverFade += (fadeTarget - m_hoverFade) * 0.25;
        if (qAbs(m_hoverFade - fadeTarget) < 0.02)
            m_hoverFade = fadeTarget;
        busy = true;
    }
    if (m_autoFit && !m_bodies.isEmpty()) {
        qreal s;
        QPointF c;
        fitTarget(&s, &c);
        if (qAbs(s - m_scale) > 0.002 || QLineF(c, m_center).length() > 0.3) {
            m_scale += (s - m_scale) * 0.12;
            m_center += (c - m_center) * 0.12;
            busy = true;
        }
    }
    if (!busy)
        m_timer.stop();
    update();
}

qreal MapView::radius(int i) const
{
    const auto &node = m_graph.nodes.at(i);
    qreal r = 3.2 + 1.6 * qSqrt(qreal(node.degree));
    if (node.kind == LinkGraph::MissingNote || node.kind == LinkGraph::MissingSource || node.kind == LinkGraph::MissingClaim)
        r = qMin(r, 4.0);
    return r;
}

QPointF MapView::toScreen(const QPointF &world) const
{
    return (world - m_center) * m_scale + QPointF(width() / 2.0, height() / 2.0);
}

QPointF MapView::toWorld(const QPointF &screen) const
{
    return (screen - QPointF(width() / 2.0, height() / 2.0)) / m_scale + m_center;
}

void MapView::fitTarget(qreal *scale, QPointF *center) const
{
    if (m_bodies.isEmpty()) {
        *scale = 1;
        *center = {};
        return;
    }
    // QRectF::united skips empty rectangles, so take the extremes by hand.
    qreal x0 = 1e18, y0 = 1e18, x1 = -1e18, y1 = -1e18;
    for (const Body &b : m_bodies) {
        x0 = qMin(x0, b.pos.x());
        y0 = qMin(y0, b.pos.y());
        x1 = qMax(x1, b.pos.x());
        y1 = qMax(y1, b.pos.y());
    }
    // Margins in screen pixels leave room for the labels at any zoom.
    const qreal padX = 44, padTop = 14, padBottom = 26;
    const qreal bw = qMax(1.0, x1 - x0), bh = qMax(1.0, y1 - y0);
    const qreal sx = (width() - 2 * padX) / bw;
    const qreal sy = (height() - padTop - padBottom) / bh;
    *scale = qBound(0.2, qMin(sx, sy), 1.6);
    *center = QPointF((x0 + x1) / 2, (y0 + y1) / 2 + (padBottom - padTop) / 2 / *scale);
}

void MapView::fitToView(bool animate)
{
    m_autoFit = true;
    if (animate) {
        restart(0);
        return;
    }
    fitTarget(&m_scale, &m_center);
    update();
}

int MapView::nodeAt(const QPointF &screen) const
{
    const QPointF w = toWorld(screen);
    int best = -1;
    qreal bestD = 1e18;
    for (int i = 0; i < m_bodies.size(); ++i) {
        const qreal d = QLineF(w, m_bodies.at(i).pos).length();
        const qreal reach = radius(i) + 5 / m_scale;
        if (d <= reach && d < bestD) {
            best = i;
            bestD = d;
        }
    }
    return best;
}

void MapView::setHover(int i)
{
    if (i == m_hover)
        return;
    m_hover = i;
    setCursor(i >= 0 ? Qt::PointingHandCursor : Qt::ArrowCursor);
    if (!m_timer.isActive())
        m_timer.start();
    update();
}

void MapView::paintEvent(QPaintEvent *)
{
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    const QPalette pal = palette();
    const QColor base = pal.color(QPalette::Base);
    const QColor text = pal.color(QPalette::Text);
    const QColor accent = pal.color(QPalette::Highlight);
    const QColor link = pal.color(QPalette::Link);
    const QColor noteColor = mix(text, base, 0.42);
    const QColor claimColor = Claims::color(link);
    const QColor ghost = mix(text, base, 0.7);

    if (m_graph.isEmpty()) {
        p.setPen(mix(text, base, 0.5));
        p.drawText(rect().adjusted(16, 16, -16, -16), Qt::AlignCenter | Qt::TextWordWrap,
                   tr("No links yet.\nLink notes with [[name]] or cite a source with [@key]."));
        return;
    }

    // Who is lit while hovering: the node and its neighbours.
    const int focus = m_hover >= 0 ? m_hover : m_drag;
    QSet<int> lit;
    if (focus >= 0) {
        lit.insert(focus);
        for (int j : m_adj.at(focus))
            lit.insert(j);
    }
    const qreal fade = focus >= 0 ? qMax(m_hoverFade, m_drag >= 0 ? 1.0 : 0.0) : m_hoverFade;
    auto dim = [&](int i) { return (focus >= 0 && !lit.contains(i)) ? 1.0 - 0.8 * fade : 1.0; };

    // Edges
    for (const auto &e : m_graph.edges) {
        const bool hot = focus >= 0 && (e.a == focus || e.b == focus);
        QColor c = hot ? withAlpha(accent, 0.35 + 0.5 * fade) : withAlpha(text, 0.16 * (focus >= 0 ? 1 - 0.7 * fade : 1));
        p.setPen(QPen(c, hot ? 1.6 : 1.0));
        p.drawLine(toScreen(m_bodies.at(e.a).pos), toScreen(m_bodies.at(e.b).pos));
    }

    // Nodes
    const int cur = m_graph.indexOf(m_current);
    for (int i = 0; i < m_bodies.size(); ++i) {
        const auto &node = m_graph.nodes.at(i);
        const QPointF c = toScreen(m_bodies.at(i).pos);
        const qreal r = radius(i) * qBound(0.6, m_scale, 1.8);
        QColor fill;
        switch (node.kind) {
        case LinkGraph::Note:
            fill = noteColor;
            break;
        case LinkGraph::MissingNote:
            fill = ghost;
            break;
        case LinkGraph::Source:
            fill = link;
            break;
        case LinkGraph::MissingSource:
            fill = mix(link, base, 0.45);
            break;
        case LinkGraph::Claim:
            fill = claimColor;
            break;
        case LinkGraph::MissingClaim:
            fill = mix(claimColor, base, 0.45);
            break;
        }
        if (i == cur || (focus >= 0 && i == focus))
            fill = accent;
        const qreal a = dim(i);
        if (i == cur) {
            p.setPen(Qt::NoPen);
            p.setBrush(withAlpha(accent, 0.22 * a));
            p.drawEllipse(c, r + 5, r + 5);
        }
        const bool hollow = node.kind == LinkGraph::MissingNote || node.kind == LinkGraph::MissingSource
                            || node.kind == LinkGraph::MissingClaim;
        if (hollow) {
            p.setPen(QPen(withAlpha(fill, a), 1.4));
            p.setBrush(withAlpha(base, a));
        } else {
            p.setPen(Qt::NoPen);
            p.setBrush(withAlpha(fill, a));
        }
        if (node.kind == LinkGraph::Source || node.kind == LinkGraph::MissingSource) {
            // Sources are rounded squares, notes are circles.
            const QRectF sq(c.x() - r * 0.9, c.y() - r * 0.9, r * 1.8, r * 1.8);
            p.drawRoundedRect(sq, r * 0.45, r * 0.45);
        } else if (node.kind == LinkGraph::Claim || node.kind == LinkGraph::MissingClaim) {
            // Conclusions are diamonds.
            const qreal d = r * 1.25;
            p.drawPolygon(QPolygonF({c + QPointF(0, -d), c + QPointF(d, 0), c + QPointF(0, d), c + QPointF(-d, 0)}));
        } else {
            p.drawEllipse(c, r, r);
        }
    }

    // Labels fade in as you zoom; hovered, neighbours and the current note always show.
    QFont f = font();
    f.setPointSizeF(f.pointSizeF() * 0.86);
    p.setFont(f);
    const QFontMetricsF fm(f);
    const qreal zoomAlpha = qBound(0.0, (m_scale - 0.55) / 0.45, 1.0);
    // The most important labels first; later ones that would overlap are left out.
    QList<int> order(m_bodies.size());
    std::iota(order.begin(), order.end(), 0);
    auto rank = [&](int i) {
        if (i == focus)
            return 0;
        if (i == cur)
            return 1;
        if (lit.contains(i))
            return 2;
        if (cur >= 0 && m_adj.at(cur).contains(i))
            return 3;
        return 4;
    };
    std::stable_sort(order.begin(), order.end(), [&](int a, int b) {
        const int ra = rank(a), rb = rank(b);
        return ra != rb ? ra < rb : m_graph.nodes.at(a).degree > m_graph.nodes.at(b).degree;
    });
    QList<QRectF> taken;
    for (int i : order) {
        const bool important = rank(i) <= 3 && !(focus >= 0 && rank(i) == 3 && !lit.contains(i));
        qreal a = important ? 1.0 : zoomAlpha * dim(i);
        if (focus >= 0 && !lit.contains(i))
            a *= (1 - fade);
        if (a < 0.03)
            continue;
        const auto &node = m_graph.nodes.at(i);
        const QPointF c = toScreen(m_bodies.at(i).pos);
        const qreal r = radius(i) * qBound(0.6, m_scale, 1.8);
        const QString label = fm.elidedText(node.label, Qt::ElideRight, qMin(150, width() / 2));
        const qreal w = fm.horizontalAdvance(label);
        // A label near an edge slides inwards rather than being cut by it.
        const qreal left = qBound(4.0, c.x() - w / 2, qMax(4.0, width() - 4 - w));
        const QRectF box(left, c.y() + r + 3, w, fm.height());
        bool overlaps = false;
        for (const QRectF &t : taken)
            overlaps = overlaps || t.intersects(box.adjusted(-2, 0, 2, 0));
        if (overlaps && rank(i) > 1)
            continue;
        taken << box;
        QColor tc = node.kind == LinkGraph::MissingNote || node.kind == LinkGraph::MissingSource
                            || node.kind == LinkGraph::MissingClaim
                        ? mix(text, base, 0.45)
                        : text;
        if (i == focus)
            tc = text;
        p.setPen(withAlpha(tc, a * (important ? 1.0 : 0.85)));
        p.drawText(QPointF(box.left(), box.top() + fm.ascent()), label);
    }
}

void MapView::mousePressEvent(QMouseEvent *event)
{
    m_pressPos = m_lastPos = event->position();
    m_moved = false;
    if (event->button() != Qt::LeftButton)
        return;
    const int i = nodeAt(event->position());
    if (i >= 0) {
        m_drag = i;
        m_bodies[i].fixed = true;
        m_alphaTarget = 0.25;
        restart(0.25);
    } else {
        m_panning = true;
        setCursor(Qt::ClosedHandCursor);
    }
}

void MapView::mouseMoveEvent(QMouseEvent *event)
{
    const QPointF pos = event->position();
    if (QLineF(pos, m_pressPos).length() > 4)
        m_moved = true;
    if (m_drag >= 0) {
        m_bodies[m_drag].pos = toWorld(pos);
        m_autoFit = false;
        update();
    } else if (m_panning) {
        m_center -= (pos - m_lastPos) / m_scale;
        m_autoFit = false;
        update();
    } else {
        setHover(nodeAt(pos));
    }
    m_lastPos = pos;
}

void MapView::mouseReleaseEvent(QMouseEvent *event)
{
    if (m_drag >= 0) {
        const int i = m_drag;
        m_bodies[i].fixed = false;
        m_drag = -1;
        m_alphaTarget = 0;
        restart(0.1);
        if (!m_moved && event->button() == Qt::LeftButton) {
            const auto &node = m_graph.nodes.at(i);
            switch (node.kind) {
            case LinkGraph::Note:
                emit noteActivated(node.path);
                break;
            case LinkGraph::MissingNote:
                emit missingNoteActivated(node.key);
                break;
            case LinkGraph::Source:
            case LinkGraph::MissingSource:
                emit sourceActivated(node.key);
                break;
            case LinkGraph::Claim:
            case LinkGraph::MissingClaim:
                emit claimActivated(node.key);
                break;
            }
        }
    }
    if (m_panning) {
        m_panning = false;
        setCursor(Qt::ArrowCursor);
    }
}

void MapView::mouseDoubleClickEvent(QMouseEvent *event)
{
    if (nodeAt(event->position()) < 0)
        fitToView(true);
}

void MapView::wheelEvent(QWheelEvent *event)
{
    const qreal steps = event->angleDelta().y() / 120.0;
    if (qFuzzyIsNull(steps))
        return;
    const QPointF anchor = toWorld(event->position());
    m_scale = qBound(0.15, m_scale * qPow(1.15, steps), 5.0);
    // Keep the point under the cursor in place.
    m_center = anchor - (event->position() - QPointF(width() / 2.0, height() / 2.0)) / m_scale;
    m_autoFit = false;
    update();
    event->accept();
}

void MapView::leaveEvent(QEvent *)
{
    setHover(-1);
}

void MapView::resizeEvent(QResizeEvent *event)
{
    // The layout follows the panel's shape: let it move a little.
    const QSize old = event->oldSize();
    if (old.isValid() && !m_bodies.isEmpty() && isVisible()) {
        const qreal a0 = qreal(qMax(1, old.height())) / qMax(1, old.width());
        const qreal a1 = qreal(qMax(1, height())) / qMax(1, width());
        if (qAbs(a1 / a0 - 1) > 0.15)
            restart(0.3);
    }
    if (m_autoFit && !m_timer.isActive())
        fitToView(false);
}

void MapView::changeEvent(QEvent *event)
{
    if (event->type() == QEvent::PaletteChange)
        update();
    QWidget::changeEvent(event);
}
