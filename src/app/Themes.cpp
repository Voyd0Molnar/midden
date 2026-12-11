// SPDX-License-Identifier: MPL-2.0
#include "Themes.h"

#include <QApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QStandardPaths>
#include <QStyle>
#include <QStyleFactory>

namespace {

struct RoleName {
    const char *name;
    QPalette::ColorRole role;
};

constexpr RoleName kRoles[] = {
    {"window", QPalette::Window},
    {"windowText", QPalette::WindowText},
    {"base", QPalette::Base},
    {"alternateBase", QPalette::AlternateBase},
    {"text", QPalette::Text},
    {"button", QPalette::Button},
    {"buttonText", QPalette::ButtonText},
    {"brightText", QPalette::BrightText},
    {"highlight", QPalette::Highlight},
    {"highlightedText", QPalette::HighlightedText},
    {"link", QPalette::Link},
    {"linkVisited", QPalette::LinkVisited},
    {"placeholderText", QPalette::PlaceholderText},
    {"toolTipBase", QPalette::ToolTipBase},
    {"toolTipText", QPalette::ToolTipText},
    {"light", QPalette::Light},
    {"midlight", QPalette::Midlight},
    {"dark", QPalette::Dark},
    {"mid", QPalette::Mid},
    {"shadow", QPalette::Shadow},
};

QString g_systemStyle;
QPalette g_systemPalette;
bool g_systemSaved = false;

void saveSystem()
{
    if (g_systemSaved)
        return;
    g_systemStyle = QApplication::style()->name();
    g_systemPalette = QApplication::palette();
    g_systemSaved = true;
}

QColor dimmed(const QColor &c, const QColor &towards)
{
    return QColor((c.red() + towards.red()) / 2, (c.green() + towards.green()) / 2, (c.blue() + towards.blue()) / 2);
}

} // namespace

QPalette Themes::paletteFromJson(const QJsonObject &colors, const QPalette &base)
{
    QPalette p = base;
    for (const RoleName &r : kRoles) {
        const QColor c = QColor::fromString(colors.value(QLatin1String(r.name)).toString());
        if (c.isValid())
            p.setColor(QPalette::All, r.role, c);
    }
    // Disabled text reads as disabled: halfway towards the background.
    p.setColor(QPalette::Disabled, QPalette::Text, dimmed(p.color(QPalette::Text), p.color(QPalette::Base)));
    p.setColor(QPalette::Disabled, QPalette::WindowText,
               dimmed(p.color(QPalette::WindowText), p.color(QPalette::Window)));
    p.setColor(QPalette::Disabled, QPalette::ButtonText,
               dimmed(p.color(QPalette::ButtonText), p.color(QPalette::Button)));
    return p;
}

QJsonObject Themes::paletteToJson(const QPalette &palette)
{
    QJsonObject o;
    for (const RoleName &r : kRoles)
        o.insert(QLatin1String(r.name), palette.color(QPalette::Active, r.role).name(QColor::HexArgb));
    return o;
}

QList<Themes::Theme> Themes::curated()
{
    static QList<Theme> cache;
    if (!cache.isEmpty())
        return cache;
    QFile f(QStringLiteral(":/themes.json"));
    if (!f.open(QIODevice::ReadOnly))
        return {};
    const QJsonArray list = QJsonDocument::fromJson(f.readAll()).array();
    QPalette start = QApplication::palette();
    for (const QJsonValue &v : list) {
        const QJsonObject o = v.toObject();
        cache.append({o.value(QLatin1String("name")).toString(),
                      paletteFromJson(o.value(QLatin1String("colors")).toObject(), start)});
    }
    return cache;
}

QString Themes::customThemePath()
{
    return QStandardPaths::writableLocation(QStandardPaths::AppDataLocation) + QStringLiteral("/theme.json");
}

bool Themes::ensureCustomThemeFile(QString *error)
{
    const QString path = customThemePath();
    if (QFileInfo::exists(path))
        return true;
    QDir().mkpath(QFileInfo(path).absolutePath());
    QFile f(path);
    if (!f.open(QIODevice::WriteOnly)) {
        if (error)
            *error = tr("Cannot create %1").arg(path);
        return false;
    }
    QJsonObject root;
    root.insert(QStringLiteral("exampleColors"), paletteToJson(QApplication::palette()));
    f.write(QJsonDocument(root).toJson(QJsonDocument::Indented));
    return true;
}

bool Themes::loadCustom(QPalette *palette, QString *error)
{
    QFile f(customThemePath());
    if (!f.open(QIODevice::ReadOnly)) {
        if (error)
            *error = tr("Cannot open %1").arg(customThemePath());
        return false;
    }
    QJsonParseError parseError;
    const QJsonDocument doc = QJsonDocument::fromJson(f.readAll(), &parseError);
    if (doc.isNull()) {
        if (error)
            *error = tr("theme.json is not valid JSON: %1").arg(parseError.errorString());
        return false;
    }
    const QJsonObject root = doc.object();
    QJsonObject colors = root.value(QLatin1String("exampleColors")).toObject();
    if (colors.isEmpty())
        colors = root.value(QLatin1String("colors")).toObject();
    if (colors.isEmpty()) {
        if (error)
            *error = tr("theme.json has no \"exampleColors\" object");
        return false;
    }
    saveSystem();
    *palette = paletteFromJson(colors, g_systemPalette);
    return true;
}

bool Themes::apply(const QString &id, QString *error)
{
    saveSystem();
    if (id.isEmpty()) {
        QApplication::setStyle(QStyleFactory::create(g_systemStyle));
        QApplication::setPalette(g_systemPalette);
        return true;
    }
    QPalette palette;
    if (id == customId()) {
        if (!ensureCustomThemeFile(error) || !loadCustom(&palette, error))
            return false;
    } else {
        bool found = false;
        for (const Theme &t : curated()) {
            if (t.name == id) {
                palette = t.palette;
                found = true;
                break;
            }
        }
        if (!found) {
            if (error)
                *error = tr("Unknown theme: %1").arg(id);
            return false;
        }
    }
    // Native styles may ignore the palette; Fusion follows it everywhere.
    QApplication::setStyle(QStyleFactory::create(QStringLiteral("Fusion")));
    QApplication::setPalette(palette);
    return true;
}
