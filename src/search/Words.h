// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <QList>
#include <QString>
#include <QStringList>

// Words for searching: split, lower-cased, reduced to their stem with the
// Snowball stemmer of the text's language (so "pracy", "pracą" and "praca"
// meet), with diacritics folded so a query typed without them still matches.
// Chinese and Japanese have no spaces: their characters are indexed in pairs.
namespace Words {

struct Token {
    qsizetype start = 0;
    qsizetype end = 0;
    QString stem; // folded; for CJK a pair of characters
    bool cjk = false;
};

// "pl" -> "polish"; empty when Snowball has no stemmer for the language.
QString snowballName(const QString &language);
// False when the system's Snowball has no stemmer for the language (Polish came in
// Snowball 3.1): queries in inflected languages then match the beginnings of words.
bool canStem(const QString &language);
QList<Token> tokens(const QString &text, const QString &language);
// The stems joined by spaces, for the full-text index.
QString stemLine(const QString &text, const QString &language);
// Lower case, no diacritics ("Łódź" -> "lodz").
QString fold(const QString &word);
// A question without the words that say little ("czy", "jak", "the", "что"), for finding candidates.
QString withoutStopWords(const QString &text, const QString &language);

// A parsed query: terms that must all occur; a quoted phrase must occur as written.
struct Query {
    struct Term {
        QStringList stems; // one stem, or several for a phrase / a CJK word
        bool phrase = false;
        bool prefix = true;
    };
    QList<Term> terms;
    bool isEmpty() const { return terms.isEmpty(); }
    // FTS5 MATCH syntax; `any` joins the terms with OR instead of AND.
    QString match(bool any = false) const;
    // Whether a token of a text matches one of the terms (for highlighting).
    bool matches(const QString &stem) const;
};
Query parseQuery(const QString &text, const QString &language);

} // namespace Words
