// SPDX-License-Identifier: MPL-2.0
#include "AskSources.h"

#include <QJsonArray>
#include <QJsonDocument>

namespace AskSources {
namespace {

QChar unify(QChar c)
{
    switch (c.unicode()) {
    case u'„': case u'”': case u'“': case u'«': case u'»': case u'″': return u'"';
    case u'’': case u'‘': case u'‚': case u'′': return u'\'';
    case u'–': case u'—': case u'‒': case u'−': return u'-';
    case 0x00a0: case 0x202f: case 0x2009: return u' ';
    default: return c.toLower();
    }
}

// Chinese and Japanese signs, with their punctuation: written without spaces, so a line
// break between them stands for nothing.
bool isWide(QChar c)
{
    const ushort u = c.unicode();
    return (u >= 0x3000 && u <= 0x30ff) || (u >= 0x3400 && u <= 0x9fff) || (u >= 0xf900 && u <= 0xfaff)
           || (u >= 0xff00 && u <= 0xffef);
}

// A passage on one line, as the model reads it.
QString oneLine(const QString &text)
{
    const QString s = text.simplified();
    QString out;
    out.reserve(s.size());
    for (qsizetype i = 0; i < s.size(); ++i)
        if (s.at(i) != u' ' || !isWide(s.at(i - 1)) || !isWide(s.at(i + 1))) // never first or last
            out += s.at(i);
    return out;
}

// The text without the differences that do not count, and where each of its characters came from.
QString normalise(const QString &text, QList<int> *origin)
{
    QString out;
    out.reserve(text.size());
    if (origin)
        origin->clear();
    const int n = int(text.size());
    for (int i = 0; i < n; ++i) {
        QChar c = text.at(i);
        // A word broken at a line end: "pra-\ncy" reads "pracy".
        if ((c == u'-' || c == QChar(0x00ad)) && i + 1 < n && text.at(i + 1) == u'\n' && i > 0 && text.at(i - 1).isLetter()) {
            int j = i + 1;
            while (j < n && text.at(j).isSpace())
                ++j;
            if (j < n && text.at(j).isLower()) {
                i = j - 1;
                continue;
            }
        }
        if (c == QChar(0x00ad))
            continue;
        if (c.isSpace()) {
            if (!out.isEmpty() && (out.back() == u' ' || isWide(out.back())))
                continue;
            int next = i + 1;
            while (next < n && text.at(next).isSpace())
                ++next;
            if (next < n && isWide(text.at(next)))
                continue;
            out += u' ';
            if (origin)
                origin->append(i);
            continue;
        }
        if (c == u'…') { // the model may write three dots for it
            for (int k = 0; k < 3; ++k) {
                out += u'.';
                if (origin)
                    origin->append(i);
            }
            continue;
        }
        out += unify(c);
        if (origin)
            origin->append(i);
    }
    return out;
}

} // namespace

QJsonObject request(const QString &question, const QList<Passage> &passages)
{
    QString list;
    for (int i = 0; i < passages.size(); ++i)
        list += QStringLiteral("[%1] (%2)\n%3\n\n").arg(i + 1).arg(passages.at(i).label, oneLine(passages.at(i).text));
    const QString system = QStringLiteral(
        "You help a researcher find evidence in their own sources. You receive numbered passages and a question. "
        "Answer only by pointing at passages: for each passage that helps to answer the question, copy the exact "
        "words that do so (a sentence or a short span, at most 40 words), character for character, in the "
        "passage's own language. Never paraphrase, translate, summarise, shorten with an ellipsis or add words "
        "of your own. Give the passage number as it is written in brackets. If no passage helps, return an "
        "empty list.");
    const QString user = QStringLiteral("Question: %1\n\nPassages:\n\n%2").arg(question.trimmed(), list);
    const QJsonObject item{{QStringLiteral("type"), QStringLiteral("object")},
                           {QStringLiteral("properties"),
                            QJsonObject{{QStringLiteral("passage"), QJsonObject{{QStringLiteral("type"), QStringLiteral("integer")}}},
                                        {QStringLiteral("quote"), QJsonObject{{QStringLiteral("type"), QStringLiteral("string")}}}}},
                           {QStringLiteral("required"), QJsonArray{QStringLiteral("passage"), QStringLiteral("quote")}}};
    const QJsonObject schema{
        {QStringLiteral("type"), QStringLiteral("object")},
        {QStringLiteral("properties"),
         QJsonObject{{QStringLiteral("quotes"), QJsonObject{{QStringLiteral("type"), QStringLiteral("array")},
                                                             {QStringLiteral("maxItems"), 6},
                                                             {QStringLiteral("items"), item}}}}},
        {QStringLiteral("required"), QJsonArray{QStringLiteral("quotes")}}};
    return QJsonObject{
        {QStringLiteral("messages"),
         QJsonArray{QJsonObject{{QStringLiteral("role"), QStringLiteral("system")}, {QStringLiteral("content"), system}},
                    QJsonObject{{QStringLiteral("role"), QStringLiteral("user")}, {QStringLiteral("content"), user}}}},
        {QStringLiteral("temperature"), 0},
        {QStringLiteral("max_tokens"), 900},
        // Without this llama-server lets some models think aloud before the shape below
        // applies: all the tokens go there and the answer comes back empty.
        {QStringLiteral("reasoning_format"), QStringLiteral("none")},
        {QStringLiteral("response_format"),
         QJsonObject{{QStringLiteral("type"), QStringLiteral("json_schema")},
                     {QStringLiteral("json_schema"),
                      QJsonObject{{QStringLiteral("name"), QStringLiteral("pointers")}, {QStringLiteral("schema"), schema}}}}}};
}

QList<Pointer> parseReply(const QJsonObject &reply, QString *error)
{
    QList<Pointer> out;
    const QString content = reply.value(QStringLiteral("choices")).toArray().at(0).toObject()
                                .value(QStringLiteral("message")).toObject().value(QStringLiteral("content")).toString();
    QString json = content.trimmed();
    // Some models wrap the JSON in a code fence.
    if (json.startsWith(QLatin1String("```"))) {
        json = json.section(u'\n', 1);
        json = json.left(json.lastIndexOf(QLatin1String("```")));
    }
    QJsonParseError pe;
    const QJsonDocument doc = QJsonDocument::fromJson(json.toUtf8(), &pe);
    if (pe.error != QJsonParseError::NoError || !doc.isObject()) {
        if (error)
            *error = QStringLiteral("not JSON");
        return out;
    }
    for (const QJsonValue &v : doc.object().value(QStringLiteral("quotes")).toArray()) {
        const QJsonObject o = v.toObject();
        Pointer p;
        p.passage = o.value(QStringLiteral("passage")).toInt() - 1;
        p.quote = o.value(QStringLiteral("quote")).toString();
        if (p.passage >= 0 && !p.quote.trimmed().isEmpty())
            out << p;
    }
    return out;
}

namespace {
bool locateAs(const QString &passage, const QString &q, int *start, int *end)
{
    if (q.size() < 8)
        return false;
    const qsizetype exact = passage.indexOf(q);
    if (exact >= 0) {
        *start = int(exact);
        *end = int(exact + q.size());
        return true;
    }
    QList<int> origin;
    const QString hay = normalise(passage, &origin);
    const QString needle = normalise(q, nullptr).trimmed();
    if (needle.size() < 8)
        return false;
    const qsizetype at = hay.indexOf(needle);
    if (at < 0)
        return false;
    *start = origin.at(at);
    *end = origin.at(at + needle.size() - 1) + 1;
    return true;
}
} // namespace

bool locate(const QString &passage, const QString &quote, int *start, int *end)
{
    // As written first, so quotation marks that are in the source stay shown.
    const QString whole = quote.trimmed();
    if (locateAs(passage, whole, start, end))
        return true;
    // Then without quotation marks or an ellipsis around the words.
    QString q = whole;
    static const QString edges = QStringLiteral("\"„”“«»'‘’… ");
    while (!q.isEmpty() && edges.contains(q.front()))
        q.remove(0, 1);
    while (q.endsWith(QLatin1String("...")) || q.endsWith(u'…'))
        q.chop(q.endsWith(u'…') ? 1 : 3);
    while (!q.isEmpty() && edges.contains(q.back()))
        q.chop(1);
    q = q.trimmed();
    // An ellipsis inside means words were left out: that is not a quotation (unless the source has one there).
    return locateAs(passage, q, start, end);
}

} // namespace AskSources
