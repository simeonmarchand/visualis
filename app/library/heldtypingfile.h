#pragma once

#include <QList>
#include <QString>

// Typing that Reflow holds for a song (#581), as the crash file stores it. HeldTyping has the rules.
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

// A missing file holds nothing and isn't an error.
HeldTypingFile readHeldTyping(const QString &path);
// Replaces the file, or removes it when `songs` is empty. Returns why it couldn't, or "".
QString writeHeldTyping(const QString &path, const QList<HeldText> &songs);
