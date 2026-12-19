// Reads members of a zip (DOCX and ODT are zip files) in tests: unzip where it is installed,
// else bsdtar/tar (the tar.exe of Windows 10 and later reads zip files).
#pragma once
#include <QProcess>
#include <QStandardPaths>
#include <QString>

namespace ZipTool {
inline QString unzip() { return QStandardPaths::findExecutable(QStringLiteral("unzip")); }
inline QString tar()
{
    const QString bsd = QStandardPaths::findExecutable(QStringLiteral("bsdtar"));
#ifdef Q_OS_WIN
    return bsd.isEmpty() ? QStandardPaths::findExecutable(QStringLiteral("tar")) : bsd;
#else
    return bsd;
#endif
}
inline bool available() { return !unzip().isEmpty() || !tar().isEmpty(); }
inline QByteArray run(const QString &program, const QStringList &args)
{
    QProcess p;
    p.start(program, args);
    if (!p.waitForFinished(30000))
        return {};
    return p.readAllStandardOutput();
}
inline QByteArray member(const QString &zip, const QString &name)
{
    if (!unzip().isEmpty())
        return run(unzip(), {QStringLiteral("-p"), zip, name});
    return run(tar(), {QStringLiteral("-xOf"), zip, name});
}
inline QString list(const QString &zip)
{
    if (!unzip().isEmpty())
        return QString::fromUtf8(run(unzip(), {QStringLiteral("-Z1"), zip}));
    return QString::fromUtf8(run(tar(), {QStringLiteral("-tf"), zip}));
}
} // namespace ZipTool
