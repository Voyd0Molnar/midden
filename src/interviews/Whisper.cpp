// SPDX-License-Identifier: MPL-2.0
#include "Whisper.h"

#include "Tools.h"

#include <QAudioBuffer>
#include <QAudioDecoder>
#include <QCryptographicHash>
#include <QDataStream>
#include <QDir>
#include <QElapsedTimer>
#include <QEventLoop>
#include <QFile>
#include <QFileInfo>
#include <QHash>
#include <QProcess>
#include <QRegularExpression>
#include <QSettings>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QThread>
#include <QTimer>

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

namespace {
QString programName()
{
#ifdef Q_OS_WIN
    return QStringLiteral("whisper-cli.exe");
#else
    return QStringLiteral("whisper-cli");
#endif
}
} // namespace

QString Whisper::Model::url() const
{
    return QStringLiteral("https://huggingface.co/ggerganov/whisper.cpp/resolve/main/") + file;
}

QList<Whisper::Model> Whisper::catalogue()
{
    // Sizes as published at huggingface.co/ggerganov/whisper.cpp. From the most to the least
    // accurate within each group; q5 and q8 are the same models stored in fewer bits.
    const auto m = [](const char *id, qint64 bytes, int memoryMb, const QString &note, bool english = false) {
        const QString name = QString::fromLatin1(id);
        return Model{name, QStringLiteral("ggml-%1.bin").arg(name), bytes, memoryMb, note, english};
    };
    return {
        m("large-v3-turbo-q5_0", 574041195, 1600, tr("Best for most computers: accurate and quick for its size")),
        m("large-v3-turbo-q8_0", 874188075, 1900, tr("As above, a little closer to the full turbo model")),
        m("large-v3-turbo", 1624555275, 2600, tr("The full turbo model; needs more memory")),
        m("large-v3", 3095033483, 3900, tr("The largest and most careful; several times slower than turbo")),
        m("large-v3-q5_0", 1081140203, 2100, tr("The largest model in a third of its size; slow")),
        m("large-v2", 3094623691, 3900, tr("The previous large model; try it when v3 repeats itself or makes words up")),
        m("large-v2-q5_0", 1080732091, 2100, tr("The previous large model in a third of its size; slow")),
        m("medium", 1533763059, 2100, tr("Between small and large; turbo is usually better")),
        m("medium-q5_0", 539212467, 1200, tr("Medium in a third of its size")),
        m("small", 487601967, 1000, tr("For weaker computers; noticeably more mistakes")),
        m("small-q5_1", 190085487, 700, tr("Small in less than half its size; for weaker computers")),
        m("base", 147951465, 500, tr("Very fast and rough; for a first look only")),
        m("base-q5_1", 59707625, 400, tr("Base in less than half its size")),
        m("tiny", 77691713, 300, tr("The fastest; only to check that everything works")),
        m("tiny-q5_1", 32152673, 250, tr("The smallest download of all")),
        m("medium.en-q5_0", 539225533, 1200, tr("Only for recordings in English"), true),
        m("small.en-q5_1", 190098681, 700, tr("Only for recordings in English; for weaker computers"), true),
        m("base.en-q5_1", 59721011, 400, tr("Only for recordings in English; fast and rough"), true),
    };
}

QString Whisper::recommendedModel()
{
    const qint64 free = availableMemoryMb();
    const QStringList ladder = {QStringLiteral("large-v3-turbo-q5_0"), QStringLiteral("small-q5_1"), QStringLiteral("base-q5_1")};
    for (const QString &id : ladder)
        if (free < 0 || free >= model(id).memoryMb + 300)
            return id;
    return ladder.last();
}

QString Whisper::defaultModel(const QString &language)
{
    const auto fits = [&](const QString &id) {
        return isInstalled(id) && (!model(id).englishOnly || language == QLatin1String("en"));
    };
    // The one chosen by hand counts also when the language is still to be recognised.
    const QString chosen = QSettings().value(QStringLiteral("interview/model")).toString();
    if (fits(chosen) || (language.isEmpty() && isInstalled(chosen)))
        return chosen;
    if (fits(recommendedModel()))
        return recommendedModel();
    QString any;
    for (const Model &m : catalogue()) {
        if (!fits(m.id))
            continue;
        if (hardwareProblem(m).isEmpty())
            return m.id;
        any = m.id; // the smallest of those too big for now
    }
    return any;
}

void Whisper::chooseModel(const QString &id)
{
    QSettings().setValue(QStringLiteral("interview/model"), id);
}

const QStringList &Whisper::recordingSuffixes()
{
    static const QStringList suffixes =
        QStringLiteral("opus ogg oga mp3 m4a m4b aac wav flac wma amr aif aiff caf mka webm mp4 m4v mov mkv 3gp avi").split(u' ');
    return suffixes;
}

bool Whisper::isRecording(const QString &path)
{
    return recordingSuffixes().contains(QFileInfo(path).suffix().toLower());
}

QString Whisper::recordingPatterns()
{
    return QStringLiteral("*.") + recordingSuffixes().join(QStringLiteral(" *."));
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
    const bool pretendNone = env == "none"; // tests: only what MIDDEN itself fetched
    if (!env.isEmpty() && !pretendNone)
        return QString::fromLocal8Bit(env);
    const QFileInfo shown(QSettings().value(QStringLiteral("interview/whisper")).toString());
    if (shown.isFile() && shown.isExecutable())
        return shown.absoluteFilePath();
    for (const char *name : {"whisper-cli", "whisper.cpp", "whisper-cpp"}) {
        if (pretendNone)
            break;
        const QString path = Tools::findExecutable(QString::fromLatin1(name));
        if (!path.isEmpty())
            return path;
    }
    const QFileInfo fetched(programDir() + u'/' + programName());
    if (fetched.isFile() && fetched.isExecutable())
        return fetched.absoluteFilePath();
    return {};
}

void Whisper::setExecutable(const QString &path)
{
    QSettings().setValue(QStringLiteral("interview/whisper"), path);
}

QString Whisper::installCommand()
{
#if defined(Q_OS_MACOS)
    return QStringLiteral("brew install whisper.cpp");
#elif defined(Q_OS_FREEBSD)
    return QStringLiteral("sudo pkg install whisper.cpp");
#elif defined(Q_OS_LINUX)
    QFile f(qEnvironmentVariable("MIDDEN_OS_RELEASE", QStringLiteral("/etc/os-release")));
    if (!f.open(QIODevice::ReadOnly))
        return {};
    QHash<QString, QString> os;
    for (const QString &line : QString::fromUtf8(f.readAll()).split(u'\n')) {
        QString value = line.section(u'=', 1);
        value.remove(u'"');
        os.insert(line.section(u'=', 0, 0), value);
    }
    const QString id = os.value(QStringLiteral("ID"));
    const QStringList family = (id + u' ' + os.value(QStringLiteral("ID_LIKE"))).split(u' ', Qt::SkipEmptyParts);
    if (family.contains(QLatin1String("arch")))
        return QStringLiteral("sudo pacman -S whisper-cpp");
    // In Debian since 14; its testing and unstable name no version. (Fedora's package has only
    // the library, without the program.)
    const QString version = os.value(QStringLiteral("VERSION_ID"));
    if (id == QLatin1String("debian") && (version.isEmpty() || version.toInt() >= 14))
        return QStringLiteral("sudo apt install whisper.cpp-tools");
#endif
    return {};
}

QUrl Whisper::downloadPage()
{
    return QUrl(QStringLiteral("https://github.com/ggml-org/whisper.cpp/releases"));
}

Whisper::Archive Whisper::programArchive()
{
#ifdef Q_OS_WIN
    // A fixed release, so that the checksum can be known. whisper.cpp publishes its Windows
    // programs with the numbered builds, not with the versions.
    return {QUrl(QStringLiteral("https://github.com/ggml-org/whisper.cpp/releases/download/b5907/whisper-bin-x64.zip")),
            9168428, QByteArrayLiteral("ecca07b277d943e9b9f4712856a144b857271a6b333104e511e1988e80db582b")};
#else
    return {};
#endif
}

QString Whisper::programDir()
{
    return modelsDir() + QStringLiteral("/whisper.cpp");
}

bool Whisper::installProgram(const QString &zip, const QByteArray &sha256, QString *error)
{
    QFile file(zip);
    QCryptographicHash hash(QCryptographicHash::Sha256);
    if (!file.open(QIODevice::ReadOnly) || !hash.addData(&file) || hash.result().toHex() != sha256) {
        *error = tr("The downloaded program is not the one expected, so it was not used. Try again.");
        return false;
    }
    file.close();

    // Beside its final place: a program half unpacked must not be found and used.
    const QString staging = programDir() + QStringLiteral(".part");
    QDir(staging).removeRecursively();
    if (!QDir().mkpath(staging)) {
        *error = tr("Cannot write %1").arg(staging);
        return false;
    }
    const auto fail = [&](const QString &why) {
        QDir(staging).removeRecursively();
        *error = tr("The whisper.cpp program could not be set up: %1").arg(why.trimmed().right(400));
        return false;
    };
#ifdef Q_OS_WIN
    // Part of Windows since 10 version 1803; it reads zip archives.
    const QString tar = qEnvironmentVariable("SystemRoot", QStringLiteral("C:\\Windows")) + QStringLiteral("\\System32\\tar.exe");
    const QStringList wanted{QStringLiteral("*/whisper-cli.exe"), QStringLiteral("*/whisper.dll"), QStringLiteral("*/ggml*.dll")};
#else
    const QString tar = QStringLiteral("bsdtar");
    const QStringList wanted{QStringLiteral("*/whisper-cli")};
#endif
    // Run inside the folder with a plain name: tar does not read every letter a path can have.
    const QString plain = staging + QStringLiteral("/whisper.zip");
    if (!QFile::copy(zip, plain))
        return fail(tr("Cannot write %1").arg(plain));
    QProcess p;
    p.setProcessChannelMode(QProcess::MergedChannels);
    p.setWorkingDirectory(staging);
    p.start(tar, QStringList{QStringLiteral("-xf"), QStringLiteral("whisper.zip"), QStringLiteral("--strip-components"),
                             QStringLiteral("1")} + wanted);
    if (!p.waitForFinished(120000) || p.exitStatus() != QProcess::NormalExit || p.exitCode() != 0)
        return fail(p.error() == QProcess::FailedToStart ? p.errorString() : QString::fromLocal8Bit(p.readAll()));
    QFile::remove(plain);

#ifdef Q_OS_WIN
    // The archive lacks the Visual C++ runtime it needs. MIDDEN runs with the same one, from
    // its own folder, the Store's framework package or Windows: copied from there.
    for (const wchar_t *name : {L"msvcp140.dll", L"vcruntime140.dll", L"vcruntime140_1.dll", L"vcomp140.dll"}) {
        const HMODULE dll = LoadLibraryW(name);
        if (!dll)
            continue; // the try below tells whether it matters
        wchar_t path[32768];
        const DWORD n = GetModuleFileNameW(dll, path, DWORD(std::size(path)));
        QFile::copy(QString::fromWCharArray(path, int(n)), staging + u'/' + QString::fromWCharArray(name));
        FreeLibrary(dll);
    }
    // A missing library is an exit code for us, not a system message box.
    const UINT mode = SetErrorMode(SEM_FAILCRITICALERRORS);
    SetErrorMode(mode | SEM_FAILCRITICALERRORS);
#endif
    QProcess trial;
    trial.setProcessChannelMode(QProcess::MergedChannels);
    trial.start(staging + u'/' + programName(), {QStringLiteral("--help")});
    const bool runs = trial.waitForFinished(60000) && trial.exitStatus() == QProcess::NormalExit && trial.exitCode() == 0;
#ifdef Q_OS_WIN
    SetErrorMode(mode);
#endif
    if (!runs)
        return fail(tr("it does not start on this computer (%1)")
                        .arg(trial.error() == QProcess::UnknownError ? QString::number(uint(trial.exitCode()), 16)
                                                                     : trial.errorString()));

    QDir(programDir()).removeRecursively();
    // A virus scanner may still hold files that were just run.
    for (int i = 0; i < 20; ++i) {
        if (QDir().rename(staging, programDir()))
            return true;
        QThread::msleep(250);
    }
    return fail(tr("Cannot write %1").arg(programDir()));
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

bool Whisper::toWav(const QString &audio, const QString &wav, const std::atomic_bool *cancel, QString *error)
{
    const QString ff = ffmpeg();
    if (ff.isEmpty())
        return decodeWithQt(audio, wav, cancel, error);
    QProcess p;
    p.setProcessChannelMode(QProcess::MergedChannels);
    p.start(ff, {QStringLiteral("-hide_banner"), QStringLiteral("-nostdin"), QStringLiteral("-y"), QStringLiteral("-i"),
                 audio, QStringLiteral("-vn"), QStringLiteral("-ar"), QStringLiteral("16000"), QStringLiteral("-ac"),
                 QStringLiteral("1"), QStringLiteral("-c:a"), QStringLiteral("pcm_s16le"), wav});
    while (!p.waitForFinished(200)) {
        if (cancel && cancel->load()) {
            p.kill();
            p.waitForFinished();
            *error = tr("Transcription cancelled");
            return false;
        }
        if (p.state() == QProcess::NotRunning)
            break;
    }
    if (p.error() == QProcess::FailedToStart || p.exitStatus() != QProcess::NormalExit || p.exitCode() != 0) {
        *error = tr("ffmpeg could not read the recording: %1").arg(QString::fromUtf8(p.readAll()).trimmed().right(400));
        return false;
    }
    return true;
}

bool Whisper::decodeWithQt(const QString &audio, const QString &wav, const std::atomic_bool *cancel, QString *error)
{
    QFile out(wav);
    if (!out.open(QIODevice::WriteOnly)) {
        *error = tr("Cannot write %1").arg(wav);
        return false;
    }
    out.write(QByteArray(44, '\0')); // the header, once the length is known
    QAudioFormat format;
    format.setSampleRate(16000);
    format.setChannelCount(1);
    format.setSampleFormat(QAudioFormat::Int16);
    QAudioDecoder decoder;
    decoder.setAudioFormat(format);
    decoder.setSource(QUrl::fromLocalFile(audio));
    QEventLoop loop;
    bool ok = false;
    QString problem;
    QElapsedTimer quiet; // since the last piece of sound
    quiet.start();
    QObject::connect(&decoder, &QAudioDecoder::bufferReady, &loop, [&] {
        const QAudioBuffer b = decoder.read();
        out.write(b.constData<char>(), b.byteCount());
        quiet.restart();
    });
    QObject::connect(&decoder, &QAudioDecoder::finished, &loop, [&] {
        ok = true;
        loop.quit();
    });
    QObject::connect(&decoder, qOverload<QAudioDecoder::Error>(&QAudioDecoder::error), &loop, [&] {
        problem = decoder.errorString();
        loop.quit();
    });
    QTimer watch;
    QObject::connect(&watch, &QTimer::timeout, &loop, [&] {
        if ((cancel && cancel->load()) || quiet.elapsed() > 60000)
            loop.quit();
    });
    watch.start(200);
    QTimer::singleShot(0, &decoder, &QAudioDecoder::start);
    loop.exec();
    decoder.stop();
    if (cancel && cancel->load()) {
        *error = tr("Transcription cancelled");
        return false;
    }
    const quint32 bytes = quint32(out.size() - 44);
    if (!ok || bytes == 0) {
        *error = tr("The recording could not be read. Installing ffmpeg may help. %1").arg(problem).trimmed();
        return false;
    }
    out.seek(0);
    QDataStream h(&out);
    h.setByteOrder(QDataStream::LittleEndian);
    h.writeRawData("RIFF", 4);
    h << quint32(36 + bytes);
    h.writeRawData("WAVEfmt ", 8);
    h << quint32(16) << quint16(1) << quint16(1) << quint32(16000) << quint32(32000) << quint16(2) << quint16(16);
    h.writeRawData("data", 4);
    h << bytes;
    return true;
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
    report(0, tr("Preparing the recording…"));
    const QString wav = tmp.filePath(QStringLiteral("audio.wav"));
    if (!toWav(audio, wav, cancel, &r.error))
        return r;
    if (cancelled()) {
        r.error = tr("Transcription cancelled");
        return r;
    }
    const QString outBase = tmp.filePath(QStringLiteral("out"));
    // Run in the folder of the recording, with short names: on Windows whisper.cpp cannot open
    // a path with letters outside the system's code page, and the user's name, which every full
    // path here goes through, may have them.
    QString modelName = QFileInfo(modelFile).absoluteFilePath();
#ifdef Q_OS_WIN
    modelName = QDir(tmp.path()).relativeFilePath(modelName);
#endif
    QProcess p;
    p.setProcessChannelMode(QProcess::MergedChannels);
    const int threads = qBound(1, QThread::idealThreadCount() - 1, 16);
    p.setWorkingDirectory(tmp.path());
    p.start(exe, {QStringLiteral("-m"), modelName, QStringLiteral("-f"), QStringLiteral("audio.wav"), QStringLiteral("-l"),
                  language.isEmpty() ? QStringLiteral("auto") : language,
                  QStringLiteral("-t"), QString::number(threads), QStringLiteral("-ojf"), QStringLiteral("-of"), QStringLiteral("out"),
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
