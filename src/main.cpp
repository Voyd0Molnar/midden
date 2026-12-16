// SPDX-License-Identifier: MPL-2.0
#include "app/MainWindow.h"
#include "app/StandardButtons.h"
#include "claims/ClaimMapView.h"
#include "claims/ClaimsPanel.h"
#include "editor/Editor.h"
#include "search/SearchPanel.h"
#include "history/History.h"
#include "history/HistoryDialog.h"

#include <QListWidget>

#include <memory>
#include "app/Themes.h"
#include "preview/PreviewPanel.h"

#include <QApplication>
#include <QCommandLineParser>
#include <QElapsedTimer>
#include <QIcon>
#include <QLibraryInfo>
#include <QLocale>
#include <QSettings>
#include <QTemporaryDir>
#include <QTimer>
#include <QTranslator>

int main(int argc, char *argv[])
{
    QApplication app(argc, argv);
    QApplication::setApplicationName(QStringLiteral("MIDDEN"));
    QApplication::setOrganizationName(QStringLiteral("midden"));
    QApplication::setApplicationVersion(QStringLiteral(MIDDEN_VERSION));
    QApplication::setWindowIcon(QIcon(QStringLiteral(":/icons/midden.svg")));
    // Wayland finds the icon and groups windows through the desktop entry's name.
    QGuiApplication::setDesktopFileName(QStringLiteral(MIDDEN_APP_ID));

    QCommandLineParser parser;
    parser.setApplicationDescription(QStringLiteral("MIDDEN — a writing environment for the humanities"));
    parser.addHelpOption();
    parser.addVersionOption();
    QCommandLineOption fileOpt(QStringLiteral("file"), QStringLiteral("Text to open in the project."), QStringLiteral("path"));
    QCommandLineOption shotOpt(QStringLiteral("screenshot"),
                               QStringLiteral("Render the window to an image and quit (for testing)."),
                               QStringLiteral("png"));
    QCommandLineOption sizeOpt(QStringLiteral("size"), QStringLiteral("Window size for --screenshot."),
                               QStringLiteral("WxH"), QStringLiteral("1400x860"));
    QCommandLineOption viOpt(QStringLiteral("vi"), QStringLiteral("Start with the vi mode on."));
    QCommandLineOption themeOpt(QStringLiteral("theme"), QStringLiteral("Colour theme to use."), QStringLiteral("name"));
    QCommandLineOption langOpt(QStringLiteral("lang"), QStringLiteral("Interface language (pl, en, ru, da, zh_CN, ja)."),
                               QStringLiteral("code"));
    QCommandLineOption citationOpt(QStringLiteral("citation"),
                                   QStringLiteral("Open the n-th citation (from 1) of the text in the source panel."),
                                   QStringLiteral("n"));
    QCommandLineOption mapOpt(QStringLiteral("map"), QStringLiteral("Show the map tab (laid out at once)."));
    QCommandLineOption claimOpt(QStringLiteral("conclusion"),
                                QStringLiteral("Show the conclusions map with this conclusion chosen and the cursor at its first use."),
                                QStringLiteral("id"));
    QCommandLineOption searchOpt(QStringLiteral("search"), QStringLiteral("Show the Search tab with these words searched."),
                                 QStringLiteral("words"));
    QCommandLineOption askOpt(QStringLiteral("ask"), QStringLiteral("Show the Search tab with this question asked."),
                              QStringLiteral("question"));
    QCommandLineOption historyOpt(QStringLiteral("history"), QStringLiteral("With --screenshot: capture the version history window."));
    parser.addOptions({fileOpt, shotOpt, sizeOpt, viOpt, themeOpt, langOpt, citationOpt, mapOpt, claimOpt, searchOpt, askOpt,
                       historyOpt});
    parser.addPositionalArgument(QStringLiteral("project"), QStringLiteral("Project folder to open."));
    parser.process(app);

    const QString shot = parser.value(shotOpt);
    QTemporaryDir screenshotSettings;
    if (!shot.isEmpty()) {
        // A screenshot run must not touch the user's real settings.
        QSettings::setDefaultFormat(QSettings::IniFormat);
        QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, screenshotSettings.path());
    }

    // Language: the user's choice, else the system's; English is the source text.
    const QString language = parser.isSet(langOpt) ? parser.value(langOpt)
                                                   : QSettings().value(QStringLiteral("ui/language")).toString();
    const QLocale locale = language.isEmpty() ? QLocale() : QLocale(language);
    QLocale::setDefault(locale);
    QTranslator qtTranslator, appTranslator;
    if (qtTranslator.load(locale, QStringLiteral("qtbase"), QStringLiteral("_"),
                          QLibraryInfo::path(QLibraryInfo::TranslationsPath)))
        app.installTranslator(&qtTranslator);
    if (appTranslator.load(locale, QStringLiteral("midden"), QStringLiteral("_"), QStringLiteral(":/i18n")))
        app.installTranslator(&appTranslator);
    StandardButtons::install(&app);

    const QString theme = parser.isSet(themeOpt) ? parser.value(themeOpt)
                                                 : QSettings().value(QStringLiteral("view/theme")).toString();
    // The system palette when empty; the rounded look in any case, also when a saved
    // theme is gone or the custom theme file is broken.
    QString themeError;
    if (!Themes::apply(theme, &themeError)) {
        qWarning("%s", qPrintable(themeError));
        Themes::apply(QString());
    }
    // The offscreen platform has no desktop font settings; screenshots get a usual UI font.
    if (!shot.isEmpty() && QGuiApplication::platformName() == QLatin1String("offscreen")) {
        QFont f(QStringLiteral("Noto Sans"));
        f.setPointSizeF(10);
        QApplication::setFont(f);
    }

    MainWindow w;
    const QStringList args = parser.positionalArguments();
    if (!args.isEmpty())
        w.openProject(args.first(), parser.value(fileOpt));
    else if (shot.isEmpty())
        w.openLastProject();
    if (parser.isSet(viOpt))
        w.setViMode(true);
    if (parser.isSet(citationOpt))
        w.openNthCitation(parser.value(citationOpt).toInt() - 1);

    if (!shot.isEmpty()) {
        const QStringList wh = parser.value(sizeOpt).split(u'x');
        w.resize(wh.value(0).toInt(), wh.value(1).toInt());
        w.show();
        if (parser.isSet(mapOpt))
            w.showMap(true);
        if (parser.isSet(claimOpt)) {
            const QString id = parser.value(claimOpt);
            const qsizetype at = w.editor()->toPlainText().indexOf(QStringLiteral("[[w/") + id);
            if (at >= 0) {
                QTextCursor c(w.editor()->document());
                c.setPosition(int(at));
                w.editor()->setTextCursor(c);
                w.editor()->centerCursor();
            }
            w.showClaim(id);
            QApplication::processEvents();
            w.claims()->map()->settle();
        }
        if (parser.isSet(searchOpt) || parser.isSet(askOpt)) {
            w.showSearch();
            w.searchPanel()->setQuery(parser.isSet(askOpt) ? parser.value(askOpt) : parser.value(searchOpt));
        }
        // Wait for LaTeX blocks, the index and an answer (at most 60 s), then capture.
        auto *timer = new QTimer(&w);
        auto *elapsed = new QElapsedTimer;
        elapsed->start();
        auto asked = std::make_shared<bool>(!parser.isSet(askOpt) && !parser.isSet(searchOpt));
        const bool ask = parser.isSet(askOpt);
        const bool history = parser.isSet(historyOpt);
        QObject::connect(timer, &QTimer::timeout, &w, [&w, shot, timer, elapsed, asked, ask, history] {
            if (!*asked && !w.isIndexing()) {
                *asked = true;
                if (ask)
                    w.searchPanel()->ask();
                else
                    w.searchPanel()->search();
                return;
            }
            if ((w.preview()->hasPendingBlocks() || w.isIndexing() || !*asked || w.searchPanel()->isBusy())
                && elapsed->elapsed() < 60000)
                return;
            timer->stop();
            delete elapsed;
            if (history && w.history() && w.history()->isOn()) {
                auto *dialog = new HistoryDialog(w.history(), w.currentRelativeFile(),
                                                 [&w](const QString &f) { return w.currentText(f); }, &w);
                if (dialog->versionList()->count() > 1)
                    dialog->versionList()->setCurrentRow(1);
                dialog->show();
                QApplication::processEvents();
                dialog->grab().save(shot);
            } else {
                w.grab().save(shot);
            }
            QApplication::quit();
        });
        QTimer::singleShot(800, &w, [timer] { timer->start(200); });
        return app.exec();
    }

    w.show();
    return app.exec();
}
