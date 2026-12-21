// SPDX-License-Identifier: MPL-2.0
#include "Project.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>

bool Project::create(const QString &root, QString *error, QString *firstFile)
{
    QDir dir(root);
    for (const char *sub : {"text", "sources", "export"}) {
        if (!dir.mkpath(QString::fromLatin1(sub))) {
            if (error)
                *error = tr("Cannot create the folder %1").arg(dir.filePath(QString::fromLatin1(sub)));
            return false;
        }
    }
    const QString draft = dir.filePath(QStringLiteral("text/draft.md"));
    if (!QFileInfo::exists(draft)) {
        QFile f(draft);
        if (!f.open(QIODevice::WriteOnly)) {
            if (error)
                *error = tr("Cannot create %1").arg(draft);
            return false;
        }
    }
    // The working index and real names stay out of version control.
    ensureIgnored(root, {QStringLiteral(".midden/"), QStringLiteral("private/")});
    if (firstFile)
        *firstFile = draft;
    return true;
}

bool Project::looksLikeProject(const QString &root)
{
    return QFileInfo(root + QStringLiteral("/text")).isDir();
}

bool Project::open(const QString &root)
{
    const QFileInfo fi(root);
    if (!fi.isDir())
        return false;
    m_root = fi.absoluteFilePath();
    return true;
}

void Project::close() { m_root.clear(); }

QString Project::name() const { return QFileInfo(m_root).fileName(); }
QString Project::textDir() const { return m_root + QStringLiteral("/text"); }
void Project::ensureIgnored(const QString &root, const QStringList &patterns)
{
    QFile f(root + QStringLiteral("/.gitignore"));
    QString text;
    if (f.open(QIODevice::ReadOnly)) {
        text = QString::fromUtf8(f.readAll());
        f.close();
    }
    const QStringList lines = text.split(u'\n');
    QString add;
    for (const QString &p : patterns)
        if (!lines.contains(p))
            add += p + u'\n';
    if (add.isEmpty())
        return;
    if (!text.isEmpty() && !text.endsWith(u'\n'))
        text += u'\n';
    if (f.open(QIODevice::WriteOnly))
        f.write((text + add).toUtf8());
}

QString Project::exportDir() const { return m_root + QStringLiteral("/export"); }
QString Project::cacheDir() const { return m_root + QStringLiteral("/.midden/latex"); }

QString Project::createFile(const QString &name, QString *error) const
{
    QString n = name.trimmed();
    if (n.isEmpty() || n.startsWith(u'.') || n.contains(u'/') || n.contains(u'\\')) {
        if (error)
            *error = tr("Invalid file name");
        return {};
    }
    if (QFileInfo(n).suffix().isEmpty())
        n += QStringLiteral(".md");
    if (!isTextFile(n)) {
        if (error)
            *error = tr("Use a .md or .txt file name");
        return {};
    }
    QDir().mkpath(textDir());
    const QString path = textDir() + u'/' + n;
    if (QFileInfo::exists(path)) {
        if (error)
            *error = tr("%1 already exists").arg(n);
        return {};
    }
    QFile f(path);
    if (!f.open(QIODevice::WriteOnly)) {
        if (error)
            *error = tr("Cannot create %1").arg(path);
        return {};
    }
    return path;
}

bool Project::isTextFile(const QString &path)
{
    const QString s = QFileInfo(path).suffix().toLower();
    return s == QLatin1String("md") || s == QLatin1String("markdown") || s == QLatin1String("txt");
}

bool Project::isPlainText(const QString &path)
{
    return QFileInfo(path).suffix().toLower() == QLatin1String("txt");
}
