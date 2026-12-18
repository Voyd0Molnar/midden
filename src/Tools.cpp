// SPDX-License-Identifier: MPL-2.0
#include "Tools.h"

#include <QCoreApplication>
#include <QDir>
#include <QFileInfo>
#include <QStandardPaths>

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

} // namespace Tools
