// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <QCoreApplication>
#include <QHash>
#include <QMap>
#include <QString>
#include <QStringList>

// A small BibTeX reader and writer: enough for keys, authors, titles and years.
// A project reads bibliography.bib (MIDDEN's own entries) and zotero.bib (Better BibTeX's
// auto-export, never written by MIDDEN); an entry in bibliography.bib wins.
class Bibliography
{
    Q_DECLARE_TR_FUNCTIONS(Bibliography)
public:
    struct Entry {
        QString key;
        QString type; // book, article, ...
        QMap<QString, QString> fields; // lower-case names, braces removed

        QString field(const QString &name) const { return fields.value(name); }
        QStringList authorSurnames() const;
        // "Kowalski 2019", "Kowalski i Nowak 2019", "Kowalski i in. 2019"
        QString shortLabel(const QString &andWord = QStringLiteral("and"),
                           const QString &etAl = QStringLiteral("et al.")) const;
    };

    bool load(const QString &path, QString *error = nullptr);
    // Several files; an entry in an earlier file wins over one with the same key later.
    bool load(const QStringList &paths, QString *error = nullptr);
    void parse(const QString &text);
    void add(const QString &text); // parses more entries in, replacing ones with the same key
    void clear() { m_entries.clear(); m_order.clear(); }

    QString path() const { return m_path; } // the first file
    // The key of an entry with this title and year, if there is one (for not adding it twice).
    QString findKey(const QString &title, const QString &year) const;
    bool contains(const QString &key) const { return m_entries.contains(key); }
    Entry entry(const QString &key) const { return m_entries.value(key); }
    QStringList keys() const { return m_order; }
    int size() const { return int(m_entries.size()); }

    static QString format(const Entry &e);
    // Appends an entry to the .bib file (created if missing).
    static bool append(const QString &path, const Entry &e, QString *error = nullptr);
    // A key in the usual author+year style, made unique against `taken`.
    static QString suggestKey(const QString &author, const QString &year, const QStringList &taken);

private:
    QString m_path;
    QHash<QString, Entry> m_entries;
    QStringList m_order;
};
