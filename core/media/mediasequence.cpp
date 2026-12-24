#include "media/mediasequence.h"

namespace visualis {

QUuid stepInSequence(const QList<QUuid> &files, const QUuid &current, SequenceStep step,
                     const std::function<bool(const QUuid &)> &usable)
{
    const qsizetype from = files.indexOf(current);
    if (from < 0)
        return {};
    const qsizetype count = files.size();
    for (qsizetype distance = 1; distance < count; ++distance) {
        const QUuid &file = files[(from + int(step) * distance + count) % count];
        if (usable(file))
            return file;
    }
    return {};
}

} // namespace visualis
