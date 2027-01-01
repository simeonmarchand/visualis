#include "scripture/apibiblechooser.h"

#include "library/songlibrary.h"
#include "scripture/apibiblechoice.h"
#include "scripture/apibibles.h"
#include "scripture/biblelibrary.h"

#include <QQmlEngine>

#include <algorithm>
#include <tuple>

using namespace visualis;

ApiBibleChooser::ApiBibleChooser(SongLibrary *songs, BibleLibrary *bibles, ApiBibles *api, QObject *parent)
    : QObject(parent)
    , m_songs(songs)
    , m_bibles(bibles)
    , m_api(api)
{
    if (m_songs)   // the list shows the choice of the library it was opened for
        connect(m_songs, &SongLibrary::libraryChanged, this, &ApiBibleChooser::cancel);
}

ApiBibleChooser::~ApiBibleChooser() = default;

ApiBibleChooser *ApiBibleChooser::create(QQmlEngine *qml, QJSEngine *)
{
    return new ApiBibleChooser(qml->singletonInstance<SongLibrary *>("Visualis.Ui", "SongLibrary"),
                               qml->singletonInstance<BibleLibrary *>("Visualis.Ui", "BibleLibrary"),
                               qml->singletonInstance<ApiBibles *>("Visualis.Ui", "ApiBibles"));
}

void ApiBibleChooser::load()
{
    cancel();
    if (!m_api || !m_songs || !m_songs->library())
        return fail(tr("The library isn't open."));
    m_loading = true;
    emit changed();
    m_api->withKey(this, [this, load = m_load](const QByteArray &key, const QString &problem) {
        if (load != m_load)
            return;
        if (key.isEmpty())
            return fail(problem);
        m_client = std::make_unique<ApiBibleClient>(&m_network, m_api->baseUrl(), key);
        m_client->bibles([this](const ApiBibleList &list, const ApiBibleError &error) {
            if (error)
                return fail(error.message);
            arrived(list);
        });
    });
}

void ApiBibleChooser::arrived(const ApiBibleList &list)
{
    m_loading = false;
    m_list = list.bibles;
    for (const BibleTranslation &t : m_bibles->registered()) {
        const QString id = t.apiBibleId();
        if (id.isEmpty())
            continue;
        m_registered.insert(id);
        // One that the key lost is still listed, so that it can be removed.
        if (std::none_of(m_list.cbegin(), m_list.cend(), [&id](const ApiBible &b) { return b.id == id; }))
            m_list << ApiBible{id, t.abbrev, t.name, t.attributionFull};
    }
    m_chosen = m_registered;
    std::stable_sort(m_list.begin(), m_list.end(), [](const ApiBible &a, const ApiBible &b) {
        return std::tuple(!isLicensed(a), a.abbreviation.toCaseFolded(), a.name) < std::tuple(!isLicensed(b), b.abbreviation.toCaseFolded(), b.name);
    });
    emit changed();
}

void ApiBibleChooser::cancel()
{
    ++m_load;
    m_client.reset();
    m_list.clear();
    m_registered.clear();
    m_chosen.clear();
    m_search.clear();
    m_problem.clear();
    m_loading = false;
    emit changed();
}

void ApiBibleChooser::fail(const QString &problem)
{
    m_loading = false;
    m_problem = problem;
    emit changed();
}

void ApiBibleChooser::setSearch(const QString &search)
{
    if (search == m_search)
        return;
    m_search = search;
    emit changed();
}

void ApiBibleChooser::setChosen(const QString &id, bool chosen)
{
    if (chosen) {
        const auto it = std::find_if(m_list.cbegin(), m_list.cend(), [&id](const ApiBible &b) { return b.id == id; });
        if (it == m_list.cend() || !problemOf(*it).isEmpty())
            return;
        m_chosen.insert(id);
    } else {
        m_chosen.remove(id);
    }
    m_problem.clear();
    emit changed();
}

// Judged as if the unticked ones were gone already.
QString ApiBibleChooser::problemOf(const ApiBible &bible) const
{
    if (m_chosen.contains(bible.id))
        return {};
    for (const ApiBible &other : m_list)
        if (m_chosen.contains(other.id) && other.abbreviation.compare(bible.abbreviation, Qt::CaseInsensitive) == 0)
            return tr("Another %1 is chosen.").arg(other.abbreviation);
    QList<BibleTranslation> all = m_bibles->registered();
    all.removeIf([](const BibleTranslation &t) { return t.fromApiBible(); });
    return apiBibleProblem(all, bible);
}

QVariantList ApiBibleChooser::bibles() const
{
    QVariantList out;
    for (const ApiBible &b : m_list)
        if (SongLibrary::matches(b.abbreviation + u' ' + b.name, m_search))
            out << QVariantMap{{"id", b.id}, {"abbrev", b.abbreviation}, {"name", b.name}, {"notice", b.copyright},
                               {"chosen", m_chosen.contains(b.id)}, {"problem", problemOf(b)}};
    return out;
}

QString ApiBibleChooser::removalNote() const
{
    const Library *library = m_songs ? m_songs->library() : nullptr;
    QStringList removed, users;
    for (const ApiBible &b : m_list) {
        if (!m_registered.contains(b.id) || m_chosen.contains(b.id))
            continue;
        removed << b.abbreviation;
        if (library)
            users << TranslationStore(*m_songs->library()).usedBy(b.abbreviation).value_or(QStringList());
    }
    if (removed.isEmpty())
        return {};
    users.removeDuplicates();
    const QString names = removed.join(QStringLiteral(", "));
    return users.isEmpty() ? tr("This removes %1 and its text.").arg(names)
                           : tr("This removes %1 and its text. Readings in %2 will show %3 instead.")
                                 .arg(names, users.join(QStringLiteral(", ")), m_bibles->fallbackTranslation());
}

bool ApiBibleChooser::apply()
{
    Library *library = m_songs ? m_songs->library() : nullptr;
    if (!library || m_loading)
        return false;
    QList<ApiBible> chosen;
    for (const ApiBible &b : std::as_const(m_list))
        if (m_chosen.contains(b.id))
            chosen << b;
    const QSet<QString> removed = m_registered - m_chosen;
    if (const TranslationStore::Result r = saveApiBibles(*library, chosen, removed.values()); !r.ok) {
        fail(r.error);
        return false;
    }
    for (const QString &id : removed)
        m_api->removeBible(id);
    m_bibles->registryChanged();
    cancel();
    return true;
}
