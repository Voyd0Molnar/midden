// SPDX-License-Identifier: MPL-2.0
#include "Bibliography.h"

#include <QFile>
#include <QRegularExpression>

namespace {

// Strips BibTeX braces and the most common accent commands.
QString clean(QString s)
{
    static const QList<QPair<QString, QString>> accents = {
        {QStringLiteral("\\'a"), QStringLiteral("á")}, {QStringLiteral("\\'e"), QStringLiteral("é")},
        {QStringLiteral("\\'o"), QStringLiteral("ó")}, {QStringLiteral("\\'c"), QStringLiteral("ć")},
        {QStringLiteral("\\'n"), QStringLiteral("ń")}, {QStringLiteral("\\'s"), QStringLiteral("ś")},
        {QStringLiteral("\\'z"), QStringLiteral("ź")}, {QStringLiteral("\\.z"), QStringLiteral("ż")},
        {QStringLiteral("\\l"), QStringLiteral("ł")}, {QStringLiteral("\\L"), QStringLiteral("Ł")},
        {QStringLiteral("\\k{a}"), QStringLiteral("ą")}, {QStringLiteral("\\k{e}"), QStringLiteral("ę")},
        {QStringLiteral("\\\"o"), QStringLiteral("ö")}, {QStringLiteral("\\\"u"), QStringLiteral("ü")},
        {QStringLiteral("\\\"a"), QStringLiteral("ä")}, {QStringLiteral("\\&"), QStringLiteral("&")},
        {QStringLiteral("--"), QStringLiteral("–")},
        {QStringLiteral("\\%"), QStringLiteral("%")}, {QStringLiteral("\\#"), QStringLiteral("#")},
        {QStringLiteral("\\$"), QStringLiteral("$")}, {QStringLiteral("\\_"), QStringLiteral("_")},
    };
    for (const auto &[from, to] : accents)
        s.replace(from, to);
    s.remove(u'{');
    s.remove(u'}');
    return s.simplified();
}

// Braces in BibTeX values protect capitals; they are kept when balanced, dropped otherwise.
QString escapeValue(const QString &s)
{
    int depth = 0;
    for (const QChar c : s) {
        depth += c == u'{' ? 1 : c == u'}' ? -1 : 0;
        if (depth < 0)
            break;
    }
    if (depth == 0)
        return s;
    QString out = s;
    out.remove(u'{');
    out.remove(u'}');
    return out;
}

// LaTeX's special characters, which BibTeX readers (pandoc's too) would take as commands:
// "50% of" would end at the % as a comment. Not in fields read verbatim (url, doi).
QString escapeSpecials(const QString &field, const QString &s)
{
    static const QStringList verbatim{QStringLiteral("url"), QStringLiteral("doi"), QStringLiteral("file"),
                                      QStringLiteral("eprint"), QStringLiteral("urldate")};
    if (verbatim.contains(field))
        return s;
    QString out;
    out.reserve(s.size());
    for (qsizetype i = 0; i < s.size(); ++i) {
        const QChar c = s.at(i);
        if ((c == u'%' || c == u'&' || c == u'#' || c == u'$' || c == u'_') && (i == 0 || s.at(i - 1) != u'\\'))
            out += u'\\';
        out += c;
    }
    return out;
}

} // namespace

QStringList Bibliography::Entry::authorSurnames() const
{
    QString a = field(QStringLiteral("author"));
    if (a.isEmpty())
        a = field(QStringLiteral("editor"));
    QStringList out;
    for (const QString &person : a.split(QRegularExpression(QStringLiteral("\\s+and\\s+")), Qt::SkipEmptyParts)) {
        const QString p = person.trimmed();
        if (p.contains(u','))
            out << p.section(u',', 0, 0).trimmed();
        else
            out << p.section(u' ', -1).trimmed();
    }
    return out;
}

QString Bibliography::Entry::shortLabel(const QString &andWord, const QString &etAl) const
{
    const QStringList names = authorSurnames();
    QString who;
    if (names.isEmpty()) {
        // The short title, the way citation styles make it: the part before a colon,
        // and no more than five words of it.
        const QString title = field(QStringLiteral("title")).section(u':', 0, 0).simplified();
        const QStringList words = title.split(u' ', Qt::SkipEmptyParts);
        who = words.size() > 5 ? QStringList(words.mid(0, 5)).join(u' ') + QStringLiteral("…") : title;
        if (who.isEmpty())
            who = key;
    }
    else if (names.size() == 1)
        who = names.first();
    else if (names.size() == 2)
        who = names.at(0) + u' ' + andWord + u' ' + names.at(1);
    else
        who = names.first() + u' ' + etAl;
    QString year = field(QStringLiteral("year"));
    if (year.isEmpty())
        year = field(QStringLiteral("date")).left(4);
    return year.isEmpty() ? who : who + u' ' + year;
}

bool Bibliography::load(const QString &path, QString *error)
{
    return load(QStringList{path}, error);
}

bool Bibliography::load(const QStringList &paths, QString *error)
{
    clear();
    m_path = paths.value(0);
    bool ok = true;
    // Read from the last file to the first, so an entry in an earlier file wins.
    for (auto it = paths.crbegin(); it != paths.crend(); ++it) {
        QFile f(*it);
        if (!f.exists())
            continue; // no bibliography yet is fine
        if (!f.open(QIODevice::ReadOnly)) {
            if (error)
                *error = tr("Cannot read %1").arg(*it);
            ok = false;
            continue;
        }
        add(QString::fromUtf8(f.readAll()));
    }
    return ok;
}

void Bibliography::parse(const QString &text)
{
    clear();
    add(text);
}

void Bibliography::add(const QString &text)
{
    qsizetype i = 0;
    const qsizetype n = text.size();
    while (i < n) {
        const qsizetype at = text.indexOf(u'@', i);
        if (at < 0)
            break;
        qsizetype p = at + 1;
        while (p < n && text.at(p).isLetter())
            ++p;
        const QString type = text.mid(at + 1, p - at - 1).toLower();
        while (p < n && text.at(p).isSpace())
            ++p;
        if (p >= n || (text.at(p) != u'{' && text.at(p) != u'(')) {
            i = at + 1;
            continue;
        }
        const QChar close = text.at(p) == u'{' ? u'}' : u')';
        ++p;
        // Find the end of the entry by brace depth.
        int depth = 1;
        qsizetype end = p;
        bool inQuote = false;
        for (; end < n && depth > 0; ++end) {
            const QChar c = text.at(end);
            if (c == u'\\') {
                ++end;
                continue;
            }
            if (c == u'"' && depth == 1)
                inQuote = !inQuote;
            else if (!inQuote && c == u'{')
                ++depth;
            else if (!inQuote && (c == u'}' || c == close) && (c == u'}' ? true : depth == 1))
                --depth;
        }
        const QString body = text.mid(p, end - p - 1);
        i = end;
        if (type == QLatin1String("comment") || type == QLatin1String("preamble") || type == QLatin1String("string"))
            continue;

        Entry e;
        e.type = type;
        const qsizetype comma = body.indexOf(u',');
        e.key = (comma < 0 ? body : body.left(comma)).trimmed();
        if (e.key.isEmpty())
            continue;
        // Fields: name = {value} | "value" | number
        qsizetype q = comma < 0 ? body.size() : comma + 1;
        while (q < body.size()) {
            while (q < body.size() && (body.at(q).isSpace() || body.at(q) == u','))
                ++q;
            const qsizetype nameStart = q;
            while (q < body.size() && body.at(q) != u'=')
                ++q;
            if (q >= body.size())
                break;
            const QString name = body.mid(nameStart, q - nameStart).trimmed().toLower();
            ++q;
            while (q < body.size() && body.at(q).isSpace())
                ++q;
            QString value;
            if (q < body.size() && body.at(q) == u'{') {
                int d = 0;
                const qsizetype vs = q;
                for (; q < body.size(); ++q) {
                    if (body.at(q) == u'\\') {
                        ++q;
                        continue;
                    }
                    if (body.at(q) == u'{')
                        ++d;
                    else if (body.at(q) == u'}' && --d == 0)
                        break;
                }
                value = body.mid(vs + 1, q - vs - 1);
                ++q;
            } else if (q < body.size() && body.at(q) == u'"') {
                const qsizetype vs = ++q;
                while (q < body.size() && body.at(q) != u'"')
                    q += body.at(q) == u'\\' ? 2 : 1;
                value = body.mid(vs, q - vs);
                ++q;
            } else {
                const qsizetype vs = q;
                while (q < body.size() && body.at(q) != u',')
                    ++q;
                value = body.mid(vs, q - vs).trimmed();
            }
            if (!name.isEmpty())
                e.fields.insert(name, clean(value));
        }
        if (!m_entries.contains(e.key))
            m_order << e.key;
        m_entries.insert(e.key, e);
    }
}

QString Bibliography::findKey(const QString &title, const QString &year) const
{
    auto norm = [](const QString &t) {
        QString out;
        for (const QChar c : t)
            if (c.isLetterOrNumber())
                out += c.toLower();
        return out;
    };
    const QString wanted = norm(title);
    if (wanted.isEmpty())
        return {};
    for (const QString &key : m_order) {
        const Entry &e = m_entries[key];
        QString y = e.field(QStringLiteral("year"));
        if (y.isEmpty())
            y = e.field(QStringLiteral("date")).left(4);
        if (norm(e.field(QStringLiteral("title"))) == wanted && (year.isEmpty() || y.isEmpty() || y == year))
            return key;
    }
    return {};
}

QString Bibliography::format(const Entry &e)
{
    QString out = QStringLiteral("@%1{%2,\n").arg(e.type.isEmpty() ? QStringLiteral("book") : e.type, e.key);
    for (auto it = e.fields.constBegin(); it != e.fields.constEnd(); ++it) {
        if (it.value().isEmpty())
            continue;
        out += QStringLiteral("  %1 = {%2},\n").arg(it.key(), escapeValue(escapeSpecials(it.key(), it.value())));
    }
    out += QStringLiteral("}\n");
    return out;
}

bool Bibliography::append(const QString &path, const Entry &e, QString *error)
{
    QFile f(path);
    const bool existed = f.exists() && f.size() > 0;
    if (!f.open(QIODevice::Append)) {
        if (error)
            *error = tr("Cannot write %1").arg(path);
        return false;
    }
    if (existed)
        f.write("\n");
    f.write(format(e).toUtf8());
    return true;
}

QString Bibliography::suggestKey(const QString &author, const QString &year, const QStringList &taken)
{
    // Surname of the first author, ASCII letters only, lower case.
    QString first = author.split(QRegularExpression(QStringLiteral("\\s+and\\s+|;"))).value(0).trimmed();
    QString surname = first.contains(u',') ? first.section(u',', 0, 0) : first.section(u' ', -1);
    QString base = surname.normalized(QString::NormalizationForm_KD).toLower();
    base.replace(QStringLiteral("ł"), QStringLiteral("l"));
    base.remove(QRegularExpression(QStringLiteral("[^a-z]")));
    if (base.isEmpty())
        base = QStringLiteral("source");
    base += QString(year).remove(QRegularExpression(QStringLiteral("[^0-9]")));
    QString key = base;
    for (char suffix = 'a'; taken.contains(key) && suffix <= 'z'; ++suffix)
        key = base + QLatin1Char(suffix);
    for (int n = 2; taken.contains(key); ++n) // past "z": numbers
        key = base + QStringLiteral("z%1").arg(n);
    return key;
}
