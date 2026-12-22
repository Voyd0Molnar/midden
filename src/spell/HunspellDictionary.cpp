// SPDX-License-Identifier: MPL-2.0
#include "SpellChecker.h"

#include <QFile>
#include <QFileInfo>
#include <QStandardPaths>
#include <QStringDecoder>
#include <QStringEncoder>

#include <hunspell.hxx>

namespace {

class HunspellDictionary : public SpellDictionary
{
public:
    HunspellDictionary(const QString &aff, const QString &dic)
        : m_hunspell(QFile::encodeName(aff).constData(), QFile::encodeName(dic).constData())
    {
        // Hunspell's own spelling of the names: "ISO8859-2", "microsoft-cp1251".
        QByteArray name = QByteArray::fromStdString(m_hunspell.get_dict_encoding());
        if (name.startsWith("ISO8859"))
            name.replace("ISO8859", "ISO-8859");
        if (name.startsWith("microsoft-cp"))
            name.replace("microsoft-cp", "windows-");
        m_encoder = QStringEncoder(name.constData());
        m_decoder = QStringDecoder(name.constData());
    }
    bool isValid() const { return m_encoder.isValid() && m_decoder.isValid(); }

    bool check(const QString &word) override
    {
        bool ok = false;
        const std::string w = encoded(word, &ok);
        return ok && m_hunspell.spell(w);
    }

    QStringList suggest(const QString &word) override
    {
        QStringList out;
        bool ok = false;
        const std::string w = encoded(word, &ok);
        if (!ok)
            return out;
        for (const std::string &s : m_hunspell.suggest(w)) {
            m_decoder.resetState();
            out << QString(m_decoder(QByteArrayView(s.data(), qsizetype(s.size()))));
        }
        return out;
    }

private:
    std::string encoded(const QString &word, bool *ok)
    {
        m_encoder.resetState();
        const QByteArray bytes = m_encoder(word);
        *ok = !m_encoder.hasError(); // a letter the dictionary's encoding does not have
        return bytes.toStdString();
    }

    Hunspell m_hunspell;
    QStringEncoder m_encoder;
    QStringDecoder m_decoder;
};

} // namespace

SpellDictionaries openSystemDictionaries(const QString &language)
{
    // MIDDEN_DICTIONARIES names one more folder, looked in first.
    QStringList folders;
    if (qEnvironmentVariableIsSet("MIDDEN_DICTIONARIES"))
        folders << qEnvironmentVariable("MIDDEN_DICTIONARIES");
    for (const QString &base : QStandardPaths::standardLocations(QStandardPaths::GenericDataLocation))
        for (const char *sub : {"/hunspell", "/myspell", "/myspell/dicts"})
            folders << base + QLatin1String(sub);

    SpellDictionaries out;
    for (const QString &name : dictionaryNames(language)) {
        for (const QString &folder : folders) {
            const QString base = folder + u'/' + name;
            if (!QFileInfo::exists(base + QStringLiteral(".aff")) || !QFileInfo::exists(base + QStringLiteral(".dic")))
                continue;
            auto d = std::make_unique<HunspellDictionary>(base + QStringLiteral(".aff"), base + QStringLiteral(".dic"));
            if (d->isValid()) {
                out.push_back(std::move(d));
                break;
            }
        }
        if (!out.empty() && !language.startsWith(QLatin1String("en")))
            break;
    }
    return out;
}
