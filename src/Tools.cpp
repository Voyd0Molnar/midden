// SPDX-License-Identifier: MPL-2.0
#include "Tools.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QHash>
#include <QLocale>
#include <QDirIterator>
#include <QFileInfo>
#include <QStandardPaths>
#include <QThread>

namespace Tools {

QString findExecutable(const QString &name)
{
    // A tool shipped with MIDDEN (next to the program, or in tools/ beside it) first.
    const QString app = QCoreApplication::applicationDirPath();
    const QString bundled = QStandardPaths::findExecutable(name, {app, app + QStringLiteral("/tools")});
    if (!bundled.isEmpty())
        return bundled;
    const QString found = QStandardPaths::findExecutable(name);
    if (!found.isEmpty())
        return found;
    const QString home = QDir::homePath();
#ifdef Q_OS_WIN
    // Where the Windows installers of these tools put them when PATH was not changed.
    const QString programs = qEnvironmentVariable("ProgramFiles", QStringLiteral("C:/Program Files"));
    const QString local = qEnvironmentVariable("LOCALAPPDATA");
    const QStringList extra = {
        programs + QStringLiteral("/Pandoc"), local + QStringLiteral("/Pandoc"),
        programs + QStringLiteral("/Tesseract-OCR"), programs + QStringLiteral("/ffmpeg/bin"),
        programs + QStringLiteral("/llama.cpp"), programs + QStringLiteral("/whisper.cpp"),
        programs + QStringLiteral("/LibreOffice/program"),
        local + QStringLiteral("/Programs/MiKTeX/miktex/bin/x64"), programs + QStringLiteral("/MiKTeX/miktex/bin/x64"),
        home + QStringLiteral("/.cargo/bin"), home + QStringLiteral("/scoop/shims")};
#else
    const QStringList extra = {
        QStringLiteral("/opt/homebrew/bin"), QStringLiteral("/usr/local/bin"),
        QStringLiteral("/Library/TeX/texbin"), QStringLiteral("/Applications/LibreOffice.app/Contents/MacOS"),
        home + QStringLiteral("/.cargo/bin"),
        home + QStringLiteral("/.local/bin"), QStringLiteral("/usr/bin")};
#endif
    return QStandardPaths::findExecutable(name, extra);
}

QString pandoc() { return findExecutable(QStringLiteral("pandoc")); }
QString tectonic() { return findExecutable(QStringLiteral("tectonic")); }
QString pdflatex() { return findExecutable(QStringLiteral("pdflatex")); }

QString soffice()
{
    const QString office = findExecutable(QStringLiteral("soffice"));
    return office.isEmpty() ? findExecutable(QStringLiteral("libreoffice")) : office;
}

QString microtexResources()
{
    const QString app = QCoreApplication::applicationDirPath();
    const QStringList candidates = {
        app + QStringLiteral("/microtex-res"),
        app + QStringLiteral("/../microtex-res"),
        app + QStringLiteral("/../share/midden/microtex-res"),
        app + QStringLiteral("/../Resources/microtex-res"), // macOS bundle
    };
    for (const QString &c : candidates)
        if (QFileInfo::exists(c + QStringLiteral("/fonts")))
            return QDir(c).absolutePath();
    return {};
}

QString licencesFolder()
{
    const QString app = QCoreApplication::applicationDirPath();
    for (const QString &dir : {app + QStringLiteral("/.."),              // Windows: bin/..
                               app + QStringLiteral("/../Resources")}) { // macOS bundle
        if (QFileInfo::exists(dir + QStringLiteral("/THIRD-PARTY-NOTICES.txt")))
            return QDir::cleanPath(dir);
    }
    return {};
}

QStringList exampleNames()
{
    return {QStringLiteral("Mill-example"),   QStringLiteral("Kant-przyklad"), QStringLiteral("Solovyov-primer"),
            QStringLiteral("Kierkegaard-eksempel"), QStringLiteral("Mengzi-shili"), QStringLiteral("Nishida-rei")};
}

QString exampleFor(const QString &language)
{
    // One example per interface language, its analysis written in that language.
    static const QHash<QString, QString> byLanguage = {
        {QStringLiteral("pl"), QStringLiteral("Kant-przyklad")},     {QStringLiteral("ru"), QStringLiteral("Solovyov-primer")},
        {QStringLiteral("da"), QStringLiteral("Kierkegaard-eksempel")}, {QStringLiteral("zh"), QStringLiteral("Mengzi-shili")},
        {QStringLiteral("ja"), QStringLiteral("Nishida-rei")},
    };
    return byLanguage.value(language.section(u'_', 0, 0).section(u'-', 0, 0), QStringLiteral("Mill-example"));
}

QString exampleProject(const QString &language)
{
    const QString app = QCoreApplication::applicationDirPath();
    const QStringList roots = {
        app + QStringLiteral("/examples"),
        app + QStringLiteral("/../examples"),              // Windows: bin/../examples
        app + QStringLiteral("/../share/midden/examples"), // Linux
        app + QStringLiteral("/../Resources/examples"),    // macOS bundle
    };
    QStringList names = {exampleFor(language.isEmpty() ? QLocale().name() : language)};
    names << exampleNames(); // any other when that one is missing
    for (const QString &name : names)
        for (const QString &root : roots)
            if (QFileInfo::exists(root + u'/' + name + QStringLiteral("/project.sql")))
                return QDir(root + u'/' + name).absolutePath();
    return {};
}

QString copyExample(const QString &example, const QString &intoDir, QString *error)
{
    const QString to = QDir(intoDir).filePath(QFileInfo(example).fileName());
    if (QFileInfo::exists(to + QStringLiteral("/project.sql")))
        return to;
    if (QFileInfo::exists(to)) {
        if (error)
            *error = QCoreApplication::translate("Tools", "%1 is there already and is not the example project.")
                         .arg(QDir::toNativeSeparators(to));
        return {};
    }
    // On Windows another program (a virus scanner) can hold a file for a moment.
    const auto copyFile = [](const QString &file, const QString &target) {
        for (int i = 0; i < 5; ++i) {
            if (i > 0)
                QThread::msleep(100);
            if (QDir().mkpath(QFileInfo(target).absolutePath()) && QFile::copy(file, target))
                return true;
            QFile::remove(target);
        }
        return false;
    };
    QDirIterator it(example, QDir::Files | QDir::Hidden | QDir::NoDotAndDotDot, QDirIterator::Subdirectories);
    while (it.hasNext()) {
        const QString file = it.next();
        const QString target = to + u'/' + QDir(example).relativeFilePath(file);
        if (!copyFile(file, target)) {
            // Half an example would stand in the way of the next try, or open as a whole one.
            // The folder was not there before, so all in it is ours.
            QDir(to).removeRecursively();
            if (error)
                *error = QCoreApplication::translate("Tools", "Could not copy %1.").arg(QDir::toNativeSeparators(target));
            return {};
        }
        // Read-only in the package's folder; the copy is the user's to change.
        QFile::setPermissions(target, QFile::permissions(target) | QFileDevice::WriteOwner | QFileDevice::WriteUser);
    }
    return to;
}

} // namespace Tools
