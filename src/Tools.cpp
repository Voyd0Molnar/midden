// SPDX-License-Identifier: MPL-2.0
#include "Tools.h"

#include <QCoreApplication>
#include <QDir>
#include <QFileInfo>
#include <QStandardPaths>

namespace Tools {

QString findExecutable(const QString &name)
{
    const QString found = QStandardPaths::findExecutable(name);
    if (!found.isEmpty())
        return found;
    const QString home = QDir::homePath();
    const QStringList extra = {
        QStringLiteral("/opt/homebrew/bin"), QStringLiteral("/usr/local/bin"),
        QStringLiteral("/Library/TeX/texbin"), home + QStringLiteral("/.cargo/bin"),
        home + QStringLiteral("/.local/bin"), QStringLiteral("/usr/bin")};
    return QStandardPaths::findExecutable(name, extra);
}

QString pandoc() { return findExecutable(QStringLiteral("pandoc")); }
QString tectonic() { return findExecutable(QStringLiteral("tectonic")); }
QString pdflatex() { return findExecutable(QStringLiteral("pdflatex")); }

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
