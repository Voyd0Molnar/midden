// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <QCoreApplication>
#include <QString>
#include <QStringList>

class QFileSystemModel;
class QObject;

// A project is a plain folder:
//   text/      what you write (.md or .txt)
//   sources/   books and interviews (later stages)
//   export/    DOCX/ODT exports
//   .midden/   rebuildable caches (rendered LaTeX, indexes)
class Project
{
    Q_DECLARE_TR_FUNCTIONS(Project)
public:
    // Adds lines to the project's .gitignore if they are not there.
    static void ensureIgnored(const QString &root, const QStringList &patterns);
    static bool create(const QString &root, QString *error, QString *firstFile = nullptr);
    static bool looksLikeProject(const QString &root);

    bool open(const QString &root);
    void close();
    bool isOpen() const { return !m_root.isEmpty(); }
    QString root() const { return m_root; }
    QString name() const;
    QString textDir() const;
    QString exportDir() const;
    QString cacheDir() const;

    // Creates text/<name> (".md" added when no extension is given).
    QString createFile(const QString &name, QString *error) const;

    static bool isTextFile(const QString &path);
    static bool isPlainText(const QString &path);

private:
    QString m_root;
};
