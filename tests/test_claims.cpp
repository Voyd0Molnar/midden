// SPDX-License-Identifier: MPL-2.0
// Stage 4: conclusions. Slugs, data, references in texts, the checks on the map,
// export with evidence footnotes and the whole chain in the window.
#include "app/MainWindow.h"
#include "claims/ClaimMapView.h"
#include "claims/Claims.h"
#include "claims/ClaimsPanel.h"
#include "coding/Picker.h"
#include "editor/Editor.h"
#include "map/LinkGraph.h"
#include "project/Project.h"
#include "project/ProjectData.h"
#include "sources/SourceView.h"

#include <QApplication>
#include <QFile>
#include <QLineEdit>
#include <QTimer>
#include <QPlainTextEdit>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>

class TestClaims : public QObject
{
    Q_OBJECT

private slots:
    // A NUL character (some PDFs have them in their text) ended the SQL statement, and the
    // whole project.sql could not be read again.
    void nulDoesNotSpoilTheProject()
    {
        QTemporaryDir dir;
        ProjectData::Claim c;
        {
            ProjectData data;
            QVERIFY(data.open(dir.path()));
            c.text = QStringLiteral("before") + QChar(0) + QStringLiteral("after");
            QVERIFY(data.saveClaim(c));
        }
        ProjectData data;
        QString error;
        QVERIFY2(data.open(dir.path(), &error), qPrintable(error));
        QVERIFY(data.backupPath().isEmpty());
        QCOMPARE(data.claim(c.id).text, QStringLiteral("beforeafter"));
        data.close();
        // A file written by an earlier version, with the character in it, is read too.
        QFile f(dir.filePath(QStringLiteral("project.sql")));
        QVERIFY(f.open(QIODevice::ReadWrite));
        QByteArray sql = f.readAll();
        sql.replace("beforeafter", QByteArray("before\0after", 12));
        f.resize(0);
        f.seek(0);
        f.write(sql);
        f.close();
        QVERIFY2(data.open(dir.path(), &error), qPrintable(error));
        QCOMPARE(data.claim(c.id).text, QStringLiteral("beforeafter"));
    }

    // Type to filter, Enter to choose: the way the code, evidence and insert pickers are used.
    void pickerTakesEnter()
    {
        const QList<Picker::Item> items{{QStringLiteral("a"), QStringLiteral("Fallibility"), {}, false, {}, {}},
                                        {QStringLiteral("b"), QStringLiteral("Authority"), {}, false, {}, {}}};
        {
            Picker picker(QStringLiteral("Code…"));
            picker.setItems(items);
            QTimer::singleShot(0, &picker, [&picker] {
                auto *filter = picker.findChild<QLineEdit *>();
                QTest::keyClicks(filter, QStringLiteral("auth"));
                QTest::keyClick(filter, Qt::Key_Return);
            });
            QTimer::singleShot(2000, &picker, &QDialog::reject); // instead of hanging
            QCOMPARE(picker.exec(), int(QDialog::Accepted));
            QCOMPARE(picker.chosen(), QStringLiteral("b"));
        }
        {
            Picker picker(QStringLiteral("Code…"));
            picker.setItems(items);
            picker.setCreateLabel(QStringLiteral("New code “%1”"));
            QTimer::singleShot(0, &picker, [&picker] {
                auto *filter = picker.findChild<QLineEdit *>();
                QTest::keyClicks(filter, QStringLiteral("Doubt"));
                QTest::keyClick(filter, Qt::Key_Enter, Qt::KeypadModifier);
            });
            QTimer::singleShot(2000, &picker, &QDialog::reject);
            QCOMPARE(picker.exec(), int(QDialog::Accepted));
            QCOMPARE(picker.createdText(), QStringLiteral("Doubt"));
        }
    }

    void slugs()
    {
        QTemporaryDir dir;
        ProjectData d;
        QVERIFY(d.open(dir.path()));
        QCOMPARE(d.slugFor(QStringLiteral("Praca w fabryce była źródłem dumy, nie tylko zarobku.")),
                 QStringLiteral("praca-w-fabryce-byla-zrodlem-dumy"));
        QCOMPARE(d.slugFor(QStringLiteral("Łódź — miasto włókniarek")), QStringLiteral("lodz-miasto-wlokniarek"));
        QCOMPARE(d.slugFor(QStringLiteral("Straße og ærø")), QStringLiteral("strasse-og-aero"));
        QCOMPARE(d.slugFor(QStringLiteral("善は外からでなく、内面的要求から")), QStringLiteral("善は外からでなく-内面的要求から"));
        QCOMPARE(d.slugFor(QStringLiteral("Смысл половой любви — не средство")), QStringLiteral("смысл-половой-любви-не-средство"));
        QCOMPARE(d.slugFor(QStringLiteral("……")), QStringLiteral("wniosek"));
        QVERIFY(d.slugFor(QString(80, u'a')).size() <= 48);
        // Unique in the project.
        ProjectData::Claim a;
        a.text = QStringLiteral("Praca daje sens");
        QVERIFY(d.saveClaim(a));
        QCOMPARE(a.id, QStringLiteral("praca-daje-sens"));
        ProjectData::Claim b;
        b.text = QStringLiteral("Praca daje sens!");
        QVERIFY(d.saveClaim(b));
        QCOMPARE(b.id, QStringLiteral("praca-daje-sens-2"));
        // Editing the text keeps the id, so references keep working.
        a.text = QStringLiteral("Praca dawała im sens");
        QVERIFY(d.saveClaim(a));
        QCOMPARE(d.claim(QStringLiteral("praca-daje-sens")).text, QStringLiteral("Praca dawała im sens"));
        QCOMPARE(d.claims().size(), 2);
    }

    void dataRoundTrip()
    {
        QTemporaryDir dir;
        QString f1, f2;
        {
            ProjectData d;
            QVERIFY(d.open(dir.path()));
            ProjectData::Source s;
            s.key = QStringLiteral("kant");
            s.kind = QStringLiteral("pdf");
            s.file = QStringLiteral("sources/kant.pdf");
            s.textFile = QStringLiteral("sources/kant.txt");
            QVERIFY(d.saveSource(s));
            ProjectData::Fragment a;
            a.source = s.key;
            a.page = 45;
            a.start = 100;
            a.end = 130;
            a.quote = QStringLiteral("Sapere aude!");
            QVERIFY(d.saveFragment(a));
            ProjectData::Fragment b = a;
            b.id.clear();
            b.page = 12;
            b.start = 10;
            b.end = 20;
            b.quote = QStringLiteral("Aufklärung ist der Ausgang");
            QVERIFY(d.saveFragment(b));
            f1 = a.id;
            f2 = b.id;
            ProjectData::Claim c{QString(), QStringLiteral("Oświecenie to odwaga"), QStringLiteral("rozdz. 2"), QString()};
            ProjectData::Claim e{QString(), QStringLiteral("Oświecenie to posłuszeństwo"), QString(), QString()};
            ProjectData::Claim p{QString(), QStringLiteral("Rozum jest publiczny"), QString(), QString()};
            QVERIFY(d.saveClaim(c) && d.saveClaim(e) && d.saveClaim(p));
            QSignalSpy changed(&d, &ProjectData::claimsChanged);
            QVERIFY(d.addEvidence(c.id, f1));
            QVERIFY(d.addEvidence(c.id, f2));
            QVERIFY(d.addEvidence(c.id, f2)); // twice is once
            QVERIFY(changed.count() >= 2);
            QVERIFY(d.setRelation({c.id, e.id, ProjectData::Relation::Contradicts}));
            QVERIFY(d.setRelation({p.id, c.id, ProjectData::Relation::Supports}));
            QVERIFY(!d.setRelation({p.id, p.id, ProjectData::Relation::Supports})); // not with itself
            // The reverse pair replaces the old one: one relation per pair.
            QVERIFY(d.setRelation({c.id, p.id, ProjectData::Relation::Premise}));
            QCOMPARE(d.relations().size(), 2);
        }
        {
            ProjectData d; // from project.sql only
            QVERIFY(d.open(dir.path()));
            const QString c = QStringLiteral("oswiecenie-to-odwaga");
            QCOMPARE(d.claims().size(), 3);
            QCOMPARE(d.claim(c).note, QStringLiteral("rozdz. 2"));
            QCOMPARE(d.evidenceOf(c), QStringList({f2, f1})); // by page
            QCOMPARE(d.claimsOfFragment(f1), QStringList({c}));
            bool premise = false, contradiction = false;
            for (const ProjectData::ClaimRelation &r : d.relations()) {
                premise = premise || (r.from == c && r.to == QLatin1String("rozum-jest-publiczny")
                                      && r.kind == ProjectData::Relation::Premise);
                contradiction = contradiction || r.kind == ProjectData::Relation::Contradicts;
            }
            QVERIFY(premise && contradiction);
            QCOMPARE(ProjectData::relationFromName(ProjectData::relationName(ProjectData::Relation::Specifies)),
                     ProjectData::Relation::Specifies);
            // Removing a fragment takes its evidence; removing a claim, its relations.
            QVERIFY(d.removeFragment(f1));
            QCOMPARE(d.evidenceOf(c), QStringList({f2}));
            QVERIFY(d.removeClaim(c));
            QVERIFY(d.relations().isEmpty());
            QVERIFY(d.claimsOfFragment(f2).isEmpty());
            QVERIFY(d.removeRelation(QStringLiteral("x"), QStringLiteral("y"))); // nothing to remove is fine
        }
        // A project.sql from before conclusions still loads.
        QTemporaryDir old;
        QFile sql(old.filePath(QStringLiteral("project.sql")));
        QVERIFY(sql.open(QIODevice::WriteOnly));
        sql.write("INSERT INTO sources(key, kind, file, text_file, page_shift, page_count, ocr_pages, added) "
                  "VALUES('kant', 'pdf', 'sources/kant.pdf', 'sources/kant.txt', 0, 10, 0, '2026-12-01');\n");
        sql.close();
        ProjectData d;
        QVERIFY(d.open(old.path()));
        QVERIFY(d.claims().isEmpty());
        QVERIFY(d.hasSource(QStringLiteral("kant")));
    }

    void references()
    {
        const QString text = QStringLiteral("Robotnice mówiły o dumie [[w/duma]]. Jak pisze [[w/kant-odwaga|Kant]], "
                                            "trzeba odwagi. Zob. też [[notatki]] i [[w/duma]].\n\nDrugi akapit [[w/inny]].");
        const QList<Claims::Reference> refs = Claims::references(text);
        QCOMPARE(refs.size(), 4); // [[notatki]] is a note
        QCOMPARE(refs.at(0).id, QStringLiteral("duma"));
        QVERIFY(refs.at(0).label.isEmpty());
        QCOMPARE(refs.at(1).label, QStringLiteral("Kant"));
        QCOMPARE(text.mid(refs.at(1).start, refs.at(1).end - refs.at(1).start), QStringLiteral("[[w/kant-odwaga|Kant]]"));
        const qsizetype para = text.indexOf(QStringLiteral("\n\n"));
        QCOMPARE(Claims::referencedIn(text, 0, para), QStringList({"duma", "kant-odwaga"}));
        QCOMPARE(Claims::referencedIn(text, para, text.size()), QStringList({"inny"}));
        QCOMPARE(Claims::idFromTarget(QStringLiteral("w/duma")), QStringLiteral("duma"));
        QVERIFY(Claims::idFromTarget(QStringLiteral("notatki")).isEmpty());

        // Export: the marker goes, a label stays, a footnote cites the evidence.
        QHash<QString, QStringList> evidence;
        evidence.insert(QStringLiteral("duma"), {QStringLiteral("@W03 0:43"), QStringLiteral("@W05 12:01")});
        const QString one = QStringLiteral("Mówiły o dumie [[w/duma]]. Jak pisze [[w/kant-odwaga|Kant]], trzeba.");
        QCOMPARE(Claims::forExport(one, false, evidence, QStringLiteral("Zob.")),
                 QStringLiteral("Mówiły o dumie. Jak pisze Kant, trzeba."));
        QCOMPARE(Claims::forExport(one, true, evidence, QStringLiteral("Zob.")),
                 QStringLiteral("Mówiły o dumie^[Zob. [@W03 0:43; @W05 12:01].]. Jak pisze Kant, trzeba."));
        QCOMPARE(Claims::forExport(QStringLiteral("Bez wniosków."), true, evidence, QStringLiteral("Zob.")),
                 QStringLiteral("Bez wniosków."));
        // A colon that only announced the marker goes with it; one followed by words stays.
        QCOMPARE(Claims::forExport(QStringLiteral("Stąd wniosek: [[w/a]].\nDalej: [[w/a]] i więcej."), false, evidence,
                                   QStringLiteral("Zob.")),
                 QStringLiteral("Stąd wniosek.\nDalej: i więcej."));

        // The colour of conclusions differs from links and citations.
        for (const QColor link : {QColor(0x3b, 0x82, 0xf6), QColor(0x88, 0xc0, 0xd0), QColor(0x07, 0x66, 0x78),
                                  QColor(0xd6, 0x5d, 0x0e), QColor(0x98, 0xc3, 0x79)}) {
            const int h = Claims::color(link).hue();
            const int apart = qAbs(h - link.hue()) % 360;
            QVERIFY2(qMin(apart, 360 - apart) >= 60, qPrintable(link.name()));
            QVERIFY2(!(h >= 330 || h < 25) && !(h >= 85 && h < 155), qPrintable(link.name())); // not red, not green
        }
    }

    void usageAndChecks()
    {
        QTemporaryDir dir;
        QDir().mkpath(dir.filePath(QStringLiteral("text")));
        auto write = [&](const QString &name, const QByteArray &body) {
            QFile f(dir.filePath(QStringLiteral("text/") + name));
            QVERIFY(f.open(QIODevice::WriteOnly));
            f.write(body);
        };
        write(QStringLiteral("rozdzial.md"), "Duma [[w/duma]] i wstyd [[w/wstyd]].\n");
        write(QStringLiteral("notatki.md"), "Wstyd [[w/wstyd]], ale nie duma.\n");
        const QString textDir = dir.filePath(QStringLiteral("text"));
        Claims::Usage usage = Claims::usage(textDir);
        QCOMPARE(usage.value(QStringLiteral("duma")), QStringList({"rozdzial.md"}));
        QCOMPARE(usage.value(QStringLiteral("wstyd")).size(), 2);
        // The open editor's text counts instead of the file on disk.
        usage = Claims::usage(textDir, {{dir.filePath(QStringLiteral("text/notatki.md")), QStringLiteral("[[w/milczenie]]")}});
        QCOMPARE(usage.value(QStringLiteral("wstyd")), QStringList({"rozdzial.md"}));
        QCOMPARE(usage.value(QStringLiteral("milczenie")), QStringList({"notatki.md"}));

        const QStringList ids = {"duma", "wstyd", "milczenie", "bunt", "opor"};
        QHash<QString, int> evidence{{"duma", 2}, {"bunt", 1}};
        const QList<Claims::Relation> relations = {
            {"duma", "wstyd", true, false},        // contradicts; discussed together in rozdzial.md
            {"milczenie", "bunt", true, false},    // contradicts; never together
            {"bunt", "opor", false, true},         // bunt backs opor
        };
        const Claims::Check check = Claims::check(ids, relations, evidence, usage);
        QCOMPARE(check.unused, QSet<QString>({"bunt", "opor"}));
        QCOMPARE(check.bare, QSet<QString>({"wstyd", "milczenie"})); // opor is backed by bunt
        QCOMPARE(check.undiscussed.size(), 1);
        QCOMPARE(check.undiscussed.first().first, QStringLiteral("milczenie"));
    }

    void linkGraphHasClaims()
    {
        QTemporaryDir dir;
        QDir().mkpath(dir.filePath(QStringLiteral("text")));
        QFile f(dir.filePath(QStringLiteral("text/rozdzial.md")));
        QVERIFY(f.open(QIODevice::WriteOnly));
        f.write("Duma [[w/duma]] i [[w/nieznany]].\n");
        f.close();
        const LinkGraph g = LinkGraph::build(dir.filePath(QStringLiteral("text")), {}, {}, {},
                                             {{QStringLiteral("duma"), QStringLiteral("Praca była źródłem dumy")}});
        bool known = false, missing = false;
        for (const LinkGraph::Node &n : g.nodes) {
            known = known || (n.id == QLatin1String("claim:duma") && n.kind == LinkGraph::Claim
                              && n.label == QStringLiteral("Praca była źródłem dumy"));
            missing = missing || (n.id == QLatin1String("claim:nieznany") && n.kind == LinkGraph::MissingClaim);
        }
        QVERIFY(known);
        QVERIFY(missing);
    }

    void mapView()
    {
        ClaimMapView map;
        map.resize(600, 420);
        QList<ClaimMapView::Node> nodes;
        for (int i = 0; i < 12; ++i)
            nodes << ClaimMapView::Node{QStringLiteral("c%1").arg(i), QStringLiteral("Wniosek numer %1 o czymś ważnym w pracy").arg(i),
                                        i % 3, i % 4 == 0, i % 5 == 0};
        QList<ClaimMapView::Edge> edges;
        for (int i = 1; i < 12; ++i)
            edges << ClaimMapView::Edge{QStringLiteral("c%1").arg(i), QStringLiteral("c%1").arg(i / 2),
                                        ProjectData::Relation(i % 4), i == 3};
        map.setContent(nodes, edges, {{QStringLiteral("c0"), QPointF(0, 0)}});
        map.show();
        map.settle();
        QCOMPARE(map.nodeCount(), 12);
        // No two boxes overlap once settled.
        for (int i = 0; i < 12; ++i)
            for (int j = i + 1; j < 12; ++j)
                QVERIFY2(!map.screenRect(QStringLiteral("c%1").arg(i)).intersects(map.screenRect(QStringLiteral("c%1").arg(j))),
                         qPrintable(QStringLiteral("c%1 and c%2 overlap").arg(i).arg(j)));
        QCOMPARE(map.placedPositions().size(), 1); // only the one placed by hand

        // Crowded maps in a narrow panel: still no two boxes on top of each other.
        for (int count : {20, 30}) {
            ClaimMapView crowded;
            crowded.resize(360, 520);
            QList<ClaimMapView::Node> many;
            QList<ClaimMapView::Edge> links;
            for (int i = 0; i < count; ++i) {
                many << ClaimMapView::Node{QStringLiteral("k%1").arg(i),
                                           QStringLiteral("Wniosek %1, który ma dość długi tytuł").arg(i), i % 3, false, false};
                if (i > 0)
                    links << ClaimMapView::Edge{QStringLiteral("k%1").arg(i), QStringLiteral("k%1").arg((i * 7) % i),
                                                ProjectData::Relation(i % 4), false};
            }
            crowded.setContent(many, links, {{QStringLiteral("k0"), QPointF(0, 0)}});
            crowded.show();
            crowded.settle();
            for (int i = 0; i < count; ++i)
                for (int j = i + 1; j < count; ++j)
                    QVERIFY2(!crowded.screenRect(QStringLiteral("k%1").arg(i))
                                  .intersects(crowded.screenRect(QStringLiteral("k%1").arg(j))),
                             qPrintable(QStringLiteral("%1 boxes: k%2 and k%3 overlap").arg(count).arg(i).arg(j)));
        }

        // A big map left to settle by itself, as in the panel: no overlaps when it stops,
        // all of it in view, text still readable, and choosing a claim that is in view
        // does not move the map.
        {
            ClaimMapView big;
            big.resize(590, 560);
            QList<ClaimMapView::Node> many;
            QList<ClaimMapView::Edge> links;
            const int count = 36;
            for (int i = 0; i < count; ++i) {
                many << ClaimMapView::Node{QStringLiteral("b%1").arg(i),
                                           QStringLiteral("Wniosek %1, który ma dość długi tytuł i jeszcze jedno zdanie").arg(i),
                                           i % 4, false, false};
                if (i > 0)
                    links << ClaimMapView::Edge{QStringLiteral("b%1").arg(i), QStringLiteral("b%1").arg((i * 5) % i),
                                                ProjectData::Relation(i % 4), false};
            }
            big.setContent(many, links, {});
            big.show();
            QVERIFY(QTest::qWaitForWindowExposed(&big));
            QTRY_VERIFY_WITH_TIMEOUT(!big.isRunning(), 20000);
            const QRectF view(0, 0, big.width(), big.height());
            qreal scale = 0;
            for (int i = 0; i < count; ++i) {
                const QRectF r = big.screenRect(QStringLiteral("b%1").arg(i));
                scale = r.width() / 158;
                QVERIFY2(view.contains(r), qPrintable(QStringLiteral("b%1 out of view").arg(i)));
                for (int j = i + 1; j < count; ++j)
                    QVERIFY2(!r.intersects(big.screenRect(QStringLiteral("b%1").arg(j))),
                             qPrintable(QStringLiteral("animated: b%1 and b%2 overlap").arg(i).arg(j)));
            }
            QVERIFY2(scale >= 0.5, qPrintable(QStringLiteral("scale %1").arg(scale)));
            const QRectF before = big.screenRect(QStringLiteral("b7"));
            big.centerOn(QStringLiteral("b7"));
            QCOMPARE(big.screenRect(QStringLiteral("b7")), before);
        }

        // Click selects, Shift+drag draws a relation, dragging places a box.
        QSignalSpy selected(&map, &ClaimMapView::claimSelected);
        QSignalSpy drawn(&map, &ClaimMapView::relationDrawn);
        const QPoint a = map.screenRect(QStringLiteral("c5")).center().toPoint();
        const QPoint b = map.screenRect(QStringLiteral("c7")).center().toPoint();
        QTest::mouseClick(&map, Qt::LeftButton, {}, a);
        QCOMPARE(selected.count(), 1);
        QCOMPARE(map.selected(), QStringLiteral("c5"));
        QTest::mousePress(&map, Qt::LeftButton, Qt::ShiftModifier, a);
        QMouseEvent move(QEvent::MouseMove, b, map.mapToGlobal(b), Qt::NoButton, Qt::LeftButton, Qt::ShiftModifier);
        QApplication::sendEvent(&map, &move);
        QTest::mouseRelease(&map, Qt::LeftButton, Qt::ShiftModifier, b);
        QCOMPARE(drawn.count(), 1);
        QCOMPARE(drawn.first().at(0).toString(), QStringLiteral("c5"));
        QCOMPARE(drawn.first().at(1).toString(), QStringLiteral("c7"));
        QTest::mousePress(&map, Qt::LeftButton, {}, b);
        const QPoint to = b + QPoint(30, 40);
        QMouseEvent drag(QEvent::MouseMove, to, map.mapToGlobal(to), Qt::NoButton, Qt::LeftButton, {});
        QApplication::sendEvent(&map, &drag);
        QTest::mouseRelease(&map, Qt::LeftButton, {}, to);
        QVERIFY(map.placedPositions().contains(QStringLiteral("c7")));
        map.setHighlighted({QStringLiteral("c1")});
        QVERIFY(!map.grab().isNull());
    }

    void wholeChainInTheWindow()
    {
        QTemporaryDir dir;
        QString first, error;
        QVERIFY2(Project::create(dir.path(), &error, &first), qPrintable(error));
        MainWindow w;
        w.resize(1400, 900);
        QVERIFY(w.openProject(dir.path(), first));
        w.show();
        ProjectData *data = w.data();

        // A source with a text layer.
        QDir(dir.path()).mkpath(QStringLiteral("sources"));
        const QString body = QStringLiteral("Wstęp. Robotnice mówiły, że praca w zakładzie dawała im dumę i poczucie sensu. Koniec.\n");
        {
            QFile t(dir.filePath(QStringLiteral("sources/rozmowy.txt")));
            QVERIFY(t.open(QIODevice::WriteOnly));
            t.write(body.toUtf8());
        }
        ProjectData::Source s;
        s.key = QStringLiteral("rozmowy");
        s.kind = QStringLiteral("text");
        s.file = QStringLiteral("sources/rozmowy.txt");
        s.textFile = QStringLiteral("sources/rozmowy.txt");
        QVERIFY(data->saveSource(s));
        ProjectData::Fragment f;
        f.source = s.key;
        f.page = 7;
        f.start = int(body.indexOf(QStringLiteral("praca")));
        f.end = int(body.indexOf(QStringLiteral(" Koniec")));
        f.quote = body.mid(f.start, f.end - f.start);
        QVERIFY(data->saveFragment(f));

        // Source -> conclusions (one backed by the fragment, one not) -> map.
        ProjectData::Claim pride{QString(), QStringLiteral("Praca była źródłem dumy"), QString(), QString()};
        ProjectData::Claim shame{QString(), QStringLiteral("Praca była powodem wstydu"), QString(), QString()};
        QVERIFY(data->saveClaim(pride) && data->saveClaim(shame));
        QVERIFY(data->addEvidence(pride.id, f.id));
        QVERIFY(data->setRelation({pride.id, shame.id, ProjectData::Relation::Contradicts}));
        ClaimsPanel *panel = w.claims();
        QTRY_COMPARE_WITH_TIMEOUT(panel->map()->nodeCount(), 2, 3000);
        QCOMPARE(panel->check().bare, QSet<QString>({shame.id}));
        QCOMPARE(panel->check().unused.size(), 2);
        QCOMPARE(panel->check().undiscussed.size(), 1);

        // Map -> text: the reference goes in at the cursor.
        Editor *ed = w.editor();
        QTextCursor c(ed->document());
        c.movePosition(QTextCursor::End);
        c.insertText(QStringLiteral("\n\nRobotnice mówiły o dumie"));
        ed->setTextCursor(c);
        w.insertClaimReference(pride.id);
        QVERIFY2(ed->toPlainText().endsWith(QStringLiteral("o dumie [[w/praca-byla-zrodlem-dumy]]")),
                 qPrintable(ed->toPlainText()));
        // The paragraph at the cursor lights its conclusions on the map.
        QTRY_COMPARE_WITH_TIMEOUT(panel->map()->highlighted(), QSet<QString>({pride.id}), 2000);
        c.movePosition(QTextCursor::Start);
        ed->setTextCursor(c);
        QTRY_VERIFY_WITH_TIMEOUT(panel->map()->highlighted().isEmpty(), 2000);
        QVERIFY(w.save());
        QTRY_VERIFY_WITH_TIMEOUT(!panel->check().unused.contains(pride.id), 5000);
        // Both contradicting conclusions in one text: the contradiction is taken up.
        c.movePosition(QTextCursor::End);
        ed->setTextCursor(c);
        w.insertClaimReference(shame.id);
        QVERIFY(w.save());
        QTRY_VERIFY_WITH_TIMEOUT(panel->check().undiscussed.isEmpty(), 5000);

        // Ctrl+click on a conclusion shows it on the map with its evidence.
        QVERIFY(w.openNote(QStringLiteral("w/") + pride.id));
        QCOMPARE(panel->selected(), pride.id);
        QVERIFY(panel->isVisible());
        // A link to a conclusion that does not exist yet writes it, like a note.
        QVERIFY(w.openNote(QStringLiteral("w/milczenie-jako-opor")));
        QCOMPARE(data->claim(QStringLiteral("milczenie-jako-opor")).text, QStringLiteral("Milczenie jako opor"));
        QCOMPARE(panel->selected(), QStringLiteral("milczenie-jako-opor"));

        // The quick picker's fragment description points at the page.
        QVERIFY(ClaimsPanel::describe(data, f.id).startsWith(QStringLiteral("rozmowy p. 7 — “praca w zakładzie")));
    }
};

QTEST_MAIN(TestClaims)
#include "test_claims.moc"
