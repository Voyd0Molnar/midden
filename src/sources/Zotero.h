// SPDX-License-Identifier: MPL-2.0
#pragma once

#include "sources/Bibliography.h"

#include <QJsonObject>
#include <QObject>
#include <QPointer>

class QNetworkAccessManager;
class QNetworkReply;

// Zotero 7's local API on this computer (Settings → Advanced → "Allow other applications
// on this computer to communicate with Zotero"). Read only: MIDDEN searches the library
// and copies an entry into bibliography.bib; nothing is sent anywhere else.
class Zotero : public QObject
{
    Q_OBJECT
public:
    struct Item {
        QString key; // Zotero's item key
        QJsonObject data;
        QString label() const; // "Kowalski 2019"
        QString title() const;
    };

    explicit Zotero(QObject *parent = nullptr);
    // http://127.0.0.1:23119 unless MIDDEN_ZOTERO_URL says otherwise (for tests).
    static QString baseUrl();

    // Results come as found() or failed(); a newer search drops the older one's answer.
    void search(const QString &words);
    void cancel(); // drops the search under way, if any

    // A BibTeX entry for the item. The key is Zotero's citation key when it has one
    // (Better BibTeX or Zotero's own field), else author+year made unique against `taken`.
    static Bibliography::Entry toEntry(const QJsonObject &data, const QStringList &taken);

signals:
    void found(const QList<Zotero::Item> &items);
    void failed(const QString &message);

private:
    QNetworkAccessManager *m_net;
    QPointer<QNetworkReply> m_reply;
};
