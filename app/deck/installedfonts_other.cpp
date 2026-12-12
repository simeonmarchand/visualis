#include "deck/installedfonts.h"

#include <QFontDatabase>

namespace visualis {

QList<FontFace> installedFontFaces(const QStringList &, const std::atomic_bool *)
{
    QList<FontFace> faces;
    for (const QString &family : QFontDatabase::families()) {
        for (const QString &style : QFontDatabase::styles(family))
            faces << FontFace{family, style, QFontDatabase::weight(family, style), QFontDatabase::italic(family, style)};
    }
    return faces;
}

} // namespace visualis
