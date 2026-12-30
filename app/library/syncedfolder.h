#pragma once

#include <QDir>
#include <QString>

// The cloud service that syncs a folder.
enum class SyncService { None, ICloud, Other };

// Finds which cloud service syncs `folder`. It resolves links first, so a link to a folder in iCloud Drive
// counts as a folder in iCloud Drive. `home` is the user's home folder. On systems other than macOS, the
// answer is always None.
//
// This can wait for the network or for the sync service, so don't call it on the GUI thread. Any other
// thread is safe.
SyncService syncServiceOf(const QString &folder, const QString &home = QDir::homePath());
