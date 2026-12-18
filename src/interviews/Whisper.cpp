// SPDX-License-Identifier: MPL-2.0
#include "Whisper.h"

#include "Tools.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QProcess>
#include <QRegularExpression>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QThread>

#if defined(Q_OS_MACOS) || defined(Q_OS_FREEBSD)
#include <sys/sysctl.h>
#endif
#ifdef Q_OS_FREEBSD
#include <sys/types.h>
#include <unistd.h>
#endif
#ifdef Q_OS_WIN
#define NOMINMAX
#include <windows.h>
#endif

QString Whisper::Model::url() const
{
    return QStringLiteral("https://huggingface.co/ggerganov/whisper.cpp/resolve/main/") + file;
}

QList<Whisper::Model> Whisper::catalogue()
{
    return {
        {QStringLiteral("large-v3-turbo-q5_0"), QStringLiteral("ggml-large-v3-turbo-q5_0.bin"), 574041195, 1600,
         tr("Recommended: almost as accurate as the full model for Polish, a third of its size")},
        {QStringLiteral("large-v3-turbo"), QStringLiteral("ggml-large-v3-turbo.bin"), 1624555275, 2600,
         tr("The most accurate; needs more memory")},
        {QStringLiteral("small"), QStringLiteral("ggml-small.bin"), 487601967, 1000,
         tr("For weaker computers; noticeably more mistakes")},
        {QStringLiteral("base"), QStringLiteral("ggml-base.bin"), 147951465, 500,
         tr("Very fast and rough; for a first look only")},
    };
}

Whisper::Model Whisper::model(const QString &id)
{
    for (const Model &m : catalogue())
        if (m.id == id)
            return m;
    return {};
}

QString Whisper::modelsDir()
{
    const QByteArray env = qgetenv("MIDDEN_MODELS_DIR");
    if (!env.isEmpty())
        return QString::fromLocal8Bit(env);
    return QStandardPaths::writableLocation(QStandardPaths::AppDataLocation) + QStringLiteral("/models");
}

QString Whisper::modelPath(const Model &m)
{
    return modelsDir() + u'/' + m.file;
}

bool Whisper::isInstalled(const QString &id)
{
    const Model m = model(id);
    return !m.id.isEmpty() && QFileInfo(modelPath(m)).size() > 0;
}

QStringList Whisper::installedModels()
{
    QStringList out;
    for (const Model &m : catalogue())
        if (isInstalled(m.id))
            out << m.id;
    return out;
}

QString Whisper::executable()
{
    const QByteArray env = qgetenv("MIDDEN_WHISPER");
    if (!env.isEmpty())
        return QString::fromLocal8Bit(env);
    for (const char *name : {"whisper-cli", "whisper.cpp", "whisper-cpp"}) {
        const QString path = Tools::findExecutable(QString::fromLatin1(name));
        if (!path.isEmpty())
            return path;
    }
    return {};
}

QString Whisper::ffmpeg()
{
    return Tools::findExecutable(QStringLiteral("ffmpeg"));
}

qint64 Whisper::availableMemoryMb()
{
    if (!qEnvironmentVariableIsEmpty("MIDDEN_MEMORY_MB")) {
        bool ok = false;
        const int mb = qEnvironmentVariableIntValue("MIDDEN_MEMORY_MB", &ok);
        return ok ? mb : -1;
    }
#ifdef Q_OS_LINUX
    QFile f(QStringLiteral("/proc/meminfo"));
    if (f.open(QIODevice::ReadOnly)) {
        static const QRegularExpression re(QStringLiteral("^MemAvailable:\\s+(\\d+) kB"), QRegularExpression::MultilineOption);
        const auto m = re.match(QString::fromLatin1(f.readAll()));
        if (m.hasMatch())
            return m.captured(1).toLongLong() / 1024;
    }
#elif defined(Q_OS_MACOS)
    // macOS frees memory on demand; count most of the physical memory.
    qint64 bytes = 0;
    size_t len = sizeof(bytes);
    if (sysctlbyname("hw.memsize", &bytes, &len, nullptr, 0) == 0)
        return bytes / (1024 * 1024) * 6 / 10;
#elif defined(Q_OS_FREEBSD)
    // Free and inactive pages can both be given to a model.
    auto pages = [](const char *name) {
        u_int n = 0;
        size_t len = sizeof(n);
        return sysctlbyname(name, &n, &len, nullptr, 0) == 0 ? qint64(n) : qint64(-1);
    };
    const qint64 free = pages("vm.stats.vm.v_free_count"), inactive = pages("vm.stats.vm.v_inactive_count");
    if (free >= 0 && inactive >= 0)
        return (free + inactive) * qint64(getpagesize()) / (1024 * 1024);
#elif defined(Q_OS_WIN)
    MEMORYSTATUSEX status;
    status.dwLength = sizeof(status);
    if (GlobalMemoryStatusEx(&status))
        return qint64(status.ullAvailPhys / (1024 * 1024));
#endif
    return -1;
}

QString Whisper::hardwareProblem(const Model &m)
{
    const qint64 free = availableMemoryMb();
    if (free >= 0 && free < m.memoryMb + 300)
        return tr("Your computer is too weak for the %1 model right now: it needs about %2 MB of free memory and "
                  "%3 MB are free. Close other programs or choose a smaller model. Interview recordings are "
                  "personal data, so MIDDEN does not offer to send them to an online service.")
            .arg(m.id).arg(m.memoryMb).arg(free);
    return {};
}

QString Whisper::languageCode(const QString &textLanguage)
{
    return textLanguage.left(2).toLower();
}

qint64 Whisper::duration(const QString &audio)
{
    const QString ff = ffmpeg();
    if (ff.isEmpty())
        return 0;
    QProcess p;
    p.setProcessChannelMode(QProcess::MergedChannels);
    p.start(ff, {QStringLiteral("-hide_banner"), QStringLiteral("-i"), audio});
    p.waitForFinished(30000);
    static const QRegularExpression re(QStringLiteral("Duration: (\\d+):(\\d\\d):(\\d\\d)\\.(\\d\\d)"));
    const auto m = re.match(QString::fromUtf8(p.readAll()));
    if (!m.hasMatch())
        return 0;
    return ((m.captured(1).toLongLong() * 60 + m.captured(2).toLongLong()) * 60 + m.captured(3).toLongLong()) * 1000
           + m.captured(4).toLongLong() * 10;
}

Whisper::Result Whisper::transcribe(const QString &audio, const QString &modelFile, const QString &language,
                                    const std::function<void(int, const QString &)> &progress,
                                    const std::atomic_bool *cancel)
{
    Result r;
    const QString exe = executable();
    if (exe.isEmpty()) {
        r.error = tr("whisper.cpp is not installed (the whisper-cli program).");
        return r;
    }
    if (!QFileInfo::exists(modelFile)) {
        r.error = tr("The speech model is missing: %1").arg(modelFile);
        return r;
    }
    QTemporaryDir tmp;
    if (!tmp.isValid()) {
        r.error = tr("Cannot create a temporary folder");
        return r;
    }
    auto cancelled = [&] { return cancel && cancel->load(); };
    auto report = [&](int percent, const QString &stage) {
        if (progress)
            progress(percent, stage);
    };

    // whisper.cpp reads 16 kHz mono WAV.
    QString wav = audio;
    if (!audio.endsWith(QLatin1String(".wav"), Qt::CaseInsensitive) || !qEnvironmentVariableIsEmpty("MIDDEN_ALWAYS_CONVERT")) {
        const QString ff = ffmpeg();
        if (ff.isEmpty()) {
            r.error = tr("ffmpeg is needed to read %1").arg(QFileInfo(audio).fileName());
            return r;
        }
        report(0, tr("Preparing the recording…"));
        wav = tmp.filePath(QStringLiteral("audio.wav"));
        QProcess p;
        p.setProcessChannelMode(QProcess::MergedChannels);
        p.start(ff, {QStringLiteral("-hide_banner"), QStringLiteral("-nostdin"), QStringLiteral("-y"), QStringLiteral("-i"),
                     audio, QStringLiteral("-ar"), QStringLiteral("16000"), QStringLiteral("-ac"), QStringLiteral("1"),
                     QStringLiteral("-c:a"), QStringLiteral("pcm_s16le"), wav});
        while (!p.waitForFinished(200)) {
            if (cancelled()) {
                p.kill();
                p.waitForFinished();
                r.error = tr("Transcription cancelled");
                return r;
            }
        }
        if (p.exitCode() != 0) {
            r.error = tr("ffmpeg could not read the recording: %1").arg(QString::fromUtf8(p.readAll()).right(400));
            return r;
        }
    }

    if (cancelled()) {
        r.error = tr("Transcription cancelled");
        return r;
    }
    const QString outBase = tmp.filePath(QStringLiteral("out"));
    QProcess p;
    p.setProcessChannelMode(QProcess::MergedChannels);
    const int threads = qBound(1, QThread::idealThreadCount() - 1, 16);
    p.start(exe, {QStringLiteral("-m"), modelFile, QStringLiteral("-f"), wav, QStringLiteral("-l"), language,
                  QStringLiteral("-t"), QString::number(threads), QStringLiteral("-ojf"), QStringLiteral("-of"), outBase,
                  QStringLiteral("-pp")});
    if (!p.waitForStarted(10000)) {
        r.error = tr("whisper.cpp did not start: %1").arg(p.errorString());
        return r;
    }
    report(1, tr("Transcribing…"));
    static const QRegularExpression progressRe(QStringLiteral("progress\\s*=\\s*(\\d+)%"));
    QByteArray log;
    while (!p.waitForFinished(250)) {
        if (cancelled()) {
            p.kill();
            p.waitForFinished();
            r.error = tr("Transcription cancelled");
            return r;
        }
        const QByteArray chunk = p.readAll();
        log += chunk;
        auto it = progressRe.globalMatch(QString::fromUtf8(chunk));
        int last = -1;
        while (it.hasNext())
            last = it.next().captured(1).toInt();
        if (last >= 0)
            report(qBound(1, last, 99), tr("Transcribing…"));
    }
    const QByteArray rest = p.readAll();
    log += rest;
    {
        auto it = progressRe.globalMatch(QString::fromUtf8(rest));
        int last = -1;
        while (it.hasNext())
            last = it.next().captured(1).toInt();
        if (last >= 0)
            report(qBound(1, last, 99), tr("Transcribing…"));
    }
    if (p.exitStatus() != QProcess::NormalExit || p.exitCode() != 0) {
        r.error = tr("whisper.cpp failed: %1").arg(QString::fromUtf8(log).trimmed().right(600));
        return r;
    }
    QFile json(outBase + QStringLiteral(".json"));
    if (!json.open(QIODevice::ReadOnly)) {
        r.error = tr("whisper.cpp wrote no result");
        return r;
    }
    QString error;
    if (!Transcript::fromWhisperJson(json.readAll(), &r.recognised, &error)) {
        r.error = error;
        return r;
    }
    report(100, tr("Done"));
    r.ok = true;
    return r;
}
