// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <QHash>
#include <QWidget>

class Bibliography;
class ProjectData;
class QTreeWidget;
class QTreeWidgetItem;

// The Sources tab on the left: imported sources with their fragments.
class SourcesPanel : public QWidget
{
    Q_OBJECT
public:
    explicit SourcesPanel(QWidget *parent = nullptr);

    void setProject(ProjectData *data, const Bibliography *bib);
    void refresh();
    // The files the recordings came from, by key; shown only here, on the screen.
    void setRecordingNames(const QHash<QString, QString> &names);
    void selectFragment(const QString &id);

signals:
    void importRequested();
    void interviewRequested();
    void transcriptRequested(const QString &key); // open for correcting in the editor
    void transcribeRequested(const QString &key);
    void detailsRequested(const QString &key); // an interview's name, language and speakers
    void sourceActivated(const QString &key);
    void fragmentActivated(const QString &id);
    void insertQuoteRequested(const QString &fragmentId);
    void removeSourceRequested(const QString &key);
    void removeFragmentRequested(const QString &id);
    void addToClaimRequested(const QString &fragmentId);

private:
    void showMenu(const QPoint &pos);

    ProjectData *m_data = nullptr;
    const Bibliography *m_bib = nullptr;
    QTreeWidget *m_tree;
    QHash<QString, QString> m_recordingNames;
};
