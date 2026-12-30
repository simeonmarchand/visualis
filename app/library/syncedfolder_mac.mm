#include "library/syncedfolder.h"

#include <QFileInfo>

#import <Foundation/Foundation.h>

SyncService syncServiceOf(const QString &folder, const QString &home)
{
    const QString real = QFileInfo(folder).canonicalFilePath();
    if (real.isEmpty())   // the folder is gone
        return SyncService::None;
    const QString library = QFileInfo(home).canonicalFilePath() + QStringLiteral("/Library/");
    if (real.startsWith(library + QStringLiteral("Mobile Documents/")))
        return SyncService::ICloud;
    // Dropbox, Google Drive, OneDrive and others keep their folders here.
    if (real.startsWith(library + QStringLiteral("CloudStorage/")))
        return SyncService::Other;
    // With "Desktop & Documents Folders" on, iCloud syncs those two folders where they are.
    @autoreleasepool {
        NSURL *url = [NSURL fileURLWithPath:real.toNSString() isDirectory:YES];
        return [NSFileManager.defaultManager isUbiquitousItemAtURL:url] ? SyncService::ICloud : SyncService::None;
    }
}
