// SPDX-License-Identifier: MPL-2.0
#include "sources/Zotero.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QRegularExpression>
#include <QUrlQuery>

namespace {

QString yearOf(const QJsonObject &data)
{
    static const QRegularExpression year(QStringLiteral("\\b(\\d{4})\\b"));
    const auto m = year.match(data.value(QStringLiteral("date")).toString());
    return m.hasMatch() ? m.captured(1) : QString();
}

QString personName(const QJsonObject &c)
{
    const QString last = c.value(QStringLiteral("lastName")).toString();
    const QString first = c.value(QStringLiteral("firstName")).toString();
    if (last.isEmpty()) {
        // An institution, in one field: braced, so that BibTeX takes "X and Y" or "X, Y" as one name.
        const QString name = c.value(QStringLiteral("name")).toString().trimmed();
        return name.isEmpty() ? name : u'{' + name + u'}';
    }
    return first.isEmpty() ? last : last + QStringLiteral(", ") + first;
}

QStringList people(const QJsonObject &data, const QString &role)
{
    QStringList out;
    const QJsonArray creators = data.value(QStringLiteral("creators")).toArray();
    for (const auto &v : creators) {
        const QJsonObject c = v.toObject();
        if (c.value(QStringLiteral("creatorType")).toString() == role) {
            const QString n = personName(c);
            if (!n.isEmpty())
                out << n;
        }
    }
    return out;
}

QString citationKey(const QJsonObject &data)
{
    QString own = data.value(QStringLiteral("citationKey")).toString().trimmed();
    if (!own.isEmpty())
        return own;
    // Better BibTeX keeps a pinned key in Extra as "Citation Key: …".
    static const QRegularExpression extra(QStringLiteral("^\\s*Citation Key:\\s*(\\S+)\\s*$"),
                                          QRegularExpression::MultilineOption | QRegularExpression::CaseInsensitiveOption);
    const auto m = extra.match(data.value(QStringLiteral("extra")).toString());
    return m.hasMatch() ? m.captured(1) : QString();
}

} // namespace

QString Zotero::Item::label() const
{
    QStringList names = people(data, QStringLiteral("author"));
    if (names.isEmpty())
        names = people(data, QStringLiteral("editor"));
    auto surname = [](const QString &n) { return n.startsWith(u'{') ? n.mid(1, n.size() - 2) : n.section(u',', 0, 0); };
    QString who = names.isEmpty() ? QString() : surname(names.first());
    if (names.size() == 2)
        who += QStringLiteral(" & ") + surname(names.at(1));
    else if (names.size() > 2)
        who += QStringLiteral(" et al.");
    const QString year = yearOf(data);
    return QStringList{who, year}.join(u' ').trimmed();
}

QString Zotero::Item::title() const
{
    return data.value(QStringLiteral("title")).toString();
}

Zotero::Zotero(QObject *parent)
    : QObject(parent)
    , m_net(new QNetworkAccessManager(this))
{
}

QString Zotero::baseUrl()
{
    const QString env = qEnvironmentVariable("MIDDEN_ZOTERO_URL");
    return env.isEmpty() ? QStringLiteral("http://127.0.0.1:23119") : env;
}

void Zotero::cancel()
{
    if (m_reply) {
        m_reply->disconnect(this);
        m_reply->abort();
        m_reply->deleteLater();
        m_reply = nullptr;
    }
}

void Zotero::search(const QString &words)
{
    cancel();
    QUrl url(baseUrl() + QStringLiteral("/api/users/0/items/top"));
    QUrlQuery q;
    q.addQueryItem(QStringLiteral("q"), words);
    q.addQueryItem(QStringLiteral("qmode"), QStringLiteral("titleCreatorYear"));
    q.addQueryItem(QStringLiteral("limit"), QStringLiteral("40"));
    q.addQueryItem(QStringLiteral("format"), QStringLiteral("json"));
    url.setQuery(q);
    QNetworkRequest request(url);
    request.setRawHeader("Zotero-API-Version", "3");
    request.setTransferTimeout(8000);
    QNetworkReply *reply = m_net->get(request);
    m_reply = reply;
    connect(reply, &QNetworkReply::finished, this, [this, reply] {
        reply->deleteLater();
        if (m_reply == reply)
            m_reply = nullptr;
        const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        const QByteArray body = reply->readAll();
        if (reply->error() == QNetworkReply::ConnectionRefusedError
            || reply->error() == QNetworkReply::HostNotFoundError || reply->error() == QNetworkReply::TimeoutError
            || (status == 0 && reply->error() != QNetworkReply::NoError)) {
            emit failed(tr("Zotero is not running. Start Zotero 7 and try again."));
            return;
        }
        if (status == 403 || (status != 200 && body.contains("not enabled"))) {
            emit failed(tr("Zotero does not let other programs read the library yet. In Zotero: Settings → "
                           "Advanced → tick \"Allow other applications on this computer to communicate with Zotero\"."));
            return;
        }
        if (status == 404) {
            emit failed(tr("This Zotero has no local API. MIDDEN needs Zotero 7 or newer."));
            return;
        }
        const QJsonDocument doc = QJsonDocument::fromJson(body);
        if (status != 200 || !doc.isArray()) {
            emit failed(tr("Zotero answered with an error (%1).").arg(status));
            return;
        }
        QList<Item> items;
        const QJsonArray array = doc.array();
        for (const auto &v : array) {
            const QJsonObject o = v.toObject();
            const QJsonObject data = o.value(QStringLiteral("data")).toObject();
            const QString type = data.value(QStringLiteral("itemType")).toString();
            if (type == QLatin1String("attachment") || type == QLatin1String("note") || type == QLatin1String("annotation"))
                continue;
            items << Item{o.value(QStringLiteral("key")).toString(), data};
        }
        emit found(items);
    });
}

Bibliography::Entry Zotero::toEntry(const QJsonObject &data, const QStringList &taken)
{
    static const QHash<QString, QString> types = {
        {QStringLiteral("book"), QStringLiteral("book")},
        {QStringLiteral("bookSection"), QStringLiteral("incollection")},
        {QStringLiteral("journalArticle"), QStringLiteral("article")},
        {QStringLiteral("magazineArticle"), QStringLiteral("article")},
        {QStringLiteral("newspaperArticle"), QStringLiteral("article")},
        {QStringLiteral("thesis"), QStringLiteral("phdthesis")},
        {QStringLiteral("report"), QStringLiteral("report")},
        {QStringLiteral("conferencePaper"), QStringLiteral("inproceedings")},
        {QStringLiteral("webpage"), QStringLiteral("online")},
        {QStringLiteral("blogPost"), QStringLiteral("online")},
    };
    const QString itemType = data.value(QStringLiteral("itemType")).toString();
    Bibliography::Entry e;
    e.type = types.value(itemType, QStringLiteral("misc"));
    auto set = [&](const char *field, const QString &value) {
        if (!value.trimmed().isEmpty())
            e.fields.insert(QString::fromLatin1(field), value.trimmed());
    };
    auto from = [&](const char *field, const char *zoteroField) {
        set(field, data.value(QString::fromLatin1(zoteroField)).toString());
    };
    const QStringList authors = people(data, QStringLiteral("author"));
    set("author", authors.join(QStringLiteral(" and ")));
    set("editor", people(data, QStringLiteral("editor")).join(QStringLiteral(" and ")));
    set("translator", people(data, QStringLiteral("translator")).join(QStringLiteral(" and ")));
    from("title", "title");
    set("year", yearOf(data));
    const QString container = data.value(QStringLiteral("publicationTitle")).toString();
    if (e.type == QLatin1String("incollection"))
        set("booktitle", data.value(QStringLiteral("bookTitle")).toString());
    else if (e.type == QLatin1String("inproceedings"))
        set("booktitle", data.value(QStringLiteral("proceedingsTitle")).toString());
    else if (e.type == QLatin1String("online"))
        set("organization", data.value(QStringLiteral("websiteTitle")).toString() + data.value(QStringLiteral("blogTitle")).toString());
    else
        set("journal", container);
    from("publisher", "publisher");
    from("address", "place");
    from("volume", "volume");
    from("number", "issue");
    from("pages", "pages");
    from("edition", "edition");
    from("series", "series");
    from("doi", "DOI");
    from("isbn", "ISBN");
    from("issn", "ISSN");
    from("url", "url");
    if (e.type == QLatin1String("phdthesis"))
        from("school", "university");
    if (e.type == QLatin1String("report"))
        from("institution", "institution");
    if (itemType == QLatin1String("interview"))
        set("note", QStringLiteral("Interview"));

    e.key = citationKey(data);
    if (e.key.isEmpty() || taken.contains(e.key)) {
        QString who = authors.value(0);
        if (who.isEmpty())
            who = people(data, QStringLiteral("editor")).value(0);
        e.key = Bibliography::suggestKey(who, yearOf(data), taken);
    }
    return e;
}
