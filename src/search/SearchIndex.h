// SPDX-License-Identifier: MPL-2.0
#pragma once

#include "project/ProjectData.h"
#include "search/Words.h"

#include <QHash>
#include <QList>
#include <QSqlDatabase>
#include <QString>
#include <QVector>

#include <atomic>

// The project's search index: every source text, transcript, text and conclusion
// cut into passages (a paragraph, a turn of speech), with their stems in SQLite
// FTS5 and, when a local embedding model is set, their vectors for searching by
// meaning. It lives in .midden/search.db and is rebuilt from the files at will.
class SearchIndex
{
public:
    enum Kind { Source = 1, Interview = 2, Text = 4, Claim = 8, All = 15 };

    struct Chunk {
        qint64 id = 0;
        Kind kind = Text;
        QString ref;   // source key, text path relative to text/, or claim id
        QString path;  // project-relative file ("sources/kant.txt", "text/rozdzial.md"); empty for claims
        int page = 0;  // printed page, sources only
        qint64 time = -1; // ms, interviews only
        int start = 0; // offsets in the file
        int end = 0;
        QString text;  // exactly the file between start and end
        QString language;
    };
    struct Hit {
        Chunk chunk;
        double score = 0;
        QList<QPair<int, int>> marks; // matched words, offsets in chunk.text
        bool byMeaning = false;
    };

    // Everything update() needs, copied so it can run off the GUI thread.
    struct Input {
        QString root;
        QString language; // the project's text language
        QList<ProjectData::Source> sources;
        QList<QPair<QString, QString>> claims; // id, text
    };
    struct Stats {
        int files = 0;   // (re)indexed
        int removed = 0;
        int chunks = 0;  // in the index afterwards
    };

    static QString databasePath(const QString &root);
    // Brings the index up to date with the files; only changed files are read again.
    static bool update(const Input &input, Stats *stats = nullptr, QString *error = nullptr,
                       const std::atomic_bool *cancel = nullptr);

    // Passages of a text, as update() cuts them (public for tests).
    struct Piece {
        int start = 0;
        int end = 0;
        int page = 0;
        qint64 time = -1;
    };
    static QList<Piece> cutSource(const QString &text, int pageShift);
    static QList<Piece> cutTranscript(const QString &text);
    static QList<Piece> cutText(const QString &text);

    explicit SearchIndex(const QString &root);
    ~SearchIndex();
    bool isOpen() const;

    QList<Hit> search(const QString &query, int kinds = All, int limit = 200) const;
    // Words of `query` anywhere (OR), best first: candidates for a question.
    QList<Hit> searchAny(const QString &query, int kinds = All, int limit = 30) const;
    Chunk chunk(qint64 id) const;
    int chunkCount() const;
    QString language() const { return m_language; }
    void setLanguage(const QString &language) { m_language = language; }

    // Vectors for searching by meaning, kept per model.
    QList<Chunk> chunksWithoutVector(const QString &model, int kinds = Source | Interview | Text, int limit = 64) const;
    int vectorCount(const QString &model) const;
    bool storeVectors(const QString &model, const QList<qint64> &ids, const QList<QVector<float>> &vectors);
    // The nearest passages by cosine similarity, best first.
    QList<QPair<qint64, float>> nearest(const QString &model, const QVector<float> &query, int kinds = All, int k = 30) const;
    void dropVectors(const QString &model);

    // Reciprocal rank fusion of word hits and meaning hits.
    static QList<Hit> fuse(const QList<Hit> &words, const QList<Hit> &meaning, int limit);
    // Marks the words of `query` in a hit's text.
    static QList<QPair<int, int>> marksFor(const QString &text, const Words::Query &query, const QString &language);

private:
    QList<Hit> run(const Words::Query &q, bool any, int kinds, int limit) const;

    QString m_connection;
    QString m_language;
    mutable QHash<QString, QList<QPair<qint64, QVector<float>>>> m_vectorCache; // model -> vectors
    mutable QHash<qint64, int> m_kindCache;
};
