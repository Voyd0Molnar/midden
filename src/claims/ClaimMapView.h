// SPDX-License-Identifier: MPL-2.0
#pragma once

#include "project/ProjectData.h"

#include <QHash>
#include <QPointF>
#include <QSet>
#include <QTimer>
#include <QWidget>

// The map of conclusions: boxes for claims, arrows for relations. Drag a box to
// place it (it stays there), Shift+drag from one box to another to relate them,
// drag the background to pan, wheel to zoom, double-click the background to fit.
class ClaimMapView : public QWidget
{
    Q_OBJECT
public:
    struct Node {
        QString id;
        QString text;
        int evidence = 0;
        bool unused = false; // not referenced in any text
        bool bare = false;   // nothing backs it
    };
    struct Edge {
        QString from;
        QString to;
        ProjectData::Relation kind = ProjectData::Relation::Supports;
        bool undiscussed = false; // a contradiction no text takes up
    };

    explicit ClaimMapView(QWidget *parent = nullptr);

    // Placed boxes keep their place; others are laid out around them.
    void setContent(const QList<Node> &nodes, const QList<Edge> &edges, const QHash<QString, QPointF> &placed);
    QHash<QString, QPointF> placedPositions() const; // the boxes the user moved
    void unpinAll();

    void setSelected(const QString &id);
    QString selected() const { return m_selected; }
    void setHighlighted(const QSet<QString> &ids); // used by the paragraph at the cursor
    QSet<QString> highlighted() const { return m_highlighted; }
    void centerOn(const QString &id);
    void fitToView();
    void settle();
    bool isRunning() const { return m_timer.isActive(); }
    QPointF screenPosition(const QString &id) const;
    QRectF screenRect(const QString &id) const;
    int nodeCount() const { return int(m_nodes.size()); }
    QSize sizeHint() const override { return {420, 320}; }

signals:
    void claimSelected(const QString &id);
    void claimActivated(const QString &id); // double-click
    void relationDrawn(const QString &from, const QString &to);
    void nodeMenuRequested(const QString &id, const QPoint &globalPos);
    void edgeMenuRequested(const QString &from, const QString &to, const QPoint &globalPos);
    void backgroundMenuRequested(const QPoint &globalPos);
    void placementChanged();

protected:
    void paintEvent(QPaintEvent *event) override;
    void mousePressEvent(QMouseEvent *event) override;
    void mouseMoveEvent(QMouseEvent *event) override;
    void mouseReleaseEvent(QMouseEvent *event) override;
    void mouseDoubleClickEvent(QMouseEvent *event) override;
    void wheelEvent(QWheelEvent *event) override;
    void contextMenuEvent(QContextMenuEvent *event) override;
    void resizeEvent(QResizeEvent *event) override;
    void changeEvent(QEvent *event) override;

private:
    struct Box {
        QPointF pos;
        QPointF vel;
        QSizeF size;
        bool pinned = false;
        QStringList lines;
    };
    void layoutText();
    void restart(qreal alpha = 1.0);
    void tick();
    void step();
    void separate();
    int nodeAt(const QPointF &screen) const;
    int edgeAt(const QPointF &screen) const;
    QRectF worldRect(int i) const;
    QPointF toScreen(const QPointF &world) const;
    QPointF toWorld(const QPointF &screen) const;
    int indexOf(const QString &id) const;

    QList<Node> m_nodes;
    QList<Edge> m_edges;
    QList<Box> m_boxes;
    QHash<QString, int> m_index;
    QString m_selected;
    QSet<QString> m_highlighted;

    QTimer m_timer;
    qreal m_alpha = 0;
    qreal m_scale = 1.0;
    QPointF m_center;
    bool m_autoFit = true;

    int m_drag = -1;
    int m_linkFrom = -1;
    QPointF m_linkTo;
    bool m_panning = false;
    bool m_moved = false;
    QPointF m_pressPos;
    QPointF m_lastPos;
};
