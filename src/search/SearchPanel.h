// SPDX-License-Identifier: MPL-2.0
#pragma once

#include "search/SearchIndex.h"

#include <QTimer>
#include <QWidget>

class LocalModels;
class QCheckBox;
class QComboBox;
class QLabel;
class QLineEdit;
class QListWidget;
class QListWidgetItem;
class QPushButton;

// The Search tab: words in every source, transcript, text and conclusion, with
// Polish (and other) endings taken into account; optionally by meaning; and
// "Ask the sources", where a local model points at passages and only the words
// really found in the sources are shown.
class SearchPanel : public QWidget
{
    Q_OBJECT
public:
    explicit SearchPanel(QWidget *parent = nullptr);

    void setIndex(SearchIndex *index, LocalModels *models); // null when no project is open
    void setIndexing(bool busy, const QString &text = QString());
    void indexChanged(); // after an update of the index: search again
    void focusQuery();
    void setQuery(const QString &text);
    QString query() const;
    void setKinds(int kinds);
    void setByMeaning(bool on);
    bool byMeaning() const;

    // What is shown, for tests and for the window.
    struct Result {
        SearchIndex::Chunk chunk;
        int start = 0; // the passage words to show and open, offsets in the file
        int end = 0;
        QString html;
        bool answer = false; // from Ask the sources: a verified quotation
    };
    const QList<Result> &results() const { return m_results; }
    QString statusText() const;
    bool isBusy() const { return m_asking || m_embedding; }

public slots:
    void search();
    void ask();
    void stopWork();

signals:
    void activated(const SearchIndex::Chunk &chunk, int start, int end);
    void evidenceRequested(const SearchIndex::Chunk &chunk, int start, int end);
    void quoteRequested(const SearchIndex::Chunk &chunk, int start, int end);
    void modelsRequested();
    void searched(); // results are in
    void answered();

private:
    void show(const QList<SearchIndex::Hit> &hits);
    void showStatus(const QString &text);
    void prepareMeaning(); // vectors for the passages that have none yet
    void searchByMeaning(const QList<SearchIndex::Hit> &wordHits);
    void askWith(const QList<SearchIndex::Hit> &candidates, const QString &question);
    void menu(const QPoint &pos);
    QString label(const SearchIndex::Chunk &c) const;
    QString html(const SearchIndex::Chunk &c, const QList<QPair<int, int>> &marks, bool answer) const;
    int kinds() const;

    SearchIndex *m_index = nullptr;
    LocalModels *m_models = nullptr;
    QLineEdit *m_query;
    QComboBox *m_kinds;
    QCheckBox *m_meaning;
    QPushButton *m_ask;
    QPushButton *m_stop;
    QLabel *m_status;
    QListWidget *m_list;
    QList<Result> m_results;
    QTimer m_debounce;
    bool m_indexing = false;
    bool m_asking = false;
    bool m_embedding = false;
    int m_generation = 0; // a newer search makes older replies moot
    QString m_statusText;
    QString m_indexingShown; // the status set while indexing, to clear it afterwards
};
