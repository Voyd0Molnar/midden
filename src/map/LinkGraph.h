// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <QHash>
#include <QList>
#include <QSet>
#include <QString>

// Links between notes: [[wiki links]], relative markdown links to other texts,
// and citations of sources. Used by the map and to resolve links in the editor.
namespace Links {
struct WikiLink {
    qsizetype start = 0; // of "[["
    qsizetype end = 0;   // after "]]"
    QString target;      // note name or relative path, without #heading
    QString heading;
    QString label;       // text after '|', or the target
    bool labelled = false; // the link has its own text after '|'
};

// Skips fenced code blocks and inline code spans.
QList<WikiLink> wikiLinks(const QString &text);
bool wikiLinkAt(const QString &text, qsizetype pos, WikiLink *link);
// For exports: [[a|b]] -> b, [[a#h]] -> a, outside code. With `titles` (from
// LinkGraph::noteTitles), a link without its own text shows the note's title.
QString replaceWikiLinks(const QString &markdown, const QHash<QString, QString> &titles = {});
// Targets of [label](file.md) links that point at local texts (not URLs).
QStringList markdownLinkTargets(const QString &text);
} // namespace Links

class LinkGraph
{
public:
    enum Kind { Note, MissingNote, Source, MissingSource, Claim, MissingClaim };
    struct Node {
        QString id;    // "note:<rel path>", "missing:<name>", "source:<key>"
        QString label;
        Kind kind = Note;
        QString path;  // absolute, for notes
        QString key;   // citation key, or the missing note's name
        int degree = 0;
    };
    struct Edge {
        int a = 0;
        int b = 0;
    };

    QList<Node> nodes;
    QList<Edge> edges;

    int indexOf(const QString &id) const { return m_index.value(id, -1); }
    bool isEmpty() const { return nodes.isEmpty(); }

    // Every .md/.txt under textDir. `overrides` maps absolute paths to unsaved
    // text; `imported` are keys with a PDF in the project; `labels` give the
    // short bibliography label for keys.
    // `claims`: conclusion id -> its text, for [[w/id]] links (drawn as diamonds).
    static LinkGraph build(const QString &textDir, const QHash<QString, QString> &overrides = {},
                           const QSet<QString> &imported = {}, const QHash<QString, QString> &labels = {},
                           const QHash<QString, QString> &claims = {});
    // The nodes within `depth` links of `id`.
    LinkGraph neighbourhood(const QString &id, int depth) const;
    LinkGraph withoutSources() const;

    static QString noteId(const QString &textDir, const QString &absolutePath);
    // Finds the note a [[target]] means: a relative path, or a file name anywhere
    // in textDir (case-insensitive, the shortest path wins). Empty if none.
    static QString resolve(const QString &textDir, const QString &target);
    // Lower-cased names and relative paths (without extension) that resolve.
    static QSet<QString> noteNames(const QString &textDir);
    // The first heading of each note, by every name a [[link]] can use for it (as noteNames).
    static QHash<QString, QString> noteTitles(const QString &textDir);

private:
    int addNode(const Node &n);
    void addEdge(int a, int b);
    LinkGraph subgraph(const QList<int> &keep) const;
    QHash<QString, int> m_index;
    QSet<quint64> m_edgeSet;
};
