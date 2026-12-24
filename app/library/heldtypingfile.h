#pragma once

#include <QList>
#include <QString>

// The typing that Reflow holds for a song (#581), as the crash file stores it. HeldTyping lists the rules.
struct HeldText {
    QString songId;
    QString title;
    QString folder;   // the library the song is in; a copy of the library can have the same song
    QString text;
    QString base;     // the song's lyrics when the typing began
    bool operator==(const HeldText &) const = default;
};

struct HeldTypingFile {
    QList<HeldText> songs;
    QString error;   // why some or all of the file wasn't read
};

// If the file is missing, there is no held typing, and that isn't an error.
HeldTypingFile readHeldTyping(const QString &path);
// Replaces the file, or removes it when `songs` is empty. Returns the reason if that fails, or "".
QString writeHeldTyping(const QString &path, const QList<HeldText> &songs);
