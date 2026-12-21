// SPDX-License-Identifier: MPL-2.0
#include "ProjectData.h"

#include <QDate>
#include <QDateTime>
#include <QSet>
#include <QDir>
#include <QFile>
#include <QHash>
#include <QFileInfo>
#include <QRandomGenerator>
#include <QRegularExpression>
#include <QSaveFile>
#include <QSqlError>
#include <QSqlQuery>
#include <QSqlRecord>
#include <QTextStream>

namespace {

constexpr auto kHeader = "-- MIDDEN project data, format 1. One row per line, sorted.\n"
                         "-- Generated from the program; safe to keep in git. Edit only if you know SQL.\n";

struct Table {
    const char *name;
    const char *columns; // in dump order
    const char *schema;
};

constexpr Table kTables[] = {
    {"settings", "key, value", "CREATE TABLE settings(key TEXT PRIMARY KEY, value TEXT)"},
    {"sources", "key, kind, file, text_file, page_shift, page_count, ocr_pages, added, label, language, speakers, duration",
     "CREATE TABLE sources(key TEXT PRIMARY KEY, kind TEXT, file TEXT, text_file TEXT, page_shift INTEGER, "
     "page_count INTEGER, ocr_pages INTEGER, added TEXT, label TEXT DEFAULT '', language TEXT DEFAULT '', "
     "speakers TEXT DEFAULT '', duration INTEGER DEFAULT 0)"},
    {"fragments", "id, source, page, start, end, quote, note, created, time_start, time_end",
     "CREATE TABLE fragments(id TEXT PRIMARY KEY, source TEXT, page INTEGER, start INTEGER, end INTEGER, "
     "quote TEXT, note TEXT, created TEXT, time_start INTEGER DEFAULT -1, time_end INTEGER DEFAULT -1)"},
    {"codes", "id, name, color, parent, description",
     "CREATE TABLE codes(id TEXT PRIMARY KEY, name TEXT, color TEXT, parent TEXT DEFAULT '', description TEXT DEFAULT '')"},
    {"codings", "fragment, code",
     "CREATE TABLE codings(fragment TEXT, code TEXT, PRIMARY KEY(fragment, code))"},
    {"claims", "id, text, note, created",
     "CREATE TABLE claims(id TEXT PRIMARY KEY, text TEXT, note TEXT DEFAULT '', created TEXT)"},
    {"claim_evidence", "claim, fragment",
     "CREATE TABLE claim_evidence(claim TEXT, fragment TEXT, PRIMARY KEY(claim, fragment))"},
    {"claim_relations", "source, target, kind",
     "CREATE TABLE claim_relations(source TEXT, target TEXT, kind TEXT, PRIMARY KEY(source, target))"},
    {"remarks", "id, document, kind, author, date, body, anchor, before, after, done",
     "CREATE TABLE remarks(id TEXT PRIMARY KEY, document TEXT, kind TEXT, author TEXT, date TEXT, body TEXT, "
     "anchor TEXT, before TEXT, after TEXT, done INTEGER DEFAULT 0)"},
};

QString newFragmentId()
{
    static const char digits[] = "0123456789abcdefghijklmnopqrstuvwxyz";
    QString id = QStringLiteral("f");
    for (int i = 0; i < 7; ++i)
        id += QLatin1Char(digits[QRandomGenerator::global()->bounded(36)]);
    return id;
}

ProjectData::Source sourceFrom(const QSqlQuery &q)
{
    ProjectData::Source s;
    s.key = q.value(0).toString();
    s.kind = q.value(1).toString();
    s.file = q.value(2).toString();
    s.textFile = q.value(3).toString();
    s.pageShift = q.value(4).toInt();
    s.pageCount = q.value(5).toInt();
    s.ocrPages = q.value(6).toInt();
    s.added = q.value(7).toString();
    s.label = q.value(8).toString();
    s.language = q.value(9).toString();
    s.speakers = q.value(10).toString();
    s.duration = q.value(11).toLongLong();
    return s;
}

ProjectData::Fragment fragmentFrom(const QSqlQuery &q)
{
    ProjectData::Fragment f;
    f.id = q.value(0).toString();
    f.source = q.value(1).toString();
    f.page = q.value(2).toInt();
    f.start = q.value(3).toInt();
    f.end = q.value(4).toInt();
    f.quote = q.value(5).toString();
    f.note = q.value(6).toString();
    f.created = q.value(7).toString();
    f.timeStart = q.value(8).isNull() ? -1 : q.value(8).toLongLong();
    f.timeEnd = q.value(9).isNull() ? -1 : q.value(9).toLongLong();
    return f;
}

// Colours for new codes, readable on light and dark themes.
const char *const kCodeColors[] = {"#e06c75", "#61afef", "#98c379", "#e5c07b", "#c678dd", "#56b6c2",
                                   "#d19a66", "#be5046", "#7f9fbf", "#a3be8c", "#b48ead", "#ebcb8b"};

} // namespace

ProjectData::ProjectData(QObject *parent)
    : QObject(parent)
    , m_connection(QStringLiteral("midden-data-%1").arg(quintptr(this), 0, 16))
{
}

ProjectData::~ProjectData()
{
    close();
}

QString ProjectData::dumpPath() const
{
    return m_root + QStringLiteral("/project.sql");
}

bool ProjectData::open(const QString &root, QString *error)
{
    close();
    m_root = QFileInfo(root).absoluteFilePath();
    const QString dir = m_root + QStringLiteral("/.midden");
    QDir().mkpath(dir);
    m_backup.clear();
    QString dbPath = dir + QStringLiteral("/index.sqlite");
    // A working copy, always rebuilt from project.sql. Where it cannot be replaced (a
    // read-only folder) it lives in memory.
    if (!QFile::remove(dbPath) && (QFileInfo::exists(dbPath) || !QFileInfo(dir).isWritable()))
        dbPath = QStringLiteral(":memory:");

    m_db = QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), m_connection);
    m_db.setDatabaseName(dbPath);
    if (!m_db.open()) {
        if (error)
            *error = m_db.lastError().text();
        return false;
    }
    if (!createSchema(error))
        return false;
    if (QFileInfo::exists(dumpPath()) && !loadDump(dumpPath(), error))
        return false;
    emit sourcesChanged();
    return true;
}

void ProjectData::close()
{
    if (m_db.isValid()) {
        m_db.close();
        m_db = QSqlDatabase();
        QSqlDatabase::removeDatabase(m_connection);
    }
}

bool ProjectData::createSchema(QString *error)
{
    for (const Table &t : kTables)
        if (!exec(QString::fromLatin1(t.schema), {}, error))
            return false;
    return true;
}

bool ProjectData::exec(const QString &sql, const QVariantList &values, QString *error)
{
    QSqlQuery q(m_db);
    if (!q.prepare(sql)) {
        if (error)
            *error = q.lastError().text();
        return false;
    }
    for (const QVariant &v : values)
        q.addBindValue(v);
    if (!q.exec()) {
        if (error)
            *error = q.lastError().text();
        return false;
    }
    return true;
}

bool ProjectData::loadDump(const QString &path, QString *error)
{
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly)) {
        if (error)
            *error = tr("Cannot read %1").arg(path);
        return false;
    }
    // Only plain inserts into our own tables are replayed; anything else is ignored.
    static const QRegularExpression insert(
        QStringLiteral("^INSERT INTO (settings|sources|fragments|codes|codings|claims|claim_evidence|claim_relations|remarks)\\([a-z_, ]+\\) VALUES\\(.*\\);$"));
    m_db.transaction();
    QTextStream in(&f);
    in.setEncoding(QStringConverter::Utf8);
    int lineNo = 0;
    bool skipped = false;
    while (!in.atEnd()) {
        QString line = in.readLine();
        ++lineNo;
        // Earlier versions could write a NUL character (from a PDF's text) into a value.
        const bool nul = line.contains(QChar(0));
        line.remove(QChar(0));
        if (!insert.match(line).hasMatch()) {
            // Comments and blank lines are expected; anything else (a git conflict
            // marker, a damaged line) would be lost at the next save.
            if (nul || (!line.trimmed().isEmpty() && !line.startsWith(QLatin1String("--"))))
                skipped = true;
            continue;
        }
        QSqlQuery q(m_db);
        if (!q.exec(line)) {
            m_db.rollback();
            keepBackup();
            if (error)
                *error = tr("project.sql, line %1: %2").arg(lineNo).arg(q.lastError().text());
            return false;
        }
    }
    if (skipped)
        keepBackup();
    return m_db.commit();
}

void ProjectData::keepBackup()
{
    const QString stamp = QDateTime::currentDateTime().toString(QStringLiteral("yyyy-MM-dd-HHmmss"));
    const QString path = m_root + QStringLiteral("/project-%1.sql").arg(stamp);
    if (QFile::copy(dumpPath(), path))
        m_backup = path;
}

QString ProjectData::sqlLiteral(const QVariant &value)
{
    if (value.isNull() || !value.isValid())
        return QStringLiteral("NULL");
    if (value.typeId() == QMetaType::Int || value.typeId() == QMetaType::LongLong)
        return QString::number(value.toLongLong());
    // Strings stay on one line: line breaks become ||char(10)||.
    const QString s = value.toString();
    QString out = QStringLiteral("'");
    for (const QChar c : s) {
        if (c == u'\'')
            out += QStringLiteral("''");
        else if (c == u'\n')
            out += QStringLiteral("'||char(10)||'");
        else if (c == u'\r')
            out += QStringLiteral("'||char(13)||'");
        else if (c == u'\f')
            out += QStringLiteral("'||char(12)||'");
        else if (c.isNull())
            continue; // SQLite ends the statement there, and the whole file could not be read again
        else
            out += c;
    }
    out += u'\'';
    return out;
}

QString ProjectData::dumpText() const
{
    QString out = QString::fromLatin1(kHeader);
    for (const Table &t : kTables) {
        const QString cols = QString::fromLatin1(t.columns);
        QSqlQuery q(m_db);
        q.exec(QStringLiteral("SELECT %1 FROM %2 ORDER BY 1, 2").arg(cols, QString::fromLatin1(t.name)));
        const int n = q.record().count();
        while (q.next()) {
            QStringList values;
            for (int i = 0; i < n; ++i)
                values << sqlLiteral(q.value(i));
            out += QStringLiteral("INSERT INTO %1(%2) VALUES(%3);\n")
                       .arg(QString::fromLatin1(t.name), cols, values.join(QStringLiteral(", ")));
        }
    }
    return out;
}

bool ProjectData::writeDump(QString *error)
{
    QSaveFile f(dumpPath());
    if (!f.open(QIODevice::WriteOnly)) {
        if (error)
            *error = tr("Cannot write %1").arg(dumpPath());
        return false;
    }
    f.write(dumpText().toUtf8());
    if (!f.commit()) {
        if (error)
            *error = tr("Cannot write %1").arg(dumpPath());
        return false;
    }
    return true;
}

QList<ProjectData::Source> ProjectData::sources() const
{
    QList<Source> out;
    QSqlQuery q(m_db);
    q.exec(QStringLiteral("SELECT %1 FROM sources ORDER BY key").arg(QString::fromLatin1(kTables[1].columns)));
    while (q.next())
        out << sourceFrom(q);
    return out;
}

bool ProjectData::hasSource(const QString &key) const
{
    QSqlQuery q(m_db);
    q.prepare(QStringLiteral("SELECT 1 FROM sources WHERE key = ?"));
    q.addBindValue(key);
    return q.exec() && q.next();
}

ProjectData::Source ProjectData::source(const QString &key) const
{
    QSqlQuery q(m_db);
    q.prepare(QStringLiteral("SELECT %1 FROM sources WHERE key = ?").arg(QString::fromLatin1(kTables[1].columns)));
    q.addBindValue(key);
    if (q.exec() && q.next())
        return sourceFrom(q);
    return {};
}

bool ProjectData::saveSource(const Source &s, QString *error)
{
    Source copy = s;
    if (copy.added.isEmpty())
        copy.added = QDate::currentDate().toString(Qt::ISODate);
    if (!exec(QStringLiteral("INSERT OR REPLACE INTO sources(%1) VALUES(?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?)")
                  .arg(QString::fromLatin1(kTables[1].columns)),
              {copy.key, copy.kind, copy.file, copy.textFile, copy.pageShift, copy.pageCount, copy.ocrPages,
               copy.added, copy.label, copy.language, copy.speakers, copy.duration},
              error))
        return false;
    if (!writeDump(error))
        return false;
    emit sourcesChanged();
    return true;
}

bool ProjectData::removeSource(const QString &key, QString *error)
{
    if (!exec(QStringLiteral("DELETE FROM claim_evidence WHERE fragment IN (SELECT id FROM fragments WHERE source = ?)"), {key}, error)
        || !exec(QStringLiteral("DELETE FROM codings WHERE fragment IN (SELECT id FROM fragments WHERE source = ?)"), {key}, error)
        || !exec(QStringLiteral("DELETE FROM fragments WHERE source = ?"), {key}, error)
        || !exec(QStringLiteral("DELETE FROM sources WHERE key = ?"), {key}, error) || !writeDump(error))
        return false;
    emit sourcesChanged();
    return true;
}

QList<ProjectData::Fragment> ProjectData::fragments(const QString &sourceKey) const
{
    QList<Fragment> out;
    QSqlQuery q(m_db);
    const QString cols = QString::fromLatin1(kTables[2].columns);
    if (sourceKey.isEmpty()) {
        q.exec(QStringLiteral("SELECT %1 FROM fragments ORDER BY source, start").arg(cols));
    } else {
        q.prepare(QStringLiteral("SELECT %1 FROM fragments WHERE source = ? ORDER BY start").arg(cols));
        q.addBindValue(sourceKey);
        q.exec();
    }
    while (q.next())
        out << fragmentFrom(q);
    return out;
}

ProjectData::Fragment ProjectData::fragment(const QString &id) const
{
    QSqlQuery q(m_db);
    q.prepare(QStringLiteral("SELECT %1 FROM fragments WHERE id = ?").arg(QString::fromLatin1(kTables[2].columns)));
    q.addBindValue(id);
    if (q.exec() && q.next())
        return fragmentFrom(q);
    return {};
}

bool ProjectData::saveFragment(Fragment &f, QString *error)
{
    if (f.id.isEmpty()) {
        do
            f.id = newFragmentId();
        while (!fragment(f.id).id.isEmpty());
    }
    if (f.created.isEmpty())
        f.created = QDate::currentDate().toString(Qt::ISODate);
    if (!exec(QStringLiteral("INSERT OR REPLACE INTO fragments(%1) VALUES(?, ?, ?, ?, ?, ?, ?, ?, ?, ?)")
                  .arg(QString::fromLatin1(kTables[2].columns)),
              {f.id, f.source, f.page, f.start, f.end, f.quote, f.note, f.created, f.timeStart, f.timeEnd}, error)
        || !writeDump(error))
        return false;
    emit fragmentsChanged(f.source);
    return true;
}

bool ProjectData::removeFragment(const QString &id, QString *error)
{
    const QString source = fragment(id).source;
    if (!exec(QStringLiteral("DELETE FROM codings WHERE fragment = ?"), {id}, error)
        || !exec(QStringLiteral("DELETE FROM claim_evidence WHERE fragment = ?"), {id}, error)
        || !exec(QStringLiteral("DELETE FROM fragments WHERE id = ?"), {id}, error) || !writeDump(error))
        return false;
    emit fragmentsChanged(source);
    emit codesChanged();
    return true;
}

QString ProjectData::setting(const QString &key, const QString &fallback) const
{
    QSqlQuery q(m_db);
    q.prepare(QStringLiteral("SELECT value FROM settings WHERE key = ?"));
    q.addBindValue(key);
    if (q.exec() && q.next())
        return q.value(0).toString();
    return fallback;
}

bool ProjectData::setSetting(const QString &key, const QString &value, QString *error)
{
    return exec(QStringLiteral("INSERT OR REPLACE INTO settings(key, value) VALUES(?, ?)"), {key, value}, error)
        && writeDump(error);
}

QStringList ProjectData::Source::speakerLabels() const
{
    QStringList out;
    for (const QString &part : speakers.split(u';', Qt::SkipEmptyParts))
        out << part.section(u'=', 0, 0).trimmed();
    return out;
}

bool ProjectData::saveFragments(QList<Fragment> &list, QString *error)
{
    if (list.isEmpty())
        return true;
    m_db.transaction();
    QSet<QString> sources;
    for (Fragment &f : list) {
        if (f.id.isEmpty()) {
            do
                f.id = newFragmentId();
            while (!fragment(f.id).id.isEmpty());
        }
        if (f.created.isEmpty())
            f.created = QDate::currentDate().toString(Qt::ISODate);
        if (!exec(QStringLiteral("INSERT OR REPLACE INTO fragments(%1) VALUES(?, ?, ?, ?, ?, ?, ?, ?, ?, ?)")
                      .arg(QString::fromLatin1(kTables[2].columns)),
                  {f.id, f.source, f.page, f.start, f.end, f.quote, f.note, f.created, f.timeStart, f.timeEnd}, error)) {
            m_db.rollback();
            return false;
        }
        sources.insert(f.source);
    }
    if (!m_db.commit() || !writeDump(error))
        return false;
    for (const QString &s : sources)
        emit fragmentsChanged(s);
    return true;
}

QList<ProjectData::Code> ProjectData::codes() const
{
    QList<Code> out;
    QSqlQuery q(m_db);
    q.exec(QStringLiteral("SELECT id, name, color, parent, description FROM codes ORDER BY name COLLATE NOCASE"));
    while (q.next())
        out << Code{q.value(0).toString(), q.value(1).toString(), q.value(2).toString(), q.value(3).toString(),
                    q.value(4).toString()};
    return out;
}

ProjectData::Code ProjectData::code(const QString &id) const
{
    QSqlQuery q(m_db);
    q.prepare(QStringLiteral("SELECT id, name, color, parent, description FROM codes WHERE id = ?"));
    q.addBindValue(id);
    if (q.exec() && q.next())
        return Code{q.value(0).toString(), q.value(1).toString(), q.value(2).toString(), q.value(3).toString(),
                    q.value(4).toString()};
    return {};
}

bool ProjectData::saveCode(Code &c, QString *error)
{
    if (c.id.isEmpty()) {
        do
            c.id = QStringLiteral("c") + newFragmentId().mid(1);
        while (!code(c.id).id.isEmpty());
    }
    if (c.color.isEmpty()) {
        const int n = int(codes().size());
        c.color = QString::fromLatin1(kCodeColors[n % std::size(kCodeColors)]);
    }
    if (!exec(QStringLiteral("INSERT OR REPLACE INTO codes(id, name, color, parent, description) VALUES(?, ?, ?, ?, ?)"),
              {c.id, c.name, c.color, c.parent, c.description}, error)
        || !writeDump(error))
        return false;
    emit codesChanged();
    return true;
}

bool ProjectData::removeCode(const QString &id, QString *error)
{
    const QString parent = code(id).parent;
    if (!exec(QStringLiteral("DELETE FROM codings WHERE code = ?"), {id}, error)
        || !exec(QStringLiteral("UPDATE codes SET parent = ? WHERE parent = ?"), {parent, id}, error)
        || !exec(QStringLiteral("DELETE FROM codes WHERE id = ?"), {id}, error) || !writeDump(error))
        return false;
    emit codesChanged();
    return true;
}

QStringList ProjectData::codesOf(const QString &fragmentId) const
{
    QStringList out;
    QSqlQuery q(m_db);
    q.prepare(QStringLiteral("SELECT code FROM codings WHERE fragment = ? ORDER BY code"));
    q.addBindValue(fragmentId);
    q.exec();
    while (q.next())
        out << q.value(0).toString();
    return out;
}

QList<ProjectData::Fragment> ProjectData::fragmentsWithCode(const QString &codeId) const
{
    QList<Fragment> out;
    QSqlQuery q(m_db);
    QStringList cols;
    for (const QString &c : QString::fromLatin1(kTables[2].columns).split(QStringLiteral(", ")))
        cols << QStringLiteral("f.") + c;
    q.prepare(QStringLiteral("SELECT %1 FROM fragments f JOIN codings c ON c.fragment = f.id WHERE c.code = ? "
                             "ORDER BY f.source, f.time_start, f.start")
                  .arg(cols.join(QStringLiteral(", "))));
    q.addBindValue(codeId);
    q.exec();
    while (q.next())
        out << fragmentFrom(q);
    return out;
}

int ProjectData::codingCount(const QString &codeId) const
{
    QSqlQuery q(m_db);
    q.prepare(QStringLiteral("SELECT COUNT(*) FROM codings WHERE code = ?"));
    q.addBindValue(codeId);
    return q.exec() && q.next() ? q.value(0).toInt() : 0;
}

bool ProjectData::addCoding(const QString &fragmentId, const QString &codeId, QString *error)
{
    if (!exec(QStringLiteral("INSERT OR IGNORE INTO codings(fragment, code) VALUES(?, ?)"), {fragmentId, codeId}, error)
        || !writeDump(error))
        return false;
    emit codesChanged();
    return true;
}

bool ProjectData::removeCoding(const QString &fragmentId, const QString &codeId, QString *error)
{
    if (!exec(QStringLiteral("DELETE FROM codings WHERE fragment = ? AND code = ?"), {fragmentId, codeId}, error)
        || !writeDump(error))
        return false;
    emit codesChanged();
    return true;
}

// --- conclusions -------------------------------------------------------------

QString ProjectData::relationName(Relation r)
{
    switch (r) {
    case Relation::Supports: return QStringLiteral("supports");
    case Relation::Contradicts: return QStringLiteral("contradicts");
    case Relation::Premise: return QStringLiteral("premise");
    case Relation::Specifies: return QStringLiteral("specifies");
    }
    return QStringLiteral("supports");
}

ProjectData::Relation ProjectData::relationFromName(const QString &name)
{
    if (name == QLatin1String("contradicts"))
        return Relation::Contradicts;
    if (name == QLatin1String("premise"))
        return Relation::Premise;
    if (name == QLatin1String("specifies"))
        return Relation::Specifies;
    return Relation::Supports;
}

QList<ProjectData::Claim> ProjectData::claims() const
{
    QList<Claim> out;
    QSqlQuery q(m_db);
    q.exec(QStringLiteral("SELECT id, text, note, created FROM claims ORDER BY created, id"));
    while (q.next())
        out << Claim{q.value(0).toString(), q.value(1).toString(), q.value(2).toString(), q.value(3).toString()};
    return out;
}

ProjectData::Claim ProjectData::claim(const QString &id) const
{
    QSqlQuery q(m_db);
    q.prepare(QStringLiteral("SELECT id, text, note, created FROM claims WHERE id = ?"));
    q.addBindValue(id);
    if (q.exec() && q.next())
        return Claim{q.value(0).toString(), q.value(1).toString(), q.value(2).toString(), q.value(3).toString()};
    return {};
}

QString ProjectData::slugFor(const QString &text) const
{
    // Readable and stable: the first words, lower case, letters without accents.
    static const QHash<QChar, QString> special = {{u'ł', QStringLiteral("l")}, {u'Ł', QStringLiteral("l")},
                                                  {u'ß', QStringLiteral("ss")}, {u'æ', QStringLiteral("ae")},
                                                  {u'ø', QStringLiteral("o")}, {u'Ø', QStringLiteral("o")},
                                                  {u'å', QStringLiteral("a")}, {u'Å', QStringLiteral("a")}};
    QString plain;
    for (QChar c : text) {
        if (special.contains(c)) {
            plain += special.value(c);
            continue;
        }
        // Cyrillic, kana and Hangul keep their marks: й is not и, で is not て.
        if ((c.unicode() >= 0x0400 && c.unicode() <= 0x04FF) || (c.unicode() >= 0x3040 && c.unicode() <= 0x30FF)
            || (c.unicode() >= 0xAC00 && c.unicode() <= 0xD7AF)) {
            plain += c;
            continue;
        }
        const QString d = QString(c).normalized(QString::NormalizationForm_KD);
        for (QChar k : d)
            if (k.category() != QChar::Mark_NonSpacing)
                plain += k;
    }
    QStringList words;
    QString word;
    int length = 0;
    auto flush = [&] {
        if (!word.isEmpty() && words.size() < 6 && length + word.size() <= 48) {
            words << word;
            length += int(word.size()) + 1;
        }
        word.clear();
    };
    for (QChar c : plain.toLower()) {
        if (c.isLetterOrNumber())
            word += c;
        else
            flush();
    }
    flush();
    QString base = words.join(u'-');
    if (base.isEmpty())
        base = QStringLiteral("wniosek");
    QString slug = base;
    for (int n = 2; !claim(slug).id.isEmpty(); ++n)
        slug = base + u'-' + QString::number(n);
    return slug;
}

bool ProjectData::saveClaim(Claim &c, QString *error)
{
    if (c.id.isEmpty())
        c.id = slugFor(c.text);
    if (c.created.isEmpty())
        c.created = QDateTime::currentDateTime().toString(Qt::ISODate);
    if (!exec(QStringLiteral("INSERT OR REPLACE INTO claims(id, text, note, created) VALUES(?, ?, ?, ?)"),
              {c.id, c.text, c.note, c.created}, error)
        || !writeDump(error))
        return false;
    emit claimsChanged();
    return true;
}

bool ProjectData::removeClaim(const QString &id, QString *error)
{
    if (!exec(QStringLiteral("DELETE FROM claim_evidence WHERE claim = ?"), {id}, error)
        || !exec(QStringLiteral("DELETE FROM claim_relations WHERE source = ? OR target = ?"), {id, id}, error)
        || !exec(QStringLiteral("DELETE FROM claims WHERE id = ?"), {id}, error) || !writeDump(error))
        return false;
    emit claimsChanged();
    return true;
}

// --- remarks from a reviewed document ------------------------------------------

QList<ProjectData::Remark> ProjectData::remarks() const
{
    QList<Remark> out;
    QSqlQuery q(m_db);
    q.exec(QStringLiteral("SELECT id, document, kind, author, date, body, anchor, before, after, done FROM remarks "
                          "ORDER BY document, id"));
    while (q.next())
        out << Remark{q.value(0).toString(), q.value(1).toString(), q.value(2).toString(), q.value(3).toString(),
                      q.value(4).toString(), q.value(5).toString(), q.value(6).toString(), q.value(7).toString(),
                      q.value(8).toString(), q.value(9).toInt() != 0};
    return out;
}

namespace {
QString remarkKey(const ProjectData::Remark &r)
{
    return r.kind + u'\x1f' + r.body + u'\x1f' + r.anchor + u'\x1f' + r.before;
}
} // namespace

QString ProjectData::addRemarks(QList<Remark> &list, const QString &fileName, QString *error)
{
    // The same file read again (the same remarks) replaces its list, keeping what was done.
    // Another file under the same name (a second reviewer's "praca.docx", the next round)
    // is kept beside it as "praca.docx (2)".
    QSet<QString> incoming;
    for (const Remark &r : std::as_const(list))
        incoming << remarkKey(r);
    QHash<QString, QSet<QString>> byDocument;
    QSet<QString> done;
    const QList<Remark> existing = remarks();
    for (const Remark &r : existing)
        byDocument[r.document] << remarkKey(r);
    QString document = fileName;
    for (int n = 2; byDocument.contains(document) && byDocument.value(document) != incoming; ++n)
        document = QStringLiteral("%1 (%2)").arg(fileName).arg(n);
    for (const Remark &r : existing)
        if (r.document == document && r.done)
            done << remarkKey(r);

    if (!m_db.transaction()) {
        if (error)
            *error = m_db.lastError().text();
        return {};
    }
    auto fail = [&] {
        m_db.rollback();
        return QString();
    };
    if (!exec(QStringLiteral("DELETE FROM remarks WHERE document = ?"), {document}, error))
        return fail();
    int n = 0;
    for (Remark &r : list) {
        r.document = document;
        r.id = QStringLiteral("%1#%2").arg(document).arg(++n, 4, 10, QLatin1Char('0'));
        r.done = r.done || done.contains(remarkKey(r));
        if (!exec(QStringLiteral("INSERT INTO remarks(id, document, kind, author, date, body, anchor, before, after, done) "
                                 "VALUES(?, ?, ?, ?, ?, ?, ?, ?, ?, ?)"),
                  {r.id, r.document, r.kind, r.author, r.date, r.body, r.anchor, r.before, r.after, r.done ? 1 : 0},
                  error))
            return fail();
    }
    if (!m_db.commit()) {
        if (error)
            *error = m_db.lastError().text();
        return fail();
    }
    emit remarksChanged();
    if (!writeDump(error))
        return {}; // read, but not saved in project.sql: the caller says so
    return document;
}

bool ProjectData::setRemarkDone(const QString &id, bool done, QString *error)
{
    if (!exec(QStringLiteral("UPDATE remarks SET done = ? WHERE id = ?"), {done ? 1 : 0, id}, error) || !writeDump(error))
        return false;
    emit remarksChanged();
    return true;
}

bool ProjectData::removeRemarks(const QString &document, QString *error)
{
    if (!exec(QStringLiteral("DELETE FROM remarks WHERE document = ?"), {document}, error) || !writeDump(error))
        return false;
    emit remarksChanged();
    return true;
}

QStringList ProjectData::evidenceOf(const QString &claimId) const
{
    QStringList out;
    QSqlQuery q(m_db);
    q.prepare(QStringLiteral("SELECT e.fragment FROM claim_evidence e LEFT JOIN fragments f ON f.id = e.fragment "
                             "WHERE e.claim = ? ORDER BY f.source, f.page, f.time_start, f.start"));
    q.addBindValue(claimId);
    q.exec();
    while (q.next())
        out << q.value(0).toString();
    return out;
}

QStringList ProjectData::claimsOfFragment(const QString &fragmentId) const
{
    QStringList out;
    QSqlQuery q(m_db);
    q.prepare(QStringLiteral("SELECT claim FROM claim_evidence WHERE fragment = ? ORDER BY claim"));
    q.addBindValue(fragmentId);
    q.exec();
    while (q.next())
        out << q.value(0).toString();
    return out;
}

bool ProjectData::addEvidence(const QString &claimId, const QString &fragmentId, QString *error)
{
    if (!exec(QStringLiteral("INSERT OR IGNORE INTO claim_evidence(claim, fragment) VALUES(?, ?)"), {claimId, fragmentId},
              error)
        || !writeDump(error))
        return false;
    emit claimsChanged();
    return true;
}

bool ProjectData::removeEvidence(const QString &claimId, const QString &fragmentId, QString *error)
{
    if (!exec(QStringLiteral("DELETE FROM claim_evidence WHERE claim = ? AND fragment = ?"), {claimId, fragmentId}, error)
        || !writeDump(error))
        return false;
    emit claimsChanged();
    return true;
}

QList<ProjectData::ClaimRelation> ProjectData::relations() const
{
    QList<ClaimRelation> out;
    QSqlQuery q(m_db);
    q.exec(QStringLiteral("SELECT source, target, kind FROM claim_relations ORDER BY source, target"));
    while (q.next())
        out << ClaimRelation{q.value(0).toString(), q.value(1).toString(), relationFromName(q.value(2).toString())};
    return out;
}

bool ProjectData::setRelation(const ClaimRelation &r, QString *error)
{
    if (r.from == r.to || r.from.isEmpty() || r.to.isEmpty())
        return false;
    // A pair has one relation, whichever way it was drawn.
    if (!exec(QStringLiteral("DELETE FROM claim_relations WHERE source = ? AND target = ?"), {r.to, r.from}, error)
        || !exec(QStringLiteral("INSERT OR REPLACE INTO claim_relations(source, target, kind) VALUES(?, ?, ?)"),
                 {r.from, r.to, relationName(r.kind)}, error)
        || !writeDump(error))
        return false;
    emit claimsChanged();
    return true;
}

bool ProjectData::removeRelation(const QString &from, const QString &to, QString *error)
{
    if (!exec(QStringLiteral("DELETE FROM claim_relations WHERE (source = ? AND target = ?) OR (source = ? AND target = ?)"),
              {from, to, to, from}, error)
        || !writeDump(error))
        return false;
    emit claimsChanged();
    return true;
}
