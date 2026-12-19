// SPDX-License-Identifier: MPL-2.0
// Zotero and a reviewed DOCX: the two ways the work meets the tools it lives among.
#include "app/MainWindow.h"
#include "editor/Editor.h"
#include "project/Project.h"
#include "project/ProjectData.h"
#include "review/Remarks.h"
#include "review/RemarksPanel.h"
#include "sources/Bibliography.h"
#include "sources/Zotero.h"
#include "Tools.h"

#include <QFile>
#include <QFileInfo>
#include <QTimer>
#include <QMessageBox>
#include <QApplication>
#include <QJsonArray>
#include <QJsonDocument>
#include <QCheckBox>
#include <QListWidget>
#include <QProcess>
#include <QPushButton>
#include <QSignalSpy>
#include <QTcpServer>
#include <QTcpSocket>
#include <QTemporaryDir>
#include <QElapsedTimer>
#include <QRandomGenerator>
#include <QStyle>
#include <QStyleOptionViewItem>
#include <QTest>

namespace {

QJsonObject zoteroBook()
{
    return QJsonDocument::fromJson(R"({
        "key": "ABCD1234", "itemType": "book", "title": "Writing Culture",
        "creators": [{"creatorType": "editor", "firstName": "James", "lastName": "Clifford"},
                     {"creatorType": "editor", "firstName": "George E.", "lastName": "Marcus"}],
        "date": "1986", "publisher": "University of California Press", "place": "Berkeley",
        "ISBN": "978-0-520-05729-0", "extra": ""})").object();
}

QJsonObject zoteroArticle()
{
    return QJsonDocument::fromJson(R"({
        "key": "EFGH5678", "itemType": "journalArticle", "title": "Thick Description",
        "creators": [{"creatorType": "author", "firstName": "Clifford", "lastName": "Geertz"}],
        "date": "March 1973", "publicationTitle": "The Interpretation of Cultures", "volume": "3",
        "issue": "2", "pages": "3-30", "DOI": "10.1000/xyz", "extra": "Citation Key: geertz1973thick"})").object();
}

// A tiny HTTP server answering like Zotero's local API, or with a given status.
class FakeZotero : public QTcpServer
{
public:
    int status = 200;
    QByteArray body;
    QString lastPath;
    FakeZotero()
    {
        connect(this, &QTcpServer::newConnection, this, [this] {
            QTcpSocket *s = nextPendingConnection();
            connect(s, &QTcpSocket::readyRead, s, [this, s] {
                const QByteArray request = s->readAll();
                lastPath = QString::fromUtf8(request.split(' ').value(1));
                const QByteArray reason = status == 200 ? "OK" : "Error";
                s->write("HTTP/1.1 " + QByteArray::number(status) + ' ' + reason + "\r\nContent-Type: application/json\r\n"
                         "Content-Length: " + QByteArray::number(body.size()) + "\r\nConnection: close\r\n\r\n" + body);
                s->disconnectFromHost();
            });
        });
        listen(QHostAddress::LocalHost);
    }
    QString url() const { return QStringLiteral("http://127.0.0.1:%1").arg(serverPort()); }
};

QString makeDocx(const QString &dir, const QString &markdown)
{
    const QString md = dir + QStringLiteral("/review.md"), docx = dir + QStringLiteral("/review.docx");
    QFile f(md);
    if (!f.open(QIODevice::WriteOnly))
        return {};
    f.write(markdown.toUtf8());
    f.close();
    QProcess p;
    p.start(Tools::pandoc(), {md, QStringLiteral("-o"), docx});
    return p.waitForFinished(60000) && p.exitCode() == 0 ? docx : QString();
}

const char *kReviewed =
    "# Wstęp\n\nRozum nie służy [wcale]{.deletion author=\"Promotor\" date=\"2026-12-01T10:00:00Z\"} "
    "szczęściu[ ani wygodzie]{.insertion author=\"Promotor\" date=\"2026-12-01T10:00:00Z\"}. Wola jest "
    "[Dlaczego?]{.comment-start id=\"1\" author=\"Promotor\" date=\"2026-12-01T10:00:00Z\"}dobra[]{.comment-end id=\"1\"}"
    " (Kant 1785, s. 3).\n\nDruga wola jest dobra też tutaj.\n";
const char *kChapter =
    "# Wstęp\n\nRozum nie służy *wcale* szczęściu. Wola jest dobra [@kant1785, s. 3].\n\nDruga wola jest dobra też tutaj.\n";

// The author's own text of the chapters reviewed in tests/data/word-review.docx, split in
// two files, with a decoy third one that shares words but not their surroundings.
const char *kTeren =
    "# Teren i tekst\n\nAntropolog wraca z *terenu* z notatkami i nagraniami [@geertz1973, s. 9].\n\n"
    "Opis gęsty nie *zawsze* oddziela fakty od interpretacji.\n";
const char *kPisanie =
    "# Pisanie\n\nDziennikarz pisze szybciej.\n\nFilozof pyta, co to znaczy. Potem pyta jeszcze raz.\n";
const char *kDecoy =
    "# Wabik\n\nKażdy dziennikarz pisze szybciej, gdy zna temat. Opis gęsty nie zawsze bywa potrzebny.\n";

QString wordFixture()
{
    return QStringLiteral(MIDDEN_TEST_DATA "/word-review.docx");
}

QList<Remarks::Chapter> wordChapters()
{
    return {{QStringLiteral("text/01-teren.md"), QString::fromUtf8(kTeren)},
            {QStringLiteral("text/02-pisanie.md"), QString::fromUtf8(kPisanie)},
            {QStringLiteral("text/03-wabik.md"), QString::fromUtf8(kDecoy)}};
}

QString spanOf(const QList<Remarks::Chapter> &chapters, const Remarks::Place &p)
{
    for (const auto &c : chapters)
        if (c.file == p.file)
            return c.text.mid(p.start, p.end - p.start);
    return QStringLiteral("<no file>");
}

// Applies the tracked changes in the given order to the chapters, as the window does.
QList<Remarks::Chapter> applyAll(QList<Remarks::Chapter> chapters, const QList<ProjectData::Remark> &remarks)
{
    for (const auto &r : remarks) {
        const Remarks::Place place = Remarks::locate(r, chapters);
        for (auto &c : chapters)
            if (c.file == place.file) {
                const Remarks::Edit edit = Remarks::editFor(c.text, r, place);
                if (edit.position >= 0)
                    c.text.replace(edit.position, edit.length, edit.text);
            }
    }
    return chapters;
}

QJsonObject str(const QString &s) { return QJsonObject{{QStringLiteral("t"), QStringLiteral("Str")}, {QStringLiteral("c"), s}}; }
QJsonObject space() { return QJsonObject{{QStringLiteral("t"), QStringLiteral("Space")}}; }
QJsonObject spanOfClass(const QString &cls, const QJsonArray &attrs, const QJsonArray &content)
{
    return QJsonObject{{QStringLiteral("t"), QStringLiteral("Span")},
                       {QStringLiteral("c"), QJsonArray{QJsonArray{QString(), QJsonArray{cls}, attrs}, content}}};
}

} // namespace

class TestReview : public QObject
{
    Q_OBJECT
private slots:
    void zoteroItemBecomesBibtex()
    {
        const Bibliography::Entry book = Zotero::toEntry(zoteroBook(), {});
        QCOMPARE(book.type, QStringLiteral("book"));
        QCOMPARE(book.key, QStringLiteral("clifford1986"));
        QCOMPARE(book.field(QStringLiteral("editor")), QStringLiteral("Clifford, James and Marcus, George E."));
        QCOMPARE(book.field(QStringLiteral("address")), QStringLiteral("Berkeley"));
        QCOMPARE(book.field(QStringLiteral("year")), QStringLiteral("1986"));
        QCOMPARE(Zotero::toEntry(zoteroBook(), {QStringLiteral("clifford1986")}).key, QStringLiteral("clifford1986a"));

        const Bibliography::Entry article = Zotero::toEntry(zoteroArticle(), {});
        QCOMPARE(article.key, QStringLiteral("geertz1973thick")); // Better BibTeX's key from Extra
        QCOMPARE(article.type, QStringLiteral("article"));
        QCOMPARE(article.field(QStringLiteral("author")), QStringLiteral("Geertz, Clifford"));
        QCOMPARE(article.field(QStringLiteral("journal")), QStringLiteral("The Interpretation of Cultures"));
        QCOMPARE(article.field(QStringLiteral("number")), QStringLiteral("2"));
        QCOMPARE(article.field(QStringLiteral("year")), QStringLiteral("1973"));
        QCOMPARE(article.field(QStringLiteral("doi")), QStringLiteral("10.1000/xyz"));
    }

    void ownBibliographyWinsOverZotero()
    {
        Bibliography b;
        QTemporaryDir dir;
        QFile own(dir.filePath(QStringLiteral("bibliography.bib"))), zot(dir.filePath(QStringLiteral("zotero.bib")));
        QVERIFY(own.open(QIODevice::WriteOnly) && zot.open(QIODevice::WriteOnly));
        own.write("@book{k, title={Mine}, year={2000}}\n");
        zot.write("@book{k, title={Theirs}, year={2000}}\n@book{z, title={Only Zotero}, year={2001}}\n");
        own.close();
        zot.close();
        QVERIFY(b.load(QStringList{own.fileName(), zot.fileName()}));
        QCOMPARE(b.size(), 2);
        QCOMPARE(b.entry(QStringLiteral("k")).field(QStringLiteral("title")), QStringLiteral("Mine"));
        QCOMPARE(b.findKey(QStringLiteral("only zotero!"), QStringLiteral("2001")), QStringLiteral("z"));
        QCOMPARE(b.findKey(QStringLiteral("Only Zotero"), QStringLiteral("1999")), QString());
    }

    void searchesTheLocalApi()
    {
        FakeZotero server;
        qputenv("MIDDEN_ZOTERO_URL", server.url().toUtf8());
        QJsonArray items;
        items << QJsonObject{{QStringLiteral("key"), QStringLiteral("ABCD1234")}, {QStringLiteral("data"), zoteroBook()}};
        items << QJsonObject{{QStringLiteral("key"), QStringLiteral("N1")},
                             {QStringLiteral("data"), QJsonObject{{QStringLiteral("itemType"), QStringLiteral("note")}}}};
        server.body = QJsonDocument(items).toJson();
        Zotero z;
        QSignalSpy found(&z, &Zotero::found);
        z.search(QStringLiteral("writing culture"));
        QVERIFY(found.wait(5000));
        const auto list = found.at(0).at(0).value<QList<Zotero::Item>>();
        QCOMPARE(list.size(), 1); // the note is left out
        QCOMPARE(list.at(0).label(), QStringLiteral("Clifford & Marcus 1986"));
        QVERIFY(server.lastPath.startsWith(QStringLiteral("/api/users/0/items/top?")));
        QVERIFY(server.lastPath.contains(QStringLiteral("q=writing")));

        // The local API switched off in Zotero's settings: say where to switch it on.
        server.status = 403;
        server.body = "Local API is not enabled";
        QSignalSpy failed(&z, &Zotero::failed);
        z.search(QStringLiteral("x"));
        QVERIFY(failed.wait(5000));
        QVERIFY(failed.at(0).at(0).toString().contains(QStringLiteral("Advanced")));

        // Zotero not running.
        server.close();
        z.search(QStringLiteral("x"));
        QVERIFY(failed.wait(9000));
        QVERIFY(failed.at(1).at(0).toString().contains(QStringLiteral("not running")));
        qunsetenv("MIDDEN_ZOTERO_URL");
    }

    void citingFromZoteroAddsTheEntryOnce()
    {
        QTemporaryDir dir;
        const QString root = dir.filePath(QStringLiteral("Terenowe"));
        QString error, first;
        QVERIFY2(Project::create(root, &error, &first), qPrintable(error));
        {
            QFile zot(root + QStringLiteral("/zotero.bib"));
            QVERIFY(zot.open(QIODevice::WriteOnly));
            zot.write("@article{geertz1973thick, title={Thick Description}, author={Geertz, Clifford}, year={1973}}\n");
        }
        MainWindow w;
        QVERIFY(w.openProject(root, first));
        w.editor()->setPlainText(QString());
        QCOMPARE(w.citeZoteroItem(zoteroBook()), QStringLiteral("clifford1986"));
        QCOMPARE(w.citeZoteroItem(zoteroBook()), QStringLiteral("clifford1986")); // not added twice
        // Already in zotero.bib under Better BibTeX's key: cited with it, nothing added.
        QCOMPARE(w.citeZoteroItem(zoteroArticle()), QStringLiteral("geertz1973thick"));
        QCOMPARE(w.editor()->toPlainText(), QStringLiteral("[@clifford1986][@clifford1986][@geertz1973thick]"));
        QFile bib(root + QStringLiteral("/bibliography.bib"));
        QVERIFY(bib.open(QIODevice::ReadOnly));
        const QString text = QString::fromUtf8(bib.readAll());
        QCOMPARE(text.count(QStringLiteral("@book{clifford1986,")), 1);
        QVERIFY(!text.contains(QStringLiteral("geertz")));
    }

    void readsCommentsAndTrackedChanges()
    {
        if (Tools::pandoc().isEmpty())
            QSKIP("pandoc is not installed");
        QTemporaryDir dir;
        const QString docx = makeDocx(dir.path(), QString::fromUtf8(kReviewed));
        QVERIFY(!docx.isEmpty());
        QString error;
        const QList<ProjectData::Remark> list = Remarks::readDocx(docx, &error);
        QVERIFY2(error.isEmpty(), qPrintable(error));
        QCOMPARE(list.size(), 3);
        QCOMPARE(list.at(0).kind, QStringLiteral("deletion"));
        QCOMPARE(list.at(0).anchor, QStringLiteral("wcale"));
        QCOMPARE(list.at(0).author, QStringLiteral("Promotor"));
        QCOMPARE(list.at(0).date, QStringLiteral("2026-12-01"));
        QCOMPARE(list.at(1).kind, QStringLiteral("insertion"));
        QCOMPARE(list.at(1).body, QStringLiteral("ani wygodzie"));
        QVERIFY(list.at(1).before.endsWith(QStringLiteral("szczęściu")));
        QCOMPARE(list.at(2).kind, QStringLiteral("comment"));
        QCOMPARE(list.at(2).body, QStringLiteral("Dlaczego?"));
        QCOMPARE(list.at(2).anchor, QStringLiteral("dobra"));
        QVERIFY(list.at(2).after.startsWith(QStringLiteral("(Kant 1785")));

        // Found in the Markdown despite the emphasis and the citation printed differently;
        // the words around tell the two "dobra" apart.
        const QList<Remarks::Chapter> chapters{{QStringLiteral("text/01.md"), QString::fromUtf8(kChapter)}};
        const QString chapter = QString::fromUtf8(kChapter);
        const Remarks::Place del = Remarks::locate(list.at(0), chapters);
        QCOMPARE(chapter.mid(del.start, del.end - del.start), QStringLiteral("*wcale*")); // marks and all
        const Remarks::Place comment = Remarks::locate(list.at(2), chapters);
        QCOMPARE(comment.start, int(chapter.indexOf(QStringLiteral("dobra"))));
        const Remarks::Place ins = Remarks::locate(list.at(1), chapters);
        QCOMPARE(ins.start, int(chapter.indexOf(QStringLiteral("szczęściu")) + QStringLiteral("szczęściu").size()));
        QCOMPARE(Remarks::locate(list.at(1), {{QStringLiteral("x.md"), QStringLiteral("Zupełnie inny tekst.")}}).found(),
                 false);
    }

    void deletingAParenthesisTakesItsCommas()
    {
        ProjectData::Remark r;
        r.kind = QStringLiteral("deletion");
        r.anchor = QStringLiteral(", wychowany na teorii ewolucji,");
        r.before = QStringLiteral("Współczesny czytelnik");
        r.after = QStringLiteral("może tę przesłankę odrzucić.");
        const QString text = QStringLiteral("Współczesny czytelnik, wychowany na teorii ewolucji, może tę przesłankę odrzucić.");
        const Remarks::Place place = Remarks::locate(r, {{QStringLiteral("a.md"), text}});
        QCOMPARE(text.mid(place.start, place.end - place.start), QStringLiteral(", wychowany na teorii ewolucji,"));
        const Remarks::Edit edit = Remarks::editFor(text, r, place);
        QCOMPARE(QString(text).replace(edit.position, edit.length, edit.text),
                 QStringLiteral("Współczesny czytelnik może tę przesłankę odrzucić."));
    }

    // --- Zotero, the edges ---------------------------------------------------------

    void zoteroEntriesOfEveryShape()
    {
        auto parse = [](const char *json) { return QJsonDocument::fromJson(json).object(); };
        // Nothing but a title: still a usable key, and no empty fields written.
        const auto bare = Zotero::toEntry(parse("{\"itemType\":\"document\",\"title\":\"Bez autora\"}"), {});
        QCOMPARE(bare.key, QStringLiteral("source"));
        QCOMPARE(bare.type, QStringLiteral("misc"));
        QVERIFY(!bare.fields.contains(QStringLiteral("author")));
        QVERIFY(!bare.fields.contains(QStringLiteral("year")));
        QVERIFY(!Bibliography::format(bare).contains(QStringLiteral("{}")));
        // An institution as author, in Zotero's one-field form.
        const auto report = Zotero::toEntry(parse("{\"itemType\":\"report\",\"title\":\"Raport\",\"date\":\"2021-05-03\", \"institution\":\"GUS\",\"creators\":[{\"creatorType\":\"author\",\"name\":\"Główny Urząd Statystyczny\"}]}"), {});
        QCOMPARE(report.type, QStringLiteral("report"));
        QCOMPARE(report.field(QStringLiteral("author")), QStringLiteral("{Główny Urząd Statystyczny}")); // one name, braced
        QCOMPARE(report.field(QStringLiteral("institution")), QStringLiteral("GUS"));
        QCOMPARE(report.key, QStringLiteral("statystyczny2021"));
        // A chapter in an edited book, with a translator.
        const auto chapter = Zotero::toEntry(parse("{\"itemType\":\"bookSection\",\"title\":\"Rozdział\",\"bookTitle\":\"Tom zbiorowy\", \"date\":\"1999\",\"pages\":\"10-20\",\"creators\":[{\"creatorType\":\"author\",\"firstName\":\"Anna\",\"lastName\":\"Łęcka\"}, {\"creatorType\":\"editor\",\"firstName\":\"Jan\",\"lastName\":\"Nowak\"},{\"creatorType\":\"translator\",\"firstName\":\"Ewa\",\"lastName\":\"Kot\"}]}"), {});
        QCOMPARE(chapter.type, QStringLiteral("incollection"));
        QCOMPARE(chapter.field(QStringLiteral("booktitle")), QStringLiteral("Tom zbiorowy"));
        QCOMPARE(chapter.field(QStringLiteral("editor")), QStringLiteral("Nowak, Jan"));
        QCOMPARE(chapter.field(QStringLiteral("translator")), QStringLiteral("Kot, Ewa"));
        QCOMPARE(chapter.key, QStringLiteral("lecka1999")); // Ł folded to l
        QVERIFY(!chapter.fields.contains(QStringLiteral("journal")));
        // A thesis and a web page.
        QCOMPARE(Zotero::toEntry(parse("{\"itemType\":\"thesis\",\"title\":\"T\",\"university\":\"UW\"}"), {}).field(QStringLiteral("school")),
                 QStringLiteral("UW"));
        const auto web = Zotero::toEntry(parse("{\"itemType\":\"webpage\",\"title\":\"W\",\"websiteTitle\":\"Portal\",\"url\":\"https://example.org/a\"}"), {});
        QCOMPARE(web.type, QStringLiteral("online"));
        QCOMPARE(web.field(QStringLiteral("organization")), QStringLiteral("Portal"));
        QCOMPARE(web.field(QStringLiteral("url")), QStringLiteral("https://example.org/a"));
        // Zotero's own citation key field, and Better BibTeX's line among other Extra lines.
        QCOMPARE(Zotero::toEntry(parse("{\"itemType\":\"book\",\"title\":\"X\",\"citationKey\":\"own2020\"}"), {}).key, QStringLiteral("own2020"));
        const QJsonObject withExtra{{QStringLiteral("itemType"), QStringLiteral("book")}, {QStringLiteral("title"), QStringLiteral("X")},
                                    {QStringLiteral("extra"), QStringLiteral("tex.note: x\nCitation Key: bbt2020\nPMID: 1")}};
        QCOMPARE(Zotero::toEntry(withExtra, {}).key, QStringLiteral("bbt2020"));
        // A citation key already taken by something else falls back to author+year.
        QCOMPARE(Zotero::toEntry(parse("{\"itemType\":\"book\",\"title\":\"X\",\"date\":\"2020\",\"citationKey\":\"own2020\", \"creators\":[{\"creatorType\":\"author\",\"firstName\":\"A\",\"lastName\":\"Bąk\"}]}"), {QStringLiteral("own2020")}).key,
                 QStringLiteral("bak2020"));
        // Braces and quotes in a title survive the round trip through bibliography.bib.
        Bibliography b;
        const QJsonObject odd{{QStringLiteral("itemType"), QStringLiteral("book")}, {QStringLiteral("date"), QStringLiteral("2001")},
                              {QStringLiteral("title"), QStringLiteral("O {klamrach} i \"cudzysłowach\"")}};
        b.parse(Bibliography::format(Zotero::toEntry(odd, {})));
        // Braces in BibTeX protect capitals and are not shown; the quotes stay.
        QCOMPARE(b.entry(QStringLiteral("source2001")).field(QStringLiteral("title")), QStringLiteral("O klamrach i \"cudzysłowach\""));
        // An unbalanced brace in a title must not swallow the entries after it.
        const QJsonObject smile{{QStringLiteral("itemType"), QStringLiteral("book")}, {QStringLiteral("date"), QStringLiteral("2002")},
                                {QStringLiteral("title"), QStringLiteral("Uśmiech :} i {smutek")}};
        Bibliography two;
        two.parse(Bibliography::format(Zotero::toEntry(smile, {})) + Bibliography::format(Zotero::toEntry(zoteroBook(), {})));
        QCOMPARE(two.size(), 2);
        QCOMPARE(two.entry(QStringLiteral("source2002")).field(QStringLiteral("title")), QStringLiteral("Uśmiech : i smutek"));
        QCOMPARE(two.entry(QStringLiteral("clifford1986")).field(QStringLiteral("publisher")), QStringLiteral("University of California Press"));
    }

    void zoteroLabels()
    {
        auto item = [](const char *json) { return Zotero::Item{QString(), QJsonDocument::fromJson(json).object()}; };
        QCOMPARE(item("{\"date\":\"2001\",\"creators\":[{\"creatorType\":\"author\",\"lastName\":\"A\"},{\"creatorType\":\"author\",\"lastName\":\"B\"}, {\"creatorType\":\"author\",\"lastName\":\"C\"}]}").label(), QStringLiteral("A et al. 2001"));
        QCOMPARE(item("{\"date\":\"ca. 1850\"}").label(), QStringLiteral("1850"));
        QCOMPARE(item("{\"creators\":[{\"creatorType\":\"editor\",\"lastName\":\"E\"}]}").label(), QStringLiteral("E"));
    }

    void zoteroErrorsAndRaces()
    {
        FakeZotero server;
        qputenv("MIDDEN_ZOTERO_URL", server.url().toUtf8());
        Zotero z;
        QSignalSpy found(&z, &Zotero::found), failed(&z, &Zotero::failed);
        server.status = 404;
        server.body = "No endpoint found";
        z.search(QStringLiteral("x"));
        QVERIFY(failed.wait(5000));
        QVERIFY(failed.last().at(0).toString().contains(QStringLiteral("Zotero 7")));
        server.status = 200;
        server.body = "<html>not json</html>";
        z.search(QStringLiteral("x"));
        QVERIFY(failed.wait(5000));
        QVERIFY(failed.last().at(0).toString().contains(QStringLiteral("200")));
        server.status = 500;
        server.body = "[]";
        z.search(QStringLiteral("x"));
        QVERIFY(failed.wait(5000));
        QVERIFY(failed.last().at(0).toString().contains(QStringLiteral("500")));
        // Typing fast: only the answer to the last search comes back.
        server.status = 200;
        server.body = "[]";
        found.clear();
        failed.clear();
        for (int i = 0; i < 5; ++i)
            z.search(QStringLiteral("q%1").arg(i));
        QVERIFY(found.wait(5000));
        QTest::qWait(300);
        QCOMPARE(found.size(), 1);
        QCOMPARE(failed.size(), 0);
        QVERIFY(server.lastPath.contains(QStringLiteral("q=q4")));
        qunsetenv("MIDDEN_ZOTERO_URL");
    }

    void zoteroBibIsWatched()
    {
        QTemporaryDir dir;
        const QString root = dir.filePath(QStringLiteral("Teren"));
        QString error, first;
        QVERIFY2(Project::create(root, &error, &first), qPrintable(error));
        MainWindow w;
        QVERIFY(w.openProject(root, first));
        // Better BibTeX writes zotero.bib after the project is open: picked up without reopening.
        {
            QFile zot(root + QStringLiteral("/zotero.bib"));
            QVERIFY(zot.open(QIODevice::WriteOnly));
            zot.write("@book{clifford1986writing, title={Writing Culture}, year={1986}}\n");
        }
        QTRY_VERIFY_WITH_TIMEOUT(w.isCitationKnown(QStringLiteral("clifford1986writing")), 5000);
        w.editor()->setPlainText(QString());
        QCOMPARE(w.citeZoteroItem(zoteroBook()), QStringLiteral("clifford1986writing")); // same title and year
        QFile own(root + QStringLiteral("/bibliography.bib"));
        QVERIFY(!own.exists() || (own.open(QIODevice::ReadOnly) && !own.readAll().contains("Writing Culture")));
        // Better BibTeX rewrites the file (as it does on every change): still known.
        {
            QFile zot(root + QStringLiteral("/zotero.bib"));
            QVERIFY(zot.open(QIODevice::WriteOnly));
            zot.write("@book{clifford1986writing, title={Writing Culture}, year={1986}}\n@book{marcus1998, title={Ethnography through Thick and Thin}, year={1998}}\n");
        }
        QTRY_VERIFY_WITH_TIMEOUT(w.isCitationKnown(QStringLiteral("marcus1998")), 5000);
        QVERIFY(w.isCitationKnown(QStringLiteral("clifford1986writing")));
        // No text open: nothing to cite into.
        MainWindow empty;
        QCOMPARE(empty.citeZoteroItem(zoteroBook()), QString());
    }

    // --- remarks, the edges --------------------------------------------------------

    void wordShapedReview()
    {
        if (Tools::pandoc().isEmpty())
            QSKIP("pandoc is not installed");
        QString error;
        const QList<ProjectData::Remark> list = Remarks::readDocx(wordFixture(), &error);
        QVERIFY2(error.isEmpty(), qPrintable(error));
        QStringList kinds;
        for (const auto &r : list)
            kinds << r.kind;
        QCOMPARE(kinds, (QStringList{QStringLiteral("comment"), QStringLiteral("deletion"), QStringLiteral("comment"),
                                     QStringLiteral("insertion"), QStringLiteral("comment")}));
        // A comment of two paragraphs over runs split mid-word and in italics.
        QCOMPARE(list.at(0).body, QStringLiteral("Jakiego terenu? Proszę nazwać miejsce badań."));
        QCOMPARE(list.at(0).anchor, QStringLiteral("terenu z notatkami"));
        QCOMPARE(list.at(0).author, QStringLiteral("Recenzentka"));
        // A deletion across formatting.
        QCOMPARE(list.at(1).anchor, QStringLiteral("nie zawsze"));
        // A comment whose range holds an insertion: the inserted words are not in its anchor.
        QCOMPARE(list.at(2).anchor, QStringLiteral("Dziennikarz pisze szybciej"));
        QCOMPARE(list.at(3).body, QStringLiteral(", ale płycej"));
        // A comment on a point, with no words.
        QCOMPARE(list.at(4).anchor, QString());
        QCOMPARE(list.at(4).body, QStringLiteral("Tu brakuje przykładu."));

        const auto chapters = wordChapters();
        auto where = [&](int i) { return Remarks::locate(list.at(i), chapters); };
        QCOMPARE(where(0).file, QStringLiteral("text/01-teren.md"));
        QCOMPARE(spanOf(chapters, where(0)), QStringLiteral("*terenu* z notatkami"));
        QCOMPARE(where(1).file, QStringLiteral("text/01-teren.md")); // not the decoy's "nie zawsze"
        QCOMPARE(spanOf(chapters, where(1)), QStringLiteral("nie *zawsze*"));
        QCOMPARE(where(2).file, QStringLiteral("text/02-pisanie.md")); // not the decoy's "dziennikarz pisze szybciej"
        QCOMPARE(spanOf(chapters, where(2)), QStringLiteral("Dziennikarz pisze szybciej"));
        QCOMPARE(where(3).file, QStringLiteral("text/02-pisanie.md"));
        const QString pisanie = QString::fromUtf8(kPisanie);
        QCOMPARE(where(3).start, int(pisanie.indexOf(QStringLiteral("szybciej.")) + 8));
        QCOMPARE(where(4).file, QStringLiteral("text/02-pisanie.md"));
        QCOMPARE(where(4).start, int(pisanie.indexOf(QStringLiteral("znaczy.")) + 7));
        QCOMPARE(where(4).start, where(4).end);
        // An insertion after a full stop goes after it, past closing emphasis too.
        ProjectData::Remark after;
        after.kind = QStringLiteral("insertion");
        after.body = QStringLiteral("Dodane zdanie.");
        after.before = QStringLiteral("Filozof pyta, co to znaczy.");
        after.after = QStringLiteral("Potem pyta");
        const QString em = QStringLiteral("Filozof pyta, co to *znaczy*. Potem pyta.");
        const auto ap = Remarks::locate(after, {{QStringLiteral("e.md"), em}});
        const auto ae = Remarks::editFor(em, after, ap);
        QCOMPARE(QString(em).insert(ae.position, ae.text), QStringLiteral("Filozof pyta, co to *znaczy*. Dodane zdanie. Potem pyta."));

        // Applying the two changes in either order gives the same, tidy text.
        QList<ProjectData::Remark> forward, backward;
        for (const auto &r : list)
            if (r.kind != QLatin1String("comment"))
                forward << r;
        backward = forward;
        std::reverse(backward.begin(), backward.end());
        const auto a = applyAll(chapters, forward), b = applyAll(chapters, backward);
        for (int i = 0; i < a.size(); ++i)
            QCOMPARE(a.at(i).text, b.at(i).text);
        QCOMPARE(a.at(0).text, QStringLiteral("# Teren i tekst\n\nAntropolog wraca z *terenu* z notatkami i nagraniami "
                                              "[@geertz1973, s. 9].\n\nOpis gęsty oddziela fakty od interpretacji.\n"));
        QCOMPARE(a.at(1).text, QStringLiteral("# Pisanie\n\nDziennikarz pisze szybciej, ale płycej.\n\n"
                                              "Filozof pyta, co to znaczy. Potem pyta jeszcze raz.\n"));
        QCOMPARE(a.at(2).text, QString::fromUtf8(kDecoy)); // the decoy untouched
        // Applied once, a deletion is not found again (nothing deleted twice).
        // Applied, a deletion's words are gone from the chapters (the decoy aside).
        QVERIFY(!Remarks::locate(forward.at(0), {a.at(0), a.at(1)}).found());
    }

    void remarksInFootnotesAndOddText()
    {
        // A comment inside a footnote (pandoc's Note) is read like any other.
        const QJsonArray author{QJsonArray{QStringLiteral("author"), QStringLiteral("R")}};
        const QJsonArray noteInlines{str(QStringLiteral("Zob.")), space(),
            spanOfClass(QStringLiteral("deletion"), author, QJsonArray{str(QStringLiteral("także"))}), space(), str(QStringLiteral("Geertz."))};
        const QJsonObject note{{QStringLiteral("t"), QStringLiteral("Note")},
                               {QStringLiteral("c"), QJsonArray{QJsonObject{{QStringLiteral("t"), QStringLiteral("Para")}, {QStringLiteral("c"), noteInlines}}}}};
        const QJsonObject para{{QStringLiteral("t"), QStringLiteral("Para")},
                               {QStringLiteral("c"), QJsonArray{str(QStringLiteral("Tekst")), note, str(QStringLiteral("."))}}};
        const QJsonDocument doc(QJsonObject{{QStringLiteral("blocks"), QJsonArray{para}}});
        const auto list = Remarks::fromPandocJson(doc);
        QCOMPARE(list.size(), 1);
        QCOMPARE(list.at(0).anchor, QStringLiteral("także"));
        QCOMPARE(list.at(0).before, QStringLiteral("Zob."));
        QCOMPARE(list.at(0).after, QStringLiteral("Geertz."));

        // Japanese has no spaces between words: found and applied all the same.
        ProjectData::Remark ja;
        ja.kind = QStringLiteral("deletion");
        ja.anchor = QStringLiteral("とても");
        ja.before = QStringLiteral("この文章は");
        ja.after = QStringLiteral("長いです。");
        const QString jaText = QStringLiteral("前置き。この文章はとても長いです。とても短い文もある。");
        const auto jaPlace = Remarks::locate(ja, {{QStringLiteral("j.md"), jaText}});
        QCOMPARE(jaPlace.start, int(jaText.indexOf(QStringLiteral("とても長い"))));
        const auto jaEdit = Remarks::editFor(jaText, ja, jaPlace);
        QCOMPARE(QString(jaText).replace(jaEdit.position, jaEdit.length, jaEdit.text),
                 QStringLiteral("前置き。この文章は長いです。とても短い文もある。"));

        // A one-letter anchor with nothing around it that matches is too uncertain to point at.
        ProjectData::Remark tiny;
        tiny.kind = QStringLiteral("comment");
        tiny.anchor = QStringLiteral("i");
        tiny.before = QStringLiteral("zupełnie inne słowa");
        QVERIFY(!Remarks::locate(tiny, {{QStringLiteral("t.md"), QStringLiteral("Kot i pies i mysz.")}}).found());
        // The words rewritten since the review: not found, and nothing applied.
        ProjectData::Remark gone;
        gone.kind = QStringLiteral("deletion");
        gone.anchor = QStringLiteral("bardzo długie zdanie");
        QVERIFY(!Remarks::locate(gone, {{QStringLiteral("t.md"), QStringLiteral("Krótkie.")}}).found());
        QCOMPARE(Remarks::editFor(QStringLiteral("Krótkie."), gone, {}).position, -1);
        // An insertion at the very start and at the very end of a text.
        ProjectData::Remark atStart;
        atStart.kind = QStringLiteral("insertion");
        atStart.body = QStringLiteral("Najpierw");
        atStart.after = QStringLiteral("zdanie środkowe");
        const QString mid = QStringLiteral("zdanie środkowe");
        const auto sp = Remarks::locate(atStart, {{QStringLiteral("m.md"), mid}});
        QCOMPARE(sp.start, 0);
        const auto se = Remarks::editFor(mid, atStart, sp);
        QCOMPARE(QString(mid).insert(se.position, se.text), QStringLiteral("Najpierw zdanie środkowe"));
        ProjectData::Remark atEnd;
        atEnd.kind = QStringLiteral("insertion");
        atEnd.body = QStringLiteral("na końcu");
        atEnd.before = QStringLiteral("zdanie środkowe");
        const auto ep = Remarks::locate(atEnd, {{QStringLiteral("m.md"), mid}});
        QCOMPARE(ep.start, int(mid.size()));
        const auto ee = Remarks::editFor(mid, atEnd, ep);
        QCOMPARE(QString(mid).insert(ee.position, ee.text), QStringLiteral("zdanie środkowe na końcu"));
    }

    void badDocuments()
    {
        if (Tools::pandoc().isEmpty())
            QSKIP("pandoc is not installed");
        QTemporaryDir dir;
        // Not a DOCX at all.
        const QString fake = dir.filePath(QStringLiteral("nie-docx.docx"));
        {
            QFile f(fake);
            QVERIFY(f.open(QIODevice::WriteOnly));
            f.write("to nie jest plik Worda");
        }
        QString error;
        QVERIFY(Remarks::readDocx(fake, &error).isEmpty());
        QVERIFY(!error.isEmpty());
        // A clean DOCX: no remarks, no error; the window says so and stores nothing.
        const QString clean = makeDocx(dir.path(), QStringLiteral("Czysty tekst bez uwag.\n"));
        error.clear();
        QVERIFY(Remarks::readDocx(clean, &error).isEmpty());
        QVERIFY(error.isEmpty());
        const QString root = dir.filePath(QStringLiteral("P"));
        QString first;
        QVERIFY(Project::create(root, &error, &first));
        MainWindow w;
        QVERIFY(w.openProject(root, first));
        QTimer::singleShot(0, [] { // the message boxes
            for (QWidget *top : QApplication::topLevelWidgets())
                if (auto *box = qobject_cast<QMessageBox *>(top))
                    box->accept();
        });
        QVERIFY(!w.readRemarks(clean));
        QTimer::singleShot(0, [] {
            for (QWidget *top : QApplication::topLevelWidgets())
                if (auto *box = qobject_cast<QMessageBox *>(top))
                    box->accept();
        });
        QVERIFY(!w.readRemarks(fake));
        QCOMPARE(w.remarksPanel()->list()->count(), 0);
        QVERIFY(!w.showRemark(QStringLiteral("no-such-id")));
        QVERIFY(!w.applyRemark(QStringLiteral("no-such-id")));
    }

    void remarksKeepInProjectSql()
    {
        QTemporaryDir dir;
        const QString root = dir.filePath(QStringLiteral("P"));
        QString error, first;
        QVERIFY(Project::create(root, &error, &first));
        {
            ProjectData data;
            QVERIFY(data.open(root));
            ProjectData::Remark r;
            r.kind = QStringLiteral("comment");
            r.author = QStringLiteral("O'Brien");
            r.body = QStringLiteral("Dwie linie:\npierwsza i \"druga\";\nINSERT INTO settings(key, value) VALUES('x', 'y');");
            r.anchor = QStringLiteral("zdanie z ' apostrofem");
            QList<ProjectData::Remark> list{r, r};
            list[1].kind = QStringLiteral("insertion");
            QCOMPARE(data.addRemarks(list, QStringLiteral("recenzja 1.docx"), &error), QStringLiteral("recenzja 1.docx"));
            QVERIFY(data.setRemarkDone(list.at(0).id, true));
            QList<ProjectData::Remark> other{r};
            QCOMPARE(data.addRemarks(other, QStringLiteral("recenzja 2.docx"), &error), QStringLiteral("recenzja 2.docx"));
        }
        ProjectData data;
        QVERIFY(data.open(root));
        QVERIFY(data.backupPath().isEmpty()); // every line was read back
        const auto all = data.remarks();
        QCOMPARE(all.size(), 3);
        QCOMPARE(all.at(0).body, QStringLiteral("Dwie linie:\npierwsza i \"druga\";\nINSERT INTO settings(key, value) VALUES('x', 'y');"));
        QCOMPARE(all.at(0).author, QStringLiteral("O'Brien"));
        QVERIFY(all.at(0).done);
        QVERIFY(!all.at(1).done);
        QCOMPARE(data.setting(QStringLiteral("x")), QString()); // the body did not become a row
        QVERIFY(data.removeRemarks(QStringLiteral("recenzja 1.docx")));
        QCOMPARE(data.remarks().size(), 1);
        QCOMPARE(data.remarks().at(0).document, QStringLiteral("recenzja 2.docx"));
    }

    void manyRemarksInALongWorkStayFast()
    {
        // A long work (about 120 000 characters) and 150 remarks: placing them all is quick.
        QString text;
        QList<ProjectData::Remark> remarks;
        QRandomGenerator seeded(17);
        auto *rng = &seeded;
        const QStringList words{QStringLiteral("teren"), QStringLiteral("rozmowa"), QStringLiteral("notatka"), QStringLiteral("gęsty"),
                                QStringLiteral("opis"), QStringLiteral("fakt"), QStringLiteral("sens"), QStringLiteral("pytanie")};
        while (text.size() < 120000)
            text += words.at(rng->bounded(int(words.size()))) + (rng->bounded(12) == 0 ? QStringLiteral(".\n\n") : QStringLiteral(" "));
        for (int i = 0; i < 150; ++i) {
            const int at = rng->bounded(200, int(text.size()) - 200);
            ProjectData::Remark r;
            r.kind = QStringLiteral("comment");
            r.before = text.mid(at - 80, 80);
            r.anchor = text.mid(at, 25);
            r.after = text.mid(at + 25, 80);
            remarks << r;
        }
        const QList<Remarks::Chapter> chapters{{QStringLiteral("text/a.md"), text}};
        QElapsedTimer t;
        t.start();
        int found = 0;
        for (const auto &r : remarks)
            found += Remarks::locate(r, chapters).found();
        QCOMPARE(found, 150);
#if defined(__SANITIZE_ADDRESS__)
        QVERIFY2(t.elapsed() < 60000, qPrintable(QStringLiteral("%1 ms").arg(t.elapsed())));
#else
        QVERIFY2(t.elapsed() < 4000, qPrintable(QStringLiteral("%1 ms").arg(t.elapsed())));
#endif
    }

    // --- found by the pedantic scan --------------------------------------------------

    void tickingWithTheMouse()
    {
        if (Tools::pandoc().isEmpty())
            QSKIP("pandoc is not installed");
        QTemporaryDir dir;
        const QString root = dir.filePath(QStringLiteral("Praca"));
        QString error, first;
        QVERIFY(Project::create(root, &error, &first));
        {
            QFile f(first);
            QVERIFY(f.open(QIODevice::WriteOnly));
            f.write(kChapter);
        }
        MainWindow w;
        w.resize(1400, 900);
        QVERIFY(w.openProject(root, first));
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        QVERIFY(w.readRemarks(makeDocx(dir.path(), QString::fromUtf8(kReviewed))));
        QListWidget *list = w.remarksPanel()->list();
        QTRY_COMPARE(list->count(), 3);
        // A real click on the check box of each row in turn: the list is rebuilt by the change,
        // under the very click that made it (this crashed).
        for (int left = 3; left > 0; --left) {
            QListWidgetItem *item = list->item(0);
            const QRect rect = list->visualItemRect(item);
            QStyleOptionViewItem opt;
            opt.initFrom(list);
            opt.rect = rect;
            opt.features = QStyleOptionViewItem::HasCheckIndicator | QStyleOptionViewItem::HasDisplay;
            const QRect box = list->style()->subElementRect(QStyle::SE_ItemViewItemCheckIndicator, &opt, list);
            QTest::mouseClick(list->viewport(), Qt::LeftButton, {}, box.center());
            QTRY_COMPARE(list->count(), left - 1); // done, and hidden
        }
        // Done remarks are not applied again.
        w.remarksPanel()->showDoneBox()->setChecked(true);
        QVERIFY(!w.applyRemark(list->item(0)->data(Qt::UserRole).toString()));
        QCOMPARE(w.editor()->toPlainText(), QString::fromUtf8(kChapter));
    }

    void zoteroSuccessMentioningNotEnabled()
    {
        FakeZotero server;
        qputenv("MIDDEN_ZOTERO_URL", server.url().toUtf8());
        QJsonObject data = zoteroBook();
        data.insert(QStringLiteral("title"), QStringLiteral("Why the feature was not enabled"));
        server.body = QJsonDocument(QJsonArray{QJsonObject{{QStringLiteral("key"), QStringLiteral("K")}, {QStringLiteral("data"), data}}}).toJson();
        Zotero z;
        QSignalSpy found(&z, &Zotero::found), failed(&z, &Zotero::failed);
        z.search(QStringLiteral("enabled"));
        QVERIFY(found.wait(5000));
        QCOMPARE(failed.size(), 0);
        // Cancelled: no answer at all.
        z.search(QStringLiteral("again"));
        z.cancel();
        QTest::qWait(500);
        QCOMPARE(found.size(), 1);
        QCOMPARE(failed.size(), 0);
        qunsetenv("MIDDEN_ZOTERO_URL");
    }

    void specialCharactersReachTheExport()
    {
        if (Tools::pandoc().isEmpty())
            QSKIP("pandoc is not installed");
        QTemporaryDir dir;
        const QString bib = dir.filePath(QStringLiteral("bibliography.bib"));
        const QJsonObject who = QJsonDocument::fromJson(
            "{\"itemType\":\"report\",\"title\":\"50% of the time & more: #1 in $ and_under\",\"date\":\"2020\","
            "\"url\":\"https://example.org/a_b%20c#x\",\"creators\":[{\"creatorType\":\"author\",\"name\":\"World Health Organization and Partners\"}]}").object();
        const Bibliography::Entry e = Zotero::toEntry(who, {});
        QVERIFY(Bibliography::append(bib, e));
        // Read back in MIDDEN: the title as typed, the url untouched.
        Bibliography b;
        QVERIFY(b.load(bib));
        QCOMPARE(b.entry(e.key).field(QStringLiteral("title")), QStringLiteral("50% of the time & more: #1 in $ and_under"));
        QCOMPARE(b.entry(e.key).field(QStringLiteral("url")), QStringLiteral("https://example.org/a_b%20c#x"));
        // And as pandoc formats it in an export.
        const QString md = dir.filePath(QStringLiteral("t.md"));
        {
            QFile f(md);
            QVERIFY(f.open(QIODevice::WriteOnly));
            f.write(QStringLiteral("Tekst [@%1].\n").arg(e.key).toUtf8());
        }
        QProcess p;
        p.start(Tools::pandoc(), {md, QStringLiteral("--citeproc"), QStringLiteral("--bibliography=") + bib, QStringLiteral("-t"), QStringLiteral("plain")});
        QVERIFY(p.waitForFinished(60000));
        const QString out = QString::fromUtf8(p.readAllStandardOutput()).simplified();
        // (The citation style sets titles in title case.)
        QVERIFY2(out.contains(QStringLiteral("50% of the time & more: #1 in $ and_under"), Qt::CaseInsensitive), qPrintable(out));
        QVERIFY2(out.contains(QStringLiteral("World Health Organization and Partners")), qPrintable(out));
        QVERIFY2(!out.contains(QStringLiteral("Organization, World")), qPrintable(out));
    }

    void keysNeverRunOut()
    {
        QStringList taken{QStringLiteral("nowak2020")};
        for (char c = 'a'; c <= 'z'; ++c)
            taken << QStringLiteral("nowak2020") + QLatin1Char(c);
        const QString key = Bibliography::suggestKey(QStringLiteral("Nowak, Jan"), QStringLiteral("2020"), taken);
        QVERIFY(!taken.contains(key));
        taken << key;
        QVERIFY(!taken.contains(Bibliography::suggestKey(QStringLiteral("Nowak, Jan"), QStringLiteral("2020"), taken)));
    }

    void eachChapterGoesDownTheLengthsOnItsOwn()
    {
        // The right chapter's long context changed (a neighbouring remark applied); a decoy that
        // sorts first matches only a short piece. The right chapter must still win.
        ProjectData::Remark ins;
        ins.kind = QStringLiteral("insertion");
        ins.body = QStringLiteral("naprawdę");
        ins.before = QStringLiteral("To zdanie było bardzo długie i rozbudowane, a teraz rozmówca mówi");
        ins.after = QStringLiteral("o terenie i o sobie samym w trzeciej osobie");
        const QString right = QStringLiteral("Teraz krótko, a teraz rozmówca mówi o terenie i o sobie samym w trzeciej osobie.");
        const QString decoy = QStringLiteral("Ktoś mówi o terenie wiele.");
        const QList<Remarks::Chapter> chapters{{QStringLiteral("text/01-a.md"), decoy}, {QStringLiteral("text/02-b.md"), right}};
        const Remarks::Place p = Remarks::locate(ins, chapters);
        QCOMPARE(p.file, QStringLiteral("text/02-b.md"));
        QCOMPARE(p.start, int(right.indexOf(QStringLiteral(" o terenie"))));
    }

    void chaptersBeforeNotes()
    {
        ProjectData::Remark r;
        r.kind = QStringLiteral("deletion");
        r.anchor = QStringLiteral("bardzo");
        r.before = QStringLiteral("Teren był");
        r.after = QStringLiteral("trudny do opisania.");
        // The note quotes the passage with more context, but the export (and so the review) is
        // of the chapters.
        const QList<Remarks::Chapter> both{
            {QStringLiteral("text/notatki/cytaty.md"), QStringLiteral("Teren był bardzo trudny do opisania. Teren był bardzo"), true},
            {QStringLiteral("text/02-teren.md"), QStringLiteral("Teren był bardzo trudny."), false}};
        QCOMPARE(Remarks::locate(r, both).file, QStringLiteral("text/02-teren.md"));
        // Only in a note: found there.
        const QList<Remarks::Chapter> noteOnly{both.at(0), {QStringLiteral("text/01.md"), QStringLiteral("Inny tekst."), false}};
        QCOMPARE(Remarks::locate(r, noteOnly).file, QStringLiteral("text/notatki/cytaty.md"));
    }

    void wordsAroundALinkAreFound()
    {
        // The exported document has only the link's text: "nie obroni. dobra wola jako jedyne dobro".
        const QString text = QStringLiteral("Zdrowy rozsądek sam jej nie obroni. [[w/dobra-wola|dobra wola jako jedyne dobro]] "
                                            "i dalej [[03-obowiazek]] oraz koniec.");
        const QList<Remarks::Chapter> chapters{{QStringLiteral("text/01.md"), text, false}};
        ProjectData::Remark r;
        r.kind = QStringLiteral("comment");
        r.anchor = QStringLiteral("sam jej nie obroni. dobra wola jako jedyne dobro");
        r.before = QStringLiteral("Zdrowy rozsądek ");
        r.after = QStringLiteral(" i dalej 03-obowiazek oraz koniec.");
        const Remarks::Place p = Remarks::locate(r, chapters);
        QCOMPARE(p.file, QStringLiteral("text/01.md"));
        QCOMPARE(text.mid(p.start, p.end - p.start), QStringLiteral("sam jej nie obroni. [[w/dobra-wola|dobra wola jako jedyne dobro"));
        // A link without its own text reads as its target.
        r.anchor = QStringLiteral("dalej 03-obowiazek oraz");
        r.before = QStringLiteral("jedyne dobro i ");
        r.after = QStringLiteral(" koniec.");
        const Remarks::Place q = Remarks::locate(r, chapters);
        QCOMPARE(text.mid(q.start, q.end - q.start), QStringLiteral("dalej [[03-obowiazek]] oraz"));
    }

    void anotherFileUnderTheSameName()
    {
        QTemporaryDir dir;
        const QString root = dir.filePath(QStringLiteral("P"));
        QString error, first;
        QVERIFY(Project::create(root, &error, &first));
        ProjectData data;
        QVERIFY(data.open(root));
        ProjectData::Remark a;
        a.kind = QStringLiteral("comment");
        a.body = QStringLiteral("Uwaga pierwszego recenzenta");
        ProjectData::Remark b = a;
        b.body = QStringLiteral("Uwaga drugiego recenzenta");
        QList<ProjectData::Remark> one{a}, two{b}, oneAgain{a};
        QCOMPARE(data.addRemarks(one, QStringLiteral("praca.docx")), QStringLiteral("praca.docx"));
        QVERIFY(data.setRemarkDone(one.at(0).id, true));
        // A different file of the same name: kept beside, nothing lost.
        QCOMPARE(data.addRemarks(two, QStringLiteral("praca.docx")), QStringLiteral("praca.docx (2)"));
        QCOMPARE(data.remarks().size(), 2);
        // The first file read again: its list replaced, what was done kept.
        QCOMPARE(data.addRemarks(oneAgain, QStringLiteral("praca.docx")), QStringLiteral("praca.docx"));
        QCOMPARE(data.remarks().size(), 2);
        QVERIFY(oneAgain.at(0).done);
    }

    void manyShortAnchorsStayFast()
    {
        // Short anchors ("i", "w") in a long work: whole words only, and the chapters folded once.
        QRandomGenerator rng(20261218);
        const QStringList words{QStringLiteral("i"), QStringLiteral("w"), QStringLiteral("teren"), QStringLiteral("rozmowa"),
                                QStringLiteral("notatka"), QStringLiteral("opis"), QStringLiteral("pytanie"), QStringLiteral("sens")};
        QString text;
        while (text.size() < 300000)
            text += words.at(rng.bounded(int(words.size()))) + (rng.bounded(12) == 0 ? QStringLiteral(".\n\n") : QStringLiteral(" "));
        QList<ProjectData::Remark> remarks;
        for (int i = 0; i < 100; ++i) {
            const qsizetype at = text.indexOf(QStringLiteral(" i "), rng.bounded(200, int(text.size()) - 300)) + 1;
            ProjectData::Remark r;
            r.kind = QStringLiteral("deletion");
            r.anchor = QStringLiteral("i");
            r.before = text.mid(at - 80, 80);
            r.after = text.mid(at + 1, 80);
            remarks << r;
        }
        QElapsedTimer t;
        t.start();
        const Remarks::Index index({{QStringLiteral("text/a.md"), text}});
        int found = 0;
        for (const auto &r : remarks)
            found += index.locate(r).found();
#if defined(__SANITIZE_ADDRESS__)
        const int limit = 60000;
#else
        const int limit = 6000;
#endif
        QCOMPARE(found, 100);
        QVERIFY2(t.elapsed() < limit, qPrintable(QStringLiteral("%1 ms").arg(t.elapsed())));
    }

    void tickingOffAndApplying()
    {
        if (Tools::pandoc().isEmpty())
            QSKIP("pandoc is not installed");
        QTemporaryDir dir;
        const QString root = dir.filePath(QStringLiteral("Praca"));
        QString error, first;
        QVERIFY2(Project::create(root, &error, &first), qPrintable(error));
        {
            QFile f(first);
            QVERIFY(f.open(QIODevice::WriteOnly));
            f.write(kChapter);
        }
        const QString docx = makeDocx(dir.path(), QString::fromUtf8(kReviewed));
        MainWindow w;
        QVERIFY(w.openProject(root, first));
        QVERIFY(w.readRemarks(docx));
        RemarksPanel *panel = w.remarksPanel();
        QCOMPARE(panel->list()->count(), 3);

        // (A second ProjectData on the same folder would replace the window's working copy.)
        QStringList ids;
        for (int i = 0; i < panel->list()->count(); ++i)
            ids << panel->list()->item(i)->data(Qt::UserRole).toString();
        QVERIFY(w.showRemark(ids.at(2)));
        QCOMPARE(w.editor()->textCursor().selectedText(), QStringLiteral("dobra"));

        QVERIFY(w.applyRemark(ids.at(0))); // delete "*wcale*", marks and all
        QVERIFY(w.applyRemark(ids.at(1))); // insert "ani wygodzie"
        QVERIFY(!w.applyRemark(ids.at(2))); // a comment has nothing to apply
        QCOMPARE(w.editor()->toPlainText(),
                 QStringLiteral("# Wstęp\n\nRozum nie służy szczęściu ani wygodzie. Wola jest dobra [@kant1785, s. 3].\n\n"
                                "Druga wola jest dobra też tutaj.\n"));
        QCOMPARE(panel->list()->count(), 1); // the two applied ones are done and hidden
        panel->list()->item(0)->setCheckState(Qt::Checked);
        QTRY_COMPARE(panel->list()->count(), 0); // the tick is stored right after the click is handled

        // Reading the same document again keeps what was done.
        QVERIFY(w.readRemarks(docx));
        QCOMPARE(panel->list()->count(), 0);
        panel->showDoneBox()->setChecked(true);
        QCOMPARE(panel->list()->count(), 3);
        for (int i = 0; i < 3; ++i)
            QCOMPARE(panel->list()->item(i)->checkState(), Qt::Checked);
    }
};

QTEST_MAIN(TestReview)
#include "test_review.moc"
