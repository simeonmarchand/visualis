#include "media/mediasequence.h"

namespace visualis {

QUuid nextInSequence(const QList<QUuid> &files, const QUuid &current, const std::function<bool(const QUuid &)> &usable)
{
    const qsizetype from = files.indexOf(current);
    if (from < 0)
        return {};
    for (qsizetype step = 1; step < files.size(); ++step) {
        const QUuid &file = files[(from + step) % files.size()];
        if (usable(file))
            return file;
    }
    return {};
}

} // namespace visualis
