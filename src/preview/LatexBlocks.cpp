// SPDX-License-Identifier: MPL-2.0
#include "LatexBlocks.h"

#include "Tools.h"

#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QPdfDocument>
#include <QProcess>
#include <QRegularExpression>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QTimer>

namespace {
constexpr int kTimeoutMs = 600000; // tectonic downloads its packages on first use (minutes)
}

LatexBlocks::LatexBlocks(QObject *parent)
    : QObject(parent)
{
    setCacheDir(QString());
}

LatexBlocks::~LatexBlocks()
{
    if (m_process) {
        m_process->kill();
        m_process->waitForFinished(1000);
    }
}

void LatexBlocks::setCacheDir(const QString &dir)
{
    m_cacheDir = dir.isEmpty()
        ? QStandardPaths::writableLocation(QStandardPaths::CacheLocation) + QStringLiteral("/latex")
        : dir;
    m_images.clear();
}

QString LatexBlocks::buildDocument(const QString &block)
{
    if (block.contains(QLatin1String("\\documentclass")))
        return block;
    static const QRegularExpression preambleLine(QStringLiteral(
        "^\\s*\\\\(usepackage|RequirePackage|usetikzlibrary|newcommand|renewcommand|DeclareMathOperator|def)\\b"));
    QStringList preamble, body;
    for (const QString &line : block.split(u'\n')) {
        if (preambleLine.match(line).hasMatch())
            preamble << line;
        else
            body << line;
    }
    while (!body.isEmpty() && body.last().trimmed().isEmpty())
        body.removeLast();
    QString doc = QStringLiteral("\\documentclass[varwidth,border=4pt]{standalone}\n"
                                 "\\usepackage{amsmath,amssymb}\n");
    if (!preamble.isEmpty())
        doc += preamble.join(u'\n') + u'\n';
    doc += QStringLiteral("\\begin{document}\n") + body.join(u'\n') + QStringLiteral("\n\\end{document}\n");
    return doc;
}

QString LatexBlocks::engine()
{
    const QString t = Tools::tectonic();
    return t.isEmpty() ? Tools::pdflatex() : t;
}

QString LatexBlocks::keyFor(const QString &block)
{
    const QByteArray data = (QFileInfo(engine()).baseName() + u'\n' + buildDocument(block)).toUtf8();
    return QString::fromLatin1(QCryptographicHash::hash(data, QCryptographicHash::Sha1).toHex());
}

QString LatexBlocks::pdfPath(const QString &key) const
{
    return m_cacheDir + u'/' + key + QStringLiteral(".pdf");
}

LatexBlocks::State LatexBlocks::state(const QString &key, QString *error) const
{
    if (QFileInfo::exists(pdfPath(key)))
        return State::Ready;
    if (auto it = m_errors.constFind(key); it != m_errors.constEnd()) {
        if (error)
            *error = *it;
        return State::Failed;
    }
    if (engine().isEmpty())
        return State::NoEngine;
    return State::Pending;
}

QImage LatexBlocks::image(const QString &key, qreal pixelsPerPoint, qreal dpr, const QColor &tint)
{
    const QString cacheKey = QStringLiteral("%1|%2|%3|%4").arg(key).arg(pixelsPerPoint).arg(dpr).arg(tint.rgba());
    if (auto it = m_images.constFind(cacheKey); it != m_images.constEnd())
        return *it;
    QPdfDocument pdf;
    if (pdf.load(pdfPath(key)) != QPdfDocument::Error::None || pdf.pageCount() < 1)
        return {};
    const QSizeF pt = pdf.pagePointSize(0);
    const QSize px = (pt * pixelsPerPoint * dpr).toSize();
    QImage img = pdf.render(0, px).convertToFormat(QImage::Format_ARGB32);
    if (img.isNull())
        return {};
    if (tint.isValid()) {
        // Dark theme: black ink becomes the theme's text colour, coverage kept as alpha.
        for (int y = 0; y < img.height(); ++y) {
            auto *line = reinterpret_cast<QRgb *>(img.scanLine(y));
            for (int x = 0; x < img.width(); ++x) {
                const QRgb p = line[x];
                const int coverage = qAlpha(p) * (255 - qGray(p)) / 255;
                line[x] = qRgba(tint.red(), tint.green(), tint.blue(), coverage);
            }
        }
    }
    img.setDevicePixelRatio(dpr);
    m_images.insert(cacheKey, img);
    return img;
}

void LatexBlocks::request(const QStringList &blocks)
{
    if (engine().isEmpty())
        return;
    QStringList wanted;
    for (const QString &b : blocks) {
        const QString key = keyFor(b);
        if (state(key) != State::Pending || key == m_running || wanted.contains(key))
            continue;
        m_documents.insert(key, buildDocument(b));
        wanted << key;
    }
    m_queue = wanted;
    if (!m_process)
        startNext();
}

QStringList LatexBlocks::arguments(const QString &engine, const QString &texFile, const QString &outDir)
{
    if (QFileInfo(engine).baseName() == QLatin1String("tectonic"))
        return {QStringLiteral("--chatter"), QStringLiteral("minimal"), QStringLiteral("--outdir"), outDir, texFile};
    return {QStringLiteral("-interaction=nonstopmode"), QStringLiteral("-halt-on-error"),
            QStringLiteral("-no-shell-escape"), QStringLiteral("-output-directory=") + outDir, texFile};
}

QString LatexBlocks::extractError(const QString &log)
{
    const QStringList lines = log.split(u'\n');
    for (int i = 0; i < lines.size(); ++i) {
        const QString l = lines.at(i).trimmed();
        if (l.startsWith(u'!') || l.startsWith(QLatin1String("error:")))
            return (i + 1 < lines.size() ? l + u' ' + lines.at(i + 1).trimmed() : l).left(300);
    }
    return log.trimmed().right(300);
}

void LatexBlocks::startNext()
{
    if (m_queue.isEmpty())
        return;
    m_running = m_queue.takeFirst();
    const QString exe = engine();
    QTemporaryDir tmp;
    tmp.setAutoRemove(false);
    m_workDir = tmp.path();
    QFile f(m_workDir + QStringLiteral("/block.tex"));
    if (!f.open(QIODevice::WriteOnly)) {
        m_errors.insert(m_running, tr("Cannot write a temporary file"));
        emit blockFinished(m_running);
        m_running.clear();
        startNext();
        return;
    }
    f.write(m_documents.value(m_running).toUtf8());
    f.close();

    m_process = new QProcess(this);
    m_process->setWorkingDirectory(m_workDir);
    m_process->setProcessChannelMode(QProcess::MergedChannels);
    connect(m_process, &QProcess::finished, this, [this](int code, QProcess::ExitStatus status) {
        const QString key = m_running;
        const QString log = QString::fromUtf8(m_process->readAll());
        const QString pdf = m_workDir + QStringLiteral("/block.pdf");
        if (status == QProcess::NormalExit && code == 0 && QFileInfo::exists(pdf)) {
            QDir().mkpath(m_cacheDir);
            QFile::remove(pdfPath(key));
            QFile::copy(pdf, pdfPath(key));
        } else {
            m_errors.insert(key, extractError(log));
        }
        QDir(m_workDir).removeRecursively();
        m_process->deleteLater();
        m_process = nullptr;
        m_running.clear();
        emit blockFinished(key);
        startNext();
    });
    connect(m_process, &QProcess::errorOccurred, this, [this](QProcess::ProcessError e) {
        if (e == QProcess::FailedToStart) {
            m_errors.insert(m_running, tr("Could not start %1").arg(engine()));
            const QString key = m_running;
            m_process->deleteLater();
            m_process = nullptr;
            m_running.clear();
            emit blockFinished(key);
            startNext();
        }
    });
    QTimer::singleShot(kTimeoutMs, m_process, [p = m_process] { p->kill(); });
    m_process->start(exe, arguments(exe, QStringLiteral("block.tex"), m_workDir));
}

QString LatexBlocks::compileBlocking(const QString &block, const QString &cacheDir, QString *error)
{
    const QString key = keyFor(block);
    const QString target = cacheDir + u'/' + key + QStringLiteral(".pdf");
    if (QFileInfo::exists(target))
        return target;
    const QString exe = engine();
    if (exe.isEmpty()) {
        if (error)
            *error = tr("No TeX engine found (install tectonic)");
        return {};
    }
    QTemporaryDir tmp;
    QFile f(tmp.filePath(QStringLiteral("block.tex")));
    if (!f.open(QIODevice::WriteOnly))
        return {};
    f.write(buildDocument(block).toUtf8());
    f.close();
    QProcess p;
    p.setWorkingDirectory(tmp.path());
    p.setProcessChannelMode(QProcess::MergedChannels);
    p.start(exe, arguments(exe, QStringLiteral("block.tex"), tmp.path()));
    if (!p.waitForFinished(kTimeoutMs) || p.exitCode() != 0) {
        if (error)
            *error = extractError(QString::fromUtf8(p.readAll()));
        return {};
    }
    QDir().mkpath(cacheDir);
    QFile::copy(tmp.filePath(QStringLiteral("block.pdf")), target);
    return QFileInfo::exists(target) ? target : QString();
}
