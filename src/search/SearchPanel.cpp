// SPDX-License-Identifier: MPL-2.0
#include "SearchPanel.h"

#include "ai/AskSources.h"
#include "ai/LocalModels.h"
#include "interviews/Transcript.h"

#include <QAbstractTextDocumentLayout>
#include <QApplication>
#include <QCheckBox>
#include <QComboBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMenu>
#include <QPainter>
#include <QPushButton>
#include <QStyledItemDelegate>
#include <QTextDocument>
#include <QVBoxLayout>

namespace {
enum Role { IndexRole = Qt::UserRole + 1 };

// List items drawn from a little HTML: the place, then the words with the matches marked.
class HtmlDelegate : public QStyledItemDelegate
{
public:
    using QStyledItemDelegate::QStyledItemDelegate;

    void paint(QPainter *p, const QStyleOptionViewItem &option, const QModelIndex &index) const override
    {
        QStyleOptionViewItem opt = option;
        initStyleOption(&opt, index);
        const QString html = opt.text;
        opt.text.clear();
        const QWidget *w = opt.widget;
        (w ? w->style() : QApplication::style())->drawControl(QStyle::CE_ItemViewItem, &opt, p, w);
        QTextDocument doc;
        doc.setDefaultFont(opt.font);
        doc.setDocumentMargin(6);
        doc.setHtml(html);
        doc.setTextWidth(opt.rect.width());
        p->save();
        p->translate(opt.rect.topLeft());
        QAbstractTextDocumentLayout::PaintContext ctx;
        ctx.palette = opt.palette;
        ctx.palette.setColor(QPalette::Text, opt.state & QStyle::State_Selected
                                                 ? opt.palette.color(QPalette::HighlightedText)
                                                 : opt.palette.color(QPalette::Text));
        doc.documentLayout()->draw(p, ctx);
        p->restore();
    }

    QSize sizeHint(const QStyleOptionViewItem &option, const QModelIndex &index) const override
    {
        QStyleOptionViewItem opt = option;
        initStyleOption(&opt, index);
        QTextDocument doc;
        doc.setDefaultFont(opt.font);
        doc.setDocumentMargin(6);
        doc.setHtml(opt.text);
        const int width = opt.widget ? opt.widget->width() - 24 : 260;
        doc.setTextWidth(qMax(120, width));
        return QSize(int(doc.idealWidth()), int(doc.size().height()) + 2);
    }
};

// The sentence around a position, within [from, to).
QPair<int, int> sentenceAround(const QString &text, int pos, int from, int to)
{
    auto ends = [](QChar c) { return c == u'.' || c == u'?' || c == u'!' || c == u'…' || c == u'\n'; };
    int s = pos;
    while (s > from && !(ends(text.at(s - 1)) && (s - 1 == from || text.at(s).isSpace() || text.at(s - 1) == u'\n')))
        --s;
    int e = pos;
    while (e < to && !ends(text.at(e)))
        ++e;
    if (e < to && text.at(e) != u'\n')
        ++e;
    while (s < e && text.at(s).isSpace())
        ++s;
    while (e > s && text.at(e - 1).isSpace())
        --e;
    // A very long "sentence" (a table, a list): keep it short around the word.
    if (e - s > 320) {
        s = qMax(s, pos - 120);
        e = qMin(e, pos + 200);
    }
    return {s, e};
}
} // namespace

SearchPanel::SearchPanel(QWidget *parent)
    : QWidget(parent)
    , m_query(new QLineEdit)
    , m_kinds(new QComboBox)
    , m_meaning(new QCheckBox(tr("By meaning")))
    , m_ask(new QPushButton(tr("Ask the sources")))
    , m_stop(new QPushButton(tr("Stop")))
    , m_status(new QLabel)
    , m_list(new QListWidget)
{
    m_query->setPlaceholderText(tr("Search sources, interviews and texts…"));
    m_query->setClearButtonEnabled(true);
    m_query->setToolTip(tr("All words must occur, in any form (pracy, pracą, praca). \"Quotation marks\" find a phrase. "
                           "Enter asks the sources when the text is a question."));
    m_kinds->addItem(tr("Everything"), int(SearchIndex::All));
    m_kinds->addItem(tr("Sources"), int(SearchIndex::Source));
    m_kinds->addItem(tr("Interviews"), int(SearchIndex::Interview));
    m_kinds->addItem(tr("Texts"), int(SearchIndex::Text));
    m_kinds->addItem(tr("Conclusions"), int(SearchIndex::Claim));
    m_meaning->setToolTip(tr("Also find passages that say the same in other words (a local language model)"));
    m_ask->setToolTip(tr("A local model reads the passages found for your question and points at the words that "
                         "answer it. Only words that are really in your sources are shown."));
    m_stop->setVisible(false);
    m_status->setWordWrap(true);
    m_status->setForegroundRole(QPalette::PlaceholderText);
    m_status->setTextFormat(Qt::RichText);
    connect(m_status, &QLabel::linkActivated, this, [this] { emit modelsRequested(); });
    m_list->setItemDelegate(new HtmlDelegate(m_list));
    m_list->setWordWrap(true);
    m_list->setVerticalScrollMode(QAbstractItemView::ScrollPerPixel);
    m_list->setContextMenuPolicy(Qt::CustomContextMenu);
    m_list->setUniformItemSizes(false);

    auto *options = new QHBoxLayout;
    options->setContentsMargins(0, 0, 0, 0);
    options->addWidget(m_kinds, 1);
    options->addWidget(m_meaning);
    auto *buttons = new QHBoxLayout;
    buttons->setContentsMargins(0, 0, 0, 0);
    buttons->addWidget(m_ask, 1);
    buttons->addWidget(m_stop);
    auto *l = new QVBoxLayout(this);
    l->setContentsMargins(6, 6, 6, 6);
    l->setSpacing(5);
    l->addWidget(m_query);
    l->addLayout(options);
    l->addLayout(buttons);
    l->addWidget(m_status);
    l->addWidget(m_list, 1);

    m_debounce.setSingleShot(true);
    m_debounce.setInterval(250);
    connect(&m_debounce, &QTimer::timeout, this, &SearchPanel::search);
    connect(m_query, &QLineEdit::textEdited, this, [this] { m_debounce.start(); });
    connect(m_query, &QLineEdit::returnPressed, this, [this] {
        if (m_query->text().trimmed().endsWith(u'?') || m_query->text().trimmed().endsWith(u'？'))
            ask();
        else
            search();
    });
    connect(m_kinds, &QComboBox::currentIndexChanged, this, &SearchPanel::search);
    connect(m_meaning, &QCheckBox::toggled, this, [this](bool on) {
        if (on && m_models && !m_models->unavailable(LocalModels::Embedding).isEmpty()) {
            showStatus(m_models->unavailable(LocalModels::Embedding) + QStringLiteral(" <a href=\"models\">%1</a>")
                                                                            .arg(tr("Language models…")));
            const QSignalBlocker block(m_meaning);
            m_meaning->setChecked(false);
            return;
        }
        if (on)
            prepareMeaning();
        search();
    });
    connect(m_ask, &QPushButton::clicked, this, &SearchPanel::ask);
    connect(m_stop, &QPushButton::clicked, this, &SearchPanel::stopWork);
    connect(m_list, &QListWidget::itemActivated, this, [this](QListWidgetItem *item) {
        const Result &r = m_results.at(item->data(IndexRole).toInt());
        emit activated(r.chunk, r.start, r.end);
    });
    connect(m_list, &QListWidget::customContextMenuRequested, this, &SearchPanel::menu);
    setIndex(nullptr, nullptr);
}

void SearchPanel::setIndex(SearchIndex *index, LocalModels *models)
{
    stopWork();
    m_index = index;
    m_models = models;
    m_results.clear();
    m_list->clear();
    setEnabled(index);
    showStatus(index ? QString() : tr("Open a project to search it."));
}

void SearchPanel::setIndexing(bool busy, const QString &text)
{
    m_indexing = busy;
    if (busy) {
        showStatus(text.isEmpty() ? tr("Indexing the project…") : text);
        m_indexingShown = m_statusText;
    } else if (!text.isEmpty()) {
        showStatus(text);
    } else if (!m_indexingShown.isEmpty() && m_statusText == m_indexingShown) {
        // Done: the "indexing" note goes, whatever else the panel shows stays.
        showStatus(QString());
    }
    if (!busy)
        m_indexingShown.clear();
}

void SearchPanel::indexChanged()
{
    if (!m_query->text().trimmed().isEmpty() && !m_asking)
        search();
    if (m_meaning->isChecked())
        prepareMeaning();
}

void SearchPanel::focusQuery()
{
    m_query->setFocus();
    m_query->selectAll();
}

void SearchPanel::setQuery(const QString &text)
{
    m_query->setText(text);
}

QString SearchPanel::query() const
{
    return m_query->text();
}

void SearchPanel::setKinds(int kinds)
{
    const int i = m_kinds->findData(kinds);
    if (i >= 0)
        m_kinds->setCurrentIndex(i);
}

void SearchPanel::setByMeaning(bool on)
{
    m_meaning->setChecked(on);
}

bool SearchPanel::byMeaning() const
{
    return m_meaning->isChecked();
}

int SearchPanel::kinds() const
{
    return m_kinds->currentData().toInt();
}

QString SearchPanel::statusText() const
{
    return m_statusText;
}

void SearchPanel::showStatus(const QString &text)
{
    m_statusText = text;
    m_status->setText(text);
    m_status->setVisible(!text.isEmpty());
}

QString SearchPanel::label(const SearchIndex::Chunk &c) const
{
    switch (c.kind) {
    case SearchIndex::Source:
        return c.page > 0 ? QStringLiteral("%1 · %2").arg(c.ref, tr("p. %1").arg(c.page)) : c.ref;
    case SearchIndex::Interview:
        return c.time >= 0 ? QStringLiteral("%1 · %2").arg(c.ref, Transcript::formatShort(c.time)) : c.ref;
    case SearchIndex::Text:
        return c.ref;
    case SearchIndex::Claim:
        return QStringLiteral("◆ ") + tr("Conclusion");
    default:
        return c.ref;
    }
}

QString SearchPanel::html(const SearchIndex::Chunk &c, const QList<QPair<int, int>> &marks, bool answer) const
{
    const QColor mark = palette().color(QPalette::Highlight);
    const QString markStyle = QStringLiteral("background-color: rgba(%1,%2,%3,%4); font-weight: 600;")
                                  .arg(mark.red()).arg(mark.green()).arg(mark.blue()).arg(answer ? 0.45 : 0.30);
    const QColor quiet = palette().color(QPalette::PlaceholderText);
    // A window of the passage around the first mark.
    const QString &t = c.text;
    int from = 0, to = int(t.size());
    const int window = answer ? 520 : 260;
    if (to > window) {
        const int focus = marks.isEmpty() ? 0 : marks.first().first;
        from = qMax(0, focus - window / 3);
        to = qMin(int(t.size()), from + window);
        if (!marks.isEmpty() && answer)
            to = qMax(to, qMin(int(t.size()), marks.first().second + 40));
        while (from > 0 && !t.at(from - 1).isSpace() && focus - from < window / 3 + 20)
            --from;
    }
    QString body;
    int pos = from;
    for (const auto &[s, e] : marks) {
        if (e <= from || s >= to)
            continue;
        const int ms = qMax(s, from), me = qMin(e, to);
        body += t.mid(pos, ms - pos).toHtmlEscaped();
        body += QStringLiteral("<span style=\"%1\">%2</span>").arg(markStyle, t.mid(ms, me - ms).toHtmlEscaped());
        pos = me;
    }
    body += t.mid(pos, to - pos).toHtmlEscaped();
    body = body.simplified();
    if (from > 0)
        body.prepend(QStringLiteral("… "));
    if (to < t.size())
        body += QStringLiteral(" …");
    return QStringLiteral("<div style=\"color:%1; font-size:small;\">%2</div><div>%3</div>")
        .arg(quiet.name(), label(c).toHtmlEscaped(), body);
}

void SearchPanel::show(const QList<SearchIndex::Hit> &hits)
{
    m_results.clear();
    m_list->clear();
    for (const SearchIndex::Hit &h : hits) {
        Result r;
        r.chunk = h.chunk;
        const int focus = h.marks.isEmpty() ? 0 : h.marks.first().first;
        const auto [s, e] = sentenceAround(h.chunk.text, focus, 0, int(h.chunk.text.size()));
        r.start = h.chunk.start + s;
        r.end = h.chunk.start + e;
        r.html = html(h.chunk, h.marks, false);
        if (h.byMeaning)
            r.html.replace(QStringLiteral("</div><div>"), QStringLiteral(" · %1</div><div>").arg(tr("by meaning")));
        m_results << r;
    }
    for (int i = 0; i < m_results.size(); ++i) {
        auto *item = new QListWidgetItem(m_results.at(i).html, m_list);
        item->setData(IndexRole, i);
    }
}

void SearchPanel::search()
{
    m_debounce.stop();
    ++m_generation;
    if (!m_index)
        return;
    const QString q = m_query->text().trimmed();
    if (q.isEmpty()) {
        m_results.clear();
        m_list->clear();
        showStatus(m_indexing ? tr("Indexing the project…") : QString());
        emit searched();
        return;
    }
    const QList<SearchIndex::Hit> hits = m_index->search(q, kinds(), 150);
    if (m_meaning->isChecked() && m_models && m_models->unavailable(LocalModels::Embedding).isEmpty()) {
        show(hits);
        searchByMeaning(hits);
        return;
    }
    show(hits);
    showStatus(hits.isEmpty() ? tr("Nothing found.") : tr("%n passage(s)", nullptr, int(hits.size())));
    emit searched();
}

void SearchPanel::searchByMeaning(const QList<SearchIndex::Hit> &wordHits)
{
    const int generation = m_generation;
    const QString q = m_query->text().trimmed();
    showStatus(tr("Searching by meaning…"));
    m_models->embed({q}, true, [this, generation, wordHits, q](const QList<QVector<float>> &v, const QString &error) {
        if (generation != m_generation || !m_index)
            return;
        if (!error.isEmpty()) {
            showStatus(tr("Searching by meaning failed: %1").arg(error));
            emit searched();
            return;
        }
        const QString model = m_models->modelName(LocalModels::Embedding);
        const Words::Query parsed = Words::parseQuery(q, m_index->language());
        QList<SearchIndex::Hit> meaning;
        for (const auto &[id, score] : m_index->nearest(model, v.value(0), kinds(), 40)) {
            SearchIndex::Hit h;
            h.chunk = m_index->chunk(id);
            if (h.chunk.id == 0)
                continue;
            h.score = score;
            h.byMeaning = true;
            h.marks = SearchIndex::marksFor(h.chunk.text, parsed, h.chunk.language);
            meaning << h;
        }
        QList<SearchIndex::Hit> fused = SearchIndex::fuse(wordHits, meaning, 150);
        QSet<qint64> byWords;
        for (const SearchIndex::Hit &h : wordHits)
            byWords.insert(h.chunk.id);
        for (SearchIndex::Hit &h : fused)
            h.byMeaning = !byWords.contains(h.chunk.id);
        show(fused);
        QString text = fused.isEmpty() ? tr("Nothing found.") : tr("%n passage(s)", nullptr, int(fused.size()));
        const int missing = m_index->chunkCount() - m_index->vectorCount(model);
        if (missing > 0 && m_embedding)
            text += u' ' + tr("(meaning: still preparing %n passage(s))", nullptr, missing);
        showStatus(text);
        emit searched();
    });
}

void SearchPanel::prepareMeaning()
{
    if (m_embedding || !m_index || !m_models || !m_models->unavailable(LocalModels::Embedding).isEmpty())
        return;
    const QString model = m_models->modelName(LocalModels::Embedding);
    const QList<SearchIndex::Chunk> batch = m_index->chunksWithoutVector(model, SearchIndex::All, 16);
    if (batch.isEmpty())
        return;
    m_embedding = true;
    m_stop->setVisible(true);
    QStringList texts;
    QList<qint64> ids;
    for (const SearchIndex::Chunk &c : batch) {
        texts << c.text.simplified();
        ids << c.id;
    }
    m_models->embed(texts, false, [this, ids, model](const QList<QVector<float>> &vectors, const QString &error) {
        if (!m_embedding || !m_index)
            return;
        m_embedding = false;
        m_stop->setVisible(m_asking);
        if (!error.isEmpty()) {
            showStatus(tr("Preparing search by meaning failed: %1").arg(error));
            return;
        }
        m_index->storeVectors(model, ids, vectors);
        const int done = m_index->vectorCount(model), all = m_index->chunkCount();
        if (done < all) {
            if (!m_asking)
                showStatus(tr("Preparing search by meaning: %1 of %2 passages").arg(done).arg(all));
            QTimer::singleShot(0, this, &SearchPanel::prepareMeaning);
        } else if (!m_asking) {
            showStatus(tr("Search by meaning is ready."));
            if (!m_query->text().trimmed().isEmpty())
                search();
        }
    });
}

void SearchPanel::ask()
{
    if (!m_index || !m_models || m_asking)
        return;
    const QString question = m_query->text().trimmed();
    if (question.isEmpty()) {
        showStatus(tr("Write a question first."));
        return;
    }
    const QString why = m_models->unavailable(LocalModels::Chat);
    if (!why.isEmpty()) {
        showStatus(why + QStringLiteral(" <a href=\"models\">%1</a>").arg(tr("Language models…")));
        return;
    }
    ++m_generation;
    const int kindsAsked = kinds() & (SearchIndex::Source | SearchIndex::Interview);
    const int k = kindsAsked ? kindsAsked : (SearchIndex::Source | SearchIndex::Interview);
    const QList<SearchIndex::Hit> words = m_index->searchAny(question, k, 20);
    m_asking = true;
    m_stop->setVisible(true);
    m_ask->setEnabled(false);
    const QString embedModel = m_models->modelName(LocalModels::Embedding);
    if (m_models->unavailable(LocalModels::Embedding).isEmpty() && m_index->vectorCount(embedModel) > 0) {
        showStatus(tr("Looking for passages…"));
        const int generation = m_generation;
        m_models->embed({question}, true, [this, generation, words, question, k, embedModel](const QList<QVector<float>> &v,
                                                                                           const QString &error) {
            if (generation != m_generation || !m_asking)
                return;
            QList<SearchIndex::Hit> meaning;
            if (error.isEmpty())
                for (const auto &[id, score] : m_index->nearest(embedModel, v.value(0), k, 20)) {
                    SearchIndex::Hit h;
                    h.chunk = m_index->chunk(id);
                    if (h.chunk.id)
                        meaning << h;
                }
            askWith(SearchIndex::fuse(words, meaning, 8), question);
        });
        return;
    }
    QList<SearchIndex::Hit> top = words.mid(0, 8);
    askWith(top, question);
}

void SearchPanel::askWith(const QList<SearchIndex::Hit> &candidates, const QString &question)
{
    if (candidates.isEmpty()) {
        m_asking = false;
        m_stop->setVisible(m_embedding);
        m_ask->setEnabled(true);
        m_results.clear();
        m_list->clear();
        showStatus(tr("No passage of the sources matches the question."));
        emit answered();
        return;
    }
    QList<AskSources::Passage> passages;
    for (const SearchIndex::Hit &h : candidates)
        passages.append({h.chunk.text, label(h.chunk)});
    showStatus(tr("The model is reading %n passage(s)…", nullptr, int(passages.size())));
    const int generation = m_generation;
    m_models->chat(AskSources::request(question, passages),
                   [this, generation, candidates](const QJsonObject &reply, const QString &error) {
        if (generation != m_generation || !m_asking)
            return;
        m_asking = false;
        m_stop->setVisible(m_embedding);
        m_ask->setEnabled(true);
        if (!error.isEmpty()) {
            showStatus(tr("The model could not answer: %1").arg(error));
            emit answered();
            return;
        }
        QString parseError;
        const QList<AskSources::Pointer> pointers = AskSources::parseReply(reply, &parseError);
        m_results.clear();
        m_list->clear();
        if (!parseError.isEmpty()) {
            showStatus(tr("The model could not answer: %1").arg(LocalModels::tr("The model's answer could not be read")));
            emit answered();
            return;
        }
        int rejected = 0;
        QSet<QPair<qint64, int>> seen;
        for (const AskSources::Pointer &p : pointers) {
            int s = 0, e = 0;
            // Models mix up numbers (a passage may have numbered sections of its own), so the
            // words are then looked for in the other passages; what is shown is where they are.
            qsizetype at = -1;
            if (p.passage < candidates.size() && AskSources::locate(candidates.at(p.passage).chunk.text, p.quote, &s, &e))
                at = p.passage;
            for (qsizetype i = 0; at < 0 && i < candidates.size(); ++i)
                if (AskSources::locate(candidates.at(i).chunk.text, p.quote, &s, &e))
                    at = i;
            if (at < 0) {
                ++rejected;
                continue;
            }
            const SearchIndex::Chunk &c = candidates.at(at).chunk;
            if (seen.contains({c.id, s}))
                continue;
            seen.insert({c.id, s});
            Result r;
            r.chunk = c;
            r.start = c.start + s;
            r.end = c.start + e;
            r.answer = true;
            r.html = html(c, {{s, e}}, true);
            m_results << r;
        }
        for (int i = 0; i < m_results.size(); ++i) {
            auto *item = new QListWidgetItem(m_results.at(i).html, m_list);
            item->setData(IndexRole, i);
        }
        QString text = m_results.isEmpty() ? tr("The model found nothing in these passages that answers the question.")
                                           : tr("%n quotation(s) from the sources.", nullptr, int(m_results.size()));
        if (rejected > 0)
            text += u' ' + tr("%n pointer(s) left out: those words are not in the sources.", nullptr, rejected);
        showStatus(text);
        emit answered();
    });
}

void SearchPanel::stopWork()
{
    ++m_generation;
    m_asking = false;
    m_embedding = false;
    m_stop->setVisible(false);
    m_ask->setEnabled(true);
}

void SearchPanel::menu(const QPoint &pos)
{
    QListWidgetItem *item = m_list->itemAt(pos);
    if (!item)
        return;
    const Result r = m_results.at(item->data(IndexRole).toInt());
    QMenu menu;
    menu.addAction(r.chunk.kind == SearchIndex::Claim ? tr("Show on the map") : tr("Show"), this,
                   [this, r] { emit activated(r.chunk, r.start, r.end); });
    if (r.chunk.kind == SearchIndex::Source || r.chunk.kind == SearchIndex::Interview) {
        menu.addAction(tr("Evidence for a conclusion…"), this, [this, r] { emit evidenceRequested(r.chunk, r.start, r.end); });
        menu.addAction(tr("Insert quotation into the text"), this, [this, r] { emit quoteRequested(r.chunk, r.start, r.end); });
    }
    menu.exec(m_list->viewport()->mapToGlobal(pos));
}
