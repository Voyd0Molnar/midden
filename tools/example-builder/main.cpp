// SPDX-License-Identifier: MPL-2.0
// Builds an example project from a description: a plain-text source, printed
// to PDF by LibreOffice as MIDDEN's own import does, with codes, fragments,
// conclusions and chapters written with placeholders.
//
//   midden-example-builder <dir with spec.json> <output folder>
//
// spec.json: folder, language, key, locator, quotes [open, close], bib {type,
// fields}, source (text file next to spec.json), codes [{key, name, desc}],
// fragments [{key, quote, codes}], claims [{key, text, evidence}], relations
// [[from, to, supports|contradicts|premise|specifies]]. Chapters are in
// chapters/ (Markdown) with {Q:fragment} (the quotation and its citation),
// {P:fragment} (the citation alone) and {C:claim|shown text}.
#include "claims/Claims.h"
#include "coding/Anchors.h"
#include "project/Project.h"
#include "project/ProjectData.h"
#include "sources/Bibliography.h"
#include "sources/DocumentConvert.h"
#include "sources/PdfImport.h"

#include <QCoreApplication>
#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QHash>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>
#include <QTemporaryDir>
#include <cstdio>

static int g_fail = 0;
static void say(const QString &s) { std::fprintf(stdout, "%s\n", qPrintable(s)); std::fflush(stdout); }
static void bad(const QString &s) { ++g_fail; say(QStringLiteral("!! ") + s); }

static QString readAll(const QString &p)
{
    QFile f(p);
    return f.open(QIODevice::ReadOnly) ? QString::fromUtf8(f.readAll()) : QString();
}
static void writeAll(const QString &p, const QString &s)
{
    QDir().mkpath(QFileInfo(p).absolutePath());
    QFile f(p);
    if (!f.open(QIODevice::WriteOnly))
        bad(QStringLiteral("cannot write ") + p);
    f.write(s.toUtf8());
}
static QStringList strings(const QJsonValue &v)
{
    QStringList out;
    for (const QJsonValue &x : v.toArray())
        out << x.toString();
    return out;
}

int main(int argc, char **argv)
{
    QCoreApplication app(argc, argv);
    if (argc != 3) {
        say(QStringLiteral("usage: midden-example-builder <spec dir> <output folder>"));
        return 2;
    }
    const QString specDir = QDir(QString::fromLocal8Bit(argv[1])).absolutePath();
    const QString outDir = QDir(QString::fromLocal8Bit(argv[2])).absolutePath();
    QJsonParseError perr;
    const QJsonObject spec = QJsonDocument::fromJson(readAll(specDir + QStringLiteral("/spec.json")).toUtf8(), &perr).object();
    if (spec.isEmpty()) {
        say(QStringLiteral("spec.json: ") + perr.errorString());
        return 2;
    }
    const QString key = spec.value(QStringLiteral("key")).toString();
    const QString locator = spec.value(QStringLiteral("locator")).toString();
    const QStringList quotes = strings(spec.value(QStringLiteral("quotes")));
    const QString root = outDir + u'/' + spec.value(QStringLiteral("folder")).toString();
    QDir(root).removeRecursively();

    QString error, first;
    if (!Project::create(root, &error, &first)) {
        bad(error);
        return 1;
    }
    QFile::remove(first);
    ProjectData data;
    if (!data.open(root, &error)) {
        bad(error);
        return 1;
    }
    data.setSetting(QStringLiteral("language"), spec.value(QStringLiteral("language")).toString());
    data.setSetting(QStringLiteral("export/claimNotes"), QStringLiteral("1"));

    const QJsonObject bib = spec.value(QStringLiteral("bib")).toObject();
    Bibliography::Entry e;
    e.key = key;
    e.type = bib.value(QStringLiteral("type")).toString();
    const QJsonObject fields = bib.value(QStringLiteral("fields")).toObject();
    for (auto it = fields.begin(); it != fields.end(); ++it)
        e.fields.insert(it.key(), it.value().toString());
    if (!Bibliography::append(root + QStringLiteral("/bibliography.bib"), e, &error))
        bad(error);

    // The source, printed to PDF the way an imported text is.
    // With "font", the text goes through HTML in that one font: LibreOffice would
    // otherwise set Latin quotation marks in a Western font, and Chinese text
    // read back from the PDF would have them out of place.
    QTemporaryDir tmp;
    const QString sourceText = readAll(specDir + u'/' + spec.value(QStringLiteral("source")).toString());
    const QString font = spec.value(QStringLiteral("font")).toString();
    QString input = tmp.filePath(key + (font.isEmpty() ? QStringLiteral(".txt") : QStringLiteral(".html")));
    if (font.isEmpty()) {
        writeAll(input, sourceText);
    } else {
        QString html = QStringLiteral("<!DOCTYPE html>\n<html lang=\"%1\"><head><meta charset=\"utf-8\"><style>"
                                      "body, p { font-family: '%2'; font-size: 11pt; } p { margin: 0 0 0.6em 0; }"
                                      "</style></head><body>\n")
                           .arg(spec.value(QStringLiteral("language")).toString().replace(u'_', u'-'), font);
        for (const QString &line : sourceText.split(u'\n'))
            if (!line.trimmed().isEmpty())
                html += QStringLiteral("<p>") + line.toHtmlEscaped() + QStringLiteral("</p>\n");
        html += QStringLiteral("</body></html>\n");
        writeAll(input, html);
    }
    const DocumentConvert::Result conv = DocumentConvert::toPdf(input, tmp.filePath(QStringLiteral("pdf")));
    if (!conv.ok || conv.pdf.isEmpty()) {
        bad(QStringLiteral("convert: ") + conv.error);
        return 1;
    }
    const QString pdf = QStringLiteral("sources/") + key + QStringLiteral(".pdf");
    const QString text = QStringLiteral("sources/") + key + QStringLiteral(".txt");
    QFile::copy(conv.pdf, root + u'/' + pdf);
    const PdfImport::Result r = PdfImport::extract(root + u'/' + pdf, root + u'/' + text, QString());
    if (!r.ok) {
        bad(QStringLiteral("extract: ") + r.error);
        return 1;
    }
    ProjectData::Source src;
    src.key = key;
    src.kind = QStringLiteral("pdf");
    src.file = pdf;
    src.textFile = text;
    src.pageCount = r.pages;
    if (!data.saveSource(src, &error))
        bad(error);
    const QString body = readAll(root + u'/' + text);
    say(QStringLiteral("source: %1 pages").arg(r.pages));

    QHash<QString, QString> codeId;
    for (const QJsonValue &v : spec.value(QStringLiteral("codes")).toArray()) {
        const QJsonObject o = v.toObject();
        ProjectData::Code c;
        c.name = o.value(QStringLiteral("name")).toString();
        c.description = o.value(QStringLiteral("desc")).toString();
        if (!data.saveCode(c, &error))
            bad(error);
        codeId.insert(o.value(QStringLiteral("key")).toString(), c.id);
    }

    QHash<QString, ProjectData::Fragment> fragOf;
    for (const QJsonValue &v : spec.value(QStringLiteral("fragments")).toArray()) {
        const QJsonObject o = v.toObject();
        const QString q = o.value(QStringLiteral("quote")).toString();
        const auto [s, en] = Anchors::locate(body, q, 0, false);
        if (s < 0) {
            bad(QStringLiteral("quote not found: ") + q);
            continue;
        }
        ProjectData::Fragment f;
        f.source = key;
        f.start = s;
        f.end = en;
        f.quote = Anchors::quoteOf(body, s, en, false);
        f.page = PdfImport::pageForOffset(body, s) + src.pageShift;
        if (!data.saveFragment(f, &error))
            bad(error);
        for (const QString &c : strings(o.value(QStringLiteral("codes")))) {
            if (!codeId.contains(c))
                bad(QStringLiteral("unknown code ") + c);
            else if (!data.addCoding(f.id, codeId.value(c), &error))
                bad(error);
        }
        fragOf.insert(o.value(QStringLiteral("key")).toString(), f);
    }

    QHash<QString, QString> claimId;
    for (const QJsonValue &v : spec.value(QStringLiteral("claims")).toArray()) {
        const QJsonObject o = v.toObject();
        ProjectData::Claim c;
        c.text = o.value(QStringLiteral("text")).toString();
        if (!data.saveClaim(c, &error))
            bad(error);
        claimId.insert(o.value(QStringLiteral("key")).toString(), c.id);
        for (const QString &fk : strings(o.value(QStringLiteral("evidence")))) {
            if (!fragOf.contains(fk))
                bad(QStringLiteral("unknown evidence ") + fk);
            else if (!data.addEvidence(c.id, fragOf.value(fk).id, &error))
                bad(error);
        }
    }
    using R = ProjectData::Relation;
    const QHash<QString, R> kinds = {{QStringLiteral("supports"), R::Supports},
                                     {QStringLiteral("contradicts"), R::Contradicts},
                                     {QStringLiteral("premise"), R::Premise},
                                     {QStringLiteral("specifies"), R::Specifies}};
    for (const QJsonValue &v : spec.value(QStringLiteral("relations")).toArray()) {
        const QStringList x = strings(v);
        if (x.size() != 3 || !claimId.contains(x[0]) || !claimId.contains(x[1]) || !kinds.contains(x[2])) {
            bad(QStringLiteral("bad relation ") + x.join(u' '));
            continue;
        }
        if (!data.setRelation({claimId.value(x[0]), claimId.value(x[1]), kinds.value(x[2])}, &error))
            bad(error);
    }

    const QString chapters = specDir + QStringLiteral("/chapters");
    static const QRegularExpression ph(QStringLiteral("\\{([QPC]):([a-z0-9-]+)(?:\\|([^}]*))?\\}"));
    QDirIterator it(chapters, {QStringLiteral("*.md")}, QDir::Files, QDirIterator::Subdirectories);
    while (it.hasNext()) {
        const QString path = it.next();
        const QString t = readAll(path);
        QString out;
        qsizetype last = 0;
        for (auto m = ph.globalMatch(t); m.hasNext();) {
            const auto mm = m.next();
            out += t.mid(last, mm.capturedStart() - last);
            last = mm.capturedEnd();
            const QString kind = mm.captured(1), k = mm.captured(2), shown = mm.captured(3);
            if (kind == u'C') {
                if (!claimId.contains(k))
                    bad(QStringLiteral("unknown claim ") + k);
                out += QStringLiteral("[[w/") + claimId.value(k) + (shown.isEmpty() ? QString() : u'|' + shown)
                       + QStringLiteral("]]");
                continue;
            }
            if (!fragOf.contains(k)) {
                bad(QStringLiteral("unknown fragment ") + k);
                continue;
            }
            const auto &f = fragOf[k];
            const QString cite = QStringLiteral("[@%1, %2%3]").arg(key, locator).arg(f.page);
            if (kind == u'Q')
                out += quotes.value(0) + f.quote + quotes.value(1) + spec.value(QStringLiteral("citeGap")).toString(
                           QStringLiteral(" ")) + cite;
            else
                out += cite;
        }
        out += t.mid(last);
        writeAll(root + QStringLiteral("/text/") + QDir(chapters).relativeFilePath(path), out);
    }

    // The map's work checks.
    {
        QStringList ids;
        QHash<QString, int> ev;
        for (const auto &c : data.claims()) {
            ids << c.id;
            ev.insert(c.id, data.evidenceOf(c.id).size());
        }
        QList<Claims::Relation> rl;
        for (const auto &x : data.relations())
            rl << Claims::Relation{x.from, x.to, x.kind == R::Contradicts, x.kind == R::Supports || x.kind == R::Premise};
        const Claims::Check ch = Claims::check(ids, rl, ev, Claims::usage(root + QStringLiteral("/text")));
        say(QStringLiteral("unused: ") + QStringList(ch.unused.values()).join(QStringLiteral(", ")));
        say(QStringLiteral("bare: ") + QStringList(ch.bare.values()).join(QStringLiteral(", ")));
        for (const auto &p : ch.undiscussed)
            say(QStringLiteral("undiscussed contradiction: ") + p.first + QStringLiteral(" x ") + p.second);
    }
    data.close();
    writeAll(root + QStringLiteral("/.gitignore"), QStringLiteral(".midden/\nprivate/\n"));
    say(QStringLiteral("fragments %1, claims %2, failures %3").arg(fragOf.size()).arg(claimId.size()).arg(g_fail));
    return g_fail ? 1 : 0;
}
