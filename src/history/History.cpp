// SPDX-License-Identifier: MPL-2.0
#include "History.h"

#include "project/Project.h"
#include "search/Words.h"

#include <QDir>
#include <QFileInfo>
#include <QHash>
#include <QRegularExpression>

#include <git2.h>

namespace {

// libgit2 is initialised once for the whole program.
struct Library {
    Library() { git_libgit2_init(); }
    ~Library() { git_libgit2_shutdown(); }
};
void ensureLibrary()
{
    static Library library;
}

// Owners for libgit2 objects.
template<typename T, void (*Free)(T *)>
struct Owned {
    T *p = nullptr;
    Owned() = default;
    Owned(const Owned &) = delete;
    ~Owned() { if (p) Free(p); }
    T **out() { return &p; }
    T *operator->() const { return p; }
    operator T *() const { return p; }
};
using Commit = Owned<git_commit, git_commit_free>;
using Tree = Owned<git_tree, git_tree_free>;
using Index = Owned<git_index, git_index_free>;
using Signature = Owned<git_signature, git_signature_free>;
using Reference = Owned<git_reference, git_reference_free>;
using Revwalk = Owned<git_revwalk, git_revwalk_free>;
using TreeEntry = Owned<git_tree_entry, git_tree_entry_free>;
using Blob = Owned<git_blob, git_blob_free>;
using Config = Owned<git_config, git_config_free>;
using Object = Owned<git_object, git_object_free>;
using StatusList = Owned<git_status_list, git_status_list_free>;
using BranchIterator = Owned<git_branch_iterator, git_branch_iterator_free>;

QString idString(const git_oid *oid)
{
    char buf[GIT_OID_MAX_HEXSIZE + 1];
    git_oid_tostr(buf, sizeof buf, oid);
    return QString::fromLatin1(buf);
}

bool parseId(const QString &id, git_oid *oid)
{
    return git_oid_fromstr(oid, id.toLatin1().constData()) == 0;
}

// The marker of automatic versions: a trailer line, not shown anywhere.
const char *const automaticTrailer = "\n\nMIDDEN-Automatic: yes\n";

// What a history keeps out: recordings, PDFs, exports and the private folder stay
// plain local files. Texts, transcripts and project.sql are kept.
const QStringList ignored = {
    QStringLiteral(".midden/"), QStringLiteral("private/"), QStringLiteral("export/"),
    QStringLiteral("*.pdf"), QStringLiteral("*.PDF"), QStringLiteral("*.opus"), QStringLiteral("*.mp3"),
    QStringLiteral("*.wav"), QStringLiteral("*.m4a"), QStringLiteral("*.ogg"), QStringLiteral("*.flac"),
    QStringLiteral("*.aac"), QStringLiteral("*.mp4"), QStringLiteral("*.mkv"), QStringLiteral("*.webm"),
    QStringLiteral("*.mov"), QStringLiteral("*.avi")};

} // namespace

History::History(const QString &root)
    : m_root(QDir(root).absolutePath())
{
    ensureLibrary();
    // Only the project's own repository: a project inside some other repository
    // (a code folder, a home directory under git) must not write into that one.
    if (QFileInfo(m_root + QStringLiteral("/.git")).exists())
        git_repository_open_ext(&m_repo, m_root.toUtf8().constData(), GIT_REPOSITORY_OPEN_NO_SEARCH, nullptr);
}

History::~History()
{
    if (m_repo)
        git_repository_free(m_repo);
}

QString History::lastError() const
{
    const git_error *e = git_error_last();
    return e && e->message ? QString::fromUtf8(e->message) : tr("unknown error");
}

bool History::isOn() const
{
    if (!m_repo)
        return false;
    Config config;
    if (git_repository_config(config.out(), m_repo) != 0)
        return true;
    int on = 1;
    if (git_config_get_bool(&on, config, "midden.history") != 0)
        return true;
    return on != 0;
}

bool History::turnOn(QString *error)
{
    Project::ensureIgnored(m_root, ignored);
    if (!m_repo) {
        git_repository_init_options opts = GIT_REPOSITORY_INIT_OPTIONS_INIT;
        opts.flags = GIT_REPOSITORY_INIT_MKPATH | GIT_REPOSITORY_INIT_NO_REINIT;
        opts.initial_head = "main";
        if (git_repository_init_ext(&m_repo, m_root.toUtf8().constData(), &opts) != 0) {
            if (error)
                *error = lastError();
            return false;
        }
        Config config;
        if (git_repository_config(config.out(), m_repo) == 0)
            git_config_set_string(config, "branch.main.description", tr("Main text").toUtf8().constData());
    }
    Config config;
    if (git_repository_config(config.out(), m_repo) == 0)
        git_config_set_bool(config, "midden.history", 1);
    return !saveVersion(tr("History started"), false, error).isEmpty();
}

void History::turnOff()
{
    if (!m_repo)
        return;
    Config config;
    if (git_repository_config(config.out(), m_repo) == 0)
        git_config_set_bool(config, "midden.history", 0);
}

bool History::hasChanges() const
{
    if (!m_repo)
        return false;
    git_status_options opts = GIT_STATUS_OPTIONS_INIT;
    opts.show = GIT_STATUS_SHOW_INDEX_AND_WORKDIR;
    opts.flags = GIT_STATUS_OPT_INCLUDE_UNTRACKED | GIT_STATUS_OPT_RECURSE_UNTRACKED_DIRS;
    StatusList list;
    if (git_status_list_new(list.out(), m_repo, &opts) != 0)
        return false;
    return git_status_list_entrycount(list) > 0;
}

bool History::commitTree(const QString &message, QString *id, QString *error)
{
    auto fail = [&] {
        if (error)
            *error = lastError();
        return false;
    };
    Index index;
    if (git_repository_index(index.out(), m_repo) != 0)
        return fail();
    // Everything not ignored: new and changed files, and deleted ones dropped.
    if (git_index_add_all(index, nullptr, GIT_INDEX_ADD_DEFAULT, nullptr, nullptr) != 0
        || git_index_update_all(index, nullptr, nullptr, nullptr) != 0 || git_index_write(index) != 0)
        return fail();
    git_oid treeId;
    if (git_index_write_tree(&treeId, index) != 0)
        return fail();

    Commit parent;
    git_oid headId;
    const bool born = git_reference_name_to_id(&headId, m_repo, "HEAD") == 0;
    if (born) {
        if (git_commit_lookup(parent.out(), m_repo, &headId) != 0)
            return fail();
        if (git_oid_equal(git_commit_tree_id(parent), &treeId)) {
            *id = idString(&headId); // nothing changed
            return true;
        }
    }
    Tree tree;
    if (git_tree_lookup(tree.out(), m_repo, &treeId) != 0)
        return fail();
    Signature sig;
    if (git_signature_default(sig.out(), m_repo) != 0) {
        // No name set for git on this computer: the login name, a local address.
        QString name = qEnvironmentVariable("USER", qEnvironmentVariable("USERNAME"));
        if (name.isEmpty())
            name = QStringLiteral("MIDDEN");
        if (git_signature_now(sig.out(), name.toUtf8().constData(), "midden@localhost") != 0)
            return fail();
    }
    const git_commit *parents[] = {parent};
    git_oid commitId;
    if (git_commit_create(&commitId, m_repo, "HEAD", sig, sig, "UTF-8", message.toUtf8().constData(), tree,
                          born ? 1 : 0, born ? parents : nullptr)
        != 0)
        return fail();
    *id = idString(&commitId);
    return true;
}

QString History::saveVersion(const QString &message, bool automatic, QString *error)
{
    if (!m_repo) {
        if (error)
            *error = tr("The project has no version history yet.");
        return {};
    }
    QString text = message.trimmed();
    if (text.isEmpty())
        text = automatic ? automaticMessage() : tr("Version");
    text += automatic ? QString::fromLatin1(automaticTrailer) : QStringLiteral("\n");
    QString id;
    if (!commitTree(text, &id, error))
        return {};
    return id;
}

QList<History::Version> History::versions(const QString &variant, const QString &path, int limit) const
{
    QList<Version> out;
    if (!m_repo)
        return out;
    // Marks by the version they point at.
    QHash<QString, QStringList> marks;
    git_strarray tags{};
    if (git_tag_list(&tags, m_repo) == 0) {
        for (size_t i = 0; i < tags.count; ++i) {
            const QByteArray ref = QByteArray("refs/tags/") + tags.strings[i];
            Object target;
            if (git_revparse_single(target.out(), m_repo, ref.constData()) != 0)
                continue;
            QString label = QString::fromUtf8(tags.strings[i]);
            if (git_object_type(target) == GIT_OBJECT_TAG) {
                label = QString::fromUtf8(git_tag_message(reinterpret_cast<git_tag *>(target.p))).trimmed();
                if (label.isEmpty())
                    label = QString::fromUtf8(tags.strings[i]);
            }
            Object peeled;
            if (git_object_peel(peeled.out(), target, GIT_OBJECT_COMMIT) == 0)
                marks[idString(git_object_id(peeled))].append(label.section(u'\n', 0, 0));
        }
        git_strarray_dispose(&tags);
    }

    Revwalk walk;
    if (git_revwalk_new(walk.out(), m_repo) != 0)
        return out;
    git_revwalk_sorting(walk, GIT_SORT_TOPOLOGICAL | GIT_SORT_TIME);
    const QByteArray start = variant.isEmpty() ? QByteArray("HEAD") : (QStringLiteral("refs/heads/") + variant).toUtf8();
    if (git_revwalk_push_ref(walk, start.constData()) != 0)
        return out;
    const QByteArray file = path.toUtf8();
    git_oid oid;
    while (out.size() < limit && git_revwalk_next(&oid, walk) == 0) {
        Commit commit;
        if (git_commit_lookup(commit.out(), m_repo, &oid) != 0)
            continue;
        if (!path.isEmpty()) {
            // Only versions in which this file differs from the one before.
            auto entryId = [&](git_commit *c, git_oid *id) {
                Tree tree;
                TreeEntry entry;
                if (git_commit_tree(tree.out(), c) != 0 || git_tree_entry_bypath(entry.out(), tree, file.constData()) != 0)
                    return false;
                git_oid_cpy(id, git_tree_entry_id(entry));
                return true;
            };
            git_oid mine, before;
            const bool here = entryId(commit, &mine);
            bool there = false;
            if (git_commit_parentcount(commit) > 0) {
                Commit parent;
                if (git_commit_parent(parent.out(), commit, 0) == 0)
                    there = entryId(parent, &before);
            }
            if (here == there && (!here || git_oid_equal(&mine, &before)))
                continue;
        }
        const QString message = QString::fromUtf8(git_commit_message(commit));
        Version v;
        v.id = idString(&oid);
        v.when = QDateTime::fromSecsSinceEpoch(git_commit_time(commit));
        v.message = message.section(u'\n', 0, 0).trimmed();
        v.automatic = message.contains(QLatin1String("MIDDEN-Automatic: yes"));
        v.marks = marks.value(v.id);
        out.append(v);
    }
    return out;
}

QByteArray History::fileAt(const QString &versionId, const QString &path, bool *found) const
{
    if (found)
        *found = false;
    git_oid oid;
    Commit commit;
    Tree tree;
    TreeEntry entry;
    Blob blob;
    if (!m_repo || !parseId(versionId, &oid) || git_commit_lookup(commit.out(), m_repo, &oid) != 0
        || git_commit_tree(tree.out(), commit) != 0
        || git_tree_entry_bypath(entry.out(), tree, path.toUtf8().constData()) != 0
        || git_tree_entry_type(entry) != GIT_OBJECT_BLOB
        || git_blob_lookup(blob.out(), m_repo, git_tree_entry_id(entry)) != 0)
        return {};
    if (found)
        *found = true;
    return QByteArray(static_cast<const char *>(git_blob_rawcontent(blob)), qsizetype(git_blob_rawsize(blob)));
}

QStringList History::filesAt(const QString &versionId) const
{
    QStringList out;
    git_oid oid;
    Commit commit;
    Tree tree;
    if (!m_repo || !parseId(versionId, &oid) || git_commit_lookup(commit.out(), m_repo, &oid) != 0
        || git_commit_tree(tree.out(), commit) != 0)
        return out;
    git_tree_walk(
        tree, GIT_TREEWALK_PRE,
        [](const char *root, const git_tree_entry *entry, void *payload) -> int {
            if (git_tree_entry_type(entry) == GIT_OBJECT_BLOB)
                static_cast<QStringList *>(payload)->append(QString::fromUtf8(root)
                                                            + QString::fromUtf8(git_tree_entry_name(entry)));
            return 0;
        },
        &out);
    out.sort();
    return out;
}

QString History::refName(const QString &label)
{
    QString out;
    for (const QString &w : Words::fold(label).split(QRegularExpression(QStringLiteral("[^\\w]+")), Qt::SkipEmptyParts))
        out += (out.isEmpty() ? QString() : QStringLiteral("-")) + w;
    out = out.left(60);
    if (out.isEmpty())
        out = QStringLiteral("version");
    return out;
}

bool History::mark(const QString &label, QString *error)
{
    const QString id = saveVersion(label, false, error);
    if (id.isEmpty())
        return false;
    git_oid oid;
    Object target;
    if (!parseId(id, &oid) || git_object_lookup(target.out(), m_repo, &oid, GIT_OBJECT_COMMIT) != 0) {
        if (error)
            *error = lastError();
        return false;
    }
    // A free tag name: the label's slug, numbered when used before.
    const QString base = refName(label);
    QString name = base;
    for (int n = 2;; ++n) {
        git_oid existing;
        if (git_reference_name_to_id(&existing, m_repo, (QStringLiteral("refs/tags/") + name).toUtf8().constData()) != 0)
            break;
        name = base + u'-' + QString::number(n);
    }
    Signature sig;
    if (git_signature_default(sig.out(), m_repo) != 0
        && git_signature_now(sig.out(), "MIDDEN", "midden@localhost") != 0) {
        if (error)
            *error = lastError();
        return false;
    }
    git_oid tagId;
    if (git_tag_create(&tagId, m_repo, name.toUtf8().constData(), target, sig, (label.trimmed() + u'\n').toUtf8().constData(), 0) != 0) {
        if (error)
            *error = lastError();
        return false;
    }
    return true;
}

QList<History::Variant> History::variants() const
{
    QList<Variant> out;
    if (!m_repo)
        return out;
    const QString current = currentVariant();
    Config config;
    git_repository_config(config.out(), m_repo);
    BranchIterator it;
    if (git_branch_iterator_new(it.out(), m_repo, GIT_BRANCH_LOCAL) != 0)
        return out;
    git_reference *ref = nullptr;
    git_branch_t type;
    while (git_branch_next(&ref, &type, it) == 0) {
        const char *name = nullptr;
        git_branch_name(&name, ref);
        Variant v;
        v.name = QString::fromUtf8(name);
        v.label = v.name;
        git_buf buf = GIT_BUF_INIT;
        if (config && git_config_get_string_buf(&buf, config, ("branch." + v.name + ".description").toUtf8().constData()) == 0) {
            v.label = QString::fromUtf8(buf.ptr).trimmed();
            git_buf_dispose(&buf);
        }
        if (v.label == v.name && (v.name == QLatin1String("main") || v.name == QLatin1String("master")))
            v.label = tr("Main text");
        v.current = v.name == current;
        out.append(v);
        git_reference_free(ref);
    }
    std::sort(out.begin(), out.end(), [](const Variant &a, const Variant &b) {
        return a.label.localeAwareCompare(b.label) < 0;
    });
    return out;
}

QString History::currentVariant() const
{
    if (!m_repo)
        return {};
    Reference head;
    if (git_reference_lookup(head.out(), m_repo, "HEAD") != 0)
        return {};
    const char *target = git_reference_symbolic_target(head);
    if (!target)
        return {};
    return QString::fromUtf8(target).mid(int(qstrlen("refs/heads/")));
}

bool History::newVariant(const QString &label, QString *error)
{
    const QString id = saveVersion(tr("Before the variant %1").arg(label), true, error);
    if (id.isEmpty())
        return false;
    QString name = refName(label);
    for (int n = 2;; ++n) {
        git_oid existing;
        if (git_reference_name_to_id(&existing, m_repo, (QStringLiteral("refs/heads/") + name).toUtf8().constData()) != 0)
            break;
        name = refName(label) + u'-' + QString::number(n);
    }
    git_oid oid;
    Commit commit;
    Reference branch;
    if (!parseId(id, &oid) || git_commit_lookup(commit.out(), m_repo, &oid) != 0
        || git_branch_create(branch.out(), m_repo, name.toUtf8().constData(), commit, 0) != 0
        || git_repository_set_head(m_repo, git_reference_name(branch)) != 0) {
        if (error)
            *error = lastError();
        return false;
    }
    Config config;
    if (git_repository_config(config.out(), m_repo) == 0)
        git_config_set_string(config, ("branch." + name + ".description").toUtf8().constData(),
                              label.trimmed().toUtf8().constData());
    return true;
}

bool History::switchVariant(const QString &name, QString *error)
{
    if (name == currentVariant())
        return true;
    if (saveVersion(tr("Before switching to another variant"), true, error).isEmpty())
        return false;
    const QByteArray ref = (QStringLiteral("refs/heads/") + name).toUtf8();
    Object target;
    if (git_revparse_single(target.out(), m_repo, ref.constData()) != 0) {
        if (error)
            *error = lastError();
        return false;
    }
    // The folder has just been saved, so files may be replaced safely; files the
    // history ignores (recordings, PDFs) are left alone.
    git_checkout_options opts = GIT_CHECKOUT_OPTIONS_INIT;
    opts.checkout_strategy = GIT_CHECKOUT_SAFE;
    if (git_checkout_tree(m_repo, target, &opts) != 0 || git_repository_set_head(m_repo, ref.constData()) != 0) {
        if (error)
            *error = lastError();
        return false;
    }
    return true;
}
