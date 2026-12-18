#include "song.h"

#include <algorithm>

namespace visualis {

bool Group::operator==(const Group &other) const
{
    if (id != other.id || label != other.label || color != other.color || slides != other.slides
        || defaultBackground != other.defaultBackground || regionText != other.regionText
        || slideImages != other.slideImages)
        return false;
    for (qsizetype i = 0; i < slides.size(); ++i) {
        if (slideOverride(i) != other.slideOverride(i))
            return false;
    }
    return true;
}

QString creditLine(const QString &title, const Credits &credits, const QString &ccliLicense)
{
    const QString authors = credits.authors.simplified();
    const QString copyright = credits.copyright.simplified();
    const QString number = credits.ccliNumber.simplified();
    if (authors.isEmpty() && copyright.isEmpty() && number.isEmpty())
        return {};
    QStringList lines{authors.isEmpty() ? title.simplified() : title.simplified() + QStringLiteral(" — ") + authors};
    if (!copyright.isEmpty())
        lines << copyright;
    if (!number.isEmpty()) {
        const QString license = ccliLicense.simplified();
        lines << QStringLiteral("CCLI Song # ") + number
                     + (license.isEmpty() ? QString() : QStringLiteral(" · CCLI License # ") + license);
    }
    return lines.join(u'\n');
}

const Group *Song::group(const QUuid &id) const
{
    auto it = std::find_if(groups.cbegin(), groups.cend(), [&](const Group &g) { return g.id == id; });
    return it == groups.cend() ? nullptr : &*it;
}

Group *Song::group(const QUuid &id)
{
    auto it = std::find_if(groups.begin(), groups.end(), [&](const Group &g) { return g.id == id; });
    return it == groups.end() ? nullptr : &*it;
}

const Arrangement *Song::arrangement(const QUuid &id) const
{
    auto it = std::find_if(arrangements.cbegin(), arrangements.cend(), [&](const Arrangement &a) { return a.id == id; });
    return it == arrangements.cend() ? nullptr : &*it;
}

void Song::removeGroup(const QUuid &id)
{
    groups.removeIf([&](const Group &g) { return g.id == id; });
    for (Arrangement &a : arrangements)
        a.sequence.removeAll(id);
}

QList<QUuid> Song::playOrder(const QUuid &arrangementId) const
{
    const Arrangement *a = nullptr;
    if (!arrangementId.isNull())
        a = arrangement(arrangementId);
    if (!a && !defaultArrangement.isNull())
        a = arrangement(defaultArrangement);
    if (!a && !arrangements.isEmpty())
        a = &arrangements.first();
    if (a)
        return a->sequence;

    QList<QUuid> all;
    for (const Group &g : groups)
        all << g.id;
    return all;
}

bool sameContent(const Song &a, const Song &b)
{
    Song c = a;
    keepStoreFields(c, b);
    return c == b;
}

void keepStoreFields(Song &to, const Song &from)
{
    to.created = from.created;
    to.updated = from.updated;
}

} // namespace visualis
