// SPDX-License-Identifier: MPL-2.0
#include "LocalModels.h"

#include "Tools.h"
#include "interviews/Whisper.h"

#include <QCoreApplication>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QProcess>
#include <QSettings>
#include <QStandardPaths>
#include <QTcpServer>
#include <QTimer>

#if defined(Q_OS_LINUX)
#include <csignal>
#include <sys/prctl.h>
#elif defined(Q_OS_FREEBSD)
#include <csignal>
#include <sys/procctl.h>
#elif defined(Q_OS_WIN)
#define NOMINMAX
#include <windows.h>
#endif

namespace {
// A model takes gigabytes of memory: its server must not outlive MIDDEN when MIDDEN is killed
// or crashes. (macOS has no such call; there only a normal exit stops the server.)
void endWithUs(QProcess *process)
{
#if defined(Q_OS_LINUX)
    process->setChildProcessModifier([] { prctl(PR_SET_PDEATHSIG, SIGTERM); });
#elif defined(Q_OS_FREEBSD)
    process->setChildProcessModifier([] {
        int signal = SIGTERM;
        procctl(P_PID, 0, PROC_PDEATHSIG_CTL, &signal);
    });
#elif defined(Q_OS_WIN)
    // Windows closes the job with our last handle to it and ends what is inside.
    static const HANDLE job = [] {
        const HANDLE j = CreateJobObjectW(nullptr, nullptr);
        JOBOBJECT_EXTENDED_LIMIT_INFORMATION limits = {};
        limits.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
        if (j)
            SetInformationJobObject(j, JobObjectExtendedLimitInformation, &limits, sizeof(limits));
        return j;
    }();
    QObject::connect(process, &QProcess::started, process, [process] {
        const HANDLE h = OpenProcess(PROCESS_SET_QUOTA | PROCESS_TERMINATE, FALSE, DWORD(process->processId()));
        if (h && job)
            AssignProcessToJobObject(job, h);
        if (h)
            CloseHandle(h);
    });
#else
    Q_UNUSED(process)
#endif
}

const char *settingKey(LocalModels::Role role)
{
    return role == LocalModels::Embedding ? "ai/embeddingModel" : "ai/chatModel";
}
} // namespace

QList<LocalModels::Model> LocalModels::catalogue()
{
    const QString hf = QStringLiteral("https://huggingface.co/%1/resolve/main/%2");
    QList<Model> list;
    auto add = [&](const QString &id, const QString &repo, const QString &file, qint64 bytes, int memoryMb, Role role,
                   const QString &note, const QString &prefix = {}, const QString &suffix = {}) {
        list.append({id, file, hf.arg(repo, file), bytes, memoryMb, role, note, prefix, suffix});
    };
    add(QStringLiteral("qwen3-embedding-0.6b"), QStringLiteral("Qwen/Qwen3-Embedding-0.6B-GGUF"),
        QStringLiteral("Qwen3-Embedding-0.6B-Q8_0.gguf"), 639150592, 1000, Embedding,
        tr("Recommended for searching by meaning; many languages, Polish included. Apache 2.0, Qwen team"),
        QStringLiteral("Instruct: Given a question, retrieve passages of the sources that answer it\nQuery: "),
        QStringLiteral("<|endoftext|>"));
    add(QStringLiteral("bge-m3"), QStringLiteral("gpustack/bge-m3-GGUF"), QStringLiteral("bge-m3-Q4_K_M.gguf"), 437778496,
        800, Embedding, tr("Smaller, many languages. MIT, BAAI"));
    add(QStringLiteral("ministral-3-8b"), QStringLiteral("mistralai/Ministral-3-8B-Instruct-2512-GGUF"),
        QStringLiteral("Ministral-3-8B-Instruct-2512-Q4_K_M.gguf"), 5198911904, 6600, Chat,
        tr("Recommended for pointing at fragments; many European languages. Apache 2.0, Mistral AI"));
    add(QStringLiteral("inkling-2-mini"), QStringLiteral("unsloth/Inkling-2-Mini-GGUF"),
        QStringLiteral("Inkling-2-Mini-UD-IQ3_XXS.gguf"), 11663310784, 13000, Chat,
        tr("The most precise, for computers with a lot of memory; quick for its size. Apache 2.0, Thinking Machines Lab"));
    add(QStringLiteral("qwen3-4b-instruct"), QStringLiteral("unsloth/Qwen3-4B-Instruct-2507-GGUF"),
        QStringLiteral("Qwen3-4B-Instruct-2507-Q4_K_M.gguf"), 2497281120, 3800, Chat,
        tr("Many languages, Chinese and Japanese included. Apache 2.0, Qwen team"));
    add(QStringLiteral("ministral-3-3b"), QStringLiteral("mistralai/Ministral-3-3B-Instruct-2512-GGUF"),
        QStringLiteral("Ministral-3-3B-Instruct-2512-Q4_K_M.gguf"), 2147023008, 3300, Chat,
        tr("For weaker computers; points at fragments less precisely. Apache 2.0, Mistral AI"));
    return list;
}

LocalModels::Model LocalModels::model(const QString &id)
{
    for (const Model &m : catalogue())
        if (m.id == id)
            return m;
    return {};
}

QString LocalModels::modelPath(const Model &m)
{
    return Whisper::modelsDir() + u'/' + m.file;
}

bool LocalModels::isInstalled(const QString &id)
{
    const Model m = model(id);
    return !m.id.isEmpty() && QFileInfo(modelPath(m)).size() > 0;
}

QString LocalModels::chosen(Role role)
{
    const QString set = QSettings().value(QLatin1String(settingKey(role))).toString();
    if (!set.isEmpty() && isInstalled(set) && model(set).role == role)
        return set;
    for (const Model &m : catalogue())
        if (m.role == role && isInstalled(m.id))
            return m.id;
    return {};
}

void LocalModels::choose(Role role, const QString &id)
{
    QSettings().setValue(QLatin1String(settingKey(role)), id);
}

QString LocalModels::hardwareProblem(const Model &m)
{
    const qint64 free = Whisper::availableMemoryMb();
    if (free >= 0 && free < m.memoryMb + 300)
        return tr("Your computer is too weak for the %1 model right now: it needs about %2 MB of free memory and "
                  "%3 MB are free. Close other programs or choose a smaller model. MIDDEN does not offer an online "
                  "service instead: the cloud is just some company's computer, and your sources would leave yours.")
            .arg(m.id).arg(m.memoryMb).arg(free);
    return {};
}

ModelCatalogue LocalModels::modelsCatalogue()
{
    ModelCatalogue c;
    c.title = tr("Language models");
    c.intro = tr("Searching by meaning and pointing at fragments run on this computer with llama.cpp. A model is "
                 "downloaded once from huggingface.co and used for all projects. The model never writes text of "
                 "its own into your work: it only points at passages of your sources, and MIDDEN shows only "
                 "what is really there.");
    c.dir = Whisper::modelsDir();
    c.recommended = QStringLiteral("qwen3-embedding-0.6b");
    for (const Model &m : catalogue())
        c.models.append({m.id, m.file, m.url, m.bytes, m.memoryMb, m.note,
                         m.role == Embedding ? tr("search by meaning") : tr("pointing at fragments")});
    c.hardwareProblem = [](const ModelCatalogue::Entry &e) { return hardwareProblem(model(e.id)); };
    c.inUse = [](const ModelCatalogue::Entry &e) { return chosen(model(e.id).role) == e.id; };
    c.use = [](const ModelCatalogue::Entry &e) { choose(model(e.id).role, e.id); };
    return c;
}

QString LocalModels::executable()
{
    const QByteArray env = qgetenv("MIDDEN_LLAMA_SERVER");
    if (!env.isEmpty())
        return QString::fromLocal8Bit(env);
    return Tools::findExecutable(QStringLiteral("llama-server"));
}

QString LocalModels::fixedUrl()
{
    return qEnvironmentVariable("MIDDEN_AI_URL");
}

LocalModels::LocalModels(QObject *parent)
    : QObject(parent)
    , m_net(new QNetworkAccessManager(this))
{
}

LocalModels::~LocalModels()
{
    stop();
}

QString LocalModels::unavailable(Role role) const
{
    if (!fixedUrl().isEmpty())
        return {};
    if (executable().isEmpty())
        return tr("llama.cpp is not installed (the llama-server program).");
    if (chosen(role).isEmpty())
        return role == Embedding ? tr("No model for searching by meaning yet: download one in Search → Language models…")
                                 : tr("No model for pointing at fragments yet: download one in Search → Language models…");
    return {};
}

QString LocalModels::modelName(Role role) const
{
    if (!fixedUrl().isEmpty())
        return qEnvironmentVariable("MIDDEN_AI_MODEL", QStringLiteral("local"));
    return chosen(role);
}

bool LocalModels::isStarting(Role role) const
{
    const auto it = m_servers.constFind(role);
    return it != m_servers.cend() && it->process && !it->ready;
}

void LocalModels::stop()
{
    for (Server &s : m_servers) {
        if (s.process) {
            s.process->disconnect(this);
            s.process->terminate();
            if (!s.process->waitForFinished(3000))
                s.process->kill();
            s.process->waitForFinished(1000);
            delete s.process;
        }
        for (const auto &w : s.waiting)
            w(QString(), tr("Stopped"));
    }
    m_servers.clear();
}

void LocalModels::withServer(Role role, const std::function<void(const QString &, const QString &)> &then)
{
    if (!fixedUrl().isEmpty()) {
        then(fixedUrl(), QString());
        return;
    }
    const QString problem = unavailable(role);
    if (!problem.isEmpty()) {
        then(QString(), problem);
        return;
    }
    const QString wanted = chosen(role);
    Server &s = m_servers[role];
    if (s.process && s.model == wanted) {
        if (s.ready)
            then(QStringLiteral("http://127.0.0.1:%1").arg(s.port), QString());
        else
            s.waiting << then;
        return;
    }
    if (s.process) { // another model was chosen meanwhile
        s.process->disconnect(this);
        s.process->kill();
        s.process->waitForFinished(2000);
        delete s.process;
    }
    // A free port on this computer only.
    QTcpServer probe;
    probe.listen(QHostAddress::LocalHost, 0);
    s.port = probe.serverPort();
    probe.close();
    s.model = wanted;
    s.ready = false;
    s.waiting = {then};
    const Model m = model(wanted);
    QStringList args = {QStringLiteral("-m"), modelPath(m), QStringLiteral("--host"), QStringLiteral("127.0.0.1"),
                        QStringLiteral("--port"), QString::number(s.port)};
    // No --threads: llama.cpp takes one for each core by itself. With one for almost every
    // hardware thread the answer nearly stops as soon as other programs are busy too.
    if (role == Embedding)
        args << QStringLiteral("--embedding") << QStringLiteral("-c") << QStringLiteral("4096") << QStringLiteral("-b")
             << QStringLiteral("2048") << QStringLiteral("-ub") << QStringLiteral("2048");
    else
        args << QStringLiteral("-c") << QStringLiteral("8192") << QStringLiteral("--jinja");
    s.process = new QProcess(this);
    s.process->setProcessChannelMode(QProcess::MergedChannels);
    endWithUs(s.process);
    QProcess *proc = s.process;
    connect(proc, &QProcess::finished, this, [this, role, proc](int code) {
        auto it = m_servers.find(role);
        if (it == m_servers.end() || it->process != proc)
            return;
        const QString tail = QString::fromLocal8Bit(proc->readAll()).trimmed().right(400);
        it->ready = false;
        proc->deleteLater();
        it->process = nullptr;
        finishWaiting(role, tr("llama.cpp stopped (%1): %2").arg(code).arg(tail));
    });
    emit status(role == Embedding ? tr("Starting the model for searching by meaning…")
                                  : tr("Starting the model for pointing at fragments…"));
    proc->start(executable(), args);
    QTimer::singleShot(400, this, [this, role] { poll(role, 0); });
}

void LocalModels::poll(Role role, int attempt)
{
    auto it = m_servers.find(role);
    if (it == m_servers.end() || !it->process)
        return;
    QNetworkRequest req(QUrl(QStringLiteral("http://127.0.0.1:%1/health").arg(it->port)));
    QNetworkReply *reply = m_net->get(req);
    connect(reply, &QNetworkReply::finished, this, [this, role, attempt, reply] {
        reply->deleteLater();
        auto it = m_servers.find(role);
        if (it == m_servers.end() || !it->process)
            return;
        if (reply->error() == QNetworkReply::NoError) {
            it->ready = true;
            emit status(QString());
            finishWaiting(role, QString());
            return;
        }
        // Loading a large model from disk takes a while.
        if (attempt > 600) {
            finishWaiting(role, tr("llama.cpp did not start in time"));
            return;
        }
        QTimer::singleShot(500, this, [this, role, attempt] { poll(role, attempt + 1); });
    });
}

void LocalModels::finishWaiting(Role role, const QString &error)
{
    auto it = m_servers.find(role);
    if (it == m_servers.end())
        return;
    const auto waiting = std::exchange(it->waiting, {});
    const QString url = error.isEmpty() ? QStringLiteral("http://127.0.0.1:%1").arg(it->port) : QString();
    for (const auto &w : waiting)
        w(url, error);
}

void LocalModels::post(const QString &url, const QJsonObject &body, int timeoutMs,
                       const std::function<void(const QJsonObject &, const QString &)> &done)
{
    QNetworkRequest req{QUrl(url)};
    req.setHeader(QNetworkRequest::ContentTypeHeader, QStringLiteral("application/json"));
    req.setTransferTimeout(timeoutMs);
    QNetworkReply *reply = m_net->post(req, QJsonDocument(body).toJson(QJsonDocument::Compact));
    connect(reply, &QNetworkReply::finished, this, [reply, done] {
        reply->deleteLater();
        const QByteArray data = reply->readAll();
        QJsonParseError pe;
        const QJsonDocument doc = QJsonDocument::fromJson(data, &pe);
        if (reply->error() != QNetworkReply::NoError) {
            QString message = doc.object().value(QStringLiteral("error")).toObject().value(QStringLiteral("message")).toString();
            done({}, message.isEmpty() ? reply->errorString() : message);
            return;
        }
        if (pe.error != QJsonParseError::NoError || !doc.isObject()) {
            done({}, tr("The model's answer could not be read"));
            return;
        }
        done(doc.object(), QString());
    });
}

void LocalModels::embed(const QStringList &texts, bool asQuery, const EmbedDone &done)
{
    withServer(Embedding, [this, texts, asQuery, done](const QString &base, const QString &error) {
        if (!error.isEmpty()) {
            done({}, error);
            return;
        }
        const Model m = model(chosen(Embedding));
        QJsonArray input;
        for (const QString &t : texts)
            input.append((asQuery ? m.queryPrefix : QString()) + t + m.suffix);
        QJsonObject body{{QStringLiteral("input"), input}, {QStringLiteral("model"), modelName(Embedding)}};
        post(base + QStringLiteral("/v1/embeddings"), body, 300000, [done, n = texts.size()](const QJsonObject &o, const QString &err) {
            if (!err.isEmpty()) {
                done({}, err);
                return;
            }
            QList<QVector<float>> vectors(n);
            const QJsonArray data = o.value(QStringLiteral("data")).toArray();
            for (const QJsonValue &v : data) {
                const QJsonObject item = v.toObject();
                const int index = item.value(QStringLiteral("index")).toInt(-1);
                if (index < 0 || index >= n)
                    continue;
                const QJsonArray e = item.value(QStringLiteral("embedding")).toArray();
                QVector<float> vec;
                vec.reserve(e.size());
                for (const QJsonValue &x : e)
                    vec << float(x.toDouble());
                vectors[index] = vec;
            }
            for (const QVector<float> &v : vectors)
                if (v.isEmpty()) {
                    done({}, tr("The model returned no vector for some passages"));
                    return;
                }
            done(vectors, QString());
        });
    });
}

void LocalModels::chat(const QJsonObject &request, const ChatDone &done)
{
    withServer(Chat, [this, request, done](const QString &base, const QString &error) {
        if (!error.isEmpty()) {
            done({}, error);
            return;
        }
        QJsonObject body = request;
        body.insert(QStringLiteral("model"), modelName(Chat));
        post(base + QStringLiteral("/v1/chat/completions"), body, 900000, done);
    });
}
