#include "library/heldtypingfile.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSaveFile>
#include <QUuid>

namespace {
constexpr qint64 kMaxFileBytes = 16 * 1024 * 1024;
}

HeldTypingFile readHeldTyping(const QString &path)
{
    QFile file(path);
    if (!file.exists())
        return {};
    if (!file.open(QIODevice::ReadOnly))
        return {{}, file.errorString()};
    if (file.size() > kMaxFileBytes)
        return {{}, QStringLiteral("it is too large")};
    QJsonParseError parsed;
    const QJsonDocument doc = QJsonDocument::fromJson(file.readAll(), &parsed);
    if (parsed.error != QJsonParseError::NoError)
        return {{}, parsed.errorString()};
    if (!doc.object().value(QStringLiteral("songs")).isArray())
        return {{}, QStringLiteral("it has no songs")};

    HeldTypingFile out;
    qsizetype skipped = 0;
    const QJsonArray songs = doc.object().value(QStringLiteral("songs")).toArray();
    for (const QJsonValue &v : songs) {
        const QJsonObject o = v.toObject();
        const HeldText song{o.value(QStringLiteral("song")).toString(), o.value(QStringLiteral("title")).toString(),
                            o.value(QStringLiteral("library")).toString(), o.value(QStringLiteral("text")).toString(),
                            o.value(QStringLiteral("base")).toString()};
        if (QUuid::fromString(song.songId).isNull() || song.folder.isEmpty()
            || !o.value(QStringLiteral("text")).isString() || !o.value(QStringLiteral("base")).isString())
            ++skipped;
        else
            out.songs << song;
    }
    if (skipped > 0)
        out.error = QStringLiteral("%1 of its songs can't be read").arg(skipped);
    return out;
}

QString writeHeldTyping(const QString &path, const QList<HeldText> &songs)
{
    if (songs.isEmpty()) {
        QFile file(path);
        return !file.exists() || file.remove() ? QString() : file.errorString();
    }
    QJsonArray array;
    for (const HeldText &s : songs)
        array << QJsonObject{{"song", s.songId}, {"title", s.title}, {"library", s.folder}, {"text", s.text}, {"base", s.base}};
    const QByteArray json = QJsonDocument(QJsonObject{{"version", 1}, {"songs", array}}).toJson();
    QDir().mkpath(QFileInfo(path).absolutePath());
    QSaveFile file(path);
    const bool written = file.open(QIODevice::WriteOnly) && file.write(json) == json.size() && file.commit();
    return written ? QString() : file.errorString();
}
