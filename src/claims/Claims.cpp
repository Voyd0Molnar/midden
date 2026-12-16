// SPDX-License-Identifier: MPL-2.0
#include "Claims.h"

#include "map/LinkGraph.h"

#include <QDirIterator>
#include <QFile>

namespace Claims {

QColor color(const QColor &linkColor)
{
    int hue = linkColor.hsvHue() < 0 ? 280 : (linkColor.hsvHue() + 120) % 360;
    // Red and green already mean warnings and support on the map: step past them.
    if (hue >= 330 || hue < 25)
        hue = (hue + 60) % 360 < 25 ? 285 : 300;
    else if (hue >= 85 && hue < 155)
        hue = 175;
    return QColor::fromHsv(hue, qMax(130, linkColor.hsvSaturation()), qBound(140, linkColor.value(), 225));
}

QString idFromTarget(const QString &linkTarget)
{
    const QString t = linkTarget.trimmed();
    if (t.size() > 2 && (t.startsWith(QLatin1String("w/")) || t.startsWith(QLatin1String("W/"))))
        return t.mid(2).trimmed();
    return {};
}

QString target(const QString &claimId)
{
    return QStringLiteral("w/") + claimId;
}

QList<Reference> references(const QString &text)
{
    QList<Reference> out;
    if (!text.contains(QLatin1String("[[")))
        return out;
    for (const Links::WikiLink &l : Links::wikiLinks(text)) {
        const QString id = idFromTarget(l.target);
        if (id.isEmpty())
            continue;
        // A label is only kept when one was written after '|'.
        const QString inner = text.mid(l.start + 2, l.end - l.start - 4);
        const qsizetype bar = inner.indexOf(u'|');
        out << Reference{l.start, l.end, id, bar >= 0 ? inner.mid(bar + 1).trimmed() : QString()};
    }
    return out;
}

QStringList referencedIn(const QString &text, qsizetype from, qsizetype to)
{
    QStringList out;
    for (const Reference &r : references(text))
        if (r.end > from && r.start < to && !out.contains(r.id))
            out << r.id;
    return out;
}

Usage usage(const QString &textDir, const QHash<QString, QString> &overrides)
{
    Usage u;
    QDirIterator it(textDir, {QStringLiteral("*.md"), QStringLiteral("*.markdown"), QStringLiteral("*.txt")}, QDir::Files,
                    QDirIterator::Subdirectories);
    QSet<QString> seen;
    auto scan = [&](const QString &path, const QString &text) {
        const QString rel = QDir(textDir).relativeFilePath(path);
        for (const Reference &r : references(text))
            if (!u.value(r.id).contains(rel))
                u[r.id] << rel;
    };
    while (it.hasNext()) {
        const QString path = QFileInfo(it.next()).absoluteFilePath();
        seen.insert(path);
        if (overrides.contains(path)) {
            scan(path, overrides.value(path));
            continue;
        }
        QFile f(path);
        if (f.open(QIODevice::ReadOnly))
            scan(path, QString::fromUtf8(f.readAll()));
    }
    // An unsaved text that is not on disk yet.
    for (auto o = overrides.cbegin(); o != overrides.cend(); ++o)
        if (!seen.contains(o.key()) && o.key().startsWith(textDir))
            scan(o.key(), o.value());
    return u;
}

Check check(const QStringList &claimIds, const QList<Relation> &relations, const QHash<QString, int> &evidenceCount,
            const Usage &usage)
{
    Check c;
    QSet<QString> backed;
    for (const Relation &r : relations)
        if (r.backs)
            backed.insert(r.to);
    for (const QString &id : claimIds) {
        if (usage.value(id).isEmpty())
            c.unused.insert(id);
        if (evidenceCount.value(id) == 0 && !backed.contains(id))
            c.bare.insert(id);
    }
    for (const Relation &r : relations) {
        if (!r.contradicts)
            continue;
        const QStringList a = usage.value(r.from), b = usage.value(r.to);
        bool together = false;
        for (const QString &file : a)
            together = together || b.contains(file);
        if (!together)
            c.undiscussed.append({r.from, r.to});
    }
    return c;
}

QString forExport(const QString &markdown, bool footnotes, const QHash<QString, QStringList> &evidence, const QString &see)
{
    const QList<Reference> refs = references(markdown);
    if (refs.isEmpty())
        return markdown;
    QString out = markdown;
    for (qsizetype n = refs.size() - 1; n >= 0; --n) {
        const Reference &r = refs.at(n);
        qsizetype start = r.start;
        QString replacement;
        if (!r.label.isEmpty())
            replacement = r.label;
        if (footnotes && !evidence.value(r.id).isEmpty())
            replacement += QStringLiteral("^[%1 [%2].]").arg(see, evidence.value(r.id).join(QStringLiteral("; ")));
        // A bare marker after a word: drop the space before it too.
        if (r.label.isEmpty()) {
            while (start > 0 && out.at(start - 1) == u' ')
                --start;
            // "…jak mówi Kalikles: [[w/x]]." would leave "Kalikles:." behind; the colon
            // only announced the marker, so it goes too when the sentence ends there.
            const QChar next = r.end < out.size() ? out.at(r.end) : QChar(u'\n');
            if (start > 0 && out.at(start - 1) == u':' && QStringLiteral(".,;)!?\n").contains(next)) {
                --start;
                while (start > 0 && out.at(start - 1) == u' ')
                    --start;
            }
        }
        out.replace(start, r.end - start, replacement);
    }
    return out;
}

} // namespace Claims
