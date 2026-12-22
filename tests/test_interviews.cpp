// SPDX-License-Identifier: MPL-2.0
// Stage 3: interviews. Transcripts, word times, whisper.cpp (a stand-in script),
// model downloads, coding, the player and the whole flow in the window.
#include "app/MainWindow.h"
#include "coding/Anchors.h"
#include "coding/CodesPanel.h"
#include "editor/Editor.h"
#include "export/Exporter.h"
#include "interviews/InterviewDialog.h"
#include "interviews/ModelsDialog.h"
#include "interviews/SetupDialog.h"
#include "interviews/PlayerBar.h"
#include "interviews/Transcript.h"
#include "interviews/Whisper.h"
#include "project/Project.h"
#include "project/ProjectData.h"
#include "sources/Citations.h"
#include "sources/SourceView.h"

#include <QApplication>
#include <QAudioDecoder>
#include <QComboBox>
#include <QCryptographicHash>
#include <QElapsedTimer>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLayout>
#include <QPlainTextEdit>
#include <QStatusBar>
#include <QProcess>
#include <QPushButton>
#include <QSettings>
#include <QTimer>
#include <QRandomGenerator>
#include <QScopeGuard>
#include <QSignalSpy>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QTest>
#include <QTreeWidget>

namespace {

struct SpokenWord {
    QString text;
    qint64 t0, t1;
};

// whisper.cpp's -ojf output for some segments; one word is split into two tokens.
QByteArray whisperJson(const QList<QPair<qint64, QStringList>> &segments, qint64 end)
{
    QJsonArray transcription;
    for (int s = 0; s < segments.size(); ++s) {
        const qint64 from = segments.at(s).first;
        const qint64 to = s + 1 < segments.size() ? segments.at(s + 1).first : end;
        const QStringList words = segments.at(s).second;
        QJsonArray tokens;
        tokens.append(QJsonObject{{"text", "[_BEG_]"}, {"offsets", QJsonObject{{"from", from}, {"to", from}}}});
        const qint64 step = (to - from) / qMax<qsizetype>(1, words.size());
        for (int i = 0; i < words.size(); ++i) {
            const qint64 t0 = from + i * step, t1 = t0 + step;
            const QString w = words.at(i);
            if (w.size() > 6) { // "Pracowałam" -> " Prac" + "owałam"
                tokens.append(QJsonObject{{"text", u' ' + w.left(4)}, {"offsets", QJsonObject{{"from", t0}, {"to", t0 + step / 2}}}});
                tokens.append(QJsonObject{{"text", w.mid(4)}, {"offsets", QJsonObject{{"from", t0 + step / 2}, {"to", t1}}}});
            } else {
                tokens.append(QJsonObject{{"text", u' ' + w}, {"offsets", QJsonObject{{"from", t0}, {"to", t1}}}});
            }
        }
        transcription.append(QJsonObject{{"offsets", QJsonObject{{"from", from}, {"to", to}}},
                                         {"text", u' ' + words.join(u' ')},
                                         {"tokens", tokens}});
    }
    return QJsonDocument(QJsonObject{{"result", QJsonObject{{"language", "pl"}}}, {"transcription", transcription}}).toJson();
}

const QList<QPair<qint64, QStringList>> kInterview = {
    {0, {"Dzień", "dobry,", "opowie", "Pani", "o", "pracy?"}},
    {4000, {"Pracowałam", "w", "fabryce", "przez", "dwadzieścia", "lat."}},
    {9000, {"To", "był", "trudny", "czas."}},
};

bool makeTone(const QString &path, int seconds)
{
    QProcess p;
    p.start(QStringLiteral("ffmpeg"), {QStringLiteral("-hide_banner"), QStringLiteral("-nostdin"), QStringLiteral("-y"),
                                       QStringLiteral("-f"), QStringLiteral("lavfi"), QStringLiteral("-i"),
                                       QStringLiteral("sine=frequency=330:duration=%1").arg(seconds),
                                       QStringLiteral("-ar"), QStringLiteral("16000"), QStringLiteral("-ac"),
                                       QStringLiteral("1"), path});
    return p.waitForFinished(30000) && p.exitCode() == 0;
}

} // namespace

class TestInterviews : public QObject
{
    Q_OBJECT
private slots:
    void initTestCase()
    {
        QVERIFY(m_home.isValid());
        qputenv("XDG_CONFIG_HOME", QFile::encodeName(m_home.filePath(QStringLiteral("config"))));
        qputenv("MIDDEN_MODELS_DIR", QFile::encodeName(m_home.filePath(QStringLiteral("models"))));
        qputenv("MIDDEN_MUTE", "1");
        qputenv("MIDDEN_MEMORY_MB", "8000");
        QStandardPaths::setTestModeEnabled(true);
        QCoreApplication::setOrganizationName(QStringLiteral("midden-test"));

        // A stand-in for whisper-cli: reports progress and writes the prepared JSON.
        m_json = m_home.filePath(QStringLiteral("whisper.json"));
        QFile json(m_json);
        QVERIFY(json.open(QIODevice::WriteOnly));
        json.write(whisperJson(kInterview, 12000));
        json.close();
        m_fake = m_home.filePath(QStringLiteral("fake-whisper"));
        QFile script(m_fake);
        QVERIFY(script.open(QIODevice::WriteOnly));
        script.write("#!/bin/sh\n"
                     "out=''\n"
                     "echo \"$@\" >> \"$MIDDEN_FAKE_JSON.log\"\n"
                     "while [ $# -gt 0 ]; do\n"
                     "  case \"$1\" in -of) out=\"$2\"; shift;; -f) [ -f \"$2\" ] || exit 3; shift;; esac\n"
                     "  shift\n"
                     "done\n"
                     "echo 'whisper_print_progress_callback: progress =  30%'\n"
                     "echo 'whisper_print_progress_callback: progress =  80%'\n"
                     "sleep ${MIDDEN_FAKE_SLEEP:-0}\n"
                     "cat \"$MIDDEN_FAKE_JSON\" > \"$out.json\"\n");
        script.close();
        script.setPermissions(script.permissions() | QFileDevice::ExeOwner);
        qputenv("MIDDEN_WHISPER", QFile::encodeName(m_fake));
        qputenv("MIDDEN_FAKE_JSON", QFile::encodeName(m_json));
        m_hasFfmpeg = !QStandardPaths::findExecutable(QStringLiteral("ffmpeg")).isEmpty();
    }

    void transcriptFormat()
    {
        const QString text = QStringLiteral("[00:00:01.5 Badaczka] Dzień dobry.\n"
                                            "[00:00:04 Anna] No więc: pracowałam\n"
                                            "w fabryce.\n"
                                            "[0:09.2] Długo.\n"
                                            "[1:02:03] Koniec.\n");
        const auto segs = Transcript::parse(text);
        QCOMPARE(segs.size(), 4);
        QCOMPARE(segs.at(0).time, 1500);
        QCOMPARE(segs.at(0).speaker, QStringLiteral("Badaczka"));
        QCOMPARE(segs.at(1).speaker, QStringLiteral("Anna"));
        // "No więc:" is speech, not a speaker; the next line continues the segment.
        QVERIFY(text.mid(segs.at(1).textStart).startsWith(QStringLiteral("No więc: pracowałam\nw fabryce.")));
        QCOMPARE(segs.at(2).time, 9200);
        QCOMPARE(segs.at(2).speaker, QStringLiteral("Anna")); // inherited
        QVERIFY(!segs.at(2).speakerWritten);
        QCOMPARE(segs.at(3).time, 3723000);
        QCOMPARE(Transcript::formatStamp(3723400), QStringLiteral("01:02:03.4"));
        QCOMPARE(Transcript::formatShort(754000), QStringLiteral("12:34"));
        QCOMPARE(Transcript::formatShort(3723000), QStringLiteral("1:02:03"));
        QCOMPARE(Transcript::parseTime(QStringLiteral("12:34")), 754000);
        QCOMPARE(Transcript::parseTime(QStringLiteral("hello")), -1);
        QCOMPARE(Transcript::line(1000, QStringLiteral("Anna"), QStringLiteral("Tak.")), QStringLiteral("[00:00:01.0 Anna] Tak."));
        QCOMPARE(Transcript::segmentAtTime(segs, 5000), 1);
        QCOMPARE(Transcript::segmentAt(segs, int(text.indexOf(QStringLiteral("fabryce")))), 1);

        // Citations of a moment in a recording.
        const auto cites = Citations::parse(QStringLiteral("„Długo.” [@W01 0:09] i [@W02, 1:02:03.5]"));
        QCOMPARE(cites.size(), 2);
        QCOMPARE(cites.at(0).items.first().time, 9000);
        QCOMPARE(cites.at(1).items.first().time, 3723500);
    }

    void whisperOutput()
    {
        Transcript::Recognised r;
        QString error;
        QVERIFY2(Transcript::fromWhisperJson(whisperJson(kInterview, 12000), &r, &error), qPrintable(error));
        QVERIFY(r.text.startsWith(QStringLiteral("[00:00:00.0] Dzień dobry, opowie Pani o pracy?\n[00:00:04.0] Pracowałam")));
        QCOMPARE(r.duration, 12000);
        QCOMPARE(r.words.size(), 16);
        QCOMPARE(r.words.at(6).text, QStringLiteral("Pracowałam")); // two tokens, one word
        QCOMPARE(r.words.at(6).t0, 4000);
        QVERIFY(!Transcript::fromWhisperJson("not json", &r, &error));

        QTemporaryDir dir;
        const QString path = Transcript::wordsPath(dir.filePath(QStringLiteral("W01.txt")));
        QCOMPARE(QFileInfo(path).fileName(), QStringLiteral("W01.words.json"));
        QVERIFY(Transcript::saveWords(path, r.words));
        const auto back = Transcript::loadWords(path);
        QCOMPARE(back.size(), r.words.size());
        QCOMPARE(back.at(6).text, QStringLiteral("Pracowałam"));
        QCOMPARE(back.at(15).t1, r.words.at(15).t1);
    }

    void timesSurviveCorrections()
    {
        Transcript::Recognised r;
        QVERIFY(Transcript::fromWhisperJson(whisperJson(kInterview, 12000), &r));
        // Corrected: a speaker added, a word inserted, case and punctuation changed.
        const QString text = QStringLiteral("[00:00:00.0 Badaczka] Dzień dobry, opowie pani o pracy?\n"
                                            "[00:00:04.0 Anna] Pracowałam wtedy w fabryce przez dwadzieścia lat...\n"
                                            "[00:00:09.0] To był trudny czas.\n");
        const auto segs = Transcript::parse(text);
        auto at = [&](const QString &w) { return Transcript::timeAt(text, segs, r.words, text.indexOf(w), 12000); };
        const qint64 step = 5000 / 6;
        QCOMPARE(at(QStringLiteral("fabryce")), 4000 + 2 * step);
        QCOMPARE(at(QStringLiteral("pani")), 3 * (4000 / 6));
        QCOMPARE(at(QStringLiteral("lat...")), 4000 + 5 * step);
        const qint64 inserted = at(QStringLiteral("wtedy"));
        QVERIFY2(inserted > 4000 && inserted < 4000 + 2 * step, qPrintable(QString::number(inserted)));
        QCOMPARE(at(QStringLiteral("[00:00:09.0]")), 9000);
        // Without word times: in proportion within the segment.
        const qint64 plain = Transcript::timeAt(text, segs, {}, text.indexOf(QStringLiteral("czas")), 12000);
        QVERIFY(plain > 9000 && plain < 12000);
    }

    void anchors()
    {
        const QString text = QStringLiteral("[00:00:01.0 A] Ala ma\nkota.\n[00:00:03.0 B] A kot ma Alę.\n");
        const int s = int(text.indexOf(QStringLiteral("ma\nkota"))), e = int(text.indexOf(QStringLiteral("kot ma")) + 3);
        const QString quote = Anchors::quoteOf(text, s, e, true);
        QCOMPARE(quote, QStringLiteral("ma kota. A kot"));
        // Text inserted before it and the stamp changed: still found.
        const QString edited = QStringLiteral("[00:00:00.0 A] Wstęp.\n[00:00:01.2 Anna] Ala ma\nkota.\n[00:00:03.0 B] A kot ma Alę.\n");
        const auto at = Anchors::locate(edited, quote, s, true);
        QCOMPARE(edited.mid(at.first, at.second - at.first), QStringLiteral("ma\nkota.\n[00:00:03.0 B] A kot"));
        QCOMPARE(Anchors::locate(edited, QStringLiteral("nie ma tego"), s, true).first, -1);
        // Two occurrences: the nearer one wins.
        const QString twice = QStringLiteral("tak tak\n") + QString(500, u'x') + QStringLiteral(" tak tak");
        QCOMPARE(Anchors::locate(twice, QStringLiteral("tak tak"), 500, false).first, int(twice.lastIndexOf(QStringLiteral("tak tak"))));
        // Chinese and Japanese: a line break of the PDF inside a sentence is no space.
        const QString zh = QStringLiteral("孟子曰：人性之善也，犹水之就\n下也。人无有不善。\nA line\nbreak.");
        const auto z = Anchors::locate(zh, QStringLiteral("犹水之就下也。人无"), 0, false);
        QCOMPARE(zh.mid(z.first, z.second - z.first), QStringLiteral("犹水之就\n下也。人无"));
        QCOMPARE(Anchors::quoteOf(zh, z.first, z.second, false), QStringLiteral("犹水之就下也。人无"));
        // A selection copied with the break as a space is found as well.
        QCOMPARE(Anchors::locate(zh, QStringLiteral("犹水之就 下也"), 0, false).first, z.first);
        // Between Latin words the break stays a space.
        QCOMPARE(Anchors::quoteOf(zh, int(zh.indexOf(u'A')), int(zh.size()), false), QStringLiteral("A line break."));
    }

    void hourLongInterview()
    {
        // About 1200 lines and 12000 words: an hour of talk.
        QString text;
        QList<Transcript::Word> words;
        QRandomGenerator rng(7);
        const QStringList vocab = {"no", "więc", "pracowałam", "wtedy", "w", "fabryce", "i", "to", "było", "trudne",
                                   "mąż", "dzieci", "szkoła", "potem", "zamknęli", "zakład", "pamiętam", "dobrze"};
        qint64 t = 0;
        for (int s = 0; s < 1200; ++s) {
            QStringList line;
            for (int i = 0; i < 10; ++i) {
                const QString w = vocab.at(int(rng.bounded(vocab.size())));
                words << Transcript::Word{t + i * 300, t + i * 300 + 280, w};
                // A corrected word now and then.
                line << (rng.bounded(10) == 0 ? w.toUpper() + QStringLiteral("x") : w);
            }
            text += Transcript::line(t, s % 2 ? QStringLiteral("Anna") : QStringLiteral("Badaczka"), line.join(u' ')) + u'\n';
            t += 3000;
        }
        QElapsedTimer timer;
        timer.start();
        const auto segs = Transcript::parse(text);
        const qint64 parseMs = timer.restart();
        QCOMPARE(segs.size(), 1200);
        QVERIFY2(parseMs < 200, qPrintable(QString::number(parseMs)));
        for (int i = 0; i < 300; ++i) {
            const int off = int(rng.bounded(int(text.size())));
            const qint64 ms = Transcript::timeAt(text, segs, words, off, t);
            const int si = Transcript::segmentAt(segs, off);
            QVERIFY(ms >= segs.at(si).time && ms <= segs.at(si).time + 3000);
        }
        const qint64 timeMs = timer.restart();
        QVERIFY2(timeMs < 1000, qPrintable(QString::number(timeMs)));
        // Re-finding 200 coded passages after a correction near the start.
        QList<QPair<int, QString>> passages;
        for (int i = 0; i < 200; ++i) {
            const int a = segs.at(i * 6).textStart;
            passages.append({a, Anchors::quoteOf(text, a, a + 40, true)});
        }
        QString edited = text;
        edited.insert(segs.at(1).textStart, QStringLiteral("dopisane słowa "));
        timer.restart();
        int found = 0;
        Anchors::Finder finder(edited, true);
        for (const auto &[start, quote] : passages)
            found += finder.locate(quote, start).first >= 0;
        // A passage broken by a new line still turns up.
        edited.replace(passages.at(100).first + 10, 1, u'\n');
        found += Anchors::locate(edited, passages.at(100).second, passages.at(100).first, true).first >= 0;
        QCOMPARE(found, 201);
        found = 200;
        QCOMPARE(found, 200);
        QVERIFY2(timer.elapsed() < 3000, qPrintable(QString::number(timer.elapsed())));
        qInfo("hour: parse %lld ms, 300 time lookups %lld ms, 200 anchors %lld ms", parseMs, timeMs, timer.elapsed());
    }

    void codesRoundTrip()
    {
        QTemporaryDir dir;
        {
            ProjectData d;
            QVERIFY(d.open(dir.path()));
            ProjectData::Source s;
            s.key = QStringLiteral("W01");
            s.kind = QStringLiteral("interview");
            s.file = QStringLiteral("sources/W01.wav");
            s.textFile = QStringLiteral("sources/W01.txt");
            s.label = QStringLiteral("Anna");
            s.speakers = QStringLiteral("Badaczka;Anna");
            s.duration = 3600000;
            QVERIFY(d.saveSource(s));
            ProjectData::Fragment f;
            f.source = s.key;
            f.start = 10;
            f.end = 40;
            f.quote = QStringLiteral("pracowałam w fabryce");
            f.timeStart = 4000;
            f.timeEnd = 6000;
            QVERIFY(d.saveFragment(f));
            ProjectData::Code work{QString(), QStringLiteral("Praca"), QString(), QString(), QString()};
            QVERIFY(d.saveCode(work));
            ProjectData::Code factory{QString(), QStringLiteral("Fabryka"), QString(), work.id, QStringLiteral("Zakład pracy")};
            QVERIFY(d.saveCode(factory));
            QVERIFY(!work.color.isEmpty() && work.color != factory.color);
            QVERIFY(d.addCoding(f.id, factory.id));
            QVERIFY(d.addCoding(f.id, work.id));
            QVERIFY(d.addCoding(f.id, work.id)); // twice is once
            QCOMPARE(d.codingCount(work.id), 1);
        }
        {
            ProjectData d; // from project.sql only
            QVERIFY(d.open(dir.path()));
            const auto s = d.source(QStringLiteral("W01"));
            QVERIFY(s.isInterview());
            QCOMPARE(s.label, QStringLiteral("Anna"));
            QCOMPARE(s.speakerLabels(), QStringList({"Badaczka", "Anna"}));
            QCOMPARE(s.duration, 3600000);
            const auto frags = d.fragments(QStringLiteral("W01"));
            QCOMPARE(frags.size(), 1);
            QCOMPARE(frags.first().timeStart, 4000);
            QCOMPARE(d.codes().size(), 2);
            QCOMPARE(d.codesOf(frags.first().id).size(), 2);
            QString factory;
            for (const auto &c : d.codes())
                if (c.name == QLatin1String("Fabryka"))
                    factory = c.id;
            QCOMPARE(d.fragmentsWithCode(factory).size(), 1);
            QCOMPARE(d.code(factory).description, QStringLiteral("Zakład pracy"));
            // Removing the parent keeps the child, at the top.
            QVERIFY(d.removeCode(d.code(factory).parent));
            QCOMPARE(d.codes().size(), 1);
            QVERIFY(d.code(factory).parent.isEmpty());
            QVERIFY(d.removeFragment(frags.first().id));
            QCOMPARE(d.codingCount(factory), 0);
        }
        // An older project.sql without the new columns still loads.
        QTemporaryDir old;
        QFile sql(old.filePath(QStringLiteral("project.sql")));
        QVERIFY(sql.open(QIODevice::WriteOnly));
        sql.write("INSERT INTO sources(key, kind, file, text_file, page_shift, page_count, ocr_pages, added) "
                  "VALUES('kant', 'pdf', 'sources/kant.pdf', 'sources/kant.txt', 0, 10, 0, '2026-12-01');\n"
                  "INSERT INTO fragments(id, source, page, start, end, quote, note, created) "
                  "VALUES('f1', 'kant', 3, 0, 5, 'Sapere', '', '2026-12-01');\n");
        sql.close();
        ProjectData d;
        QVERIFY(d.open(old.path()));
        QCOMPARE(d.fragment(QStringLiteral("f1")).timeStart, -1);
        QVERIFY(!d.source(QStringLiteral("kant")).isInterview());
    }

    void exportLabelsAndPseudonyms()
    {
        const QHash<QString, QString> interviews{{"W01", "Anna"}, {"W02", QString()}};
        QCOMPARE(Exporter::resolveInterviewCitations(QStringLiteral("„Długo.” [@W01 12:34] oraz [@kant, s. 3]."), interviews),
                 QStringLiteral("„Długo.” (Anna, 12:34) oraz [@kant, s. 3]."));
        QCOMPARE(Exporter::resolveInterviewCitations(QStringLiteral("[@W02 1:00; @kant, s. 3]"), interviews),
                 QStringLiteral("[@kant, s. 3] (W02, 1:00)"));
        QTemporaryDir dir;
        QFile f(dir.filePath(QStringLiteral("p.txt")));
        QVERIFY(f.open(QIODevice::WriteOnly));
        f.write("# real = pseudonym\nJan Kowalski = Piotr\nJan = Piotr\nStocznia Gdańska = Zakład X\n");
        f.close();
        const auto p = Exporter::readPseudonyms(f.fileName());
        QCOMPARE(p.size(), 3);
        QCOMPARE(Exporter::applyPseudonyms(QStringLiteral("Jan Kowalski i Janek z Stocznia Gdańska; Jan."), p),
                 QStringLiteral("Piotr i Janek z Zakład X; Piotr."));
    }

    void fakeWhisperTranscribes()
    {
        if (!m_hasFfmpeg)
            QSKIP("ffmpeg is not installed");
        QTemporaryDir dir;
        const QString wav = dir.filePath(QStringLiteral("a.wav"));
        QVERIFY(makeTone(wav, 12));
        QVERIFY(qAbs(Whisper::duration(wav) - 12000) < 100);
        QDir().mkpath(Whisper::modelsDir());
        const Whisper::Model m = Whisper::model(QStringLiteral("base"));
        QFile model(Whisper::modelPath(m));
        QVERIFY(model.open(QIODevice::WriteOnly));
        model.write("fake");
        model.close();
        QVERIFY(Whisper::isInstalled(QStringLiteral("base")));
        QVERIFY(Whisper::installedModels().contains(QStringLiteral("base")));
        QCOMPARE(Whisper::executable(), m_fake);

        QList<int> progress;
        const auto r = Whisper::transcribe(wav, Whisper::modelPath(m), QStringLiteral("pl"),
                                           [&](int p, const QString &) { progress << p; });
        QVERIFY2(r.ok, qPrintable(r.error));
        QCOMPARE(Transcript::parse(r.recognised.text).size(), 3);
        QCOMPARE(progress.last(), 100);
        QVERIFY(progress.contains(80));

        std::atomic_bool cancel = true;
        const auto stopped = Whisper::transcribe(wav, Whisper::modelPath(m), QStringLiteral("pl"), {}, &cancel);
        QVERIFY(!stopped.ok);
        QVERIFY(!Whisper::transcribe(wav, dir.filePath(QStringLiteral("none.bin")), QStringLiteral("pl")).ok);

        qputenv("MIDDEN_MEMORY_MB", "900");
        QVERIFY(!Whisper::hardwareProblem(Whisper::model(QStringLiteral("large-v3-turbo"))).isEmpty());
        QVERIFY(Whisper::hardwareProblem(Whisper::model(QStringLiteral("base"))).isEmpty());
        qputenv("MIDDEN_MEMORY_MB", "8000");
    }

    void modelDownload()
    {
        QTemporaryDir dir;
        const QString src = dir.filePath(QStringLiteral("small.bin"));
        QFile f(src);
        QVERIFY(f.open(QIODevice::WriteOnly));
        f.write(QByteArray(300000, 'm'));
        f.close();
        QFile::remove(Whisper::modelPath(Whisper::model(QStringLiteral("small"))));
        ModelsDialog d;
        d.setUrlOverride(QStringLiteral("small"), QUrl::fromLocalFile(src));
        QSignalSpy done(&d, &ModelsDialog::downloadFinished);
        d.download(QStringLiteral("small"));
        QVERIFY(done.wait(10000));
        QCOMPARE(done.first().at(0).toString(), QStringLiteral("small"));
        QVERIFY(done.first().at(1).toBool());
        QVERIFY(Whisper::isInstalled(QStringLiteral("small")));
        QCOMPARE(QFileInfo(Whisper::modelPath(Whisper::model(QStringLiteral("small")))).size(), 300000);
        QVERIFY(!QFileInfo::exists(Whisper::modelPath(Whisper::model(QStringLiteral("small"))) + QStringLiteral(".part")));

        // A missing file fails and leaves nothing behind.
        d.setUrlOverride(QStringLiteral("large-v3-turbo"), QUrl::fromLocalFile(dir.filePath(QStringLiteral("none"))));
        done.clear();
        d.download(QStringLiteral("large-v3-turbo"));
        QVERIFY(done.wait(10000));
        QVERIFY(!done.first().at(1).toBool());
        QVERIFY(!Whisper::isInstalled(QStringLiteral("large-v3-turbo")));

        QCOMPARE(InterviewDialog::suggestKey({"W01", "W02", "kant"}), QStringLiteral("W03"));
    }

    void modelsToChooseFrom()
    {
        QStringList ids, files;
        for (const Whisper::Model &m : Whisper::catalogue()) {
            ids << m.id;
            files << m.file;
            QVERIFY(m.bytes > 0 && m.memoryMb > 0 && !m.note.isEmpty());
            QCOMPARE(m.file, QStringLiteral("ggml-%1.bin").arg(m.id));
            QCOMPARE(m.englishOnly, m.id.contains(QLatin1String(".en")));
        }
        QVERIFY(ids.size() >= 15);
        QCOMPARE(ids.removeDuplicates(), 0);
        // Those of the versions before keep their names, so a downloaded model is still found.
        for (const char *old : {"large-v3-turbo-q5_0", "large-v3-turbo", "small", "base"})
            QVERIFY(ids.contains(QLatin1String(old)));

        // The recommended model follows the free memory.
        QCOMPARE(Whisper::recommendedModel(), QStringLiteral("large-v3-turbo-q5_0"));
        qputenv("MIDDEN_MEMORY_MB", "1500");
        QCOMPARE(Whisper::recommendedModel(), QStringLiteral("small-q5_1"));
        qputenv("MIDDEN_MEMORY_MB", "300");
        QCOMPARE(Whisper::recommendedModel(), QStringLiteral("base-q5_1"));
        qputenv("MIDDEN_MEMORY_MB", "8000");

        // Which one is used when none is named.
        const QByteArray usual = qgetenv("MIDDEN_MODELS_DIR");
        QTemporaryDir models;
        qputenv("MIDDEN_MODELS_DIR", QFile::encodeName(models.path()));
        const auto put = [](const char *id) {
            QFile f(Whisper::modelPath(Whisper::model(QLatin1String(id))));
            return f.open(QIODevice::WriteOnly) && f.write("fake") == 4;
        };
        QCOMPARE(Whisper::defaultModel(), QString());
        QVERIFY(put("small.en-q5_1"));
        QCOMPARE(Whisper::defaultModel(QStringLiteral("pl")), QString()); // it knows no Polish
        QCOMPARE(Whisper::defaultModel(), QString());
        QCOMPARE(Whisper::defaultModel(QStringLiteral("en")), QStringLiteral("small.en-q5_1"));
        QVERIFY(put("base"));
        QCOMPARE(Whisper::defaultModel(QStringLiteral("pl")), QStringLiteral("base"));
        QVERIFY(put("large-v3-turbo-q5_0"));
        QCOMPARE(Whisper::defaultModel(), QStringLiteral("large-v3-turbo-q5_0"));
        Whisper::chooseModel(QStringLiteral("small.en-q5_1"));
        QCOMPARE(Whisper::defaultModel(), QStringLiteral("small.en-q5_1"));
        QCOMPARE(Whisper::defaultModel(QStringLiteral("pl")), QStringLiteral("large-v3-turbo-q5_0"));
        Whisper::chooseModel(QString());
        qputenv("MIDDEN_MODELS_DIR", usual);
    }

    void howToGetWhisper()
    {
#ifdef Q_OS_LINUX
        QTemporaryDir dir;
        const auto on = [&](const QByteArray &release) {
            QFile f(dir.filePath(QStringLiteral("os-release")));
            if (!f.open(QIODevice::WriteOnly))
                return QString();
            f.write(release);
            f.close();
            qputenv("MIDDEN_OS_RELEASE", QFile::encodeName(f.fileName()));
            const QString command = Whisper::installCommand();
            qunsetenv("MIDDEN_OS_RELEASE");
            return command;
        };
        QCOMPARE(on("NAME=\"CachyOS Linux\"\nID=cachyos\nID_LIKE=arch\n"), QStringLiteral("sudo pacman -S whisper-cpp"));
        QCOMPARE(on("ID=debian\nVERSION_ID=\"14\"\n"), QStringLiteral("sudo apt install whisper.cpp-tools"));
        QCOMPARE(on("ID=debian\nVERSION_ID=\"13\"\n"), QString()); // no such package there
        QCOMPARE(on("ID=fedora\nVERSION_ID=44\n"), QString());      // the package has no program
#endif
        QCOMPARE(Whisper::downloadPage().host(), QStringLiteral("github.com"));
    }

    void longSegmentsAreCutIntoSentences()
    {
        const QStringList said = {"Od", "kiedy?", "Od", "roku", "1990,", "np.", "w", "fabryce.", "Tak.", "Potem", "ją", "zamknięto."};
        Transcript::Recognised r;
        QVERIFY(Transcript::fromWhisperJson(whisperJson({{0, said}}, 24000), &r));
        // Every word two seconds; "np. w" does not end a sentence.
        QCOMPARE(r.text, QStringLiteral("[00:00:00.0] Od kiedy?\n[00:00:04.0] Od roku 1990, np. w fabryce.\n"
                                        "[00:00:16.0] Tak.\n[00:00:18.0] Potem ją zamknięto.\n"));
        QCOMPARE(r.words.size(), said.size());
        // A short one stays together.
        QVERIFY(Transcript::fromWhisperJson(whisperJson({{0, said}}, 6000), &r));
        QCOMPARE(Transcript::parse(r.text).size(), 1);
        // And one whose pieces do not make up its text.
        QByteArray broken = whisperJson({{0, said}}, 24000);
        broken.replace("\" Tak.\"", "\" T\xEF\xBF\xBDk.\"");
        QVERIFY(Transcript::fromWhisperJson(broken, &r));
        QCOMPARE(Transcript::parse(r.text).size(), 1);
        QVERIFY(r.text.contains(QStringLiteral("Tak.")));
    }

    void blankTranscripts()
    {
        QVERIFY(Transcript::isBlank(QString()));
        QVERIFY(Transcript::isBlank(QStringLiteral("\n")));
        QVERIFY(Transcript::isBlank(Transcript::line(0, QStringLiteral("Anna"), QString()) + u'\n'));
        QVERIFY(!Transcript::isBlank(Transcript::line(0, QStringLiteral("Anna"), QStringLiteral("Tak."))));
        QVERIFY(!Transcript::isBlank(QStringLiteral("notatka")));
        QVERIFY(!Transcript::isBlank(QStringLiteral("notatka\n[00:00:01.0 Anna] ")));
    }

    void recordingWithoutFfmpeg()
    {
        if (!m_hasFfmpeg)
            QSKIP("ffmpeg is not installed"); // it makes the recording
        QTemporaryDir dir;
        const QString mp3 = dir.filePath(QStringLiteral("a.ogg")), wav = dir.filePath(QStringLiteral("a.wav"));
        QVERIFY(makeTone(mp3, 5));
        QString error;
        if (!QAudioDecoder().isSupported())
            QSKIP("no audio decoder here");
        QVERIFY2(Whisper::decodeWithQt(mp3, wav, nullptr, &error), qPrintable(error));
        QVERIFY(qAbs(QFileInfo(wav).size() - 5 * 32000) < 6000);
        QVERIFY(qAbs(Whisper::duration(wav) - 5000) < 200); // a WAV others can read
        // Something that is no recording is refused with a reason.
        const QString bad = dir.filePath(QStringLiteral("bad.mp3"));
        QFile f(bad);
        QVERIFY(f.open(QIODevice::WriteOnly));
        f.write("this is not sound");
        f.close();
        error.clear();
        QVERIFY(!Whisper::decodeWithQt(bad, wav, nullptr, &error));
        QVERIFY(!error.isEmpty());
        error.clear();
        QVERIFY(!Whisper::toWav(bad, wav, nullptr, &error));
        QVERIFY(!error.isEmpty());
    }

    // A recording let go over the window is all it takes.
    void dropAndNothingElse()
    {
        if (!m_hasFfmpeg)
            QSKIP("ffmpeg is not installed");
        installModel();
        QTemporaryDir home;
        const QByteArray usual = qgetenv("HOME");
        qputenv("HOME", QFile::encodeName(home.path()));
        const QString a = home.filePath(QStringLiteral("Anna Nowak.ogg")), b = home.filePath(QStringLiteral("drugi.wav"));
        QVERIFY(makeTone(a, 12));
        QVERIFY(makeTone(b, 12));
        QFile::remove(m_json + QStringLiteral(".log"));
        qputenv("MIDDEN_FAKE_SLEEP", "1");
        QString root;
        {
            MainWindow w;
            w.resize(1300, 800);
            w.show();
            bool asked = false;
            QTimer watch;
            connect(&watch, &QTimer::timeout, this, [&] {
                if (QWidget *d = QApplication::activeModalWidget()) {
                    asked = true;
                    d->close();
                }
            });
            watch.start(50);
            // No project is open: one for interviews is made.
            w.openDropped({a, b});
            root = QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation) + QStringLiteral("/MIDDEN/Interviews");
            QVERIFY(root.startsWith(home.path()));
            QVERIFY(QFileInfo::exists(root + QStringLiteral("/sources/W01.ogg")));
            QVERIFY(QFileInfo::exists(root + QStringLiteral("/sources/W02.wav")));
            QVERIFY(QFileInfo::exists(a)); // copied, not taken
            QCOMPARE(w.transcriptKey(), QStringLiteral("W01"));
            QVERIFY(w.isTranscribing());
            // Typed in the meantime.
            w.editor()->setPlainText(QStringLiteral("[00:00:01.0] moja notatka\n"));
            QTRY_VERIFY_WITH_TIMEOUT(!w.isTranscribing(), 20000);
            QVERIFY(!asked);
            QVERIFY(w.editor()->toPlainText().contains(QStringLiteral("Pracowałam w fabryce")));
            QVERIFY(read(root + QStringLiteral("/sources/W02.txt")).contains(QStringLiteral("Pracowałam w fabryce")));
            QVERIFY(read(root + QStringLiteral("/sources/W01-typed.txt")).contains(QStringLiteral("moja notatka")));
            // The language came from the recording and is remembered.
            QVERIFY(read(m_json + QStringLiteral(".log")).contains(QStringLiteral("-l auto")));
            ProjectData *live = w.findChild<ProjectData *>();
            QCOMPARE(live->source(QStringLiteral("W01")).language, QStringLiteral("pl"));
            // The file's name can be a person's: only in private/, never in what is shared.
            QVERIFY(live->source(QStringLiteral("W01")).label.isEmpty());
            QVERIFY(!read(root + QStringLiteral("/project.sql")).contains(QStringLiteral("Nowak")));
            QVERIFY(read(root + QStringLiteral("/private/recordings.txt")).contains(QStringLiteral("W01\tAnna Nowak.ogg")));
            QVERIFY(read(root + QStringLiteral("/.gitignore")).contains(QStringLiteral("private/")));
        }
        {
            // The next time the same project is used, with the next key.
            MainWindow w;
            w.openDropped({b});
            QCOMPARE(w.transcriptKey(), QStringLiteral("W03"));
            QVERIFY(QFileInfo::exists(root + QStringLiteral("/sources/W03.wav")));
            // Closing the window object stops the work instead of waiting for it.
            QVERIFY(w.isTranscribing());
        }
        qunsetenv("MIDDEN_FAKE_SLEEP");
        qputenv("HOME", usual);
    }

    void stopAndTryAgain()
    {
        if (!m_hasFfmpeg)
            QSKIP("ffmpeg is not installed");
        installModel();
        QTemporaryDir dir;
        QString first, error;
        QVERIFY(Project::create(dir.path(), &error, &first));
        const QString wav = m_home.filePath(QStringLiteral("stop.wav"));
        QVERIFY(makeTone(wav, 5));
        MainWindow w;
        w.resize(1300, 800);
        QVERIFY(w.openProject(dir.path(), first));
        w.show();
        qputenv("MIDDEN_FAKE_SLEEP", "30");
        w.openDropped({wav, wav});
        QVERIFY(w.isTranscribing());
        w.stopTranscription(QStringLiteral("W02")); // it was waiting
        QTest::qWait(300);
        w.stopTranscription(QStringLiteral("W01")); // it is running
        QTRY_VERIFY_WITH_TIMEOUT(!w.isTranscribing(), 5000);
        qunsetenv("MIDDEN_FAKE_SLEEP");
        // The empty transcript offers a button.
        QPushButton *button = nullptr;
        for (QPushButton *b : w.findChildren<QPushButton *>())
            if (b->isVisible() && b->text() == QLatin1String("Transcribe now"))
                button = b;
        QVERIFY(button);
        button->click();
        QVERIFY(w.isTranscribing());
        QTRY_VERIFY_WITH_TIMEOUT(!w.isTranscribing(), 20000);
        QVERIFY(w.editor()->toPlainText().contains(QStringLiteral("Pracowałam w fabryce")));
        QVERIFY(!button->isVisible());
        QVERIFY(!QFileInfo::exists(dir.filePath(QStringLiteral("sources/W01-typed.txt"))));
        // A recording of a removed source is not overwritten by the next one.
        ProjectData *live = w.findChild<ProjectData *>();
        QVERIFY(live->removeSource(QStringLiteral("W02"), &error));
        w.openDropped({wav});
        QCOMPARE(w.transcriptKey(), QStringLiteral("W03"));
        QTRY_VERIFY_WITH_TIMEOUT(!w.isTranscribing(), 20000);
    }

    // With nothing installed one window helps, and then the work begins by itself.
    void firstTime()
    {
        if (!m_hasFfmpeg)
            QSKIP("ffmpeg is not installed");
        const QByteArray usual = qgetenv("MIDDEN_MODELS_DIR");
        QTemporaryDir models, dir;
        qputenv("MIDDEN_MODELS_DIR", QFile::encodeName(models.path()));
        const QString model = m_home.filePath(QStringLiteral("model.bin"));
        QFile f(model);
        QVERIFY(f.open(QIODevice::WriteOnly));
        f.write(QByteArray(200000, 'm'));
        f.close();
        const QString wav = m_home.filePath(QStringLiteral("first.wav"));
        QVERIFY(makeTone(wav, 5));
        QString first, error;
        QVERIFY(Project::create(dir.path(), &error, &first));
        MainWindow w;
        QVERIFY(w.openProject(dir.path(), first));
        w.show();
        QVERIFY(SetupDialog::isNeeded());
        // "Not now": the recording is kept, nothing runs.
        QTimer::singleShot(300, this, [] {
            if (auto *d = qobject_cast<SetupDialog *>(QApplication::activeModalWidget()))
                d->reject();
        });
        w.openDropped({wav});
        QVERIFY(!w.isTranscribing());
        QCOMPARE(w.transcriptKey(), QStringLiteral("W01"));
        bool offered = false;
        QTimer::singleShot(300, this, [&] {
            auto *d = qobject_cast<SetupDialog *>(QApplication::activeModalWidget());
            if (!d)
                return;
            offered = d->models()->currentData().toString() == Whisper::recommendedModel();
            d->setUrlOverride(QUrl::fromLocalFile(model));
            d->downloadButton()->click();
        });
        w.openDropped({wav});
        QVERIFY(offered);
        QVERIFY(w.isTranscribing()); // no further click
        QTRY_VERIFY_WITH_TIMEOUT(!w.isTranscribing(), 20000);
        QVERIFY(w.editor()->toPlainText().contains(QStringLiteral("Pracowałam w fabryce")));
        QCOMPARE(Whisper::defaultModel(), Whisper::recommendedModel());
        Whisper::chooseModel(QString());
        qputenv("MIDDEN_MODELS_DIR", usual);
    }

    // An archive shaped like whisper.cpp's for Windows: the program in a folder, among others.
    Whisper::Archive makeArchive(const QString &dir, const QByteArray &script)
    {
        QDir().mkpath(dir + QStringLiteral("/Release"));
        for (const char *name : {"whisper-cli", "bench"}) {
            QFile f(dir + QStringLiteral("/Release/") + QLatin1String(name));
            if (!f.open(QIODevice::WriteOnly))
                return {};
            f.write(script);
            f.setPermissions(f.permissions() | QFileDevice::ExeOwner);
        }
        QProcess p;
        p.setWorkingDirectory(dir);
        p.start(QStringLiteral("bsdtar"), {QStringLiteral("-a"), QStringLiteral("-cf"), QStringLiteral("w.zip"),
                                           QStringLiteral("Release")});
        p.waitForFinished();
        QFile zip(dir + QStringLiteral("/w.zip"));
        if (!zip.open(QIODevice::ReadOnly))
            return {};
        const QByteArray data = zip.readAll();
        return {QUrl::fromLocalFile(zip.fileName()), data.size(),
                QCryptographicHash::hash(data, QCryptographicHash::Sha256).toHex()};
    }

    void programFromItsArchive()
    {
        if (QStandardPaths::findExecutable(QStringLiteral("bsdtar")).isEmpty())
            QSKIP("bsdtar is not installed");
        const QByteArray usual = qgetenv("MIDDEN_MODELS_DIR");
        const auto back = qScopeGuard([&] { qputenv("MIDDEN_MODELS_DIR", usual); });
        QTemporaryDir tmp;
        const QString models = tmp.filePath(QStringLiteral("Łucja Жук/models"));
        QDir().mkpath(models);
        qputenv("MIDDEN_MODELS_DIR", QFile::encodeName(models));
        const Whisper::Archive good = makeArchive(tmp.filePath(QStringLiteral("good")), "#!/bin/sh\nexit 0\n");
        QVERIFY(good.bytes > 0);
        QString error;
        // Not the file it should be: not even unpacked.
        QVERIFY(!Whisper::installProgram(good.url.toLocalFile(), QByteArray(64, '0'), &error));
        QVERIFY(!error.isEmpty());
        QVERIFY(QDir(models).isEmpty());
        // Unpacked but unable to start: nothing is left that would be found later.
        const Whisper::Archive bad = makeArchive(tmp.filePath(QStringLiteral("bad")), "#!/bin/sh\nexit 53\n");
        error.clear();
        QVERIFY(!Whisper::installProgram(bad.url.toLocalFile(), bad.sha256, &error));
        QVERIFY(error.contains(QStringLiteral("35"))); // the exit code, as Windows writes them
        QVERIFY(QDir(models).isEmpty());
        error.clear();
        QVERIFY2(Whisper::installProgram(good.url.toLocalFile(), good.sha256, &error), qPrintable(error));
        QCOMPARE(QDir(Whisper::programDir()).entryList(QDir::Files), QStringList{QStringLiteral("whisper-cli")});
        QCOMPARE(QDir(models).entryList(QDir::AllEntries | QDir::NoDotAndDotDot), QStringList{QStringLiteral("whisper.cpp")});
        // Again over the one that is there.
        QVERIFY2(Whisper::installProgram(good.url.toLocalFile(), good.sha256, &error), qPrintable(error));
    }

    // Where MIDDEN can fetch the program, one click brings both parts.
    void oneClickBringsBoth()
    {
        if (QStandardPaths::findExecutable(QStringLiteral("bsdtar")).isEmpty())
            QSKIP("bsdtar is not installed");
        const QByteArray usual = qgetenv("MIDDEN_MODELS_DIR"), whisper = qgetenv("MIDDEN_WHISPER");
        const auto back = qScopeGuard([&] {
            qputenv("MIDDEN_MODELS_DIR", usual);
            qputenv("MIDDEN_WHISPER", whisper);
            Whisper::chooseModel(QString());
        });
        QTemporaryDir tmp;
        qputenv("MIDDEN_MODELS_DIR", QFile::encodeName(tmp.filePath(QStringLiteral("models"))));
        const Whisper::Archive good = makeArchive(tmp.filePath(QStringLiteral("good")), "#!/bin/sh\nexit 0\n");
        const QString model = tmp.filePath(QStringLiteral("model.bin"));
        QFile f(model);
        QVERIFY(f.open(QIODevice::WriteOnly) && f.write(QByteArray(5000, 'm')) == 5000);
        f.close();
        // A computer without whisper-cli.
        qputenv("MIDDEN_WHISPER", "none");
        QVERIFY(Whisper::executable().isEmpty());

        SetupDialog d;
        d.setUrlOverride(QUrl::fromLocalFile(model));
        // A wrong checksum: said plainly, nothing kept, and the button works again.
        Whisper::Archive wrong = good;
        wrong.sha256 = QByteArray(64, '0');
        d.setArchiveOverride(wrong);
        d.show();
        QVERIFY(d.height() >= d.layout()->totalHeightForWidth(d.width()));
        d.downloadButton()->click();
        QTRY_VERIFY(d.downloadButton()->isEnabled() && d.downloadButton()->text() != QStringLiteral("Stop download"));
        QVERIFY(Whisper::executable().isEmpty());
        QVERIFY(Whisper::installedModels().isEmpty());
        QVERIFY(d.isVisible());
        QVERIFY(d.height() >= d.layout()->totalHeightForWidth(d.width())); // the whole message shows

        d.setArchiveOverride(good);
        QCOMPARE(d.downloadButton()->text(), QStringLiteral("Download both"));
        QSignalSpy accepted(&d, &QDialog::accepted);
        d.downloadButton()->click();
        QTRY_COMPARE_WITH_TIMEOUT(accepted.size(), 1, 10000);
        QCOMPARE(Whisper::executable(), Whisper::programDir() + QStringLiteral("/whisper-cli"));
        QCOMPARE(Whisper::installedModels(), QStringList{Whisper::recommendedModel()});
        QVERIFY(!QFile::exists(Whisper::programDir() + QStringLiteral(".zip")));
        QVERIFY(!SetupDialog::isNeeded());

        // The model is there, the program went missing: the same button brings only it.
        QVERIFY(QDir(Whisper::programDir()).removeRecursively());
        SetupDialog again;
        again.setArchiveOverride(good);
        again.show();
        QVERIFY(again.downloadButton()->isVisible());
        QVERIFY(!again.models()->isVisible());
        QSignalSpy done(&again, &QDialog::accepted);
        again.downloadButton()->click();
        QTRY_COMPARE_WITH_TIMEOUT(done.size(), 1, 10000);
        QVERIFY(!Whisper::executable().isEmpty());
    }

    void player()
    {
        if (!m_hasFfmpeg)
            QSKIP("ffmpeg is not installed");
        QTemporaryDir dir;
        const QString wav = dir.filePath(QStringLiteral("tone.wav"));
        QVERIFY(makeTone(wav, 20));
        PlayerBar bar;
        QVERIFY(!bar.isAudible()); // never through the speakers in tests
        bar.setSource(wav);
        QTRY_VERIFY_WITH_TIMEOUT(bar.duration() > 19000, 10000);
        bar.seek(7000);
        QTRY_COMPARE_WITH_TIMEOUT(bar.position(), 7000, 5000);
        bar.seekBy(-5000);
        QTRY_COMPARE_WITH_TIMEOUT(bar.position(), 2000, 5000);
        bar.seekBy(-5000);
        QTRY_COMPARE_WITH_TIMEOUT(bar.position(), 0, 5000);
    }

    void wholeInterviewInTheWindow()
    {
        if (!m_hasFfmpeg)
            QSKIP("ffmpeg is not installed");
        QTemporaryDir dir;
        QString first, error;
        QVERIFY2(Project::create(dir.path(), &error, &first), qPrintable(error));
        {
            QFile ignore(dir.filePath(QStringLiteral(".gitignore")));
            QVERIFY(ignore.open(QIODevice::ReadOnly));
            QVERIFY(ignore.readAll().contains("private/"));
        }
        QDir().mkpath(Whisper::modelsDir());
        {
            QFile model(Whisper::modelPath(Whisper::model(QStringLiteral("base"))));
            QVERIFY(model.open(QIODevice::WriteOnly));
            model.write("fake");
        }
        const QString wav = m_home.filePath(QStringLiteral("rozmowa.wav"));
        QVERIFY(makeTone(wav, 12));
        MainWindow w;
        w.resize(1400, 900);
        QVERIFY(w.openProject(dir.path(), first));
        w.show();

        // Added and transcribed in the background.
        QVERIFY(w.addInterview(wav, QStringLiteral("W01"), QStringLiteral("Anna"), QStringLiteral("pl"),
                               QStringLiteral("Badaczka;Anna"), QStringLiteral("base")));
        QVERIFY(QFileInfo::exists(dir.filePath(QStringLiteral("sources/W01.wav"))));
        QCOMPARE(w.transcriptKey(), QStringLiteral("W01"));
        QVERIFY(w.player()->isVisible());
        QVERIFY(w.editor()->transcriptMode());
        QTRY_VERIFY_WITH_TIMEOUT(!w.isTranscribing(), 20000);
        QTRY_VERIFY_WITH_TIMEOUT(w.editor()->toPlainText().contains(QStringLiteral("Pracowałam w fabryce")), 5000);
        QVERIFY(QFileInfo::exists(dir.filePath(QStringLiteral("sources/W01.words.json"))));
        // The window's own data: a second ProjectData on the same folder would rebuild its index.
        ProjectData *live = w.findChild<ProjectData *>();
        QVERIFY(live);
        QVERIFY(qAbs(live->source(QStringLiteral("W01")).duration - 12000) < 100);

        // Speakers: Alt+1 / Alt+2 on the line.
        Editor *ed = w.editor();
        QTextCursor c(ed->document());
        c.setPosition(int(ed->toPlainText().indexOf(QStringLiteral("opowie"))));
        ed->setTextCursor(c);
        w.setSpeaker(0);
        c.setPosition(int(ed->toPlainText().indexOf(QStringLiteral("fabryce"))));
        ed->setTextCursor(c);
        w.setSpeaker(1);
        QVERIFY(ed->toPlainText().startsWith(QStringLiteral("[00:00:00.0 Badaczka] Dzień dobry")));
        QVERIFY(ed->toPlainText().contains(QStringLiteral("[00:00:04.0 Anna] Pracowałam")));

        // A correction, then Ctrl+click plays from that word.
        c.setPosition(int(ed->toPlainText().indexOf(QStringLiteral("w fabryce"))));
        c.insertText(QStringLiteral("wtedy "));
        const QPoint word = ed->cursorRect([&] {
            QTextCursor k(ed->document());
            k.setPosition(int(ed->toPlainText().indexOf(QStringLiteral("dwadzieścia"))) + 2);
            return k;
        }()).center();
        QTest::mouseClick(ed->viewport(), Qt::LeftButton, Qt::ControlModifier, word);
        QTRY_VERIFY_WITH_TIMEOUT(qAbs(w.player()->position() - (4000 + 4 * (5000 / 6))) < 300, 5000);
        w.player()->pause();

        // Ctrl+Return: a new line at the playing moment, with the same speaker.
        c.setPosition(int(ed->toPlainText().indexOf(QStringLiteral("przez"))));
        ed->setTextCursor(c);
        w.insertTimedLine();
        QVERIFY2(ed->toPlainText().contains(QStringLiteral("fabryce\n[00:00:07.")), qPrintable(ed->toPlainText()));
        QVERIFY(ed->toPlainText().contains(QStringLiteral(" Anna] przez dwadzieścia")));

        // Coding the selection; the stripe follows the text.
        c.setPosition(int(ed->toPlainText().indexOf(QStringLiteral("To był"))));
        c.setPosition(int(ed->toPlainText().indexOf(QStringLiteral("czas.")) + 5), QTextCursor::KeepAnchor);
        ed->setTextCursor(c);
        const QString fragment = w.transcriptFragmentFromSelection();
        QVERIFY(!fragment.isEmpty());
        QCOMPARE(w.transcriptFragmentFromSelection(), fragment); // the same passage again
        ProjectData::Code hard{QString(), QStringLiteral("Trudności"), QString(), QString(), QString()};
        QVERIFY(live->saveCode(hard));
        QVERIFY(live->addCoding(fragment, hard.id));
        QTRY_COMPARE_WITH_TIMEOUT(ed->stripes().size(), 1, 3000);
        QCOMPARE(live->fragment(fragment).timeStart, 9000);
        QCOMPARE(live->fragment(fragment).quote, QStringLiteral("To był trudny czas."));
        auto *tree = w.codes()->findChild<QTreeWidget *>();
        QVERIFY(tree && tree->topLevelItemCount() == 1);
        QVERIFY(tree->topLevelItem(0)->text(0).contains(QStringLiteral("Trudności")));

        c.setPosition(0);
        c.insertText(QStringLiteral("[00:00:00.0 Badaczka] (nagranie zaczyna się w połowie zdania)\n"));
        QVERIFY(w.save());
        const ProjectData::Fragment moved = live->fragment(fragment);
        QCOMPARE(ed->toPlainText().mid(moved.start, moved.end - moved.start), QStringLiteral("To był trudny czas."));
        QTRY_COMPARE_WITH_TIMEOUT(ed->stripes().first().start, moved.start, 3000);

        // Quoting it in a text, and following the citation back to the moment.
        QVERIFY(w.openFile(first));
        QVERIFY(!w.editor()->transcriptMode());
        QVERIFY(!w.player()->isVisible());
        QTextCursor end(w.editor()->document());
        end.movePosition(QTextCursor::End);
        w.editor()->setTextCursor(end);
        w.insertQuote(fragment);
        QVERIFY2(w.editor()->toPlainText().contains(QStringLiteral("To był trudny czas.” [@W01 0:09]")),
                 qPrintable(w.editor()->toPlainText()));
        const auto item = Citations::parse(QStringLiteral("[@W01 0:09]")).first().items.first();
        QCOMPARE(w.citationLabel(item), QStringLiteral("Anna, 0:09"));
        QVERIFY(w.citationTooltip(item).contains(QStringLiteral("To był trudny czas.")));
        w.openCitation(QStringLiteral("W01"), 0, QStringLiteral("To był trudny czas."), 9000);
        SourceView *sv = w.findChild<SourceView *>();
        QVERIFY(sv && sv->isInterview());
        QVERIFY(sv->lastQuoteFound());
        QCOMPARE(sv->textView()->textCursor().selectedText(), QStringLiteral("To był trudny czas."));
        QTRY_COMPARE_WITH_TIMEOUT(sv->player()->position(), 9000, 5000);
        QVERIFY(!sv->player()->isPlaying()); // shown, not played

        // Coding from the source panel.
        QTextCursor sc(sv->textView()->document());
        sc.setPosition(int(sv->textView()->toPlainText().indexOf(QStringLiteral("Dzień"))));
        sc.setPosition(int(sv->textView()->toPlainText().indexOf(QStringLiteral("dobry")) + 5), QTextCursor::KeepAnchor);
        sv->textView()->setTextCursor(sc);
        const QString greeting = sv->fragmentFromSelection();
        QVERIFY(!greeting.isEmpty());
        QCOMPARE(live->fragment(greeting).timeStart, 0);
        QCOMPARE(live->fragment(greeting).quote, QStringLiteral("Dzień dobry"));
    }

private:
    static QString read(const QString &path)
    {
        QFile f(path);
        return f.open(QIODevice::ReadOnly) ? QString::fromUtf8(f.readAll()) : QString();
    }
    static void installModel()
    {
        QDir().mkpath(Whisper::modelsDir());
        QFile f(Whisper::modelPath(Whisper::model(QStringLiteral("base"))));
        if (f.open(QIODevice::WriteOnly))
            f.write("fake");
    }

    QTemporaryDir m_home;
    QString m_fake, m_json;
    bool m_hasFfmpeg = false;
};

QTEST_MAIN(TestInterviews)
#include "test_interviews.moc"
