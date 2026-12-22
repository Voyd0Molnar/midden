// SPDX-License-Identifier: MPL-2.0
#pragma once

#include "claims/Claims.h"

#include <QTimer>
#include <QWidget>

class ClaimMapView;
class ProjectData;
class QLabel;
class QListWidget;
class QPlainTextEdit;
class QPushButton;
class QStackedWidget;
class QToolButton;

// The Conclusions tab on the right: the map of claims above, the chosen claim
// below with its text, where it is used, its evidence and its relations.
class ClaimsPanel : public QWidget
{
    Q_OBJECT
public:
    explicit ClaimsPanel(QWidget *parent = nullptr);

    void setProject(ProjectData *data);
    // Rebuilds from the data; `usage` says which texts reference which claims.
    void refresh(const Claims::Usage &usage);
    void refresh() { refresh(m_usage); }
    void showKeys(); // the hints, with the present keys
    void select(const QString &id);
    QString selected() const { return m_selected; }
    // The claims the paragraph at the cursor uses, lit on the map.
    void setParagraphClaims(const QStringList &ids);
    const Claims::Check &check() const { return m_check; }
    ClaimMapView *map() const { return m_map; }

    // Writes a new claim (asks for its text when empty); returns its id or empty.
    QString newClaim(const QString &text = QString());
    // A one-line description of a fragment: "W03 0:43 — „quote…”".
    static QString describe(const ProjectData *data, const QString &fragmentId, int quoteLength = 70);

signals:
    void insertReferenceRequested(const QString &claimId);
    void fragmentActivated(const QString &fragmentId);
    void insertQuoteRequested(const QString &fragmentId);
    void message(const QString &text);

private:
    void showDetails();
    void saveText();
    void savePlacement();
    void chooseRelation(const QString &from, const QString &to, const QPoint &globalPos);
    void nodeMenu(const QString &id, const QPoint &globalPos);
    void edgeMenu(const QString &from, const QString &to, const QPoint &globalPos);
    void addRelationFromDetails();
    void removeClaim(const QString &id);
    void cycle(int which); // 0 unused, 1 bare, 2 undiscussed
    QString shortText(const QString &id, int length = 40) const;

    ProjectData *m_data = nullptr;
    Claims::Usage m_usage;
    Claims::Check m_check;
    QString m_selected;
    int m_cycle[3] = {-1, -1, -1};
    bool m_filling = false;

    ClaimMapView *m_map;
    QToolButton *m_unusedChip;
    QToolButton *m_bareChip;
    QToolButton *m_conflictChip;
    QStackedWidget *m_detailsStack;
    QLabel *m_none;
    QLabel *m_reference;
    QPushButton *m_insert;
    QPlainTextEdit *m_text;
    QLabel *m_usageLabel;
    QListWidget *m_evidence;
    QListWidget *m_relations;
    QTimer m_saveTimer;
};
