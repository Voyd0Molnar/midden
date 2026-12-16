// SPDX-License-Identifier: MPL-2.0
#include "PdfImport.h"

#include "Tools.h"

#include <QFile>
#include <QImage>
#include <QPdfDocument>
#include <QPdfSelection>
#include <QPainter>
#include <QProcess>
#include <QRegularExpression>
#include <QSaveFile>
#include <QTemporaryDir>

namespace {

// Fewer non-space characters than this on a page means "no usable text layer".
constexpr int kMinTextChars = 25;

QString ocrPage(QPdfDocument &pdf, int page, const QString &languages, const QString &exe, QString *error)
{
    const QSizeF pt = pdf.pagePointSize(page);
    const qreal dpi = 300;
    QImage img = pdf.render(page, (pt * dpi / 72.0).toSize());
    if (img.isNull()) {
        *error = QStringLiteral("render failed");
        return {};
    }
    // Tesseract wants an opaque image.
    QImage opaque(img.size(), QImage::Format_RGB32);
    opaque.fill(Qt::white);
    {
        QPainter p(&opaque);
        p.drawImage(0, 0, img);
    }
    opaque.setDotsPerMeterX(qRound(dpi / 0.0254));
    opaque.setDotsPerMeterY(qRound(dpi / 0.0254));
    QTemporaryDir tmp;
    const QString png = tmp.filePath(QStringLiteral("page.png"));
    if (!opaque.save(png)) {
        *error = QStringLiteral("cannot save page image");
        return {};
    }
    QProcess p;
    p.start(exe, {png, QStringLiteral("stdout"), QStringLiteral("-l"), languages, QStringLiteral("--dpi"),
                  QStringLiteral("300")});
    if (!p.waitForFinished(300000) || p.exitCode() != 0) {
        *error = QString::fromUtf8(p.readAllStandardError()).trimmed().left(300);
        return {};
    }
    return QString::fromUtf8(p.readAllStandardOutput());
}

QString normalisePage(QString s)
{
    s = PdfImport::cleanText(s);
    s.replace(QLatin1String("\r\n"), QLatin1String("\n"));
    s.remove(u'\f');
    // Join words hyphenated across lines: "przy-\nkład" -> "przykład".
    static const QRegularExpression hyphen(QStringLiteral("(\\p{Ll})-\\n(\\p{Ll})"));
    s.replace(hyphen, QStringLiteral("\\1\\2"));
    return s.trimmed();
}

} // namespace

QString PdfImport::cleanText(const QString &text)
{
    // Telugu code points standing in for Latin letters: only when the page has no
    // other Telugu, so real Telugu text is left alone.
    bool otherTelugu = false;
    bool misreported = false;
    for (const QChar c : text) {
        const char16_t u = c.unicode();
        if (u == 0x0C17 || u == 0x0C1D)
            misreported = true;
        else if (u >= 0x0C00 && u <= 0x0C7F)
            otherTelugu = true;
    }
    const bool fixTelugu = misreported && !otherTelugu;
    QString out;
    out.reserve(text.size());
    for (const QChar c : text) {
        const char16_t u = c.unicode();
        if (u == 0xFFFE || u == 0x00AD) // a hyphenation point, or a soft hyphen
            continue;
        if (u >= 0xF730 && u <= 0xF739) // old-style figures
            out += QChar(u'0' + (u - 0xF730));
        else if (u >= 0xF761 && u <= 0xF77A) // small capitals
            out += QChar(u'a' + (u - 0xF761));
        else if (u == 0xEECA) // Junicode's "fr", "fy" ligatures
            out += QStringLiteral("fr");
        else if (u == 0xEECD)
            out += QStringLiteral("fy");
        else if (fixTelugu && u == 0x0C17)
            out += u'j';
        else if (fixTelugu && u == 0x0C1D)
            out += QChar(0x0142); // ł
        else if (u == 0x0133) // "ij" set as one glyph (przyjmĳmy)
            out += QStringLiteral("ij");
        else if (u == 0x0132)
            out += QStringLiteral("IJ");
        else if (u == 0x01F1)
            out += QStringLiteral("DZ");
        else if (u == 0x01F2)
            out += QStringLiteral("Dz");
        else if (u == 0x01F3)
            out += QStringLiteral("dz");
        else if (u >= 0xFB00 && u <= 0xFB06) // ff, fi, fl, ffi, ffl, long st, st
            out += QString(c).normalized(QString::NormalizationForm_KC);
        else
            out += c;
    }
    return out;
}

PdfImport::Info PdfImport::inspect(const QString &pdfPath)
{
    Info info;
    QPdfDocument pdf;
    if (pdf.load(pdfPath) != QPdfDocument::Error::None)
        return info;
    info.ok = true;
    info.pages = pdf.pageCount();
    info.title = pdf.metaData(QPdfDocument::MetaDataField::Title).toString().trimmed();
    info.author = pdf.metaData(QPdfDocument::MetaDataField::Author).toString().trimmed();
    const QDateTime created = pdf.metaData(QPdfDocument::MetaDataField::CreationDate).toDateTime();
    if (created.isValid())
        info.year = QString::number(created.date().year());
    if (info.pages > 0)
        info.firstPageLabel = pdf.pageLabel(0);
    return info;
}

QString PdfImport::tesseract()
{
    return Tools::findExecutable(QStringLiteral("tesseract"));
}

QStringList PdfImport::installedOcrLanguages()
{
    const QString exe = tesseract();
    if (exe.isEmpty())
        return {};
    QProcess p;
    p.start(exe, {QStringLiteral("--list-langs")});
    if (!p.waitForFinished(20000))
        return {};
    QStringList out;
    const QString all = QString::fromUtf8(p.readAllStandardOutput() + p.readAllStandardError());
    for (const QString &line : all.split(u'\n')) {
        const QString l = line.trimmed();
        if (!l.isEmpty() && !l.contains(u' ') && !l.endsWith(u':') && l != QLatin1String("osd"))
            out << l;
    }
    return out;
}

QString PdfImport::ocrLanguagesFor(const QString &textLanguage, QString *missing)
{
    static const QHash<QString, QString> codes = {
        {QStringLiteral("pl"), QStringLiteral("pol")}, {QStringLiteral("en"), QStringLiteral("eng")},
        {QStringLiteral("ru"), QStringLiteral("rus")}, {QStringLiteral("da"), QStringLiteral("dan")},
        {QStringLiteral("zh"), QStringLiteral("chi_sim")}, {QStringLiteral("ja"), QStringLiteral("jpn")},
        {QStringLiteral("de"), QStringLiteral("deu")}, {QStringLiteral("fr"), QStringLiteral("fra")},
    };
    const QStringList installed = installedOcrLanguages();
    const QString wanted = codes.value(textLanguage.left(2).toLower(), QStringLiteral("eng"));
    QStringList use;
    if (installed.contains(wanted))
        use << wanted;
    else if (missing)
        *missing = wanted;
    if (wanted != QLatin1String("eng") && installed.contains(QStringLiteral("eng")))
        use << QStringLiteral("eng");
    if (use.isEmpty() && !installed.isEmpty())
        use << installed.first();
    return use.join(u'+');
}

PdfImport::Result PdfImport::extract(const QString &pdfPath, const QString &txtPath, const QString &ocrLanguages,
                                     const std::function<void(int, int)> &progress, const std::atomic_bool *cancel)
{
    Result r;
    QPdfDocument pdf;
    if (pdf.load(pdfPath) != QPdfDocument::Error::None) {
        r.error = tr("Cannot open the PDF (damaged or password-protected?)");
        return r;
    }
    r.pages = pdf.pageCount();
    const QString exe = ocrLanguages.isEmpty() ? QString() : tesseract();
    QStringList pages;
    for (int i = 0; i < r.pages; ++i) {
        if (cancel && cancel->load()) {
            r.error = tr("Import cancelled");
            return r;
        }
        QString text = normalisePage(pdf.getAllText(i).text());
        int visible = 0;
        for (const QChar c : text)
            visible += !c.isSpace();
        if (visible < kMinTextChars) {
            if (!exe.isEmpty()) {
                QString error;
                const QString ocr = ocrPage(pdf, i, ocrLanguages, exe, &error);
                if (error.isEmpty()) {
                    text = normalisePage(ocr);
                    ++r.ocrPages;
                } else {
                    r.warnings << tr("Page %1: OCR failed: %2").arg(i + 1).arg(error);
                }
            } else if (visible == 0) {
                ++r.emptyPages;
            }
        }
        pages << text;
        if (progress)
            progress(i + 1, r.pages);
    }
    QSaveFile out(txtPath);
    if (!out.open(QIODevice::WriteOnly)) {
        r.error = tr("Cannot write %1").arg(txtPath);
        return r;
    }
    out.write(pages.join(u'\f').toUtf8());
    out.write("\n");
    if (!out.commit()) {
        r.error = tr("Cannot write %1").arg(txtPath);
        return r;
    }
    r.ok = true;
    return r;
}

int PdfImport::pageForOffset(const QString &text, qsizetype offset)
{
    int page = 1;
    const qsizetype end = qMin(offset, text.size());
    for (qsizetype i = 0; i < end; ++i)
        if (text.at(i) == u'\f')
            ++page;
    return page;
}

QStringList PdfImport::pages(const QString &text)
{
    return text.split(u'\f');
}
