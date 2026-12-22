// SPDX-License-Identifier: MPL-2.0
#include "ClaimsPanel.h"

#include "app/Shortcuts.h"
#include "claims/ClaimMapView.h"
#include "coding/Picker.h"
#include "interviews/Transcript.h"
#include "project/ProjectData.h"

#include <QApplication>
#include <QClipboard>
#include <QHBoxLayout>
#include <QInputDialog>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLabel>
#include <QListWidget>
#include <QMenu>
#include <QMessageBox>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QSplitter>
#include <QStackedWidget>
#include <QToolButton>
#include <QVBoxLayout>

namespace {
enum Role { FragmentRole = Qt::UserRole + 1, FromRole, ToRole };
const char kLayoutSetting[] = "claims/layout";

QLabel *heading(const QString &text)
{
    auto *l = new QLabel(text);
    QFont f = l->font();
    f.setWeight(QFont::DemiBold);
    f.setPointSizeF(f.pointSizeF() * 0.92);
    l->setFont(f);
    l->setForegroundRole(QPalette::PlaceholderText);
    return l;
}

QString relationPhrase(ProjectData::Relation r)
{
    switch (r) {
    case ProjectData::Relation::Supports: return ClaimsPanel::tr("supports");
    case ProjectData::Relation::Contradicts: return ClaimsPanel::tr("contradicts");
    case ProjectData::Relation::Premise: return ClaimsPanel::tr("is a premise of");
    case ProjectData::Relation::Specifies: return ClaimsPanel::tr("specifies");
    }
    return {};
}
} // namespace

ClaimsPanel::ClaimsPanel(QWidget *parent)
    : QWidget(parent)
    , m_map(new ClaimMapView)
{
    auto *newButton = new QPushButton(tr("New conclusion…"));
    connect(newButton, &QPushButton::clicked, this, [this] { newClaim(); });
    auto chip = [this](int which) {
        auto *b = new QToolButton;
        b->setAutoRaise(true);
        b->setVisible(false);
        connect(b, &QToolButton::clicked, this, [this, which] { cycle(which); });
        return b;
    };
    m_unusedChip = chip(0);
    m_unusedChip->setToolTip(tr("Conclusions not used in any text yet; click to go through them"));
    m_bareChip = chip(1);
    m_bareChip->setToolTip(tr("Conclusions with no fragment and no supporting conclusion; click to go through them"));
    m_conflictChip = chip(2);
    m_conflictChip->setToolTip(tr("Contradicting conclusions that no text discusses together; click to go through them"));
    auto *fit = new QToolButton;
    fit->setText(QStringLiteral("⤢"));
    fit->setAutoRaise(true);
    fit->setToolTip(tr("Fit the map to the panel"));
    connect(fit, &QToolButton::clicked, m_map, &ClaimMapView::fitToView);

    auto *bar = new QHBoxLayout;
    bar->setContentsMargins(8, 4, 8, 4);
    bar->setSpacing(4);
    bar->addWidget(newButton);
    bar->addStretch(1);
    bar->addWidget(fit);
    // The checks' chips on a line of their own: beside the button, three of them
    // squeezed it and cut their own words in a panel of the usual width.
    auto *chips = new QHBoxLayout;
    chips->setContentsMargins(8, 0, 8, 0);
    chips->setSpacing(4);
    chips->addWidget(m_unusedChip);
    chips->addWidget(m_bareChip);
    chips->addWidget(m_conflictChip);
    chips->addStretch(1);

    // Details of the chosen claim
    m_none = new QLabel(tr("Choose a conclusion on the map to see its evidence.\n"
                           "Shift+drag from one conclusion to another to relate them."));
    m_none->setAlignment(Qt::AlignCenter);
    m_none->setWordWrap(true);
    m_none->setForegroundRole(QPalette::PlaceholderText);

    m_reference = new QLabel;
    m_reference->setTextInteractionFlags(Qt::TextSelectableByMouse);
    auto *insert = new QPushButton(tr("Insert into the text"));
    m_insert = insert;
    connect(insert, &QPushButton::clicked, this, [this] {
        if (!m_selected.isEmpty())
            emit insertReferenceRequested(m_selected);
    });
    auto *more = new QToolButton;
    more->setText(QStringLiteral("⋯"));
    more->setAutoRaise(true);
    more->setPopupMode(QToolButton::InstantPopup);
    auto *moreMenu = new QMenu(more);
    moreMenu->addAction(tr("Copy the reference"), this, [this] {
        QApplication::clipboard()->setText(QStringLiteral("[[%1]]").arg(Claims::target(m_selected)));
    });
    moreMenu->addAction(tr("Add a relation…"), this, &ClaimsPanel::addRelationFromDetails);
    moreMenu->addSeparator();
    moreMenu->addAction(tr("Delete conclusion…"), this, [this] { removeClaim(m_selected); });
    more->setMenu(moreMenu);
    auto *top = new QHBoxLayout;
    top->setContentsMargins(0, 0, 0, 0);
    top->addWidget(m_reference, 1);
    top->addWidget(insert);
    top->addWidget(more);

    m_text = new QPlainTextEdit;
    m_text->setPlaceholderText(tr("The conclusion in one or two sentences"));
    m_text->setFixedHeight(m_text->fontMetrics().lineSpacing() * 3 + 16);
    m_text->setTabChangesFocus(true);
    m_saveTimer.setSingleShot(true);
    m_saveTimer.setInterval(700);
    connect(&m_saveTimer, &QTimer::timeout, this, &ClaimsPanel::saveText);
    connect(m_text, &QPlainTextEdit::textChanged, this, [this] {
        if (!m_filling)
            m_saveTimer.start();
    });

    m_usageLabel = new QLabel;
    m_usageLabel->setWordWrap(true);
    m_usageLabel->setForegroundRole(QPalette::PlaceholderText);

    m_evidence = new QListWidget;
    m_evidence->setWordWrap(true);
    m_evidence->setContextMenuPolicy(Qt::CustomContextMenu);
    m_evidence->setToolTip(tr("Double-click opens the fragment in its source"));
    connect(m_evidence, &QListWidget::itemActivated, this,
            [this](QListWidgetItem *item) { emit fragmentActivated(item->data(FragmentRole).toString()); });
    connect(m_evidence, &QListWidget::customContextMenuRequested, this, [this](const QPoint &pos) {
        QListWidgetItem *item = m_evidence->itemAt(pos);
        if (!item)
            return;
        const QString f = item->data(FragmentRole).toString();
        QMenu menu;
        menu.addAction(tr("Show in source"), this, [this, f] { emit fragmentActivated(f); });
        menu.addAction(tr("Insert quotation into the text"), this, [this, f] { emit insertQuoteRequested(f); });
        menu.addSeparator();
        menu.addAction(tr("Remove from this conclusion"), this, [this, f] { m_data->removeEvidence(m_selected, f); });
        menu.exec(m_evidence->viewport()->mapToGlobal(pos));
    });

    m_relations = new QListWidget;
    m_relations->setWordWrap(true);
    m_relations->setContextMenuPolicy(Qt::CustomContextMenu);
    connect(m_relations, &QListWidget::itemActivated, this, [this](QListWidgetItem *item) {
        const QString other = item->data(FromRole).toString() == m_selected ? item->data(ToRole).toString()
                                                                           : item->data(FromRole).toString();
        select(other);
        m_map->centerOn(other);
    });
    connect(m_relations, &QListWidget::customContextMenuRequested, this, [this](const QPoint &pos) {
        QListWidgetItem *item = m_relations->itemAt(pos);
        if (item)
            edgeMenu(item->data(FromRole).toString(), item->data(ToRole).toString(),
                     m_relations->viewport()->mapToGlobal(pos));
    });

    auto *details = new QWidget;
    auto *dl = new QVBoxLayout(details);
    dl->setContentsMargins(8, 6, 8, 4);
    dl->setSpacing(4);
    dl->addLayout(top);
    dl->addWidget(m_text);
    dl->addWidget(m_usageLabel);
    dl->addWidget(heading(tr("Evidence")));
    dl->addWidget(m_evidence, 3);
    dl->addWidget(heading(tr("Relations")));
    dl->addWidget(m_relations, 2);

    m_detailsStack = new QStackedWidget;
    m_detailsStack->addWidget(m_none);
    m_detailsStack->addWidget(details);

    auto *split = new QSplitter(Qt::Vertical);
    split->setChildrenCollapsible(false);
    split->addWidget(m_map);
    split->addWidget(m_detailsStack);
    split->setStretchFactor(0, 3);
    split->setStretchFactor(1, 2);

    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(0);
    layout->addLayout(bar);
    layout->addLayout(chips);
    layout->addWidget(split, 1);

    connect(m_map, &ClaimMapView::claimSelected, this, &ClaimsPanel::select);
    connect(m_map, &ClaimMapView::claimActivated, this, [this](const QString &id) {
        select(id);
        m_text->setFocus();
    });
    connect(m_map, &ClaimMapView::relationDrawn, this,
            [this](const QString &from, const QString &to) { chooseRelation(from, to, QCursor::pos()); });
    connect(m_map, &ClaimMapView::nodeMenuRequested, this, &ClaimsPanel::nodeMenu);
    connect(m_map, &ClaimMapView::edgeMenuRequested, this, &ClaimsPanel::edgeMenu);
    connect(m_map, &ClaimMapView::backgroundMenuRequested, this, [this](const QPoint &pos) {
        QMenu menu;
        menu.addAction(tr("New conclusion…"), this, [this] { newClaim(); });
        menu.addSeparator();
        menu.addAction(tr("Lay out again"), m_map, &ClaimMapView::unpinAll);
        menu.addAction(tr("Fit the map to the panel"), m_map, &ClaimMapView::fitToView);
        menu.exec(pos);
    });
    connect(m_map, &ClaimMapView::placementChanged, this, &ClaimsPanel::savePlacement);
    showDetails();
}

void ClaimsPanel::setProject(ProjectData *data)
{
    m_data = data;
    m_selected.clear();
    m_usage.clear();
    refresh(m_usage);
}

QString ClaimsPanel::shortText(const QString &id, int length) const
{
    QString t = m_data ? m_data->claim(id).text : id;
    if (t.size() > length)
        t = t.left(length - 1).trimmed() + QStringLiteral("…");
    return t;
}

QString ClaimsPanel::describe(const ProjectData *data, const QString &fragmentId, int quoteLength)
{
    const ProjectData::Fragment f = data->fragment(fragmentId);
    if (f.id.isEmpty())
        return {};
    const ProjectData::Source s = data->source(f.source);
    QString where = f.source;
    if (s.isInterview())
        where += u' ' + Transcript::formatShort(qMax<qint64>(0, f.timeStart));
    else if (f.page > 0)
        where += u' ' + tr("p. %1").arg(f.page);
    QString quote = f.quote;
    if (quote.size() > quoteLength)
        quote = quote.left(quoteLength - 1).trimmed() + QStringLiteral("…");
    return QStringLiteral("%1 — “%2”").arg(where, quote);
}

void ClaimsPanel::showKeys()
{
    m_insert->setToolTip(Shortcuts::inText(tr("Insert a reference to this conclusion at the cursor (Ctrl+Shift+L inserts any)")));
    if (m_data)
        refresh();
}

void ClaimsPanel::refresh(const Claims::Usage &usage)
{
    m_usage = usage;
    QList<ClaimMapView::Node> nodes;
    QList<ClaimMapView::Edge> edges;
    QHash<QString, QPointF> placed;
    if (m_data && m_data->isOpen()) {
        const QList<ProjectData::Claim> claims = m_data->claims();
        const QList<ProjectData::ClaimRelation> relations = m_data->relations();
        QStringList ids;
        QHash<QString, int> evidence;
        for (const ProjectData::Claim &c : claims) {
            ids << c.id;
            evidence.insert(c.id, int(m_data->evidenceOf(c.id).size()));
        }
        QList<Claims::Relation> rel;
        for (const ProjectData::ClaimRelation &r : relations)
            rel << Claims::Relation{r.from, r.to, r.kind == ProjectData::Relation::Contradicts,
                                    r.kind == ProjectData::Relation::Supports || r.kind == ProjectData::Relation::Premise};
        m_check = Claims::check(ids, rel, evidence, usage);
        for (const ProjectData::Claim &c : claims)
            nodes << ClaimMapView::Node{c.id, c.text, evidence.value(c.id), m_check.unused.contains(c.id),
                                        m_check.bare.contains(c.id)};
        for (const ProjectData::ClaimRelation &r : relations) {
            bool undiscussed = false;
            for (const auto &[a, b] : m_check.undiscussed)
                undiscussed = undiscussed || (a == r.from && b == r.to);
            edges << ClaimMapView::Edge{r.from, r.to, r.kind, undiscussed};
        }
        const QJsonObject layout = QJsonDocument::fromJson(m_data->setting(QLatin1String(kLayoutSetting)).toUtf8()).object();
        for (auto it = layout.begin(); it != layout.end(); ++it) {
            const QJsonArray xy = it.value().toArray();
            if (xy.size() == 2)
                placed.insert(it.key(), QPointF(xy.at(0).toDouble(), xy.at(1).toDouble()));
        }
    } else {
        m_check = {};
    }
    m_map->setContent(nodes, edges, placed);
    auto setChip = [](QToolButton *b, int n, const QString &text) {
        b->setVisible(n > 0);
        b->setText(text);
    };
    setChip(m_unusedChip, int(m_check.unused.size()), tr("%n unused", nullptr, int(m_check.unused.size())));
    setChip(m_bareChip, int(m_check.bare.size()), tr("%n without evidence", nullptr, int(m_check.bare.size())));
    setChip(m_conflictChip, int(m_check.undiscussed.size()),
            tr("%n open contradiction(s)", nullptr, int(m_check.undiscussed.size())));
    if (m_data && !m_selected.isEmpty() && m_data->claim(m_selected).id.isEmpty())
        m_selected.clear();
    m_map->setSelected(m_selected);
    showDetails();
}

void ClaimsPanel::select(const QString &id)
{
    if (m_saveTimer.isActive()) {
        m_saveTimer.stop();
        saveText();
    }
    m_selected = id;
    m_map->setSelected(id);
    showDetails();
}

void ClaimsPanel::setParagraphClaims(const QStringList &ids)
{
    m_map->setHighlighted(QSet<QString>(ids.begin(), ids.end()));
}

void ClaimsPanel::showDetails()
{
    if (!m_data || m_selected.isEmpty()) {
        m_detailsStack->setCurrentWidget(m_none);
        return;
    }
    const ProjectData::Claim c = m_data->claim(m_selected);
    m_detailsStack->setCurrentIndex(1);
    m_reference->setText(QStringLiteral("◆ [[%1]]").arg(Claims::target(c.id)));
    // Never rewrite the text under the user's fingers.
    if (!m_text->hasFocus() && m_text->toPlainText() != c.text) {
        m_filling = true;
        m_text->setPlainText(c.text);
        m_filling = false;
    }
    const QStringList files = m_usage.value(c.id);
    m_usageLabel->setText(files.isEmpty() ? tr("Not used in any text yet.") : tr("Used in: %1").arg(files.join(QStringLiteral(", "))));

    m_evidence->clear();
    for (const QString &f : m_data->evidenceOf(c.id)) {
        auto *item = new QListWidgetItem(describe(m_data, f, 140), m_evidence);
        item->setData(FragmentRole, f);
        item->setToolTip(m_data->fragment(f).quote.left(600));
    }
    if (m_evidence->count() == 0) {
        auto *item = new QListWidgetItem(Shortcuts::inText(tr("No fragments yet: select words in a source and press Ctrl+L.")), m_evidence);
        item->setFlags(Qt::NoItemFlags);
    }
    m_relations->clear();
    for (const ProjectData::ClaimRelation &r : m_data->relations()) {
        if (r.from != c.id && r.to != c.id)
            continue;
        const QString text = r.from == c.id ? QStringLiteral("→ %1: %2").arg(relationPhrase(r.kind), shortText(r.to, 80))
                                            : QStringLiteral("← %1 %2").arg(shortText(r.from, 80), relationPhrase(r.kind));
        auto *item = new QListWidgetItem(text, m_relations);
        item->setData(FromRole, r.from);
        item->setData(ToRole, r.to);
    }
    if (m_relations->count() == 0) {
        auto *item = new QListWidgetItem(tr("No relations: Shift+drag on the map from this conclusion to another."), m_relations);
        item->setFlags(Qt::NoItemFlags);
    }
}

void ClaimsPanel::saveText()
{
    if (!m_data || m_selected.isEmpty())
        return;
    ProjectData::Claim c = m_data->claim(m_selected);
    const QString text = m_text->toPlainText().simplified();
    if (c.id.isEmpty() || text.isEmpty() || text == c.text)
        return;
    c.text = text; // the id stays, so references in texts keep working
    m_data->saveClaim(c);
}

void ClaimsPanel::savePlacement()
{
    if (!m_data)
        return;
    QJsonObject o;
    const QHash<QString, QPointF> placed = m_map->placedPositions();
    for (auto it = placed.cbegin(); it != placed.cend(); ++it)
        o.insert(it.key(), QJsonArray{qRound(it.value().x()), qRound(it.value().y())});
    m_data->setSetting(QLatin1String(kLayoutSetting),
                       o.isEmpty() ? QString() : QString::fromUtf8(QJsonDocument(o).toJson(QJsonDocument::Compact)));
}

QString ClaimsPanel::newClaim(const QString &given)
{
    if (!m_data || !m_data->isOpen())
        return {};
    QString text = given.simplified();
    if (text.isEmpty()) {
        bool ok = false;
        text = QInputDialog::getMultiLineText(this, tr("New conclusion"), tr("The conclusion in one or two sentences:"),
                                              QString(), &ok)
                   .simplified();
        if (!ok || text.isEmpty())
            return {};
    }
    ProjectData::Claim c;
    c.text = text;
    QString error;
    if (!m_data->saveClaim(c, &error)) {
        emit message(error);
        return {};
    }
    select(c.id);
    return c.id;
}

void ClaimsPanel::chooseRelation(const QString &from, const QString &to, const QPoint &globalPos)
{
    QMenu menu;
    menu.addSection(QStringLiteral("“%1” → “%2”").arg(shortText(from, 32), shortText(to, 32)));
    for (ProjectData::Relation kind : {ProjectData::Relation::Supports, ProjectData::Relation::Premise,
                                       ProjectData::Relation::Specifies, ProjectData::Relation::Contradicts}) {
        menu.addAction(relationPhrase(kind), this, [this, from, to, kind] { m_data->setRelation({from, to, kind}); });
    }
    menu.exec(globalPos);
}

void ClaimsPanel::nodeMenu(const QString &id, const QPoint &globalPos)
{
    QMenu menu;
    menu.addAction(tr("Insert into the text"), this, [this, id] { emit insertReferenceRequested(id); });
    menu.addAction(tr("Add a relation…"), this, [this, id] {
        select(id);
        addRelationFromDetails();
    });
    menu.addSeparator();
    menu.addAction(tr("Delete conclusion…"), this, [this, id] { removeClaim(id); });
    menu.exec(globalPos);
}

void ClaimsPanel::edgeMenu(const QString &from, const QString &to, const QPoint &globalPos)
{
    QMenu menu;
    QMenu *kinds = menu.addMenu(tr("Change to"));
    for (ProjectData::Relation kind : {ProjectData::Relation::Supports, ProjectData::Relation::Premise,
                                       ProjectData::Relation::Specifies, ProjectData::Relation::Contradicts})
        kinds->addAction(relationPhrase(kind), this, [this, from, to, kind] { m_data->setRelation({from, to, kind}); });
    menu.addAction(tr("Reverse the direction"), this, [this, from, to] {
        for (const ProjectData::ClaimRelation &r : m_data->relations())
            if (r.from == from && r.to == to)
                m_data->setRelation({to, from, r.kind});
    });
    menu.addSeparator();
    menu.addAction(tr("Remove relation"), this, [this, from, to] { m_data->removeRelation(from, to); });
    menu.exec(globalPos);
}

void ClaimsPanel::addRelationFromDetails()
{
    if (!m_data || m_selected.isEmpty())
        return;
    Picker picker(tr("Conclusion to relate to…"), this);
    QList<Picker::Item> items;
    for (const ProjectData::Claim &c : m_data->claims())
        if (c.id != m_selected)
            items << Picker::Item{c.id, c.text, {}, false, c.id, {}};
    picker.setItems(items);
    picker.move(mapToGlobal(QPoint(20, height() / 3)));
    if (picker.exec() != QDialog::Accepted || picker.chosen().isEmpty())
        return;
    chooseRelation(m_selected, picker.chosen(), QCursor::pos());
}

void ClaimsPanel::removeClaim(const QString &id)
{
    if (!m_data || id.isEmpty())
        return;
    const int used = int(m_usage.value(id).size());
    QString question = tr("Delete the conclusion “%1”? Its fragments stay.").arg(shortText(id, 60));
    if (used > 0)
        question += u'\n' + tr("It is still referenced in %n text(s); those references will show as missing.", nullptr, used);
    if (QMessageBox::question(this, tr("Delete conclusion"), question) != QMessageBox::Yes)
        return;
    m_data->removeClaim(id);
}

void ClaimsPanel::cycle(int which)
{
    QStringList list;
    if (which == 0)
        list = QStringList(m_check.unused.begin(), m_check.unused.end());
    else if (which == 1)
        list = QStringList(m_check.bare.begin(), m_check.bare.end());
    else
        for (const auto &[a, b] : m_check.undiscussed)
            list << a;
    if (list.isEmpty())
        return;
    list.sort();
    m_cycle[which] = (m_cycle[which] + 1) % int(list.size());
    const QString id = list.at(m_cycle[which]);
    select(id);
    m_map->centerOn(id);
}
