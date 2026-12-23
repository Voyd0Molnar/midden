// SPDX-License-Identifier: MPL-2.0
// Stage 5: search and AI. Polish endings, the index, search by meaning and
// asking the sources, where nothing but words from the source files may be shown.
#include "ai/AskSources.h"
#include "ai/LocalModels.h"
#include "app/MainWindow.h"
#include "editor/Editor.h"
#include "project/Project.h"
#include "project/ProjectData.h"
#include "search/SearchIndex.h"
#include "search/SearchPanel.h"
#include "search/Words.h"
#include "sources/SourceView.h"

#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QPainter>
#include <QPdfWriter>
#include <QScopeGuard>
#include <QLocale>
#include <QPlainTextEdit>
#include <QRegularExpression>
#include <QSettings>
#include <QStandardPaths>
#include <QSignalSpy>
#include <QTcpServer>
#include <QTcpSocket>
#include <QTemporaryDir>
#include <QTest>

namespace {

void writeFile(const QString &path, const QString &text)
{
    QDir().mkpath(QFileInfo(path).absolutePath());
    QFile f(path);
    QVERIFY(f.open(QIODevice::WriteOnly));
    f.write(text.toUtf8());
}

// The PDF beside the text file: one page per form feed of the text.
void writePdf(const QString &path, const QString &text)
{
    QPdfWriter w(path);
    w.setResolution(72);
    w.setPageSize(QPageSize(QPageSize::A5));
    QPainter p(&w);
    QFont f(QStringLiteral("DejaVu Serif"));
    f.setPixelSize(10);
    p.setFont(f);
    const QStringList pages = text.split(u'\f');
    for (int i = 0; i < pages.size(); ++i) {
        if (i > 0)
            w.newPage();
        p.drawText(QRect(36, 36, 348, 500), Qt::TextWordWrap, pages.at(i));
    }
}

QString readFile(const QString &path)
{
    QFile f(path);
    return f.open(QIODevice::ReadOnly) ? QString::fromUtf8(f.readAll()) : QString();
}

const QString kBook = QStringLiteral(
    "Wstęp\n\nKsiążka opisuje pracę w fabryce włókienniczej.\n"
    "\fRozdział pierwszy\n\nRobotnice mówiły, że praca w zakładzie dawała im dumę. Dzię-\nki pracy czuły się potrzebne.\n\n"
    "Źródło tej dumy leżało we wspólnocie wydziału.\n"
    "\fRozdział drugi\n\nZwolnienia przyszły nagle; nikt się ich nie spodziewał.\n");

const QString kTranscript = QStringLiteral(
    "[00:00:00.0 Badaczka] Dzień dobry, opowie Pani o pracy?\n"
    "[00:00:04.0 Anna] Pracowałam w fabryce przez dwadzieścia lat.\n"
    "[00:00:09.0 Anna] Bałam się, że nas wszystkich zwolnią.\n");

// An OpenAI-compatible stand-in for llama-server: embeddings from letters of the
// words, and a "model" that points at one real passage (with its own spacing)
// and makes one quotation up.
class FakeServer : public QTcpServer
{
public:
    QStringList chatRequests;
    int embeddingCalls = 0;
    explicit FakeServer(QObject *parent = nullptr)
        : QTcpServer(parent)
    {
        connect(this, &QTcpServer::newConnection, this, [this] {
            while (QTcpSocket *s = nextPendingConnection()) {
                auto buffer = std::make_shared<QByteArray>();
                connect(s, &QTcpSocket::readyRead, s, [this, s, buffer] {
                    buffer->append(s->readAll());
                    const qsizetype head = buffer->indexOf("\r\n\r\n");
                    if (head < 0)
                        return;
                    static const QRegularExpression len(QStringLiteral("Content-Length: (\\d+)"),
                                                        QRegularExpression::CaseInsensitiveOption);
                    const auto m = len.match(QString::fromLatin1(buffer->left(head)));
                    const qsizetype bodyLength = m.hasMatch() ? m.captured(1).toLongLong() : 0;
                    if (buffer->size() < head + 4 + bodyLength)
                        return;
                    const QByteArray firstLine = buffer->left(buffer->indexOf("\r\n"));
                    const QByteArray body = buffer->mid(head + 4, bodyLength);
                    buffer->clear();
                    const QByteArray reply = answer(firstLine, QJsonDocument::fromJson(body).object());
                    s->write("HTTP/1.1 200 OK\r\nContent-Type: application/json\r\nConnection: close\r\nContent-Length: "
                             + QByteArray::number(reply.size()) + "\r\n\r\n" + reply);
                    s->disconnectFromHost();
                });
                connect(s, &QTcpSocket::disconnected, s, &QObject::deleteLater);
            }
        });
    }

    static QJsonArray vectorOf(const QString &text)
    {
        QList<double> v(48, 0.0);
        for (const Words::Token &t : Words::tokens(text, QStringLiteral("pl")))
            v[qHash(t.stem.left(4), 1) % 48] += 1;
        QJsonArray a;
        for (double x : v)
            a.append(x);
        return a;
    }

    QByteArray answer(const QByteArray &line, const QJsonObject &req)
    {
        if (line.contains("/v1/embeddings")) {
            ++embeddingCalls;
            QJsonArray data;
            const QJsonArray input = req.value(QStringLiteral("input")).toArray();
            for (int i = 0; i < input.size(); ++i)
                data.append(QJsonObject{{"index", i}, {"embedding", vectorOf(input.at(i).toString())}});
            return QJsonDocument(QJsonObject{{"data", data}}).toJson(QJsonDocument::Compact);
        }
        const QString user = req.value("messages").toArray().at(1).toObject().value("content").toString();
        chatRequests << user;
        // The passage about the workers' pride (passages with equal scores come in
        // any order, so it is found by its words, not by its number): its first
        // eight words, spaced and cased a little differently.
        int number = 1;
        QString passage;
        for (int n = 1; n <= 8; ++n) {
            const qsizetype at = user.indexOf(QStringLiteral("[%1] (").arg(n));
            if (at < 0)
                break;
            const QString text = user.mid(user.indexOf(u'\n', at) + 1).section(u'\n', 0, 0);
            if (n == 1 || text.contains(QStringLiteral("Robotnice"))) {
                number = n;
                passage = text;
            }
            if (text.contains(QStringLiteral("Robotnice")))
                break;
        }
        const QStringList words = passage.split(u' ', Qt::SkipEmptyParts);
        const QString real = words.mid(0, 8).join(QStringLiteral("  "));
        const QString misplaced = words.mid(1, 7).join(u' ');
        const QJsonArray quotes{QJsonObject{{"passage", number}, {"quote", real}},
                                QJsonObject{{"passage", number}, {"quote", "Robotnice kochały swoich kierowników bezgranicznie."}},
                                QJsonObject{{"passage", 9}, {"quote", misplaced}}};
        const QString content = QString::fromUtf8(QJsonDocument(QJsonObject{{"quotes", quotes}}).toJson(QJsonDocument::Compact));
        return QJsonDocument(QJsonObject{{"choices", QJsonArray{QJsonObject{{"message", QJsonObject{{"content", content}}}}}}})
            .toJson(QJsonDocument::Compact);
    }
};

} // namespace

class TestSearch : public QObject
{
    Q_OBJECT

private slots:
    void initTestCase()
    {
        QStandardPaths::setTestModeEnabled(true);
        // Choices of models must not reach the user's real settings.
        QSettings::setDefaultFormat(QSettings::IniFormat);
        QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, m_settings.path());
    }

    void words()
    {
        const QString pl = QStringLiteral("pl");
        auto stemOf = [&](const QString &w) { return Words::tokens(w, pl).value(0).stem; };
        if (Words::canStem(pl)) {
            QCOMPARE(stemOf(QStringLiteral("robotnicami")), stemOf(QStringLiteral("robotnice")));
            QCOMPARE(stemOf(QStringLiteral("pracy")), stemOf(QStringLiteral("pracą")));
        } else {
            qWarning("This Snowball has no Polish stemmer (it came in 3.1): queries match word beginnings");
            QCOMPARE(stemOf(QStringLiteral("robotnicami")), QStringLiteral("robotnicami"));
        }
        QVERIFY(Words::canStem(QStringLiteral("en")));
        QCOMPARE(Words::fold(QStringLiteral("Łódź")), QStringLiteral("lodz"));
        QCOMPARE(Words::snowballName(QStringLiteral("zh_CN")), QString());
        QCOMPARE(Words::snowballName(QStringLiteral("da")), QStringLiteral("danish"));
        // Offsets point into the text.
        const QString text = QStringLiteral("Robotnice — mówiły: praca!");
        for (const Words::Token &t : Words::tokens(text, pl))
            QVERIFY(text.mid(t.start, t.end - t.start).at(0).isLetter());
        // Chinese and Japanese: pairs of characters.
        const QList<Words::Token> zh = Words::tokens(QStringLiteral("工人的工作时间"), QStringLiteral("zh_CN"));
        QCOMPARE(zh.size(), 6);
        QCOMPARE(zh.first().stem, QStringLiteral("工人"));
        QVERIFY(zh.first().cjk);
        // Queries.
        const Words::Query q = Words::parseQuery(QStringLiteral("fabryce \"wspólnocie wydziału\""), pl);
        QCOMPARE(q.terms.size(), 2);
        QVERIFY(q.matches(stemOf(QStringLiteral("fabryki")))); // a shorter prefix in inflected languages
        QVERIFY(q.match().contains(QStringLiteral(" AND ")));
        QVERIFY(q.match(true).contains(QStringLiteral(" OR ")));
        QVERIFY(q.terms.at(1).phrase);
        QVERIFY(Words::parseQuery(QStringLiteral("  ,, "), pl).isEmpty());
        QCOMPARE(Words::withoutStopWords(QStringLiteral("Czego bała się Anna podczas strajku?"), pl).simplified(),
                 QStringLiteral("bała Anna strajku?"));
    }

    void cutting()
    {
        const QList<SearchIndex::Piece> book = SearchIndex::cutSource(kBook, 10);
        QVERIFY(book.size() >= 5);
        QCOMPARE(book.first().page, 11); // PDF page 1 printed as 11
        QCOMPARE(book.last().page, 13);
        for (const SearchIndex::Piece &p : book) {
            const QString piece = kBook.mid(p.start, p.end - p.start);
            QVERIFY(!piece.contains(u'\f'));
            QCOMPARE(piece, piece.trimmed());
        }
        const QList<SearchIndex::Piece> talk = SearchIndex::cutTranscript(kTranscript);
        QCOMPARE(talk.size(), 3);
        QCOMPARE(talk.at(1).time, 4000);
        QCOMPARE(kTranscript.mid(talk.at(1).start, talk.at(1).end - talk.at(1).start),
                 QStringLiteral("Pracowałam w fabryce przez dwadzieścia lat."));
        // Long paragraphs are cut at sentence ends.
        QString longText;
        for (int i = 0; i < 40; ++i)
            longText += QStringLiteral("To jest zdanie numer %1 o pracy w fabryce. ").arg(i);
        const QList<SearchIndex::Piece> pieces = SearchIndex::cutText(longText);
        QVERIFY(pieces.size() >= 2);
        for (const SearchIndex::Piece &p : pieces) {
            QVERIFY(p.end - p.start <= 900);
            QVERIFY(longText.mid(p.start, p.end - p.start).endsWith(u'.'));
        }
        // Not inside a citation or a link: "p. 2" there is no sentence end.
        QString cited;
        for (int i = 0; i < 40; ++i)
            cited += QStringLiteral("Zdanie %1 cytuje książkę „o pracy w fabryce” [@ksiazka, s. %1] i wniosek "
                                    "[[w/praca-daje-sens. Druga część|sens pracy. Dalej]]. ").arg(i);
        for (const SearchIndex::Piece &p : SearchIndex::cutText(cited)) {
            const QString piece = cited.mid(p.start, p.end - p.start);
            QVERIFY2(piece.startsWith(QStringLiteral("Zdanie")), qPrintable(piece.left(40)));
            QVERIFY(p.end - p.start <= 900);
        }
        // Chinese: cut after 。 (no space follows it), never before a closing mark.
        QString chinese;
        for (int i = 0; i < 60; ++i)
            chinese += QStringLiteral("孟子曰：“人性之善也，犹水之就下也。”人无有不善，水无有不下。");
        const QList<SearchIndex::Piece> zh = SearchIndex::cutText(chinese);
        QVERIFY(zh.size() >= 2);
        for (const SearchIndex::Piece &p : zh) {
            const QString piece = chinese.mid(p.start, p.end - p.start);
            QVERIFY2(piece.startsWith(QStringLiteral("孟子")) || piece.startsWith(QStringLiteral("人无")), qPrintable(piece.left(10)));
            QVERIFY(piece.endsWith(u'。') || piece.endsWith(u'”'));
            QVERIFY(p.end - p.start <= 900);
        }
    }

    void indexAndSearch()
    {
        QTemporaryDir dir;
        const QString root = dir.path();
        writeFile(root + "/sources/ksiazka.txt", kBook);
        writeFile(root + "/sources/W03.txt", kTranscript);
        writeFile(root + "/text/rozdzial.md", "# Rozdział\n\nPraca dawała sens.\n\nZwolnienia zmieniły wszystko.\n");
        SearchIndex::Input in;
        in.root = root;
        in.language = QStringLiteral("pl");
        ProjectData::Source book;
        book.key = QStringLiteral("ksiazka");
        book.kind = QStringLiteral("pdf");
        book.textFile = QStringLiteral("sources/ksiazka.txt");
        book.pageShift = 10;
        ProjectData::Source talk;
        talk.key = QStringLiteral("W03");
        talk.kind = QStringLiteral("interview");
        talk.textFile = QStringLiteral("sources/W03.txt");
        talk.language = QStringLiteral("pl");
        in.sources = {book, talk};
        in.claims = {{QStringLiteral("duma"), QStringLiteral("Praca była źródłem dumy")}};
        SearchIndex::Stats st;
        QVERIFY(SearchIndex::update(in, &st));
        QCOMPARE(st.files, 3);
        QVERIFY(st.chunks >= 10);

        SearchIndex idx(root);
        idx.setLanguage(QStringLiteral("pl"));
        // Any form finds every form.
        QList<SearchIndex::Hit> hits = idx.search(QStringLiteral("pracą"));
        QSet<int> kinds;
        for (const SearchIndex::Hit &h : hits) {
            kinds.insert(h.chunk.kind);
            QVERIFY(!h.marks.isEmpty());
            // The chunk is exactly the file's text.
            if (!h.chunk.path.startsWith(u'#'))
                QCOMPARE(readFile(root + u'/' + h.chunk.path).mid(h.chunk.start, h.chunk.end - h.chunk.start), h.chunk.text);
        }
        QCOMPARE(kinds, QSet<int>({SearchIndex::Source, SearchIndex::Interview, SearchIndex::Text, SearchIndex::Claim}));
        // Without diacritics, and across a hyphenated line end the page number is right.
        hits = idx.search(QStringLiteral("zrodlo dumy"), SearchIndex::Source);
        QCOMPARE(hits.size(), 1);
        QCOMPARE(hits.first().chunk.page, 12);
        // All words must occur; a phrase as written.
        QCOMPARE(idx.search(QStringLiteral("zwolnienia nagle")).size(), 1);
        QCOMPARE(idx.search(QStringLiteral("\"nagle przyszły\"")).size(), 0);
        QCOMPARE(idx.search(QStringLiteral("\"przyszły nagle\"")).size(), 1);
        // Kinds.
        hits = idx.search(QStringLiteral("fabryce"), SearchIndex::Interview);
        QCOMPARE(hits.size(), 1);
        QCOMPARE(hits.first().chunk.time, 4000);
        QCOMPARE(hits.first().chunk.ref, QStringLiteral("W03"));
        // A question: any of its words, short ones left out.
        QVERIFY(idx.searchAny(QStringLiteral("Czy zwolnienia były nagłe?")).size() >= 2);

        // Only changed files are read again; removed files leave.
        QTest::qWait(20);
        writeFile(root + "/text/rozdzial.md", "# Rozdział\n\nStrajk dał poczucie sprawczości.\n");
        QVERIFY(SearchIndex::update(in, &st));
        QCOMPARE(st.files, 1);
        QCOMPARE(idx.search(QStringLiteral("sprawczość")).size(), 1);
        QCOMPARE(idx.search(QStringLiteral("sens"), SearchIndex::Text).size(), 0);
        QFile::remove(root + "/text/rozdzial.md");
        QVERIFY(SearchIndex::update(in, &st));
        QCOMPARE(st.removed, 1);
        QCOMPARE(idx.search(QStringLiteral("sprawczość")).size(), 0);
        // Conclusions follow their texts.
        in.claims = {{QStringLiteral("duma"), QStringLiteral("Wspólnota dawała siłę")}};
        QVERIFY(SearchIndex::update(in, &st));
        QCOMPARE(idx.search(QStringLiteral("siła"), SearchIndex::Claim).size(), 1);

        // Vectors: nearest by cosine, fused with the words.
        const QList<SearchIndex::Chunk> todo = idx.chunksWithoutVector(QStringLiteral("m"), SearchIndex::All, 1000);
        QCOMPARE(todo.size(), idx.chunkCount());
        QList<qint64> ids;
        QList<QVector<float>> vectors;
        for (const SearchIndex::Chunk &c : todo) {
            ids << c.id;
            QVector<float> v;
            for (const QJsonValue &x : FakeServer::vectorOf(c.text))
                v << float(x.toDouble());
            vectors << v;
        }
        QVERIFY(idx.storeVectors(QStringLiteral("m"), ids, vectors));
        QCOMPARE(idx.vectorCount(QStringLiteral("m")), idx.chunkCount());
        QVERIFY(idx.chunksWithoutVector(QStringLiteral("m")).isEmpty());
        QVector<float> q;
        for (const QJsonValue &x : FakeServer::vectorOf(QStringLiteral("Bałam się, że nas zwolnią")))
            q << float(x.toDouble());
        const auto near = idx.nearest(QStringLiteral("m"), q, SearchIndex::All, 3);
        QCOMPARE(near.size(), 3);
        QVERIFY(near.first().second >= near.last().second);
        QVERIFY(idx.chunk(near.first().first).text.contains(QStringLiteral("zwolnią")));
        SearchIndex::Hit a, b, c;
        a.chunk.id = 1;
        b.chunk.id = 2;
        c.chunk.id = 3;
        const QList<SearchIndex::Hit> fused = SearchIndex::fuse({a, b}, {b, c}, 10);
        QCOMPARE(fused.first().chunk.id, 2); // high in both lists
        QCOMPARE(fused.size(), 3);
    }

    void locateQuotes()
    {
        const QString passage = QStringLiteral("Robotnice mówiły, że „praca w zakładzie” dawała im dumę. Dzię-\nki pracy czuły się\n potrzebne.");
        int s = 0, e = 0;
        QVERIFY(AskSources::locate(passage, QStringLiteral("dawała im dumę"), &s, &e));
        QCOMPARE(passage.mid(s, e - s), QStringLiteral("dawała im dumę"));
        // Spacing, line breaks, hyphenation, quotation marks and case do not count...
        QVERIFY(AskSources::locate(passage, QStringLiteral("dzięki pracy czuły się potrzebne"), &s, &e));
        QCOMPARE(passage.mid(s, e - s), QStringLiteral("Dzię-\nki pracy czuły się\n potrzebne"));
        QVERIFY(AskSources::locate(passage, QStringLiteral("\"praca w zakładzie\" dawała"), &s, &e));
        QCOMPARE(passage.mid(s, e - s), QStringLiteral("„praca w zakładzie” dawała"));
        QVERIFY(AskSources::locate(passage, QStringLiteral("„Robotnice mówiły, że…"), &s, &e));
        QCOMPARE(passage.mid(s, e - s), QStringLiteral("Robotnice mówiły, że"));
        // ...but other words do: a paraphrase, a translation, a gap.
        QVERIFY(!AskSources::locate(passage, QStringLiteral("praca dawała robotnicom dumę"), &s, &e));
        QVERIFY(!AskSources::locate(passage, QStringLiteral("work gave them pride"), &s, &e));
        QVERIFY(!AskSources::locate(passage, QStringLiteral("Robotnice mówiły ... potrzebne"), &s, &e));
        QVERIFY(!AskSources::locate(passage, QStringLiteral("dumę"), &s, &e)); // too short to be a quotation

        // Chinese and Japanese have no spaces: a line break is nothing, for the model and for the search.
        const QString mengzi = QStringLiteral("孟子曰：“水信无分于东西，\n无分于上下乎？今\n夫水：搏而跃之，可使过颡。”");
        QVERIFY(AskSources::locate(mengzi, QStringLiteral("无分于东西，无分于上下乎？今夫水"), &s, &e));
        QCOMPARE(mengzi.mid(s, e - s), QStringLiteral("无分于东西，\n无分于上下乎？今\n夫水"));
        QVERIFY(AskSources::locate(mengzi, QStringLiteral("无分于东西， 无分于上下乎"), &s, &e));
        QVERIFY(!AskSources::locate(mengzi, QStringLiteral("无分于东西，亦无分于上下乎"), &s, &e));
        const QString asked = QString::fromUtf8(QJsonDocument(AskSources::request(QStringLiteral("?"),
            {{mengzi, QStringLiteral("m")}, {QStringLiteral("two\nwords"), QStringLiteral("w")}})).toJson());
        QVERIFY(asked.contains(QStringLiteral("乎？今夫水")) && asked.contains(QStringLiteral("two words")));

        const QJsonObject req = AskSources::request(QStringLiteral("Co dawała praca?"), {{passage, QStringLiteral("k, s. 3")}});
        QVERIFY(req.value("response_format").toObject().contains("json_schema"));
        QCOMPARE(req.value("reasoning_format").toString(), QStringLiteral("none")); // else the answer can come back empty
        QCOMPARE(req.value("temperature").toInt(), 0);
        const QJsonObject reply{{"choices", QJsonArray{QJsonObject{{"message", QJsonObject{
            {"content", "```json\n{\"quotes\":[{\"passage\":1,\"quote\":\"dawała im dumę\"},{\"passage\":0,\"quote\":\"x\"}]}\n```"}}}}}}};
        QString error;
        const QList<AskSources::Pointer> pointers = AskSources::parseReply(reply, &error);
        QVERIFY(error.isEmpty());
        QCOMPARE(pointers.size(), 1); // passage 0 does not exist (numbers start at 1)
        QCOMPARE(pointers.first().passage, 0);
        AskSources::parseReply(QJsonObject{{"choices", QJsonArray{QJsonObject{{"message", QJsonObject{{"content", "Praca dawała dumę."}}}}}}}, &error);
        QVERIFY(!error.isEmpty());
    }

    void languageModelsCatalogue()
    {
        QTemporaryDir models;
        qputenv("MIDDEN_MODELS_DIR", models.path().toUtf8());
        QVERIFY(LocalModels::chosen(LocalModels::Chat).isEmpty());
        const LocalModels::Model small = LocalModels::model(QStringLiteral("ministral-3-3b"));
        QVERIFY(small.url.startsWith(QLatin1String("https://huggingface.co/mistralai/")));
        QCOMPARE(small.role, LocalModels::Chat);
        writeFile(LocalModels::modelPath(small), QStringLiteral("fake"));
        QCOMPARE(LocalModels::chosen(LocalModels::Chat), small.id);
        QVERIFY(LocalModels::chosen(LocalModels::Embedding).isEmpty());
        // A model of the other kind is never used for a role.
        LocalModels::choose(LocalModels::Chat, QStringLiteral("qwen3-embedding-0.6b"));
        QCOMPARE(LocalModels::chosen(LocalModels::Chat), small.id);
        qputenv("MIDDEN_MEMORY_MB", "1000");
        QVERIFY(LocalModels::hardwareProblem(LocalModels::model(QStringLiteral("inkling-2-mini"))).contains(QStringLiteral("too weak")));
        qunsetenv("MIDDEN_MEMORY_MB");
        const ModelCatalogue cat = LocalModels::modelsCatalogue();
        QCOMPARE(cat.models.size(), LocalModels::catalogue().size());
        QVERIFY(cat.use && cat.inUse);
        qunsetenv("MIDDEN_MODELS_DIR");
    }

    void llamaServerReportsABrokenModel()
    {
        if (LocalModels::executable().isEmpty())
            QSKIP("llama.cpp is not installed");
        QTemporaryDir models;
        qputenv("MIDDEN_MODELS_DIR", models.path().toUtf8());
        writeFile(LocalModels::modelPath(LocalModels::model(QStringLiteral("ministral-3-3b"))), QStringLiteral("fake"));
        LocalModels local;
        QVERIFY(local.unavailable(LocalModels::Chat).isEmpty());
        QVERIFY(!local.unavailable(LocalModels::Embedding).isEmpty()); // no embedding model
        QString error;
        bool done = false;
        local.chat(AskSources::request(QStringLiteral("?"), {}), [&](const QJsonObject &, const QString &e) {
            error = e;
            done = true;
        });
        QTRY_VERIFY_WITH_TIMEOUT(done, 30000);
        QVERIFY2(error.contains(QStringLiteral("llama.cpp")), qPrintable(error));
        qunsetenv("MIDDEN_MODELS_DIR");
    }

    void searchAndAskInTheWindow()
    {
        FakeServer server;
        QVERIFY(server.listen(QHostAddress::LocalHost, 0));
        qputenv("MIDDEN_AI_URL", QStringLiteral("http://127.0.0.1:%1").arg(server.serverPort()).toUtf8());
        qputenv("MIDDEN_AI_MODEL", "fake");

        QTemporaryDir dir;
        QString first, error;
        QVERIFY2(Project::create(dir.path(), &error, &first), qPrintable(error));
        writeFile(dir.filePath("sources/ksiazka.txt"), kBook);
        writePdf(dir.filePath("sources/ksiazka.pdf"), kBook);
        // The project takes the system's language when it opens; the texts here are Polish
        // whatever the machine running the tests (build machines run in English or C).
        const QLocale before;
        QLocale::setDefault(QLocale(QLocale::Polish, QLocale::Poland));
        const auto restore = qScopeGuard([&] { QLocale::setDefault(before); });
        MainWindow w;
        w.resize(1400, 900);
        QVERIFY(w.openProject(dir.path(), first));
        w.show();
        ProjectData *data = w.data();
        ProjectData::Source book;
        book.key = QStringLiteral("ksiazka");
        book.kind = QStringLiteral("pdf");
        book.file = QStringLiteral("sources/ksiazka.pdf");
        book.textFile = QStringLiteral("sources/ksiazka.txt");
        book.pageShift = 10;
        book.pageCount = 3;
        QVERIFY(data->saveSource(book));
        QTRY_VERIFY_WITH_TIMEOUT(!w.isIndexing() && w.searchIndex()->chunkCount() >= 5, 8000);

        // Words.
        SearchPanel *panel = w.searchPanel();
        w.showSearch();
        QVERIFY(panel->isVisible());
        // With nothing typed, the note about indexing goes away once it is done.
        const QString statusBefore = panel->statusText();
        w.updateSearchIndex();
        QVERIFY(!panel->statusText().isEmpty());
        QTRY_VERIFY_WITH_TIMEOUT(!w.isIndexing(), 8000);
        QVERIFY2(panel->statusText() == statusBefore, qPrintable(panel->statusText() + QStringLiteral(" / ") + statusBefore));
        QSignalSpy searched(panel, &SearchPanel::searched);
        panel->setQuery(QStringLiteral("zwolnienie"));
        panel->search();
        QCOMPARE(panel->results().size(), 1);
        QCOMPARE(panel->results().first().chunk.page, 13);
        QVERIFY(panel->results().first().html.contains(QStringLiteral("Zwolnienia")));
        // A result opens its page with the words selected.
        emit panel->activated(panel->results().first().chunk, panel->results().first().start, panel->results().first().end);
        QCOMPARE(w.sourceView()->currentKey(), QStringLiteral("ksiazka"));

        // By meaning: passages get vectors, then the search uses them.
        panel->setByMeaning(true);
        QTRY_VERIFY_WITH_TIMEOUT(w.searchIndex()->vectorCount(QStringLiteral("fake")) == w.searchIndex()->chunkCount(), 8000);
        QVERIFY(server.embeddingCalls > 0);
        searched.clear();
        panel->setQuery(QStringLiteral("strach przed utratą pracy"));
        panel->search();
        QTRY_VERIFY_WITH_TIMEOUT(searched.count() > 0 && !panel->statusText().contains(QStringLiteral("Searching")), 8000);
        QVERIFY(!panel->results().isEmpty());

        // Asking: only words from the source file are shown.
        QSignalSpy answered(panel, &SearchPanel::answered);
        panel->setQuery(QStringLiteral("Co dawała robotnicom praca w zakładzie?"));
        panel->ask();
        QTRY_COMPARE_WITH_TIMEOUT(answered.count(), 1, 8000);
        QCOMPARE(server.chatRequests.size(), 1);
        QVERIFY(server.chatRequests.first().contains(QStringLiteral("dawała im dumę")));
        // The made-up quotation is left out; real words under a wrong number are shown where they are.
        QCOMPARE(panel->results().size(), 2);
        QCOMPARE(panel->results().last().chunk.id, panel->results().first().chunk.id);
        QVERIFY2(panel->statusText().contains(QStringLiteral("1 pointer")), qPrintable(panel->statusText()));
        const QString file = readFile(dir.filePath("sources/ksiazka.txt"));
        for (const SearchPanel::Result &r : panel->results()) {
            QVERIFY(r.answer);
            const QString shown = file.mid(r.start, r.end - r.start);
            QVERIFY(!shown.isEmpty());
            QVERIFY(file.contains(shown));
            QVERIFY(!r.html.contains(QStringLiteral("kochały")));
        }
        // The answer becomes a quotation with its page.
        QVERIFY(w.openFile(first));
        QTextCursor end(w.editor()->document());
        end.movePosition(QTextCursor::End);
        w.editor()->setTextCursor(end);
        const SearchPanel::Result r = panel->results().first();
        emit panel->quoteRequested(r.chunk, r.start, r.end);
        QVERIFY2(w.editor()->toPlainText().contains(QStringLiteral("[@ksiazka, ")), qPrintable(w.editor()->toPlainText()));
        QVERIFY2(w.editor()->toPlainText().contains(QStringLiteral("12]")), qPrintable(w.editor()->toPlainText().right(300)));
        QCOMPARE(data->fragments(QStringLiteral("ksiazka")).size(), 1);
        QCOMPARE(data->fragments(QStringLiteral("ksiazka")).first().page, 12);

        qunsetenv("MIDDEN_AI_URL");
        qunsetenv("MIDDEN_AI_MODEL");
    }

private:
    QTemporaryDir m_settings;
};

QTEST_MAIN(TestSearch)
#include "test_search.moc"
