// SPDX-License-Identifier: MPL-2.0
#include "SpellChecker.h"

#include "sources/Citations.h"

#include <QFile>
#include <QLocale>
#include <QRegularExpression>
#include <QSaveFile>

#include <algorithm>

namespace Prose {
namespace {

void blank(QString &text, qsizetype start, qsizetype end)
{
    for (qsizetype i = qMax<qsizetype>(0, start); i < qMin(end, text.size()); ++i)
        text[i] = u' ';
}

QString fenceOf(const QString &line)
{
    const QString t = line.trimmed();
    for (const QChar c : {QChar(u'`'), QChar(u'~')}) {
        qsizetype n = 0;
        while (n < t.size() && t.at(n) == c)
            ++n;
        if (n >= 3)
            return QString(n, c);
    }
    return {};
}

// True when the whole line is not prose; the state then already stands after it.
bool blockLine(const QString &line, State *state)
{
    const bool first = state->first;
    state->first = false;
    if (state->yaml) {
        const QString t = line.trimmed();
        if (t == QLatin1String("---") || t == QLatin1String("..."))
            state->yaml = false;
        return true;
    }
    if (first && line.trimmed() == QLatin1String("---")) {
        state->yaml = true;
        return true;
    }
    const QString fence = fenceOf(line);
    if (!state->fence.isEmpty()) {
        if (!fence.isEmpty() && fence.at(0) == state->fence.at(0) && fence.size() >= state->fence.size()
            && line.trimmed().size() == fence.size())
            state->fence.clear();
        return true;
    }
    if (!fence.isEmpty() && !state->math) {
        state->fence = fence;
        return true;
    }
    return false;
}

} // namespace

void skipLine(const QString &line, State *state, Kind kind)
{
    if (kind != Kind::Markdown || blockLine(line, state))
        return;
    if (line.count(QLatin1String("$$")) % 2)
        state->math = !state->math;
}

QList<Word> words(const QString &line, State *state, Kind kind)
{
    QString text = line;
    if (kind == Kind::Transcript) {
        static const QRegularExpression stamp(QStringLiteral("^\\s*\\[[^\\]]*\\]"));
        blank(text, 0, stamp.match(text).capturedEnd());
    } else if (kind == Kind::Markdown) {
        if (blockLine(line, state))
            return {};
        // Display math, which may go on over several lines.
        qsizetype from = 0;
        while (from <= text.size()) {
            const qsizetype mark = line.indexOf(QLatin1String("$$"), from);
            if (state->math)
                blank(text, from, mark < 0 ? text.size() : mark + 2);
            if (mark < 0)
                break;
            state->math = !state->math;
            blank(text, mark, mark + 2);
            from = mark + 2;
        }
        if (line.trimmed().startsWith(u'>'))
            return {};
        if (line.contains(u'@'))
            for (const Citations::Citation &c : Citations::parse(line)) {
                qsizetype start = c.start;
                Citations::quoteBefore(line, c.start, &start);
                blank(text, start, c.end);
            }
        static const QRegularExpression markup(QStringLiteral(
            "(`+)[^`]+\\1"                    // code
            "|\\$[^$]+\\$"                    // math
            "|\\[\\[[^\\]]*\\]\\]"            // links to notes and conclusions
            "|\\[\\^[^\\]]+\\]"               // footnote marks
            "|\\]\\([^)]*\\)|^\\s*\\[[^\\]]+\\]:.*$" // link targets
            "|<[^>]+>|\\{[#.][^}]*\\}"        // HTML, attributes
            "|\\\\[A-Za-z]+"));               // TeX commands
        auto it = markup.globalMatch(QString(text));
        while (it.hasNext()) {
            const auto m = it.next();
            blank(text, m.capturedStart(), m.capturedEnd());
        }
    }
    static const QRegularExpression address(QStringLiteral("(?:https?://|www\\.)\\S+|\\S*@\\S+"));
    auto a = address.globalMatch(QString(text));
    while (a.hasNext()) {
        const auto m = a.next();
        blank(text, m.capturedStart(), m.capturedEnd());
    }

    QList<Word> out;
    static const QRegularExpression word(
        QStringLiteral("[\\p{L}\\p{M}\\p{N}_\\x{00AD}]+(?:['’\\-\\x{2010}\\x{2011}][\\p{L}\\p{M}\\p{N}_\\x{00AD}]+)*"));
    auto it = word.globalMatch(text);
    while (it.hasNext()) {
        const auto m = it.next();
        out << Word{int(m.capturedStart()), int(m.capturedLength())};
    }
    return out;
}

} // namespace Prose

namespace {

QString plainForm(const QString &word)
{
    QString w = word;
    w.remove(QChar(0x00AD)).replace(QChar(0x2019), u'\'').replace(QChar(0x2010), u'-').replace(QChar(0x2011), u'-');
    return w.normalized(QString::NormalizationForm_C);
}

// Numbers and signatures, initials, abbreviations in capitals, and words in another
// script than the language's own are not looked up.
bool isLookedUp(const QString &word, const QString &language)
{
    const QChar::Script script = language.startsWith(QLatin1String("ru")) ? QChar::Script_Cyrillic : QChar::Script_Latin;
    int letters = 0, small = 0;
    for (const QChar c : word) {
        if (c.isNumber() || c == u'_')
            return false;
        if (!c.isLetter())
            continue;
        if (c.isSurrogate() || c.script() != script)
            return false;
        ++letters;
        small += c.isLower();
    }
    return letters > 1 && small > 0;
}

} // namespace

QStringList dictionaryNames(const QString &language)
{
    static const QHash<QString, QStringList> variants = {
        {QStringLiteral("en"), {QStringLiteral("en_GB"), QStringLiteral("en_US")}},
        {QStringLiteral("pl"), {QStringLiteral("pl_PL")}},
        {QStringLiteral("ru"), {QStringLiteral("ru_RU")}},
        {QStringLiteral("da"), {QStringLiteral("da_DK")}},
        {QStringLiteral("de"), {QStringLiteral("de_DE"), QStringLiteral("de_AT"), QStringLiteral("de_CH")}},
        {QStringLiteral("fr"), {QStringLiteral("fr_FR"), QStringLiteral("fr")}},
    };
    QStringList names = variants.value(language.left(2));
    const QString own = QLocale::system().name();
    if (!names.isEmpty() && own.left(2) == language.left(2)) {
        names.removeAll(own);
        names.prepend(own);
    }
    return names;
}

SpellChecker::SpellChecker(QObject *parent)
    : QObject(parent)
{
}

SpellChecker::~SpellChecker() = default;

bool SpellChecker::isLanguageSupported(const QString &language)
{
    return !dictionaryNames(language).isEmpty();
}

void SpellChecker::setLanguage(const QString &language)
{
    if (language == m_language)
        return;
    m_language = language;
    m_dictionaries.clear();
    m_loaded = false;
    m_known.clear();
    emit changed();
}

void SpellChecker::setDictionaries(SpellDictionaries dictionaries)
{
    m_dictionaries = std::move(dictionaries);
    m_loaded = true;
    m_known.clear();
    emit changed();
}

void SpellChecker::load()
{
    if (m_loaded)
        return;
    m_loaded = true;
    if (isLanguageSupported(m_language))
        m_dictionaries = openSystemDictionaries(m_language);
}

bool SpellChecker::isAvailable()
{
    load();
    return !m_dictionaries.empty();
}

void SpellChecker::setWordsFile(const QString &path)
{
    m_wordsFile = path;
    m_ownWords.clear();
    m_own.clear();
    QFile f(path);
    if (!path.isEmpty() && f.open(QIODevice::ReadOnly))
        for (const QString &line : QString::fromUtf8(f.readAll()).split(u'\n')) {
            const QString w = line.trimmed();
            if (w.isEmpty())
                continue;
            m_ownWords << w;
            m_own.insert(plainForm(w));
        }
    emit changed();
}

bool SpellChecker::isOwnWord(const QString &word) const
{
    const QString w = plainForm(word);
    if (m_own.contains(w))
        return true;
    // A word added in small letters is right at the start of a sentence too.
    QString lower = w;
    if (!lower.isEmpty())
        lower[0] = lower.at(0).toLower();
    return m_own.contains(lower);
}

bool SpellChecker::writeWords(QString *error)
{
    QSaveFile f(m_wordsFile);
    const QByteArray bytes = m_ownWords.isEmpty() ? QByteArray() : (m_ownWords.join(u'\n') + u'\n').toUtf8();
    if (f.open(QIODevice::WriteOnly) && f.write(bytes) == bytes.size() && f.commit())
        return true;
    if (error)
        *error = tr("Cannot write %1").arg(m_wordsFile);
    return false;
}

bool SpellChecker::addWord(const QString &word, QString *error)
{
    const QString w = plainForm(word.trimmed());
    if (w.isEmpty() || m_wordsFile.isEmpty())
        return false;
    if (isOwnWord(w))
        return true;
    const QStringList before = m_ownWords;
    m_ownWords << w;
    // Sorted, so two people's additions merge well in git.
    std::sort(m_ownWords.begin(), m_ownWords.end(),
              [](const QString &a, const QString &b) { return a.compare(b, Qt::CaseInsensitive) < 0; });
    if (!writeWords(error)) {
        m_ownWords = before;
        return false;
    }
    m_own.insert(w);
    emit changed();
    return true;
}

bool SpellChecker::removeWord(const QString &word, QString *error)
{
    QString w = plainForm(word.trimmed());
    if (!m_own.contains(w) && !w.isEmpty())
        w[0] = w.at(0).toLower();
    if (!m_own.contains(w) || m_wordsFile.isEmpty())
        return false;
    const QStringList before = m_ownWords;
    m_ownWords.removeIf([&](const QString &x) { return plainForm(x) == w; });
    if (!writeWords(error)) {
        m_ownWords = before;
        return false;
    }
    m_own.remove(w);
    emit changed();
    return true;
}

bool SpellChecker::isCorrect(const QString &word)
{
    const QString w = plainForm(word);
    if (!isAvailable() || !isLookedUp(w, m_language) || isOwnWord(w))
        return true;
    const auto known = m_known.constFind(w);
    if (known != m_known.cend())
        return *known;
    bool ok = false;
    for (const auto &d : m_dictionaries)
        ok = ok || d->check(w);
    m_known.insert(w, ok);
    return ok;
}

QStringList SpellChecker::suggestions(const QString &word, int most)
{
    QStringList out;
    if (!isAvailable())
        return out;
    for (const auto &d : m_dictionaries)
        for (const QString &s : d->suggest(plainForm(word)))
            if (!out.contains(s))
                out << s;
    return out.mid(0, most);
}

QList<Prose::Word> SpellChecker::mistakes(const QString &line, Prose::State *state, Prose::Kind kind)
{
    QList<Prose::Word> out;
    for (const Prose::Word &w : Prose::words(line, state, kind)) {
        const QString text = line.mid(w.start, w.length);
        if (isCorrect(text))
            continue;
        static const QRegularExpression hyphen(QStringLiteral("[\\-\\x{2010}\\x{2011}]"));
        if (!text.contains(hyphen)) {
            out << w;
            continue;
        }
        int at = 0;
        for (const QString &part : text.split(hyphen)) {
            if (!isCorrect(part))
                out << Prose::Word{w.start + at, int(part.size())};
            at += int(part.size()) + 1;
        }
    }
    return out;
}
