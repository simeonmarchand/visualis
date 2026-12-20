#include "live/reveallog.h"

#include <QDesktopServices>
#include <QFileInfo>
#include <QUrl>

bool revealLogFile(const QString &filePath)
{
    if (filePath.isEmpty())
        return false;
    const QFileInfo info(filePath);
    const QString dir = info.absolutePath();
    if (dir.isEmpty() || !QFileInfo::exists(dir))
        return false;
    return QDesktopServices::openUrl(QUrl::fromLocalFile(dir));
}
