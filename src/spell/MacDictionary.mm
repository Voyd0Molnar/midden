// SPDX-License-Identifier: MPL-2.0
// The spelling checker of macOS.
#include "SpellChecker.h"

#import <AppKit/AppKit.h>

#include <utility>

namespace {

class MacDictionary : public SpellDictionary
{
public:
    explicit MacDictionary(const QString &language) : m_language(language) {}

    bool check(const QString &word) override
    {
        @autoreleasepool {
            const NSRange r = [[NSSpellChecker sharedSpellChecker] checkSpellingOfString:word.toNSString()
                                                                             startingAt:0
                                                                               language:m_language.toNSString()
                                                                                   wrap:NO
                                                                 inSpellDocumentWithTag:0
                                                                              wordCount:nullptr];
            return r.length == 0;
        }
    }

    QStringList suggest(const QString &word) override
    {
        QStringList out;
        @autoreleasepool {
            NSArray<NSString *> *list =
                [[NSSpellChecker sharedSpellChecker] guessesForWordRange:NSMakeRange(0, NSUInteger(word.size()))
                                                                inString:word.toNSString()
                                                                language:m_language.toNSString()
                                                  inSpellDocumentWithTag:0];
            for (NSString *s in list)
                out << QString::fromNSString(s);
        }
        return out;
    }

private:
    QString m_language;
};

} // namespace

SpellDictionaries openSystemDictionaries(const QString &language)
{
    SpellDictionaries out;
    @autoreleasepool {
        NSArray<NSString *> *available = [[NSSpellChecker sharedSpellChecker] availableLanguages];
        QStringList names;
        for (NSString *s in available)
            names << QString::fromNSString(s);
        // "en_GB" where the variant has its own dictionary, else the bare "pl".
        QStringList wanted = dictionaryNames(language);
        wanted << language.left(2); // not inside the for: the list would be gone before the loop
        for (const QString &name : std::as_const(wanted)) {
            if (!names.contains(name))
                continue;
            // A language can be listed before its dictionary is there; then every word passes.
            auto dictionary = std::make_unique<MacDictionary>(name);
            if (dictionary->check(language.startsWith(QLatin1String("ru")) ? QStringLiteral("щзхъфыжц") : QStringLiteral("qzxwvkjq")))
                continue;
            out.push_back(std::move(dictionary));
            if (!language.startsWith(QLatin1String("en")))
                break;
        }
    }
    return out;
}
