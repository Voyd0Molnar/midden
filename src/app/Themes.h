// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <QCoreApplication>
#include <QJsonObject>
#include <QList>
#include <QPalette>
#include <QString>

// Colour themes as JSON palettes, the same format as B.LAIR_QT:
//  - built-in themes: a list of {"name", "colors": {role: "#RRGGBB"}}
//  - the user's own theme.json: {"exampleColors": {role: "#AARRGGBB"}}
// Role names follow QPalette (window, windowText, base, text, highlight, ...).
class Themes
{
    Q_DECLARE_TR_FUNCTIONS(Themes)
public:
    struct Theme {
        QString name;
        QPalette palette;
    };

    static QString systemId() { return QString(); }
    static QString customId() { return QStringLiteral("custom"); }

    static QList<Theme> curated();
    static QString customThemePath();
    // Creates theme.json from the current palette when there is none yet.
    static bool ensureCustomThemeFile(QString *error = nullptr);
    static bool loadCustom(QPalette *palette, QString *error = nullptr);

    static QPalette paletteFromJson(const QJsonObject &colors, const QPalette &base);
    static QJsonObject paletteToJson(const QPalette &palette);

    // Remembers the platform's own style and palette on first call.
    static bool apply(const QString &id, QString *error = nullptr);
    // The rounded look: a style sheet computed from the palette's colours.
    static QString styleSheet(const QPalette &palette);
    // The window colour, made distinct from the panels when a theme has them equal.
    static QPalette withChrome(QPalette palette);
};
