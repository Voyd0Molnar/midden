// SPDX-License-Identifier: MPL-2.0
#include "LinkGraph.h"

#include "claims/Claims.h"
#include "project/Project.h"

#include "sources/Citations.h"

#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QFileInfo>
#include <QRegularExpression>
#include <QUrl>

namespace {
// Ranges of fenced code blocks and inline code, which links never cross.
QList<QPair<qsizetype, qsizetype>> codeRanges(const QString &text)
{
    QList<QPair<qsizetype, qsizetype>> out;
    static const QRegularExpression fence(QStringLiteral("^(```|~~~)[^\\n]*\\n.*?(^\\1[ \\t]*$|\\z)"),
                                          QRegularExpression::MultilineOption
                                              | QRegularExpression::DotMatchesEverythingOption);
    auto it = fence.globalMatch(text);
    while (it.hasNext()) {
        const auto m = it.next();
        out.append({m.capturedStart(), m.capturedEnd()});
    }
    static const QRegularExpression inlineCode(QStringLiteral("(`+)[^`\\n].*?\\1"));
    auto jt = inlineCode.globalMatch(text);
    while (jt.hasNext()) {
        const auto m = jt.next();
        bool inFence = false;
        for (const auto &r : out)
            inFence = inFence || (m.capturedStart() >= r.first && m.capturedStart() < r.second);
        if (!inFence)
            out.append({m.capturedStart(), m.capturedEnd()});
    }
    return out;
}

bool inside(const QList<QPair<qsizetype, qsizetype>> &ranges, qsizetype pos)
{
    for (const auto &r : ranges)
        if (pos >= r.first && pos < r.second)
            return true;
    return false;
}

QString stripExtension(const QString &path)
{
    static const QRegularExpression ext(QStringLiteral("\\.(md|markdown|txt)$"),
                                        QRegularExpression::CaseInsensitiveOption);
    return QString(path).remove(ext);
}

QStringList textFiles(const QString &textDir)
{
    QStringList out;
    QDirIterator it(textDir, {QStringLiteral("*.md"), QStringLiteral("*.markdown"), QStringLiteral("*.txt")},
                    QDir::Files, QDirIterator::Subdirectories);
    while (it.hasNext())
        out << QFileInfo(it.next()).absoluteFilePath();
    out.sort();
    return out;
}

QString readText(const QString &path, const QHash<QString, QString> &overrides)
{
    const auto o = overrides.constFind(path);
    if (o != overrides.cend())
        return *o;
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly))
        return {};
    return QString::fromUtf8(f.read(4 * 1024 * 1024));
}

// name/relpath (lower case, no extension) -> absolute path; shortest path wins.
QHash<QString, QString> nameIndex(const QString &textDir, const QStringList &files)
{
    QHash<QString, QString> idx;
    const QDir dir(textDir);
    auto put = [&idx](const QString &k, const QString &path) {
        const auto it = idx.constFind(k);
        if (it == idx.cend() || path.size() < it->size())
            idx.insert(k, path);
    };
    for (const QString &path : files) {
        const QString rel = stripExtension(dir.relativeFilePath(path)).toLower();
        put(rel, path);
        put(stripExtension(QFileInfo(path).fileName()).toLower(), path);
    }
    return idx;
}

QString lookup(const QHash<QString, QString> &idx, QString target)
{
    target = stripExtension(QDir::cleanPath(target.trimmed())).toLower();
    if (target.startsWith(QLatin1String("./")))
        target = target.mid(2);
    return idx.value(target);
}
} // namespace

namespace Links {

QList<WikiLink> wikiLinks(const QString &text)
{
    QList<WikiLink> out;
    if (!text.contains(QLatin1String("[[")))
        return out;
    const auto code = codeRanges(text);
    static const QRegularExpression re(QStringLiteral("\\[\\[([^\\[\\]\\n|#]*)(?:#([^\\[\\]\\n|]*))?(?:\\|([^\\[\\]\\n]*))?\\]\\]"));
    auto it = re.globalMatch(text);
    while (it.hasNext()) {
        const auto m = it.next();
        if (inside(code, m.capturedStart()))
            continue;
        WikiLink l;
        l.start = m.capturedStart();
        l.end = m.capturedEnd();
        l.target = m.captured(1).trimmed();
        l.heading = m.captured(2).trimmed();
        l.label = m.captured(3).trimmed();
        if (l.target.isEmpty())
            continue; // [[#heading]] points inside the same note
        l.labelled = !l.label.isEmpty();
        if (!l.labelled)
            l.label = l.target;
        out << l;
    }
    return out;
}

bool wikiLinkAt(const QString &text, qsizetype pos, WikiLink *link)
{
    for (const WikiLink &l : wikiLinks(text)) {
        if (pos >= l.start && pos <= l.end) {
            if (link)
                *link = l;
            return true;
        }
    }
    return false;
}

QString replaceWikiLinks(const QString &markdown, const QHash<QString, QString> &titles)
{
    const QList<WikiLink> links = wikiLinks(markdown);
    QString out = markdown;
    for (qsizetype i = links.size() - 1; i >= 0; --i) {
        const WikiLink &l = links.at(i);
        // ![[embed]] keeps nothing of the "!"
        qsizetype start = l.start;
        if (start > 0 && out.at(start - 1) == u'!')
            --start;
        QString text = l.label;
        if (!l.labelled) {
            // A reader of the document sees "the chapter on X", not a file name.
            const QString title = lookup(titles, l.target);
            if (!title.isEmpty())
                text = title;
        }
        out.replace(start, l.end - start, text);
    }
    return out;
}

QStringList markdownLinkTargets(const QString &text)
{
    QStringList out;
    const auto code = codeRanges(text);
    static const QRegularExpression re(QStringLiteral("(?<!!)\\[[^\\]\\n]*\\]\\(<?([^)>\\s]+)>?(?:\\s+\"[^\"]*\")?\\)"));
    auto it = re.globalMatch(text);
    while (it.hasNext()) {
        const auto m = it.next();
        if (inside(code, m.capturedStart()))
            continue;
        QString target = QUrl::fromPercentEncoding(m.captured(1).toUtf8());
        if (target.contains(QLatin1String("://")) || target.startsWith(u'#') || target.startsWith(QLatin1String("mailto:")))
            continue;
        target = target.section(u'#', 0, 0);
        static const QRegularExpression ext(QStringLiteral("\\.(md|markdown|txt)$"), QRegularExpression::CaseInsensitiveOption);
        if (ext.match(target).hasMatch())
            out << target;
    }
    return out;
}

} // namespace Links

QString LinkGraph::noteId(const QString &textDir, const QString &absolutePath)
{
    return QStringLiteral("note:") + QDir(textDir).relativeFilePath(absolutePath);
}

QString LinkGraph::resolve(const QString &textDir, const QString &target)
{
    return lookup(nameIndex(textDir, textFiles(textDir)), target);
}

QSet<QString> LinkGraph::noteNames(const QString &textDir)
{
    const QHash<QString, QString> idx = nameIndex(textDir, textFiles(textDir));
    return QSet<QString>(idx.keyBegin(), idx.keyEnd());
}

QHash<QString, QString> LinkGraph::noteTitles(const QString &textDir)
{
    const QStringList files = textFiles(textDir);
    const QHash<QString, QString> idx = nameIndex(textDir, files);
    QHash<QString, QString> titleOf; // absolute path -> title
    static const QRegularExpression heading(QStringLiteral("^#{1,6}[ \\t]+(.+?)[ \\t#]*$"),
                                            QRegularExpression::MultilineOption);
    for (const QString &path : files) {
        if (Project::isPlainText(path))
            continue;
        const QString text = readText(path, {});
        const auto m = heading.match(text);
        if (m.hasMatch())
            titleOf.insert(path, m.captured(1).trimmed());
    }
    QHash<QString, QString> out;
    for (auto it = idx.cbegin(); it != idx.cend(); ++it)
        if (titleOf.contains(it.value()))
            out.insert(it.key(), titleOf.value(it.value()));
    return out;
}

int LinkGraph::addNode(const Node &n)
{
    const auto it = m_index.constFind(n.id);
    if (it != m_index.cend())
        return *it;
    nodes << n;
    m_index.insert(n.id, int(nodes.size()) - 1);
    return int(nodes.size()) - 1;
}

void LinkGraph::addEdge(int a, int b)
{
    if (a == b)
        return;
    const quint64 key = (quint64(qMin(a, b)) << 32) | quint64(qMax(a, b));
    if (m_edgeSet.contains(key))
        return;
    m_edgeSet.insert(key);
    edges << Edge{a, b};
    ++nodes[a].degree;
    ++nodes[b].degree;
}

LinkGraph LinkGraph::build(const QString &textDir, const QHash<QString, QString> &overrides,
                           const QSet<QString> &imported, const QHash<QString, QString> &labels,
                           const QHash<QString, QString> &claims)
{
    LinkGraph g;
    const QStringList files = textFiles(textDir);
    const QHash<QString, QString> idx = nameIndex(textDir, files);
    for (const QString &path : files) {
        Node n;
        n.id = noteId(textDir, path);
        n.label = stripExtension(QFileInfo(path).fileName());
        n.path = path;
        g.addNode(n);
    }
    for (const QString &path : files) {
        const int from = g.indexOf(noteId(textDir, path));
        const QString text = readText(path, overrides);
        for (const Links::WikiLink &l : Links::wikiLinks(text)) {
            const QString claim = Claims::idFromTarget(l.target);
            if (!claim.isEmpty()) {
                Node n;
                n.id = QStringLiteral("claim:") + claim;
                n.key = claim;
                QString label = claims.value(claim, claim);
                if (label.size() > 48)
                    label = label.left(46).trimmed() + QStringLiteral("…");
                n.label = label;
                n.kind = claims.contains(claim) ? Claim : MissingClaim;
                g.addEdge(from, g.addNode(n));
                continue;
            }
            const QString found = lookup(idx, l.target);
            if (!found.isEmpty()) {
                g.addEdge(from, g.indexOf(noteId(textDir, found)));
            } else {
                Node n;
                n.id = QStringLiteral("missing:") + l.target.toLower();
                n.label = l.target;
                n.key = l.target;
                n.kind = MissingNote;
                g.addEdge(from, g.addNode(n));
            }
        }
        for (const QString &t : Links::markdownLinkTargets(text)) {
            const QString abs = QDir::cleanPath(QFileInfo(path).absoluteDir().filePath(t));
            if (g.m_index.contains(noteId(textDir, abs)))
                g.addEdge(from, g.indexOf(noteId(textDir, abs)));
        }
        if (!text.contains(u'@'))
            continue;
        for (const Citations::Citation &c : Citations::parse(text)) {
            for (const Citations::Item &item : c.items) {
                Node n;
                n.id = QStringLiteral("source:") + item.key;
                n.key = item.key;
                n.label = labels.value(item.key, item.key);
                n.kind = imported.contains(item.key) ? Source : MissingSource;
                g.addEdge(from, g.addNode(n));
            }
        }
    }
    return g;
}

LinkGraph LinkGraph::subgraph(const QList<int> &keep) const
{
    LinkGraph g;
    QHash<int, int> map;
    for (int i : keep) {
        Node n = nodes.at(i);
        n.degree = 0;
        map.insert(i, g.addNode(n));
    }
    for (const Edge &e : edges)
        if (map.contains(e.a) && map.contains(e.b))
            g.addEdge(map.value(e.a), map.value(e.b));
    return g;
}

LinkGraph LinkGraph::neighbourhood(const QString &id, int depth) const
{
    const int start = indexOf(id);
    if (start < 0)
        return {};
    QList<QList<int>> adj(nodes.size());
    for (const Edge &e : edges) {
        adj[e.a] << e.b;
        adj[e.b] << e.a;
    }
    QList<int> keep{start};
    QSet<int> seen{start};
    QList<int> frontier{start};
    for (int d = 0; d < depth; ++d) {
        QList<int> next;
        for (int i : frontier)
            for (int j : adj.at(i))
                if (!seen.contains(j)) {
                    seen.insert(j);
                    keep << j;
                    next << j;
                }
        frontier = next;
    }
    return subgraph(keep);
}

LinkGraph LinkGraph::withoutSources() const
{
    QList<int> keep;
    for (int i = 0; i < nodes.size(); ++i)
        if (nodes.at(i).kind != Source && nodes.at(i).kind != MissingSource)
            keep << i;
    return subgraph(keep);
}
