#pragma once

#include <QDir>
#include <QString>

// The cloud service that syncs a folder.
enum class SyncService { None, ICloud, Other };

// Finds which cloud service syncs `folder`. It resolves links first, so a link to a folder in iCloud Drive
// counts as being there. `home` is the user's home folder. The answer is always None on systems other than macOS.
//
// This can wait for the network or for the sync service, so don't call it on the GUI thread. It's safe on
// any other thread.
SyncService syncServiceOf(const QString &folder, const QString &home = QDir::homePath());
