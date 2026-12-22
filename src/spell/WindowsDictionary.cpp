// SPDX-License-Identifier: MPL-2.0
// The spelling checker of Windows (8 and later): the languages added in
// Settings, Time & language, Language.
#include "SpellChecker.h"

#include <windows.h>
#include <objbase.h>
#include <spellcheck.h>

namespace {

template<typename T>
class Com // a COM pointer that releases itself
{
public:
    Com() = default;
    ~Com() { if (p) p->Release(); }
    Com(const Com &) = delete;
    Com &operator=(const Com &) = delete;
    T *operator->() const { return p; }
    T *p = nullptr;
};

const wchar_t *wide(const QString &s) { return reinterpret_cast<const wchar_t *>(s.utf16()); }

class WindowsDictionary : public SpellDictionary
{
public:
    explicit WindowsDictionary(ISpellChecker *checker) { m_checker.p = checker; }

    bool check(const QString &word) override
    {
        Com<IEnumSpellingError> errors;
        if (FAILED(m_checker->Check(wide(word), &errors.p)) || !errors.p)
            return true;
        Com<ISpellingError> error;
        return errors->Next(&error.p) != S_OK;
    }

    QStringList suggest(const QString &word) override
    {
        QStringList out;
        Com<IEnumString> list;
        if (FAILED(m_checker->Suggest(wide(word), &list.p)) || !list.p)
            return out;
        LPOLESTR s = nullptr;
        while (list->Next(1, &s, nullptr) == S_OK) {
            out << QString::fromWCharArray(s);
            CoTaskMemFree(s);
        }
        return out;
    }

private:
    Com<ISpellChecker> m_checker;
};

} // namespace

SpellDictionaries openSystemDictionaries(const QString &language)
{
    SpellDictionaries out;
    // Already done by Qt in the window's thread; once more is harmless.
    CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    Com<ISpellCheckerFactory> factory;
    if (FAILED(CoCreateInstance(__uuidof(SpellCheckerFactory), nullptr, CLSCTX_INPROC_SERVER,
                                __uuidof(ISpellCheckerFactory), reinterpret_cast<void **>(&factory.p))))
        return out;
    for (const QString &name : dictionaryNames(language)) {
        const QString tag = QString(name).replace(u'_', u'-');
        BOOL supported = FALSE;
        ISpellChecker *checker = nullptr;
        if (FAILED(factory->IsSupported(wide(tag), &supported)) || !supported
            || FAILED(factory->CreateSpellChecker(wide(tag), &checker)) || !checker)
            continue;
        out.push_back(std::make_unique<WindowsDictionary>(checker));
        if (!language.startsWith(QLatin1String("en")))
            break;
    }
    return out;
}
