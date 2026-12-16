// SPDX-License-Identifier: MPL-2.0
#pragma once

#include "LinkGraph.h"

#include <QWidget>

class MapView;
class QToolButton;

// The map tab: the whole project or the neighbourhood of the open note.
class MapPanel : public QWidget
{
    Q_OBJECT
public:
    explicit MapPanel(QWidget *parent = nullptr);

    void setGraph(const LinkGraph &graph);
    void setCurrentNote(const QString &id);
    MapView *view() const { return m_view; }
    bool isLocal() const;
    void setLocal(bool local);
    void setShowSources(bool show);

signals:
    void noteActivated(const QString &path);
    void missingNoteActivated(const QString &name);
    void sourceActivated(const QString &key);
    void claimActivated(const QString &id);

private:
    void update();

    LinkGraph m_full;
    QString m_current;
    MapView *m_view;
    QToolButton *m_local;
    QToolButton *m_all;
    QToolButton *m_sources;
    QToolButton *m_fit;
};
