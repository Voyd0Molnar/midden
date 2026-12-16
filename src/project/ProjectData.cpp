// SPDX-License-Identifier: MPL-2.0
#include "ProjectData.h"

#include <QDate>
#include <QSet>
#include <QDir>
#include <QFile>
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
    const QString dbPath = dir + QStringLiteral("/index.sqlite");
    QFile::remove(dbPath); // a working copy: always rebuilt from project.sql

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
        QStringLiteral("^INSERT INTO (settings|sources|fragments|codes|codings)\\([a-z_, ]+\\) VALUES\\(.*\\);$"));
    m_db.transaction();
    QTextStream in(&f);
    in.setEncoding(QStringConverter::Utf8);
    int lineNo = 0;
    while (!in.atEnd()) {
        const QString line = in.readLine();
        ++lineNo;
        if (!insert.match(line).hasMatch())
            continue;
        QSqlQuery q(m_db);
        if (!q.exec(line)) {
            m_db.rollback();
            if (error)
                *error = tr("project.sql, line %1: %2").arg(lineNo).arg(q.lastError().text());
            return false;
        }
    }
    return m_db.commit();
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
    if (!exec(QStringLiteral("DELETE FROM codings WHERE fragment IN (SELECT id FROM fragments WHERE source = ?)"), {key}, error)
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
