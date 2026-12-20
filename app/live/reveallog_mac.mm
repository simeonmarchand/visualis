#include "live/reveallog.h"

#import <AppKit/AppKit.h>

#include <QFileInfo>

bool revealLogFile(const QString &filePath)
{
    if (filePath.isEmpty())
        return false;
    @autoreleasepool {
        const QFileInfo info(filePath);
        const QString target = info.exists() ? info.absoluteFilePath() : info.absolutePath();
        if (target.isEmpty() || !QFileInfo::exists(target))
            return false;
        NSURL *url = [NSURL fileURLWithPath:target.toNSString()];
        if (!url)
            return false;
        [[NSWorkspace sharedWorkspace] activateFileViewerSelectingURLs:@[url]];
        return true;
    }
}
