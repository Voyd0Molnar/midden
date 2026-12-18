// SPDX-License-Identifier: MPL-2.0
#include "sources/DocumentConvert.h"

#include "Tools.h"

#include <QDir>
#include <QFileInfo>
#include <QProcess>
#include <QUrl>

QStringList DocumentConvert::suffixes()
{
    return {QStringLiteral("odt"), QStringLiteral("fodt"), QStringLiteral("docx"), QStringLiteral("doc"),
            QStringLiteral("rtf"), QStringLiteral("txt"), QStringLiteral("md")};
}

bool DocumentConvert::canConvert(const QString &path)
{
    return suffixes().contains(QFileInfo(path).suffix().toLower());
}

DocumentConvert::Result DocumentConvert::toPdf(const QString &input, const QString &outDir, int timeoutMs)
{
    Result r;
    const QString office = Tools::soffice();
    if (office.isEmpty()) {
        r.error = tr("LibreOffice is not installed. MIDDEN uses it to print %1 to PDF; "
                     "install it, or save the file as PDF yourself.")
                      .arg(QFileInfo(input).fileName());
        return r;
    }
    if (!QDir().mkpath(outDir)) {
        r.error = tr("Cannot create the folder %1").arg(outDir);
        return r;
    }
    // A profile of its own: the conversion works while LibreOffice is open, and the
    // user's settings stay untouched.
    const QString profile = QDir(outDir).filePath(QStringLiteral(".lo-profile"));
    QStringList args = {QStringLiteral("--headless"), QStringLiteral("--norestore"), QStringLiteral("--nolockcheck"),
                        QStringLiteral("-env:UserInstallation=") + QUrl::fromLocalFile(profile).toString()};
    const QString suffix = QFileInfo(input).suffix().toLower();
    if (suffix == QLatin1String("txt") || suffix == QLatin1String("md"))
        // Plain text as UTF-8, set in a book face rather than the monospace default (LibreOffice
        // substitutes a font it lacks).
        args << QStringLiteral("--infilter=Text (encoded):UTF8,LF,Liberation Serif,,");
    args << QStringLiteral("--convert-to") << QStringLiteral("pdf") << QStringLiteral("--outdir") << outDir << input;

    QProcess p;
    p.setProcessChannelMode(QProcess::MergedChannels);
    p.start(office, args);
    if (!p.waitForStarted()) {
        r.error = tr("Could not start %1").arg(office);
        return r;
    }
    if (!p.waitForFinished(timeoutMs)) {
        p.kill();
        p.waitForFinished();
        r.error = tr("LibreOffice took too long to print %1 to PDF").arg(QFileInfo(input).fileName());
        return r;
    }
    QDir(profile).removeRecursively();
    const QString pdf = QDir(outDir).filePath(QFileInfo(input).completeBaseName() + QStringLiteral(".pdf"));
    if (p.exitCode() != 0 || !QFileInfo::exists(pdf)) {
        r.error = tr("LibreOffice could not print %1 to PDF: %2")
                      .arg(QFileInfo(input).fileName(), QString::fromLocal8Bit(p.readAll()).trimmed());
        return r;
    }
    r.ok = true;
    r.pdf = pdf;
    return r;
}
