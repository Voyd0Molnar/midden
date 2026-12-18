// SPDX-License-Identifier: MPL-2.0
#include "Words.h"

#include <QHash>
#include <QSet>

#include <libstemmer.h>
#include <memory>

namespace Words {
namespace {

bool isCjk(char32_t c)
{
    return (c >= 0x3040 && c <= 0x30ff)     // hiragana, katakana
        || (c >= 0x3400 && c <= 0x4dbf)     // CJK extension A
        || (c >= 0x4e00 && c <= 0x9fff)     // CJK unified ideographs
        || (c >= 0xf900 && c <= 0xfaff)     // compatibility ideographs
        || (c >= 0xff66 && c <= 0xff9f)     // half-width katakana
        || (c >= 0x20000 && c <= 0x2ffff);  // further ideographs
}

bool isWordChar(char32_t c)
{
    if (c == U'_')
        return false;
    const QChar::Category cat = QChar::category(c);
    return QChar::isLetterOrNumber(c) || cat == QChar::Mark_NonSpacing || cat == QChar::Mark_SpacingCombining;
}

// One stemmer per language and thread: Snowball's stemmers are not thread-safe.
struct Stemmer {
    sb_stemmer *s = nullptr;
    ~Stemmer()
    {
        if (s)
            sb_stemmer_delete(s);
    }
};

sb_stemmer *stemmerFor(const QString &language)
{
    thread_local QHash<QString, std::shared_ptr<Stemmer>> cache;
    auto it = cache.find(language);
    if (it == cache.end()) {
        auto st = std::make_shared<Stemmer>();
        const QString name = snowballName(language);
        if (!name.isEmpty())
            st->s = sb_stemmer_new(name.toLatin1().constData(), "UTF_8");
        it = cache.insert(language, st);
    }
    return it.value()->s;
}

QString stem(const QString &lower, sb_stemmer *s)
{
    if (!s || lower.size() < 3)
        return lower;
    const QByteArray utf8 = lower.toUtf8();
    const sb_symbol *out = sb_stemmer_stem(s, reinterpret_cast<const sb_symbol *>(utf8.constData()), int(utf8.size()));
    if (!out)
        return lower;
    return QString::fromUtf8(reinterpret_cast<const char *>(out), sb_stemmer_length(s));
}

} // namespace

QString snowballName(const QString &language)
{
    static const QHash<QString, QString> names = {
        {"pl", "polish"},   {"en", "english"},    {"ru", "russian"},   {"da", "danish"},  {"de", "german"},
        {"fr", "french"},   {"it", "italian"},    {"es", "spanish"},   {"pt", "portuguese"}, {"nl", "dutch"},
        {"sv", "swedish"},  {"no", "norwegian"},  {"nb", "norwegian"}, {"fi", "finnish"}, {"cs", "czech"},
        {"uk", "ukrainian"}, {"lt", "lithuanian"}, {"hu", "hungarian"}, {"ro", "romanian"}, {"el", "greek"},
        {"tr", "turkish"},  {"sr", "serbian"},    {"ca", "catalan"},   {"et", "estonian"}, {"ga", "irish"},
        {"eu", "basque"},   {"yi", "yiddish"},    {"hy", "armenian"},  {"ar", "arabic"},  {"fa", "persian"},
        {"hi", "hindi"},    {"id", "indonesian"}, {"ne", "nepali"},    {"ta", "tamil"},   {"eo", "esperanto"}};
    return names.value(language.left(2).toLower());
}

QString fold(const QString &word)
{
    QString out;
    out.reserve(word.size());
    for (const QChar c : word.toLower().normalized(QString::NormalizationForm_D)) {
        const QChar::Category cat = c.category();
        if (cat == QChar::Mark_NonSpacing || cat == QChar::Mark_SpacingCombining || cat == QChar::Mark_Enclosing)
            continue;
        switch (c.unicode()) {
        case u'ł': out += u'l'; break;
        case u'ß': out += QStringLiteral("ss"); break;
        case u'æ': out += QStringLiteral("ae"); break;
        case u'ø': out += u'o'; break;
        case u'đ': out += u'd'; break;
        case u'ё': out += u'е'; break;
        default: out += c;
        }
    }
    return out;
}

QString withoutStopWords(const QString &text, const QString &language)
{
    static const QHash<QString, QSet<QString>> stop = [] {
        QHash<QString, QSet<QString>> h;
        auto add = [&](const char *lang, const char *words) {
            for (const QString &w : QString::fromUtf8(words).split(u' ', Qt::SkipEmptyParts))
                h[QLatin1String(lang)].insert(fold(w));
        };
        add("pl", "a aby ale albo bo by być był była było były by czy czego czym co dla do gdy gdzie i ich im ja jak "
                  "jaka jaki jakie jakim je jego jej jest już kiedy kto kogo która które który ku lub ma mi mnie na nad "
                  "nie niż o od oraz po pod podczas przez przy się są ta tak także te tego tej ten to tu tym u w we "
                  "wśród z za ze że dlaczego czemu ile jaką które której którego");
        add("en", "a an and are as at be been but by did do does for from had has have how i in is it its of on or "
                  "that the their them they this to was were what when where which who whom why with would");
        add("ru", "а без в во где да для до его её если же за и из или как какой когда кто ли на над не но о об "
                  "от по под при про с со так то у что чем это");
        add("da", "af at da de den der det du efter en er et for fra har hun hvad hvem hvor hvordan hvorfor i jeg "
                  "med men og om på som til var ved");
        return h;
    }();
    const QSet<QString> words = stop.value(language.left(2).toLower());
    if (words.isEmpty())
        return text;
    QString out;
    qsizetype pos = 0;
    for (const Token &t : tokens(text, QString())) {
        out += text.mid(pos, t.start - pos);
        const QString w = text.mid(t.start, t.end - t.start);
        if (!words.contains(fold(w)))
            out += w;
        pos = t.end;
    }
    out += text.mid(pos);
    return out;
}

QList<Token> tokens(const QString &text, const QString &language)
{
    QList<Token> out;
    sb_stemmer *s = stemmerFor(language);
    qsizetype i = 0;
    const qsizetype n = text.size();
    auto codeAt = [&](qsizetype at, int *len) -> char32_t {
        const QChar c = text.at(at);
        if (c.isHighSurrogate() && at + 1 < n && text.at(at + 1).isLowSurrogate()) {
            *len = 2;
            return QChar::surrogateToUcs4(c, text.at(at + 1));
        }
        *len = 1;
        return c.unicode();
    };
    while (i < n) {
        int len = 1;
        const char32_t c = codeAt(i, &len);
        if (isCjk(c)) {
            // A run of CJK characters: each pair, or the single character.
            QList<QPair<qsizetype, int>> chars;
            while (i < n) {
                int l = 1;
                const char32_t d = codeAt(i, &l);
                if (!isCjk(d))
                    break;
                chars.append({i, l});
                i += l;
            }
            if (chars.size() == 1) {
                out.append({chars[0].first, chars[0].first + chars[0].second,
                            text.mid(chars[0].first, chars[0].second), true});
            } else {
                for (qsizetype k = 0; k + 1 < chars.size(); ++k) {
                    const qsizetype a = chars[k].first, b = chars[k + 1].first + chars[k + 1].second;
                    out.append({a, b, text.mid(a, b - a), true});
                }
            }
            continue;
        }
        if (!isWordChar(c)) {
            i += len;
            continue;
        }
        const qsizetype start = i;
        while (i < n) {
            int l = 1;
            const char32_t d = codeAt(i, &l);
            if (!isWordChar(d) || isCjk(d))
                break;
            i += l;
        }
        out.append({start, i, fold(stem(text.mid(start, i - start).toLower(), s)), false});
    }
    return out;
}

QString stemLine(const QString &text, const QString &language)
{
    QStringList parts;
    for (const Token &t : tokens(text, language))
        parts << t.stem;
    return parts.join(u' ');
}

Query parseQuery(const QString &text, const QString &language)
{
    Query q;
    const bool inflected = snowballName(language) == QLatin1String("polish") || snowballName(language) == QLatin1String("russian")
                           || snowballName(language) == QLatin1String("ukrainian") || snowballName(language) == QLatin1String("czech");
    // Split off quoted phrases first.
    QStringList pieces;
    QList<bool> quoted;
    qsizetype pos = 0;
    while (pos < text.size()) {
        const qsizetype open = text.indexOf(u'"', pos);
        if (open < 0) {
            pieces << text.mid(pos);
            quoted << false;
            break;
        }
        pieces << text.mid(pos, open - pos);
        quoted << false;
        const qsizetype close = text.indexOf(u'"', open + 1);
        pieces << text.mid(open + 1, close < 0 ? -1 : close - open - 1);
        quoted << true;
        pos = close < 0 ? text.size() : close + 1;
    }
    for (int p = 0; p < pieces.size(); ++p) {
        const QList<Token> toks = tokens(pieces.at(p), language);
        if (toks.isEmpty())
            continue;
        if (quoted.at(p)) {
            Query::Term t;
            t.phrase = true;
            t.prefix = false;
            for (const Token &k : toks)
                t.stems << k.stem;
            q.terms << t;
            continue;
        }
        // A CJK run becomes one phrase of its pairs; other words are terms of their own.
        Query::Term cjk;
        cjk.phrase = true;
        cjk.prefix = false;
        for (const Token &k : toks) {
            if (k.cjk) {
                cjk.stems << k.stem;
                continue;
            }
            if (!cjk.stems.isEmpty()) {
                q.terms << cjk;
                cjk.stems.clear();
            }
            Query::Term t;
            QString s = k.stem;
            // Polish endings sometimes reach into the stem ("fabryce" / "fabryki"): match a little less.
            // Without a stemmer for the language, the beginning of the word stands in for its stem.
            if (inflected && !canStem(language)) {
                // "siła" -> "sil", "pracą" -> "prac", "fabryce" -> "fabr"
                const qsizetype n = s.size();
                s.chop(n <= 3 ? 0 : n <= 5 ? 1 : n == 6 ? 2 : 3);
            } else if (inflected && s.size() >= 6) {
                s.chop(1);
            }
            t.stems << s;
            q.terms << t;
        }
        if (!cjk.stems.isEmpty())
            q.terms << cjk;
    }
    return q;
}

QString Query::match(bool any) const
{
    QStringList parts;
    for (const Term &t : terms) {
        QStringList quotedStems;
        for (const QString &s : t.stems)
            quotedStems << QString(s).replace(u'"', QStringLiteral("\"\""));
        if (t.stems.size() == 1 && !t.phrase)
            parts << QStringLiteral("\"%1\"%2").arg(quotedStems.first(), t.prefix ? QStringLiteral("*") : QString());
        else
            parts << QStringLiteral("\"%1\"").arg(quotedStems.join(u' '));
    }
    return parts.join(any ? QStringLiteral(" OR ") : QStringLiteral(" AND "));
}

bool Query::matches(const QString &stem) const
{
    for (const Term &t : terms)
        for (const QString &s : t.stems)
            if (t.prefix ? stem.startsWith(s) : stem == s)
                return true;
    return false;
}

bool canStem(const QString &language)
{
    return stemmerFor(language) != nullptr;
}

} // namespace Words
