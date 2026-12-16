// SPDX-License-Identifier: MPL-2.0
#pragma once

#include "Transcript.h"

#include <QCoreApplication>
#include <QList>
#include <QString>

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
        QString url() const;
    };

    static QList<Model> catalogue();
    static Model model(const QString &id);
    static QString recommendedModel() { return QStringLiteral("large-v3-turbo-q5_0"); }
    // Models live outside projects: AppDataLocation/models (MIDDEN_MODELS_DIR overrides).
    static QString modelsDir();
    static QString modelPath(const Model &m);
    static bool isInstalled(const QString &id);
    static QStringList installedModels();

    // whisper-cli (or an older name); MIDDEN_WHISPER overrides.
    static QString executable();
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
    // Blocking; run it off the GUI thread. progress(percent 0-100, stage text).
    static Result transcribe(const QString &audio, const QString &modelFile, const QString &language,
                             const std::function<void(int, const QString &)> &progress = {},
                             const std::atomic_bool *cancel = nullptr);
    // Length of a recording in ms (via ffmpeg), 0 if unknown.
    static qint64 duration(const QString &audio);
};
