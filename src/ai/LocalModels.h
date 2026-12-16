// SPDX-License-Identifier: MPL-2.0
#pragma once

#include "interviews/ModelsDialog.h"

#include <QHash>
#include <QJsonObject>
#include <QObject>
#include <QPointer>
#include <QVector>

#include <functional>

class QNetworkAccessManager;
class QProcess;

// Language models that run on this computer with llama.cpp's llama-server (MIT),
// started as a separate program on a local port. Nothing is sent anywhere else:
// there is no setting for an online service.
class LocalModels : public QObject
{
    Q_OBJECT
public:
    enum Role { Embedding, Chat };
    struct Model {
        QString id;
        QString file;
        QString url;
        qint64 bytes = 0;
        int memoryMb = 0;
        Role role = Chat;
        QString note;
        QString queryPrefix; // embedding models: put before a question, not before passages
        QString suffix;      // embedding models: put after every text
    };

    static QList<Model> catalogue();
    static Model model(const QString &id);
    static QString modelPath(const Model &m);
    static bool isInstalled(const QString &id);
    // The model used for a role: the user's choice, else the first installed one.
    static QString chosen(Role role);
    static void choose(Role role, const QString &id);
    static QString hardwareProblem(const Model &m);
    static ModelCatalogue modelsCatalogue();
    // llama-server; MIDDEN_LLAMA_SERVER overrides.
    static QString executable();
    // MIDDEN_AI_URL: an OpenAI-compatible server already running on this computer, for both roles (tests).
    static QString fixedUrl();

    explicit LocalModels(QObject *parent = nullptr);
    ~LocalModels() override;

    // Empty when the role can be used; otherwise what is missing, in plain words.
    QString unavailable(Role role) const;
    // The name vectors are stored under: changing the model starts the vectors afresh.
    QString modelName(Role role) const;

    using EmbedDone = std::function<void(const QList<QVector<float>> &vectors, const QString &error)>;
    using ChatDone = std::function<void(const QJsonObject &reply, const QString &error)>;
    // `asQuery`: the text is a question rather than a passage.
    void embed(const QStringList &texts, bool asQuery, const EmbedDone &done);
    // A chat completion; the request's "messages" and options as llama-server takes them.
    void chat(const QJsonObject &request, const ChatDone &done);
    void stop();
    bool isStarting(Role role) const;

signals:
    void status(const QString &text);

private:
    struct Server {
        QPointer<QProcess> process;
        QString model;
        int port = 0;
        bool ready = false;
        QList<std::function<void(const QString &baseUrl, const QString &error)>> waiting;
    };
    void withServer(Role role, const std::function<void(const QString &baseUrl, const QString &error)> &then);
    void poll(Role role, int attempt);
    void finishWaiting(Role role, const QString &error);
    void post(const QString &url, const QJsonObject &body, int timeoutMs,
              const std::function<void(const QJsonObject &, const QString &)> &done);

    QNetworkAccessManager *m_net;
    QHash<int, Server> m_servers;
};
