// SPDX-License-Identifier: MPL-2.0
#include "map/LinkGraph.h"
#include "map/MapPanel.h"
#include "map/MapView.h"
#include "preview/PreviewPanel.h"
#include "preview/LatexBlocks.h"

#include <QDir>
#include <QFile>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>
#include <QtMath>

namespace {
void write(const QString &path, const QString &text)
{
    QDir().mkpath(QFileInfo(path).absolutePath());
    QFile f(path);
    QVERIFY(f.open(QIODevice::WriteOnly));
    f.write(text.toUtf8());
}
} // namespace

class TestMap : public QObject
{
    Q_OBJECT
private slots:
    void parsesWikiLinks()
    {
        const QString t = QStringLiteral("Zob. [[Obserwacja]], [[teoria/forma#Znak|forma]] i `[[nie]]`.\n"
                                         "```\n[[też nie]]\n```\n[[ ]] [[#tylko nagłówek]] [[Ślepa plamka]]");
        const auto links = Links::wikiLinks(t);
        QCOMPARE(links.size(), 3);
        QCOMPARE(links.at(0).target, QStringLiteral("Obserwacja"));
        QCOMPARE(links.at(0).label, QStringLiteral("Obserwacja"));
        QCOMPARE(links.at(1).target, QStringLiteral("teoria/forma"));
        QCOMPARE(links.at(1).heading, QStringLiteral("Znak"));
        QCOMPARE(links.at(1).label, QStringLiteral("forma"));
        QCOMPARE(links.at(2).target, QStringLiteral("Ślepa plamka"));
        QCOMPARE(t.mid(links.at(0).start, links.at(0).end - links.at(0).start), QStringLiteral("[[Obserwacja]]"));
    }
    void replacesWikiLinksForExport()
    {
        QCOMPARE(Links::replaceWikiLinks(QStringLiteral("A [[x|igrek]] i [[b#c]], ![[obraz]] `[[kod]]`")),
                 QStringLiteral("A igrek i b, obraz `[[kod]]`"));

        // With the notes' titles, a link without its own text shows the title.
        QTemporaryDir dir;
        QDir(dir.path()).mkpath(QStringLiteral("notatki"));
        auto write = [&](const QString &rel, const QByteArray &text) {
            QFile f(dir.filePath(rel));
            QVERIFY(f.open(QIODevice::WriteOnly));
            f.write(text);
        };
        write(QStringLiteral("02-traktat.md"), "# Traktat: Null, entropia ##\n\nTekst.\n");
        write(QStringLiteral("notatki/binarne.md"), "Wstęp bez nagłówka.\n\n## Ciągi binarne\n");
        write(QStringLiteral("bez.md"), "Nic.\n");
        write(QStringLiteral("zwykly.txt"), "# nie nagłówek\n");
        const QHash<QString, QString> titles = LinkGraph::noteTitles(dir.path());
        QCOMPARE(Links::replaceWikiLinks(QStringLiteral("Zob. [[02-traktat]], [[notatki/binarne]], [[binarne|tu]], "
                                                        "[[bez]], [[zwykly]] i [[02-traktat#Bóg]]."),
                                         titles),
                 QStringLiteral("Zob. Traktat: Null, entropia, Ciągi binarne, tu, bez, zwykly i Traktat: Null, entropia."));
    }
    void findsMarkdownLinks()
    {
        const QStringList t = Links::markdownLinkTargets(
            QStringLiteral("[a](inne.md) [b](https://x.org/y.md) ![c](obraz.png) [d](sub/%C5%BC.md#h) [e](#tu)"));
        QCOMPARE(t, (QStringList{QStringLiteral("inne.md"), QString::fromUtf8("sub/ż.md")}));
    }
    void buildsGraph()
    {
        QTemporaryDir dir;
        const QString text = dir.filePath(QStringLiteral("text"));
        write(text + QStringLiteral("/wstep.md"), QStringLiteral("[[Obserwacja]] i [[forma]], [[Nowa]]. [@kowalski2019, s. 3]"));
        write(text + QStringLiteral("/Obserwacja.md"), QStringLiteral("Wraca do [[wstep]]; [@nieznany]"));
        write(text + QStringLiteral("/teoria/forma.md"), QStringLiteral("[tu](../Obserwacja.md)"));
        write(text + QStringLiteral("/samotna.txt"), QStringLiteral("bez linków"));
        const LinkGraph g = LinkGraph::build(text, {}, {QStringLiteral("kowalski2019")},
                                             {{QStringLiteral("kowalski2019"), QStringLiteral("Kowalski 2019")}});
        auto node = [&](const QString &id) -> const LinkGraph::Node & {
            const int i = g.indexOf(id);
            if (i < 0)
                qFatal("no node %s", qPrintable(id));
            return g.nodes.at(i);
        };
        QCOMPARE(g.nodes.size(), 7); // 4 notes, 1 missing note, 2 sources, nothing twice
        QCOMPARE(node(QStringLiteral("note:wstep.md")).degree, 4);
        QCOMPARE(node(QStringLiteral("note:Obserwacja.md")).degree, 3); // wstep (both ways count once), forma, nieznany
        QCOMPARE(node(QStringLiteral("note:teoria/forma.md")).degree, 2);
        QCOMPARE(node(QStringLiteral("note:samotna.txt")).degree, 0);
        QCOMPARE(node(QStringLiteral("missing:nowa")).kind, LinkGraph::MissingNote);
        QCOMPARE(node(QStringLiteral("source:kowalski2019")).kind, LinkGraph::Source);
        QCOMPARE(node(QStringLiteral("source:kowalski2019")).label, QStringLiteral("Kowalski 2019"));
        QCOMPARE(node(QStringLiteral("source:nieznany")).kind, LinkGraph::MissingSource);
        QCOMPARE(g.edges.size(), 6);

        // Unsaved text of the open note wins over the file.
        const LinkGraph live = LinkGraph::build(text, {{text + QStringLiteral("/samotna.txt"), QStringLiteral("[[wstep]]")}});
        QCOMPARE(live.nodes.at(live.indexOf(QStringLiteral("note:samotna.txt"))).degree, 1);

        const LinkGraph local = g.neighbourhood(QStringLiteral("note:teoria/forma.md"), 1);
        QCOMPARE(local.nodes.size(), 3);
        QCOMPARE(g.neighbourhood(QStringLiteral("note:teoria/forma.md"), 2).nodes.size(), 6); // all but samotna
        QCOMPARE(g.withoutSources().nodes.size(), 5);

        QCOMPARE(LinkGraph::resolve(text, QStringLiteral("FORMA")), text + QStringLiteral("/teoria/forma.md"));
        QCOMPARE(LinkGraph::resolve(text, QStringLiteral("teoria/forma.md")), text + QStringLiteral("/teoria/forma.md"));
        QVERIFY(LinkGraph::resolve(text, QStringLiteral("brak")).isEmpty());
        QVERIFY(LinkGraph::noteNames(text).contains(QStringLiteral("teoria/forma")));
    }
    void layoutSettlesApart()
    {
        LinkGraph g;
        QTemporaryDir dir;
        const QString text = dir.filePath(QStringLiteral("text"));
        // A hub with 12 notes, a chain of 5 and a loose note.
        QString hub;
        for (int i = 0; i < 12; ++i) {
            hub += QStringLiteral("[[n%1]] ").arg(i);
            write(text + QStringLiteral("/n%1.md").arg(i), QString());
        }
        write(text + QStringLiteral("/hub.md"), hub);
        for (int i = 0; i < 5; ++i)
            write(text + QStringLiteral("/c%1.md").arg(i), i < 4 ? QStringLiteral("[[c%1]]").arg(i + 1) : QString());
        write(text + QStringLiteral("/loose.md"), QString());
        g = LinkGraph::build(text);
        MapView view;
        view.resize(400, 400);
        view.setGraph(g);
        view.settle();
        QVERIFY(!view.isRunning());
        qreal minD = 1e9, maxSpoke = 0;
        for (int i = 0; i < g.nodes.size(); ++i) {
            const QPointF a = view.nodePosition(g.nodes.at(i).id);
            QVERIFY(qIsFinite(a.x()) && qIsFinite(a.y()));
            for (int j = i + 1; j < g.nodes.size(); ++j)
                minD = qMin(minD, QLineF(a, view.nodePosition(g.nodes.at(j).id)).length());
        }
        const QPointF h = view.nodePosition(QStringLiteral("note:hub.md"));
        for (int i = 0; i < 12; ++i)
            maxSpoke = qMax(maxSpoke, QLineF(h, view.nodePosition(QStringLiteral("note:n%1.md").arg(i))).length());
        QVERIFY2(minD > 12, qPrintable(QString::number(minD)));       // nothing on top of anything
        QVERIFY2(maxSpoke < 160, qPrintable(QString::number(maxSpoke))); // links hold the hub together

        // Re-setting the same graph keeps positions.
        const QPointF before = view.nodePosition(QStringLiteral("note:c2.md"));
        view.setGraph(g);
        QCOMPARE(view.nodePosition(QStringLiteral("note:c2.md")), before);
    }
    void clickOpensNote()
    {
        QTemporaryDir dir;
        const QString text = dir.filePath(QStringLiteral("text"));
        write(text + QStringLiteral("/a.md"), QStringLiteral("[[b]] [[c]]"));
        write(text + QStringLiteral("/b.md"), QString());
        MapPanel panel;
        panel.resize(300, 300);
        panel.setLocal(false);
        panel.setGraph(LinkGraph::build(text));
        panel.show();
        QVERIFY(QTest::qWaitForWindowExposed(&panel));
        panel.view()->settle();
        QSignalSpy note(&panel, &MapPanel::noteActivated);
        QSignalSpy missing(&panel, &MapPanel::missingNoteActivated);
        auto screenOf = [&](const QString &id) { return panel.view()->screenPosition(id).toPoint(); };
        QTest::mouseClick(panel.view(), Qt::LeftButton, {}, screenOf(QStringLiteral("note:b.md")));
        QCOMPARE(note.size(), 1);
        QCOMPARE(note.first().first().toString(), text + QStringLiteral("/b.md"));
        QTest::mouseClick(panel.view(), Qt::LeftButton, {}, screenOf(QStringLiteral("missing:c")));
        QCOMPARE(missing.size(), 1);
        QCOMPARE(missing.first().first().toString(), QStringLiteral("c"));

        // Local mode shows the open note's neighbourhood only.
        write(text + QStringLiteral("/z.md"), QString());
        panel.setGraph(LinkGraph::build(text));
        panel.setLocal(true);
        panel.setCurrentNote(QStringLiteral("note:b.md"));
        QCOMPARE(panel.view()->graph().nodes.size(), 3); // b, a, c
    }
    void previewLinksNotes()
    {
        LatexBlocks blocks;
        PreviewPanel p(&blocks);
        p.setNoteResolver([](const QString &n) { return n == QLatin1String("Obserwacja"); });
        p.setText(QStringLiteral("Zob. [[Obserwacja|tamże]] oraz [[Brak]]."), false);
        const QString html = p.toHtml();
        QVERIFY2(html.contains(QLatin1String("midden-note:Obserwacja")), qPrintable(html));
        QVERIFY2(p.toPlainText().contains(QString::fromUtf8("tamże")), qPrintable(p.toPlainText()));
        QVERIFY(html.contains(QLatin1String("midden-note:Brak")));
        QSignalSpy spy(&p, &PreviewPanel::noteLinkClicked);
        emit p.anchorClicked(QUrl(QStringLiteral("midden-note:%C5%9Alepa%20plamka")));
        QCOMPARE(spy.first().first().toString(), QString::fromUtf8("Ślepa plamka"));
    }
};

QTEST_MAIN(TestMap)
#include "test_map.moc"
