// SPDX-License-Identifier: MPL-2.0
#pragma once

#include "LinkGraph.h"

#include <QElapsedTimer>
#include <QHash>
#include <QPointF>
#include <QTimer>
#include <QWidget>

// A force-directed map of notes and sources: drag nodes, pan, wheel to zoom,
// hover to see a node's neighbours, click to open.
class MapView : public QWidget
{
    Q_OBJECT
public:
    explicit MapView(QWidget *parent = nullptr);

    // Keeps the positions of nodes that stay.
    void setGraph(const LinkGraph &graph);
    const LinkGraph &graph() const { return m_graph; }
    void setCurrent(const QString &id);
    QString current() const { return m_current; }
    // Runs the layout to rest without animating (tests, screenshots).
    void settle();
    void fitToView(bool animate = true);
    QPointF nodePosition(const QString &id) const;
    QPointF screenPosition(const QString &id) const { return toScreen(nodePosition(id)); }
    bool isRunning() const { return m_timer.isActive(); }
    QSize sizeHint() const override { return {260, 260}; }

signals:
    void noteActivated(const QString &path);
    void missingNoteActivated(const QString &name);
    void sourceActivated(const QString &key);
    void claimActivated(const QString &id);

protected:
    void paintEvent(QPaintEvent *event) override;
    void mousePressEvent(QMouseEvent *event) override;
    void mouseMoveEvent(QMouseEvent *event) override;
    void mouseReleaseEvent(QMouseEvent *event) override;
    void mouseDoubleClickEvent(QMouseEvent *event) override;
    void wheelEvent(QWheelEvent *event) override;
    void leaveEvent(QEvent *event) override;
    void resizeEvent(QResizeEvent *event) override;
    void changeEvent(QEvent *event) override;

private:
    struct Body {
        QPointF pos;
        QPointF vel;
        bool fixed = false;
    };
    void restart(qreal alpha = 1.0);
    void tick();
    void step();
    qreal radius(int i) const;
    int nodeAt(const QPointF &screen) const;
    QPointF toScreen(const QPointF &world) const;
    QPointF toWorld(const QPointF &screen) const;
    void fitTarget(qreal *scale, QPointF *center) const;
    void setHover(int i);

    LinkGraph m_graph;
    QList<Body> m_bodies;
    QList<QList<int>> m_adj;
    QString m_current;
    QTimer m_timer;
    qreal m_alpha = 0;
    qreal m_alphaTarget = 0;

    qreal m_scale = 1.0;
    QPointF m_center; // world point at the widget centre
    bool m_autoFit = true;

    int m_hover = -1;
    qreal m_hoverFade = 0; // 0..1
    int m_drag = -1;
    bool m_panning = false;
    QPointF m_pressPos;
    QPointF m_lastPos;
    bool m_moved = false;
};
