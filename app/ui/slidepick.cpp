#include "slidepick.h"

namespace {

const QLatin1String kEdit("slide:");
const QLatin1String kShow("showSlide:");

} // namespace

QString SlidePicks::inEdit(const QString &slideKey)
{
    return slideKey.isEmpty() ? QString() : kEdit + slideKey;
}

QString SlidePicks::inShow(const QString &songId, const QString &slideKey)
{
    return songId.isEmpty() || slideKey.isEmpty() ? QString() : kShow + songId + QLatin1Char('|') + slideKey;
}

SlidePick SlidePicks::read(const QString &pick)
{
    if (pick.startsWith(kEdit))
        return {true, {}, pick.mid(kEdit.size())};
    const qsizetype bar = pick.indexOf(QLatin1Char('|'));
    if (!pick.startsWith(kShow) || bar < 0)
        return {};
    return {false, pick.mid(kShow.size(), bar - kShow.size()), pick.mid(bar + 1)};
}
