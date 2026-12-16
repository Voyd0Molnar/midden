// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <QCoreApplication>
#include <QDateTime>
#include <QList>
#include <QString>
#include <QStringList>

struct git_repository;

// The project's version history: an ordinary local git repository in the project
// folder, kept with libgit2 (no git program needed, no remote). The interface never
// says "commit", "tag" or "branch": a version, a mark and a variant.
class History
{
    Q_DECLARE_TR_FUNCTIONS(History)
public:
    struct Version {
        QString id;
        QDateTime when;
        QString message;      // first line
        QStringList marks;    // labels of the marks on it
        bool automatic = false;
    };
    struct Variant {
        QString name;   // branch name
        QString label;  // what the user called it
        bool current = false;
    };

    explicit History(const QString &root);
    ~History();
    History(const History &) = delete;
    History &operator=(const History &) = delete;

    // The project folder has its own repository (a parent folder's one does not count).
    bool exists() const { return m_repo != nullptr; }
    // Exists and the switch in the project is on.
    bool isOn() const;
    // Starts the history (or turns it on again) and saves the first version.
    bool turnOn(QString *error);
    // Stops automatic versions; the history itself stays in the folder.
    void turnOff();

    // Anything not yet in the last version (new, changed or deleted files).
    bool hasChanges() const;
    // Saves a version when something changed; returns its id, or the current one
    // when nothing did. Empty on error.
    QString saveVersion(const QString &message, bool automatic, QString *error);
    // Versions of a variant (the current one when empty), newest first. With a path
    // (relative to the project), only the versions that changed that file.
    QList<Version> versions(const QString &variant = {}, const QString &path = {}, int limit = 1000) const;
    // A file as it was in a version. Not found: an empty array and *found = false.
    QByteArray fileAt(const QString &versionId, const QString &path, bool *found = nullptr) const;
    // Files (relative paths) in a version.
    QStringList filesAt(const QString &versionId) const;

    // Saves a version and marks it ("For the supervisor, chapter 2").
    bool mark(const QString &label, QString *error);

    QList<Variant> variants() const;
    QString currentVariant() const;
    // Saves a version, starts a new variant from it and switches to it.
    bool newVariant(const QString &label, QString *error);
    // Saves a version of the current variant and puts the other one's files in the folder.
    bool switchVariant(const QString &name, QString *error);

    static QString automaticMessage() { return tr("Automatic version"); }
    // Ref-safe name for a label ("Wersja dla promotora" -> "wersja-dla-promotora").
    static QString refName(const QString &label);

private:
    QString lastError() const;
    bool commitTree(const QString &message, QString *id, QString *error);

    QString m_root;
    git_repository *m_repo = nullptr;
};
