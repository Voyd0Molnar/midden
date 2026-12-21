// SPDX-License-Identifier: MPL-2.0
#include "SearchIndex.h"

#include "interviews/Transcript.h"

#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QFileInfo>
#include <QRegularExpression>
#include <QSqlError>
#include <QSqlQuery>
#include <QThread>
#include <QUuid>
#include <QVariant>

#include <algorithm>
#include <cmath>

namespace {
// 2: passages are no longer cut inside [...] and are cut after 。！？ (rebuilt once).
constexpr int kSchema = 2;
constexpr int kLongPiece = 900;
constexpr int kPieceTarget = 700;

const char *const kTables[] = {
    "CREATE TABLE IF NOT EXISTS meta(key TEXT PRIMARY KEY, value TEXT)",
    "CREATE TABLE IF NOT EXISTS files(path TEXT PRIMARY KEY, kind INTEGER, ref TEXT, mtime INTEGER, size INTEGER, "
    "lang TEXT, extra INTEGER)",
    "CREATE TABLE IF NOT EXISTS chunks(id INTEGER PRIMARY KEY, kind INTEGER, ref TEXT, path TEXT, page INTEGER, "
    "time INTEGER, start INTEGER, end INTEGER, text TEXT, lang TEXT)",
    "CREATE INDEX IF NOT EXISTS chunks_path ON chunks(path)",
    "CREATE VIRTUAL TABLE IF NOT EXISTS fts USING fts5(stems)",
    "CREATE TABLE IF NOT EXISTS vectors(chunk INTEGER, model TEXT, vec BLOB, PRIMARY KEY(chunk, model))",
};

bool exec(QSqlDatabase &db, const QString &sql, QString *error = nullptr)
{
    QSqlQuery q(db);
    if (q.exec(sql))
        return true;
    if (error)
        *error = q.lastError().text();
    return false;
}

QSqlDatabase openDb(const QString &root, const QString &connection, QString *error)
{
    QDir().mkpath(root + QStringLiteral("/.midden"));
    QSqlDatabase db = QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), connection);
    db.setDatabaseName(SearchIndex::databasePath(root));
    db.setConnectOptions(QStringLiteral("QSQLITE_BUSY_TIMEOUT=5000"));
    if (!db.open()) {
        if (error)
            *error = db.lastError().text();
        return db;
    }
    exec(db, QStringLiteral("PRAGMA journal_mode=WAL"));
    exec(db, QStringLiteral("PRAGMA synchronous=NORMAL"));
    QSqlQuery v(db);
    bool fresh = true;
    if (v.exec(QStringLiteral("SELECT value FROM meta WHERE key='schema'")) && v.next())
        fresh = v.value(0).toInt() != kSchema;
    if (fresh) {
        for (const char *t : {"fts", "chunks", "files", "vectors", "meta"})
            exec(db, QStringLiteral("DROP TABLE IF EXISTS %1").arg(QLatin1String(t)));
    }
    for (const char *sql : kTables) {
        if (!exec(db, QString::fromLatin1(sql), error)) {
            db.close();
            return db;
        }
    }
    if (fresh)
        exec(db, QStringLiteral("INSERT OR REPLACE INTO meta(key, value) VALUES('schema', '%1')").arg(kSchema));
    return db;
}

void addPieces(const QString &text, int start, int end, int page, qint64 time, QList<SearchIndex::Piece> *out)
{
    // Trim, then cut long stretches at sentence ends.
    while (start < end && text.at(start).isSpace())
        ++start;
    while (end > start && text.at(end - 1).isSpace())
        --end;
    while (end - start > kLongPiece) {
        // Never inside [...]: "p. 12" in a citation is no sentence end, and a passage
        // starting with "12] An opinion…" reads as garbage.
        QList<bool> inBrackets(kPieceTarget + 1, false);
        {
            int depth = 0;
            for (int i = start; i <= start + kPieceTarget && i < end; ++i) {
                inBrackets[i - start] = depth > 0;
                const QChar c = text.at(i);
                if (c == u'[')
                    ++depth;
                else if (c == u']' && depth > 0)
                    --depth;
            }
        }
        int cut = -1;
        for (int i = start + kPieceTarget; i > start + 300; --i) {
            if (inBrackets.at(i - start))
                continue;
            const QChar c = text.at(i - 1);
            if ((c == u'.' || c == u'?' || c == u'!' || c == u'…' || c == u';') && text.at(i).isSpace()) {
                cut = i;
                break;
            }
            // Chinese and Japanese sentence ends need no space after them.
            if ((c == u'。' || c == u'！' || c == u'？') && !QStringLiteral("”」』）’").contains(text.at(i))) {
                cut = i;
                break;
            }
        }
        if (cut < 0) {
            for (int i = start + kPieceTarget; i > start; --i)
                if (text.at(i).isSpace() && !inBrackets.at(i - start)) {
                    cut = i;
                    break;
                }
            if (cut <= start)
                cut = start + kPieceTarget;
        }
        out->append({start, cut, page, time});
        start = cut;
        while (start < end && text.at(start).isSpace())
            ++start;
    }
    if (end > start) {
        bool letters = false;
        for (int i = start; i < end && !letters; ++i)
            letters = text.at(i).isLetterOrNumber();
        if (letters)
            out->append({start, end, page, time});
    }
}

void addParagraphs(const QString &text, int from, int to, int page, QList<SearchIndex::Piece> *out)
{
    static const QRegularExpression blank(QStringLiteral("\\n[ \\t]*\\n"));
    int pos = from;
    auto it = blank.globalMatchView(QStringView(text).mid(from, to - from));
    while (it.hasNext()) {
        const auto m = it.next();
        const int at = from + int(m.capturedStart());
        addPieces(text, pos, at, page, -1, out);
        pos = from + int(m.capturedEnd());
    }
    addPieces(text, pos, to, page, -1, out);
}

struct FileJob {
    QString path; // project-relative
    SearchIndex::Kind kind;
    QString ref;
    QString language;
    int pageShift = 0;
};

QList<FileJob> jobsFor(const SearchIndex::Input &in)
{
    QList<FileJob> jobs;
    for (const ProjectData::Source &s : in.sources) {
        if (s.textFile.isEmpty())
            continue;
        jobs.append({s.textFile, s.isInterview() ? SearchIndex::Interview : SearchIndex::Source, s.key,
                     s.language.isEmpty() ? in.language : s.language, s.pageShift});
    }
    const QString textDir = in.root + QStringLiteral("/text");
    QDirIterator it(textDir, {QStringLiteral("*.md"), QStringLiteral("*.markdown"), QStringLiteral("*.txt")}, QDir::Files,
                    QDirIterator::Subdirectories);
    while (it.hasNext()) {
        const QString abs = it.next();
        const QString rel = QDir(in.root).relativeFilePath(abs);
        jobs.append({rel, SearchIndex::Text, QDir(textDir).relativeFilePath(abs), in.language, 0});
    }
    return jobs;
}

SearchIndex::Chunk chunkFrom(const QSqlQuery &q)
{
    SearchIndex::Chunk c;
    c.id = q.value(0).toLongLong();
    c.kind = SearchIndex::Kind(q.value(1).toInt());
    c.ref = q.value(2).toString();
    c.path = q.value(3).toString();
    c.page = q.value(4).toInt();
    c.time = q.value(5).toLongLong();
    c.start = q.value(6).toInt();
    c.end = q.value(7).toInt();
    c.text = q.value(8).toString();
    c.language = q.value(9).toString();
    return c;
}

const char kChunkColumns[] = "c.id, c.kind, c.ref, c.path, c.page, c.time, c.start, c.end, c.text, c.lang";

QByteArray packVector(QVector<float> v)
{
    double norm = 0;
    for (float x : v)
        norm += double(x) * x;
    norm = std::sqrt(norm);
    if (norm > 0)
        for (float &x : v)
            x = float(x / norm);
    return QByteArray(reinterpret_cast<const char *>(v.constData()), v.size() * qsizetype(sizeof(float)));
}

QVector<float> unpackVector(const QByteArray &b)
{
    QVector<float> v(b.size() / qsizetype(sizeof(float)));
    memcpy(v.data(), b.constData(), size_t(v.size()) * sizeof(float));
    return v;
}
} // namespace

QString SearchIndex::databasePath(const QString &root)
{
    return root + QStringLiteral("/.midden/search.db");
}

QList<SearchIndex::Piece> SearchIndex::cutSource(const QString &text, int pageShift)
{
    QList<Piece> out;
    int pageStart = 0;
    int page = 1;
    while (pageStart <= text.size()) {
        int pageEnd = int(text.indexOf(u'\f', pageStart));
        if (pageEnd < 0)
            pageEnd = int(text.size());
        addParagraphs(text, pageStart, pageEnd, page + pageShift, &out);
        if (pageEnd >= text.size())
            break;
        pageStart = pageEnd + 1;
        ++page;
    }
    return out;
}

QList<SearchIndex::Piece> SearchIndex::cutTranscript(const QString &text)
{
    QList<Piece> out;
    const QList<Transcript::Segment> segments = Transcript::parse(text);
    if (segments.isEmpty()) {
        addParagraphs(text, 0, int(text.size()), 0, &out);
        return out;
    }
    for (const Transcript::Segment &s : segments)
        addPieces(text, int(s.textStart), int(s.end), 0, s.time, &out);
    return out;
}

QList<SearchIndex::Piece> SearchIndex::cutText(const QString &text)
{
    QList<Piece> out;
    addParagraphs(text, 0, int(text.size()), 0, &out);
    return out;
}

bool SearchIndex::update(const Input &in, Stats *stats, QString *error, const std::atomic_bool *cancel)
{
    const QString connection = QStringLiteral("midden-search-update-") + QUuid::createUuid().toString(QUuid::Id128);
    bool ok = true;
    Stats st;
    {
        QSqlDatabase db = openDb(in.root, connection, error);
        if (!db.isOpen()) {
            QSqlDatabase::removeDatabase(connection);
            return false;
        }
        // What the index holds now.
        struct Known {
            int kind;
            QString ref;
            qint64 mtime, size;
            QString lang;
            int extra;
        };
        QHash<QString, Known> known;
        {
            QSqlQuery q(db);
            q.exec(QStringLiteral("SELECT path, kind, ref, mtime, size, lang, extra FROM files"));
            while (q.next())
                known.insert(q.value(0).toString(), {q.value(1).toInt(), q.value(2).toString(), q.value(3).toLongLong(),
                                                     q.value(4).toLongLong(), q.value(5).toString(), q.value(6).toInt()});
        }
        auto removePath = [&](const QString &path) {
            QSqlQuery q(db);
            for (const QString &sql : {QStringLiteral("DELETE FROM fts WHERE rowid IN (SELECT id FROM chunks WHERE path = ?)"),
                                       QStringLiteral("DELETE FROM vectors WHERE chunk IN (SELECT id FROM chunks WHERE path = ?)"),
                                       QStringLiteral("DELETE FROM chunks WHERE path = ?"),
                                       QStringLiteral("DELETE FROM files WHERE path = ?")}) {
                q.prepare(sql);
                q.addBindValue(path);
                q.exec();
            }
        };
        auto insertChunk = [&](const Chunk &c, const QString &stems) {
            QSqlQuery q(db);
            q.prepare(QStringLiteral("INSERT INTO chunks(kind, ref, path, page, time, start, end, text, lang) "
                                     "VALUES(?, ?, ?, ?, ?, ?, ?, ?, ?)"));
            for (const QVariant &v : {QVariant(int(c.kind)), QVariant(c.ref), QVariant(c.path), QVariant(c.page),
                                      QVariant(c.time), QVariant(c.start), QVariant(c.end), QVariant(c.text),
                                      QVariant(c.language)})
                q.addBindValue(v);
            if (!q.exec())
                return false;
            const qint64 id = q.lastInsertId().toLongLong();
            q.prepare(QStringLiteral("INSERT INTO fts(rowid, stems) VALUES(?, ?)"));
            q.addBindValue(id);
            q.addBindValue(stems);
            return q.exec();
        };

        QSet<QString> seen;
        for (const FileJob &job : jobsFor(in)) {
            if (cancel && cancel->load())
                break;
            seen.insert(job.path);
            const QFileInfo fi(in.root + u'/' + job.path);
            if (!fi.exists())
                continue;
            const Known k = known.value(job.path, Known{-1, {}, -1, -1, {}, 0});
            if (k.kind == int(job.kind) && k.ref == job.ref && k.mtime == fi.lastModified().toMSecsSinceEpoch()
                && k.size == fi.size() && k.lang == job.language && k.extra == job.pageShift)
                continue;
            QFile f(fi.absoluteFilePath());
            if (!f.open(QIODevice::ReadOnly))
                continue;
            const QString text = QString::fromUtf8(f.readAll());
            db.transaction();
            removePath(job.path);
            const QList<Piece> pieces = job.kind == Source      ? cutSource(text, job.pageShift)
                                        : job.kind == Interview ? cutTranscript(text)
                                                                : cutText(text);
            for (const Piece &p : pieces) {
                Chunk c;
                c.kind = job.kind;
                c.ref = job.ref;
                c.path = job.path;
                c.page = p.page;
                c.time = p.time;
                c.start = p.start;
                c.end = p.end;
                c.text = text.mid(p.start, p.end - p.start);
                c.language = job.language;
                insertChunk(c, Words::stemLine(c.text, job.language));
            }
            QSqlQuery q(db);
            q.prepare(QStringLiteral("INSERT OR REPLACE INTO files(path, kind, ref, mtime, size, lang, extra) "
                                     "VALUES(?, ?, ?, ?, ?, ?, ?)"));
            for (const QVariant &v : {QVariant(job.path), QVariant(int(job.kind)), QVariant(job.ref),
                                      QVariant(fi.lastModified().toMSecsSinceEpoch()), QVariant(fi.size()),
                                      QVariant(job.language), QVariant(job.pageShift)})
                q.addBindValue(v);
            q.exec();
            ok = db.commit() && ok;
            ++st.files;
        }
        // Conclusions: all again when any changed.
        const QString claimsKey = QStringLiteral("#claims");
        seen.insert(claimsKey);
        QString all = in.language;
        for (const auto &[id, text] : in.claims)
            all += id + u'\x1f' + text + u'\x1e';
        const qint64 hash = qint64(qHash(all, 7)) & 0x7fffffffffffLL;
        if (known.value(claimsKey, Known{-1, {}, -1, -1, {}, 0}).size != hash && !(cancel && cancel->load())) {
            db.transaction();
            removePath(claimsKey);
            for (const auto &[id, text] : in.claims) {
                Chunk c;
                c.kind = Claim;
                c.ref = id;
                c.path = claimsKey;
                c.end = int(text.size());
                c.text = text;
                c.language = in.language;
                insertChunk(c, Words::stemLine(text, in.language));
            }
            QSqlQuery q(db);
            q.prepare(QStringLiteral("INSERT OR REPLACE INTO files(path, kind, ref, mtime, size, lang, extra) "
                                     "VALUES(?, ?, '', 0, ?, ?, 0)"));
            q.addBindValue(claimsKey);
            q.addBindValue(int(Claim));
            q.addBindValue(hash);
            q.addBindValue(in.language);
            q.exec();
            ok = db.commit() && ok;
        }
        // Files that are gone.
        if (!(cancel && cancel->load())) {
            for (auto it = known.cbegin(); it != known.cend(); ++it) {
                if (seen.contains(it.key()))
                    continue;
                db.transaction();
                removePath(it.key());
                db.commit();
                ++st.removed;
            }
        }
        QSqlQuery count(db);
        if (count.exec(QStringLiteral("SELECT COUNT(*) FROM chunks")) && count.next())
            st.chunks = count.value(0).toInt();
        db.close();
    }
    QSqlDatabase::removeDatabase(connection);
    if (stats)
        *stats = st;
    return ok;
}

SearchIndex::SearchIndex(const QString &root)
    : m_connection(QStringLiteral("midden-search-") + QUuid::createUuid().toString(QUuid::Id128))
{
    QString error;
    openDb(root, m_connection, &error);
}

SearchIndex::~SearchIndex()
{
    {
        QSqlDatabase db = QSqlDatabase::database(m_connection, false);
        if (db.isOpen())
            db.close();
    }
    QSqlDatabase::removeDatabase(m_connection);
}

bool SearchIndex::isOpen() const
{
    return QSqlDatabase::database(m_connection, false).isOpen();
}

QList<QPair<int, int>> SearchIndex::marksFor(const QString &text, const Words::Query &query, const QString &language)
{
    QList<QPair<int, int>> marks;
    const QList<Words::Token> toks = Words::tokens(text, language);
    for (int i = 0; i < toks.size(); ++i) {
        if (!query.matches(toks.at(i).stem))
            continue;
        // A CJK pair: join with the previous mark when they overlap.
        if (!marks.isEmpty() && marks.last().second >= toks.at(i).start)
            marks.last().second = int(toks.at(i).end);
        else
            marks.append({int(toks.at(i).start), int(toks.at(i).end)});
    }
    return marks;
}

QList<SearchIndex::Hit> SearchIndex::run(const Words::Query &q, bool any, int kinds, int limit) const
{
    QList<Hit> hits;
    if (q.isEmpty() || !isOpen())
        return hits;
    QSqlQuery sql(QSqlDatabase::database(m_connection));
    sql.prepare(QStringLiteral("SELECT %1, bm25(fts) FROM fts JOIN chunks c ON c.id = fts.rowid "
                               "WHERE fts MATCH ? AND (c.kind & ?) != 0 ORDER BY bm25(fts) LIMIT ?")
                    .arg(QLatin1String(kChunkColumns)));
    sql.addBindValue(q.match(any));
    sql.addBindValue(kinds);
    sql.addBindValue(limit);
    if (!sql.exec())
        return hits;
    while (sql.next()) {
        Hit h;
        h.chunk = chunkFrom(sql);
        h.score = -sql.value(10).toDouble();
        h.marks = marksFor(h.chunk.text, q, h.chunk.language);
        hits << h;
    }
    return hits;
}

QList<SearchIndex::Hit> SearchIndex::search(const QString &query, int kinds, int limit) const
{
    return run(Words::parseQuery(query, m_language), false, kinds, limit);
}

QList<SearchIndex::Hit> SearchIndex::searchAny(const QString &query, int kinds, int limit) const
{
    // A question's small words ("czy", "jak", "the") say little: leave them out when others remain.
    Words::Query q = Words::parseQuery(Words::withoutStopWords(query, m_language), m_language);
    if (q.isEmpty())
        q = Words::parseQuery(query, m_language);
    return run(q, true, kinds, limit);
}

SearchIndex::Chunk SearchIndex::chunk(qint64 id) const
{
    QSqlQuery q(QSqlDatabase::database(m_connection));
    q.prepare(QStringLiteral("SELECT %1 FROM chunks c WHERE c.id = ?").arg(QLatin1String(kChunkColumns)));
    q.addBindValue(id);
    if (q.exec() && q.next())
        return chunkFrom(q);
    return {};
}

int SearchIndex::chunkCount() const
{
    QSqlQuery q(QSqlDatabase::database(m_connection));
    if (q.exec(QStringLiteral("SELECT COUNT(*) FROM chunks")) && q.next())
        return q.value(0).toInt();
    return 0;
}

QList<SearchIndex::Chunk> SearchIndex::chunksWithoutVector(const QString &model, int kinds, int limit) const
{
    QList<Chunk> out;
    QSqlQuery q(QSqlDatabase::database(m_connection));
    q.prepare(QStringLiteral("SELECT %1 FROM chunks c WHERE (c.kind & ?) != 0 AND NOT EXISTS "
                             "(SELECT 1 FROM vectors v WHERE v.chunk = c.id AND v.model = ?) ORDER BY c.id LIMIT ?")
                  .arg(QLatin1String(kChunkColumns)));
    q.addBindValue(kinds);
    q.addBindValue(model);
    q.addBindValue(limit);
    if (q.exec())
        while (q.next())
            out << chunkFrom(q);
    return out;
}

int SearchIndex::vectorCount(const QString &model) const
{
    QSqlQuery q(QSqlDatabase::database(m_connection));
    q.prepare(QStringLiteral("SELECT COUNT(*) FROM vectors v JOIN chunks c ON c.id = v.chunk WHERE v.model = ?"));
    q.addBindValue(model);
    if (q.exec() && q.next())
        return q.value(0).toInt();
    return 0;
}

bool SearchIndex::storeVectors(const QString &model, const QList<qint64> &ids, const QList<QVector<float>> &vectors)
{
    if (ids.size() != vectors.size())
        return false;
    QSqlDatabase db = QSqlDatabase::database(m_connection);
    db.transaction();
    QSqlQuery q(db);
    q.prepare(QStringLiteral("INSERT OR REPLACE INTO vectors(chunk, model, vec) VALUES(?, ?, ?)"));
    for (int i = 0; i < ids.size(); ++i) {
        q.addBindValue(ids.at(i));
        q.addBindValue(model);
        q.addBindValue(packVector(vectors.at(i)));
        if (!q.exec()) {
            db.rollback();
            return false;
        }
    }
    m_vectorCache.remove(model);
    return db.commit();
}

void SearchIndex::dropVectors(const QString &model)
{
    QSqlQuery q(QSqlDatabase::database(m_connection));
    q.prepare(QStringLiteral("DELETE FROM vectors WHERE model = ?"));
    q.addBindValue(model);
    q.exec();
    m_vectorCache.remove(model);
}

QList<QPair<qint64, float>> SearchIndex::nearest(const QString &model, const QVector<float> &query, int kinds, int k) const
{
    QList<QPair<qint64, float>> out;
    auto it = m_vectorCache.find(model);
    if (it == m_vectorCache.end()) {
        QList<QPair<qint64, QVector<float>>> all;
        QSqlQuery q(QSqlDatabase::database(m_connection));
        q.prepare(QStringLiteral("SELECT v.chunk, v.vec, c.kind FROM vectors v JOIN chunks c ON c.id = v.chunk WHERE v.model = ?"));
        q.addBindValue(model);
        if (q.exec())
            while (q.next()) {
                all.append({q.value(0).toLongLong(), unpackVector(q.value(1).toByteArray())});
                m_kindCache.insert(q.value(0).toLongLong(), q.value(2).toInt());
            }
        it = m_vectorCache.insert(model, all);
    }
    const QVector<float> unit = unpackVector(packVector(query));
    for (const auto &[id, v] : it.value()) {
        if (!(m_kindCache.value(id) & kinds) || v.size() != unit.size())
            continue;
        float dot = 0;
        for (qsizetype i = 0; i < v.size(); ++i)
            dot += v[i] * unit[i];
        out.append({id, dot});
    }
    std::sort(out.begin(), out.end(), [](const auto &a, const auto &b) { return a.second > b.second; });
    if (out.size() > k)
        out.resize(k);
    return out;
}

QList<SearchIndex::Hit> SearchIndex::fuse(const QList<Hit> &words, const QList<Hit> &meaning, int limit)
{
    // Reciprocal rank fusion: a passage high in either list comes high.
    constexpr double k = 60;
    QHash<qint64, Hit> byId;
    QHash<qint64, double> score;
    for (int i = 0; i < words.size(); ++i) {
        byId.insert(words.at(i).chunk.id, words.at(i));
        score[words.at(i).chunk.id] += 1.0 / (k + i + 1);
    }
    for (int i = 0; i < meaning.size(); ++i) {
        const qint64 id = meaning.at(i).chunk.id;
        if (!byId.contains(id))
            byId.insert(id, meaning.at(i));
        score[id] += 1.0 / (k + i + 1);
    }
    QList<Hit> out = byId.values();
    for (Hit &h : out)
        h.score = score.value(h.chunk.id);
    std::sort(out.begin(), out.end(), [](const Hit &a, const Hit &b) {
        return a.score != b.score ? a.score > b.score : a.chunk.id < b.chunk.id;
    });
    if (out.size() > limit)
        out.resize(limit);
    return out;
}
