// SPDX-License-Identifier: MPL-2.0
#include "Themes.h"

#include <QApplication>
#include <QImage>
#include <QMenu>
#include <QPainter>
#include <QTemporaryDir>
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

namespace {
// Menus and tooltips get rounded corners only with a translucent window.
class RoundedPopups : public QObject
{
public:
    using QObject::QObject;
    bool eventFilter(QObject *watched, QEvent *event) override
    {
        if (event->type() == QEvent::Polish && watched->isWidgetType()) {
            auto *w = static_cast<QWidget *>(watched);
            if ((qobject_cast<QMenu *>(w) || w->inherits("QTipLabel")) && !w->testAttribute(Qt::WA_WState_Created)) {
                w->setAttribute(Qt::WA_TranslucentBackground);
                w->setWindowFlag(Qt::FramelessWindowHint);
                w->setWindowFlag(Qt::NoDropShadowWindowHint);
            }
        }
        return false;
    }
};

// Small arrow images for spin and combo boxes and for folders in trees, in the
// theme's colour. Style sheets take images only from files, so they go to a
// folder that lives as long as the program.
enum class Arrow { Up, Down, Right };
QString arrowFile(const QColor &color, Arrow arrow)
{
    static QTemporaryDir dir;
    static const char *names[] = {"up", "down", "right"};
    const QString name = QStringLiteral("%1-%2").arg(QLatin1String(names[int(arrow)]), color.name().mid(1));
    const QString path = dir.filePath(name + QStringLiteral(".png"));
    if (!QFileInfo::exists(path)) {
        for (int scale : {1, 2}) {
            const bool across = arrow == Arrow::Right;
            QImage img((across ? 5 : 8) * scale, (across ? 8 : 5) * scale, QImage::Format_ARGB32_Premultiplied);
            img.fill(Qt::transparent);
            QPainter p(&img);
            p.setRenderHint(QPainter::Antialiasing);
            p.setPen(QPen(color, 1.4 * scale, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
            const qreal w = img.width(), h = img.height(), m = 0.9 * scale;
            QPolygonF chevron;
            switch (arrow) {
            case Arrow::Up: chevron = {{m, h - m}, {w / 2, m}, {w - m, h - m}}; break;
            case Arrow::Down: chevron = {{m, m}, {w / 2, h - m}, {w - m, m}}; break;
            case Arrow::Right: chevron = {{m, m}, {w - m, h / 2}, {m, h - m}}; break;
            }
            p.drawPolyline(chevron);
            p.end();
            img.save(scale == 1 ? path : dir.filePath(name + QStringLiteral("@2x.png")));
        }
    }
    return path;
}

QString rgba(const QColor &c, qreal alpha)
{
    return QStringLiteral("rgba(%1, %2, %3, %4)").arg(c.red()).arg(c.green()).arg(c.blue()).arg(qRound(alpha * 255));
}
QColor mixed(const QColor &a, const QColor &b, qreal t)
{
    return QColor::fromRgbF(a.redF() * (1 - t) + b.redF() * t, a.greenF() * (1 - t) + b.greenF() * t,
                            a.blueF() * (1 - t) + b.blueF() * t);
}
void applyLook(const QPalette &palette)
{
    static RoundedPopups *filter = nullptr;
    if (!filter) {
        filter = new RoundedPopups(qApp);
        qApp->installEventFilter(filter);
    }
    QApplication::setStyle(QStyleFactory::create(QStringLiteral("Fusion")));
    QApplication::setPalette(palette);
    qApp->setStyleSheet(Themes::styleSheet(palette));
}
} // namespace

QPalette Themes::withChrome(QPalette p)
{
    const QColor base = p.color(QPalette::Base);
    const QColor window = p.color(QPalette::Window);
    if (qAbs(base.lightness() - window.lightness()) >= 8)
        return p;
    const bool dark = base.lightness() < 128;
    const QColor chrome = dark ? base.darker(135) : base.darker(106);
    for (auto group : {QPalette::Active, QPalette::Inactive, QPalette::Disabled})
        p.setColor(group, QPalette::Window, chrome);
    return p;
}

QString Themes::styleSheet(const QPalette &p)
{
    const QColor window = p.color(QPalette::Window);
    const QColor base = p.color(QPalette::Base);
    const QColor text = p.color(QPalette::Text);
    const QColor wtext = p.color(QPalette::WindowText);
    const QColor button = p.color(QPalette::Button);
    const QColor btext = p.color(QPalette::ButtonText);
    const QColor hl = p.color(QPalette::Highlight);
    const QColor hltext = p.color(QPalette::HighlightedText);
    const bool dark = base.lightness() < 128;
    const QColor border = mixed(base, text, dark ? 0.16 : 0.14);
    const QColor muted = mixed(text, base, 0.38);
    const QColor buttonHover = dark ? button.lighter(118) : button.darker(105);
    const QColor buttonDown = dark ? button.lighter(130) : button.darker(112);

    QString css = QStringLiteral(R"(
* { outline: 0; }
QMenuBar { background: transparent; padding: 3px 6px; }
QMenuBar::item { background: transparent; padding: 4px 10px; border-radius: 7px; }
QMenuBar::item:selected { background: @HOVER; }
QMenu { background: @BASE; color: @TEXT; border: 1px solid @BORDER; border-radius: 10px; padding: 6px; }
QMenu::item { padding: 5px 28px 5px 26px; border-radius: 6px; margin: 1px 0; }
QMenu::item:selected { background: @HL; color: @HLTEXT; }
QMenu::item:disabled { color: @MUTED; }
QMenu::separator { height: 1px; background: @BORDER; margin: 5px 10px; }
QMenu::indicator { width: 14px; height: 14px; left: 7px; }
QToolTip { background: @BASE; color: @TEXT; border: 1px solid @BORDER; border-radius: 8px; padding: 5px 8px; }
QPushButton { background: @BUTTON; color: @BTEXT; border: 1px solid @BORDER; border-radius: 8px; padding: 5px 14px; min-height: 18px; }
QPushButton:hover { background: @BUTTONHOVER; }
QPushButton:pressed { background: @BUTTONDOWN; }
QPushButton:default { border: 1px solid @HL; }
QPushButton:disabled { color: @MUTED; }
QToolButton { background: transparent; border: none; border-radius: 7px; padding: 3px 9px; color: @WTEXT; }
QToolButton:hover { background: @HOVER; }
QToolButton:checked { background: @SOFT; color: @TEXT; }
QToolButton:pressed { background: @SOFT; }
QToolButton#stageTile { color: @MUTEDW; padding: 4px 14px; border-radius: 9px; }
QToolButton#stageTile:hover { background: @HOVER; color: @WTEXT; }
QToolButton#stageTile:checked { background: @SOFT; color: @WTEXT; font-weight: 600; }
QToolButton#stageTile::menu-indicator { image: none; width: 0; }
QLabel#stageArrow { color: @MUTEDW; padding: 0 2px; }
QLineEdit, QSpinBox, QDoubleSpinBox, QComboBox, QDateEdit {
    background: @BASE; color: @TEXT; border: 1px solid @BORDER; border-radius: 7px; padding: 4px 8px;
    selection-background-color: @HL; selection-color: @HLTEXT; min-height: 18px; }
QLineEdit:focus, QSpinBox:focus, QDoubleSpinBox:focus, QComboBox:focus { border: 1px solid @HL; }
QDialogButtonBox { dialogbuttonbox-buttons-have-icons: 0; }
QSpinBox, QDoubleSpinBox { padding-right: 20px; }
QSpinBox::up-button, QDoubleSpinBox::up-button { subcontrol-origin: border; subcontrol-position: top right; width: 18px; border: none; background: transparent; border-top-right-radius: 7px; margin: 1px 1px 0 0; }
QSpinBox::down-button, QDoubleSpinBox::down-button { subcontrol-origin: border; subcontrol-position: bottom right; width: 18px; border: none; background: transparent; border-bottom-right-radius: 7px; margin: 0 1px 1px 0; }
QSpinBox::up-button:hover, QSpinBox::down-button:hover, QDoubleSpinBox::up-button:hover, QDoubleSpinBox::down-button:hover { background: @HOVER; }
QSpinBox::up-arrow, QDoubleSpinBox::up-arrow { image: url(@UPARROW); width: 8px; height: 5px; }
QSpinBox::down-arrow, QDoubleSpinBox::down-arrow { image: url(@DOWNARROW); width: 8px; height: 5px; }
QComboBox { padding-right: 22px; }
QComboBox::drop-down { border: none; width: 20px; subcontrol-origin: padding; subcontrol-position: center right; }
QComboBox::down-arrow { image: url(@DOWNARROW); width: 8px; height: 5px; }
QComboBox QAbstractItemView { background: @BASE; border: 1px solid @BORDER; border-radius: 8px; padding: 4px; selection-background-color: @HL; }
QTabWidget::pane { border: none; background: transparent; }
QTabWidget::tab-bar { left: 4px; }
QTabBar { background: transparent; qproperty-drawBase: 0; }
QTabBar::tab { background: transparent; color: @MUTED; border: none; border-radius: 7px; padding: 4px 9px; margin: 5px 1px 3px 1px; }
QTabBar::tab:hover { background: @HOVER; color: @TEXT; }
QTabBar::tab:selected { background: @SOFT; color: @TEXT; }
QTreeView, QTreeWidget, QListView, QListWidget { background: @BASE; border: none; show-decoration-selected: 0; }
QTreeView::item, QListView::item { padding: 3px 4px; border-radius: 6px; margin: 1px 0; }
QTreeView::item:hover, QListView::item:hover { background: @HOVER; }
QTreeView::item:selected, QListView::item:selected { background: @SOFT; color: @TEXT; }
QTreeView::branch:selected, QTreeView::branch:hover { background: @BASE; }
QTreeView::branch:has-children:closed { image: url(@RIGHTARROW); }
QTreeView::branch:has-children:open { image: url(@DOWNARROW); }
QScrollBar:vertical { background: transparent; width: 10px; margin: 2px 1px; }
QScrollBar:horizontal { background: transparent; height: 10px; margin: 1px 2px; }
QScrollBar::handle { background: @SCROLL; border-radius: 4px; }
QScrollBar::handle:vertical { min-height: 32px; margin: 0 2px; }
QScrollBar::handle:horizontal { min-width: 32px; margin: 2px 0; }
QScrollBar::handle:hover { background: @SCROLLHOVER; }
QScrollBar::add-line, QScrollBar::sub-line { width: 0; height: 0; border: none; background: none; }
QScrollBar::add-page, QScrollBar::sub-page { background: none; }
QAbstractScrollArea::corner { background: transparent; }
QSplitter::handle { background: transparent; }
QStatusBar { background: transparent; color: @MUTEDW; }
QStatusBar::item { border: none; }
QStatusBar QLabel { color: @MUTEDW; padding: 0 4px; }
QProgressBar { background: @HOVER; border: none; border-radius: 4px; max-height: 8px; min-height: 8px; text-align: center; color: transparent; }
QProgressBar::chunk { background: @HL; border-radius: 4px; }
QGroupBox { border: 1px solid @BORDER; border-radius: 10px; margin-top: 12px; padding: 8px; }
QGroupBox::title { subcontrol-origin: margin; left: 10px; padding: 0 4px; }
)");
    const QList<QPair<QString, QString>> vars = {
        {QStringLiteral("@UPARROW"), arrowFile(muted, Arrow::Up)},
        {QStringLiteral("@DOWNARROW"), arrowFile(muted, Arrow::Down)},
        {QStringLiteral("@RIGHTARROW"), arrowFile(muted, Arrow::Right)},
        {QStringLiteral("@SCROLLHOVER"), rgba(text, 0.42)},
        {QStringLiteral("@SCROLL"), rgba(text, 0.22)},
        {QStringLiteral("@BUTTONHOVER"), buttonHover.name()},
        {QStringLiteral("@BUTTONDOWN"), buttonDown.name()},
        {QStringLiteral("@BUTTON"), button.name()},
        {QStringLiteral("@BTEXT"), btext.name()},
        {QStringLiteral("@HLTEXT"), hltext.name()},
        {QStringLiteral("@HL"), hl.name()},
        {QStringLiteral("@HOVER"), rgba(text, dark ? 0.09 : 0.07)},
        {QStringLiteral("@SOFT"), rgba(hl, dark ? 0.32 : 0.2)},
        {QStringLiteral("@BORDER"), border.name()},
        {QStringLiteral("@MUTEDW"), mixed(wtext, window, 0.3).name()},
        {QStringLiteral("@MUTED"), muted.name()},
        {QStringLiteral("@BASE"), base.name()},
        {QStringLiteral("@WTEXT"), wtext.name()},
        {QStringLiteral("@TEXT"), text.name()},
    };
    for (const auto &[k, v] : vars)
        css.replace(k, v);
    return css;
}

bool Themes::apply(const QString &id, QString *error)
{
    saveSystem();
    if (id.isEmpty()) {
        applyLook(withChrome(g_systemPalette));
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
    applyLook(withChrome(palette));
    return true;
}
