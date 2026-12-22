// SPDX-License-Identifier: MPL-2.0
#pragma once

#include "Transcript.h"

#include <QCoreApplication>
#include <QList>
#include <QString>
#include <QStringList>
#include <QUrl>

#include <atomic>
#include <functional>

// Local speech recognition with whisper.cpp (MIT), run as a separate program.
// Nothing leaves the computer.
class Whisper
{
    Q_DECLARE_TR_FUNCTIONS(Whisper)
public:
    struct Model {
        QString id;      // "large-v3-turbo-q5_0"
        QString file;    // "ggml-large-v3-turbo-q5_0.bin"
        qint64 bytes = 0;
        int memoryMb = 0; // roughly what whisper.cpp needs to run it
        QString note;
        bool englishOnly = false;
        QString url() const;
    };

    static QList<Model> catalogue();
    static Model model(const QString &id);
    // The best model this computer can run at a sensible speed.
    static QString recommendedModel();
    // The model used when none is named: the one chosen under Speech models, else the
    // recommended one, else what is there. Empty when none is installed or none knows the language.
    static QString defaultModel(const QString &language = QString());
    static void chooseModel(const QString &id);
    // Models live outside projects: AppDataLocation/models (MIDDEN_MODELS_DIR overrides).
    static QString modelsDir();
    static QString modelPath(const Model &m);
    static bool isInstalled(const QString &id);
    static QStringList installedModels();

    // What can be a recording: file name endings, and the same for a file dialog.
    static const QStringList &recordingSuffixes();
    static bool isRecording(const QString &path);
    static QString recordingPatterns();

    // whisper-cli (or an older name): MIDDEN_WHISPER, then the one pointed at, then the usual places.
    static QString executable();
    static void setExecutable(const QString &path);
    // How to get whisper-cli here: a command for the terminal, empty when the system has no package.
    static QString installCommand();
    static QUrl downloadPage();

    // The whisper.cpp program for a system without a package of it (Windows): one published
    // archive, known by its checksum. Its url is empty elsewhere.
    struct Archive {
        QUrl url;
        qint64 bytes = 0;
        QByteArray sha256; // hex
    };
    static Archive programArchive();
    // Where MIDDEN keeps the program it fetched; executable() looks there last.
    static QString programDir();
    // Checks the archive, unpacks the program from it and tries it. The program appears in
    // programDir() only when it runs; `zip` is left alone. Slow: not for the window's thread.
    static bool installProgram(const QString &zip, const QByteArray &sha256, QString *error);
    static QString ffmpeg();
    static qint64 availableMemoryMb();
    // Empty if this computer can run the model; otherwise a plain explanation.
    static QString hardwareProblem(const Model &m);
    static QString languageCode(const QString &textLanguage); // "zh_CN" -> "zh"

    struct Result {
        bool ok = false;
        QString error;
        Transcript::Recognised recognised;
    };
    // Blocking; run it off the GUI thread. An empty language is recognised from the recording.
    // progress(percent 0-100, stage text).
    static Result transcribe(const QString &audio, const QString &modelFile, const QString &language,
                             const std::function<void(int, const QString &)> &progress = {},
                             const std::atomic_bool *cancel = nullptr);
    // Any recording to 16 kHz mono WAV: with ffmpeg, or without it by Qt's own decoder.
    static bool toWav(const QString &audio, const QString &wav, const std::atomic_bool *cancel, QString *error);
    static bool decodeWithQt(const QString &audio, const QString &wav, const std::atomic_bool *cancel, QString *error);
    // Length of a recording in ms (via ffmpeg), 0 if unknown.
    static qint64 duration(const QString &audio);
};
