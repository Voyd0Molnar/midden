// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <QHash>
#include <QList>
#include <QObject>
#include <QSet>
#include <QStringList>

#include <memory>
#include <vector>

// One dictionary of the system: Hunspell's files on Linux and the BSDs, the system's own
// spelling checker on Windows and macOS. Nothing is sent anywhere.
class SpellDictionary
{
public:
    virtual ~SpellDictionary() = default;
    virtual bool check(const QString &word) = 0;
    virtual QStringList suggest(const QString &word) = 0;
};
using SpellDictionaries = std::vector<std::unique_ptr<SpellDictionary>>;

// Which words of a line are the writer's own prose. Left out: code, math, citations,
// links, addresses, block quotations and quotations with a citation right after them
// (the words of a source, whatever its language or century).
namespace Prose {

struct State { // carried from one line to the next
    bool first = true;
    bool yaml = false;
    bool math = false;
    QString fence; // the marks that opened a code block
};
struct Word {
    int start = 0;
    int length = 0;
};
enum class Kind { Plain, Markdown, Transcript };

// Moves the state past a line without looking for words.
void skipLine(const QString &line, State *state, Kind kind);
QList<Word> words(const QString &line, State *state, Kind kind);

} // namespace Prose

// Spelling in the language of the project's texts, with the project's own words in
// dictionary.txt (one per line, in the project folder, so it is versioned with it).
class SpellChecker : public QObject
{
    Q_OBJECT
public:
    explicit SpellChecker(QObject *parent = nullptr);
    ~SpellChecker() override;

    // Languages written without spaces between words have no spelling to check this way.
    static bool isLanguageSupported(const QString &language);
    // The dictionaries are read when the first word is checked.
    void setLanguage(const QString &language);
    QString language() const { return m_language; }
    // False when the computer has no dictionary for the language.
    bool isAvailable();
    // Dictionaries given by hand instead of the system's (tests).
    void setDictionaries(SpellDictionaries dictionaries);

    void setWordsFile(const QString &path); // empty for none
    bool isOwnWord(const QString &word) const;
    bool addWord(const QString &word, QString *error = nullptr);
    bool removeWord(const QString &word, QString *error = nullptr);

    bool isCorrect(const QString &word);
    QStringList suggestions(const QString &word, int most = 6);
    // The misspelled words of a line; of a word with hyphens only the wrong part.
    QList<Prose::Word> mistakes(const QString &line, Prose::State *state, Prose::Kind kind);

signals:
    void changed(); // the language or the project's own words

private:
    void load();
    bool writeWords(QString *error);

    QString m_language;
    bool m_loaded = false;
    SpellDictionaries m_dictionaries;
    QHash<QString, bool> m_known; // words checked already
    QString m_wordsFile;
    QStringList m_ownWords; // as written in the file
    QSet<QString> m_own;
};

// Implemented once per system. For English both the British and the American dictionary
// when they are there: a word is right when either has it.
SpellDictionaries openSystemDictionaries(const QString &language);
// "pl" -> pl_PL; the user's own variant first when the system's locale is in that language.
QStringList dictionaryNames(const QString &language);
