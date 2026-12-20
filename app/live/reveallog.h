#pragma once

#include <QString>

// Reveals `filePath` in the system file manager (Finder selecting the file on macOS;
// opening the parent folder elsewhere). Returns true if the request was handed off.
bool revealLogFile(const QString &filePath);
