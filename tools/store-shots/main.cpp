// SPDX-License-Identifier: MPL-2.0
// Two Store pictures that need a hand on the mouse: the menu on a selected
// quotation, and the shortcuts window. Run by tools/store-screenshots.sh.
//   midden-store-shots <language> <project> <text> <n-th citation> <menu.png> <shortcuts.png>
#include "app/MainWindow.h"
#include "app/Shortcuts.h"
#include "app/StandardButtons.h"
#include "app/Themes.h"
#include "editor/Editor.h"
#include "preview/PreviewPanel.h"
#include "sources/Citations.h"

#include <QApplication>
#include <QElapsedTimer>
#include <QLibraryInfo>
#include <QLocale>
#include <QMenu>
#include <QPainter>
#include <QSettings>
#include <QTemporaryDir>
#include <QTextBlock>
#include <QTranslator>
#include <QTreeWidget>

namespace {

void waitFor(int ms)
{
    QElapsedTimer t;
    t.start();
    while (t.elapsed() < ms)
        QApplication::processEvents(QEventLoop::AllEvents, 20);
}

// `top` drawn over the window's picture, where it opens on the screen.
bool save(QWidget &window, QWidget &top, const QPoint &at, const QString &file)
{
    QPixmap picture = window.grab();
    const QPixmap over = top.grab();
    QPainter p(&picture);
    p.drawPixmap(at, over);
    p.setPen(window.palette().color(QPalette::Mid));
    p.drawRect(QRectF(at, over.deviceIndependentSize()).adjusted(-0.5, -0.5, 0.5, 0.5));
    p.end();
    return picture.save(file);
}

} // namespace

int main(int argc, char **argv)
{
    QApplication app(argc, argv);
    const QStringList args = app.arguments();
    if (args.size() != 7)
        return 2;
    app.setOrganizationName(QStringLiteral("midden"));
    app.setApplicationName(QStringLiteral("midden-store-shots"));
    QTemporaryDir settings; // never the user's own settings
    QSettings::setDefaultFormat(QSettings::IniFormat);
    QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, settings.path());

    const QLocale locale(args.at(1));
    QLocale::setDefault(locale);
    QTranslator qtTranslator, translator;
    if (qtTranslator.load(locale, QStringLiteral("qtbase"), QStringLiteral("_"),
                          QLibraryInfo::path(QLibraryInfo::TranslationsPath)))
        app.installTranslator(&qtTranslator);
    // The program's translations, built beside it.
    if (!translator.load(locale, QStringLiteral("midden"), QStringLiteral("_"), app.applicationDirPath()))
        return 8;
    app.installTranslator(&translator);
    StandardButtons::install(&app);
    Themes::apply(QString());
    QFont font(QStringLiteral("Noto Sans"));
    font.setPointSizeF(10);
    QApplication::setFont(font);

    MainWindow w;
    w.openProject(args.at(2), args.at(3));
    w.resize(1280, 720);
    w.show();
    waitFor(800);
    for (int i = 0; i < 100 && (w.isIndexing() || w.preview()->hasPendingBlocks()); ++i)
        waitFor(100);

    // The quotation before the n-th citation, selected, with the menu under its last line.
    Editor *editor = w.editor();
    const QString text = editor->toPlainText();
    const auto citations = Citations::parse(text);
    const int n = args.at(4).toInt() - 1;
    if (n < 0 || n >= citations.size())
        return 3;
    qsizetype start = -1;
    const QString quote = Citations::quoteBefore(text, citations.at(n).start, &start);
    const qsizetype from = quote.isEmpty() ? -1 : text.indexOf(quote.left(8), qMax<qsizetype>(start, 0));
    if (from < 0)
        return 4;
    QTextCursor c(editor->document());
    c.setPosition(int(from));
    c.setPosition(int(from + quote.size()), QTextCursor::KeepAnchor);
    editor->setTextCursor(c);
    waitFor(300);
    const QPoint spot = editor->cursorRect().bottomLeft();
    QMenu *menu = editor->buildMenu(editor->cursorRect().center());
    if (menu->actions().isEmpty())
        return 5;
    menu->ensurePolished();
    menu->resize(menu->sizeHint());
    menu->setActiveAction(menu->actions().constFirst());
    if (!save(w, *menu, editor->viewport()->mapTo(&w, spot) + QPoint(0, 4), args.at(5)))
        return 6;

    c.setPosition(0);
    editor->setTextCursor(c);
    ShortcutsDialog dialog(w.shortcuts(), false, &w);
    dialog.resize(640, 560);
    dialog.show();
    dialog.select(QStringLiteral("file.checkWork"));
    waitFor(300);
    const QPoint middle((w.width() - dialog.width()) / 2, (w.height() - dialog.height()) / 2);
    return save(w, dialog, middle, args.at(6)) ? 0 : 7;
}
