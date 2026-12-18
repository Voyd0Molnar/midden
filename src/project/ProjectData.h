// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <QCoreApplication>
#include <QList>
#include <QObject>
#include <QSqlDatabase>
#include <QString>

// Structured project data (sources, fragments, settings).
//
// The canonical copy is <project>/project.sql: plain text, one INSERT per line,
// sorted, so it diffs well and survives in git. <project>/.midden/index.sqlite
// is rebuilt from it on every open and is only a working copy.
class ProjectData : public QObject
{
    Q_OBJECT
public:
    struct Source {
        QString key;      // citation key, as in the .bib file
        QString kind;     // "pdf" or "interview"
        QString file;     // project-relative path of the original
        QString textFile; // project-relative path of the extracted text
        int pageShift = 0; // printed page number = PDF page (1-based) + pageShift
        int pageCount = 0;
        int ocrPages = 0;
        QString added;    // ISO date
        // Interviews
        QString label;    // pseudonym or short name shown in citations; the key when empty
        QString language; // spoken language, "pl", "en", ...
        QString speakers; // labels in order, separated by ';' ("A=Badaczka;B=Anna")
        qint64 duration = 0; // ms
        bool isInterview() const { return kind == QLatin1String("interview"); }
        QStringList speakerLabels() const;
    };
    struct Fragment {
        QString id;
        QString source;
        int page = 0;     // printed page number
        int start = 0;    // character offsets in the source's text file
        int end = 0;
        QString quote;
        QString note;
        QString created;
        qint64 timeStart = -1; // interviews: ms in the recording
        qint64 timeEnd = -1;
    };
    struct Code {
        QString id;
        QString name;
        QString color;  // "#rrggbb"
        QString parent; // another code's id, or empty
        QString description;
    };

    // A conclusion: the author's own claim, backed by fragments and related to other claims.
    // Its id is a readable slug, used in texts as [[w/slug]].
    struct Claim {
        QString id;
        QString text;
        QString note;
        QString created;
    };
    // A comment or a tracked change read from a reviewed copy of the work (a DOCX back from
    // a supervisor or an editor). anchor: the commented or deleted words; before/after: the
    // words around it, to find the place in the chapters again.
    struct Remark {
        QString id;
        QString document; // the DOCX's file name
        QString kind;     // comment, insertion, deletion
        QString author;
        QString date;
        QString body;     // the comment's text or the inserted words
        QString anchor;
        QString before;
        QString after;
        bool done = false;
    };
    enum class Relation { Supports, Contradicts, Premise, Specifies };
    struct ClaimRelation {
        QString from; // "from supports / contradicts / is a premise of / specifies to"
        QString to;
        Relation kind = Relation::Supports;
    };
    static QString relationName(Relation r);    // "supports", ... as stored
    static Relation relationFromName(const QString &name);

    explicit ProjectData(QObject *parent = nullptr);
    ~ProjectData() override;

    bool open(const QString &root, QString *error = nullptr);
    // After open(): a copy of project.sql kept because some of it could not be read
    // (the next save rewrites project.sql from what was read). Empty when all was read.
    QString backupPath() const { return m_backup; }
    void close();
    bool isOpen() const { return m_db.isOpen(); }
    QString dumpPath() const;

    QList<Source> sources() const;
    bool hasSource(const QString &key) const;
    Source source(const QString &key) const;
    bool saveSource(const Source &s, QString *error = nullptr);
    bool removeSource(const QString &key, QString *error = nullptr);

    QList<Fragment> fragments(const QString &sourceKey = QString()) const;
    Fragment fragment(const QString &id) const;
    // Fills in id and created when empty.
    bool saveFragment(Fragment &f, QString *error = nullptr);
    bool removeFragment(const QString &id, QString *error = nullptr);

    // Writes several fragments in one go (offsets that moved after a transcript edit).
    bool saveFragments(QList<Fragment> &list, QString *error = nullptr);

    // Codes for qualitative coding; a fragment can carry any number of them.
    QList<Code> codes() const;
    Code code(const QString &id) const;
    bool saveCode(Code &c, QString *error = nullptr); // fills in id and colour when empty
    bool removeCode(const QString &id, QString *error = nullptr);
    QStringList codesOf(const QString &fragmentId) const;
    QList<Fragment> fragmentsWithCode(const QString &codeId) const;
    bool addCoding(const QString &fragmentId, const QString &codeId, QString *error = nullptr);
    bool removeCoding(const QString &fragmentId, const QString &codeId, QString *error = nullptr);
    int codingCount(const QString &codeId) const;

    // Conclusions
    QList<Claim> claims() const;
    Claim claim(const QString &id) const;
    // A new claim gets a slug made from its text (unique in the project).
    bool saveClaim(Claim &c, QString *error = nullptr);
    bool removeClaim(const QString &id, QString *error = nullptr);
    QString slugFor(const QString &text) const;
    QStringList evidenceOf(const QString &claimId) const; // fragment ids
    QStringList claimsOfFragment(const QString &fragmentId) const;
    bool addEvidence(const QString &claimId, const QString &fragmentId, QString *error = nullptr);
    bool removeEvidence(const QString &claimId, const QString &fragmentId, QString *error = nullptr);
    QList<ClaimRelation> relations() const;
    // One relation per ordered pair; setting another kind replaces it.
    bool setRelation(const ClaimRelation &r, QString *error = nullptr);
    bool removeRelation(const QString &from, const QString &to, QString *error = nullptr);

    // Remarks
    QList<Remark> remarks() const;
    // Stores the remarks read from a file; returns the document name they were filed under
    // (the file name, or "name (2)" beside an earlier, different file of that name), or an
    // empty string on failure.
    QString addRemarks(QList<Remark> &list, const QString &fileName, QString *error = nullptr);
    bool setRemarkDone(const QString &id, bool done, QString *error = nullptr);
    bool removeRemarks(const QString &document, QString *error = nullptr);

    QString setting(const QString &key, const QString &fallback = QString()) const;
    bool setSetting(const QString &key, const QString &value, QString *error = nullptr);

    // Serialisation helpers, public for tests.
    static QString sqlLiteral(const QVariant &value);
    QString dumpText() const;

signals:
    void sourcesChanged();
    void fragmentsChanged(const QString &sourceKey);
    void codesChanged();
    void claimsChanged();
    void remarksChanged();

private:
    bool createSchema(QString *error);
    bool loadDump(const QString &path, QString *error);
    void keepBackup();
    bool writeDump(QString *error);
    bool exec(const QString &sql, const QVariantList &values, QString *error);

    QString m_root;
    QString m_connection;
    QString m_backup;
    QSqlDatabase m_db;
};
