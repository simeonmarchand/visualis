#include "media/mediastore.h"
#include "library/library.h"
#include "live/macro.h"
#include "live/prop.h"
#include "live/savedliststore.h"
#include "media/mediafiles.h"
#include "media/medialimits.h"

#include <QFile>
#include <QSqlError>
#include <QSqlQuery>
#include <QVariant>

#include <algorithm>

namespace visualis {

namespace {
QString key(const QUuid &id) { return id.toString(QUuid::WithoutBraces); }

// SQL for the asset id in JSON column `column`'s "background" key, as key() writes ids, or NULL when
// the column isn't JSON. The JSON is written in key()'s form too (overrides.h), but liveItem reads
// any form QUuid::fromString takes, so this matches those.
QString jsonBackgroundIdOf(const QString &column)
{
    return QStringLiteral("CASE WHEN json_valid(%1) THEN lower(trim(json_extract(%1, '$.background'), '{}')) END").arg(column);
}
QString text(const QString &s) { return s.isNull() ? QStringLiteral("") : s; }
QString timestamp(const QDateTime &t) { return t.toUTC().toString(Qt::ISODateWithMs); }

const char *kColumns = "id, content_hash, file, original_name, kind, width, height, duration_ms, frame_rate, codec, "
                       "created_at, end_action, scaling, still_ms";

MediaAsset fromRow(const QSqlQuery &q)
{
    MediaAsset a;
    a.id = QUuid::fromString(q.value(0).toString());
    a.contentHash = q.value(1).toString();
    a.file = q.value(2).toString();
    if (!isValidMediaFile(a.file, a.contentHash))
        a.file.clear();   // never joined to the media folder
    a.originalName = q.value(3).toString();
    a.kind = q.value(4).toString() == QLatin1String("video") ? MediaAsset::Kind::Video : MediaAsset::Kind::Image;
    a.width = q.value(5).toInt();
    a.height = q.value(6).toInt();
    a.durationMs = q.value(7).toLongLong();
    a.frameRate = q.value(8).toDouble();
    a.codec = q.value(9).toString();
    a.created = QDateTime::fromString(q.value(10).toString(), Qt::ISODateWithMs);
    // A value that only a newer build knows loads as the default, "loop" or "default", instead of
    // failing the row.
    a.atEnd = atEndFromName(q.value(11).toString()).value_or(MediaAsset::AtEnd::Loop);
    a.scaling = scalingFromName(q.value(12).toString()).value_or(MediaAsset::Scaling::Default);
    const qint64 stillMs = q.value(13).toLongLong();
    a.stillMs = medialimits::isStillLength(stillMs) ? stillMs : 0;
    return a;
}

std::optional<MediaAsset> one(QSqlDatabase db, const QString &where, const QString &value)
{
    QSqlQuery q(db);
    q.prepare(QStringLiteral("SELECT %1 FROM media_asset WHERE %2 = ?").arg(QLatin1String(kColumns), where));
    q.addBindValue(value);
    if (q.exec() && q.next())
        return fromRow(q);
    return std::nullopt;
}

// One statement that writes, without waiting on another program's lock (#88).
MediaStore::Result write(QSqlDatabase db, QSqlQuery &q, int *rowsAffected = nullptr)
{
    const Library::WriteNow w = Library::writeNow(db, q);
    if (rowsAffected)
        *rowsAffected = w.rowsAffected;
    switch (w.outcome) {
    case Library::WriteNow::Outcome::Ok:
        return {};
    case Library::WriteNow::Outcome::Busy:
        return {false, QStringLiteral("The library is in use by another program."), true};
    case Library::WriteNow::Outcome::UniqueViolation:
        return {false, QStringLiteral("This file is already in the library.")};
    case Library::WriteNow::Outcome::Failed:
        break;
    }
    return {false, w.error};
}
} // namespace

MediaStore::MediaStore(Library &library)
    : m_library(library)
{
}

namespace {
QString insertStatement()
{
    return QStringLiteral("INSERT INTO media_asset (%1) VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?)").arg(QLatin1String(kColumns));
}

// Binds every column of `asset`, in kColumns' order.
void bindColumns(QSqlQuery &q, const MediaAsset &asset)
{
    for (const QVariant &v : QVariantList{key(asset.id), asset.contentHash, asset.file, text(asset.originalName),
                                          kindName(asset.kind), asset.width, asset.height, asset.durationMs,
                                          asset.frameRate, text(asset.codec), timestamp(asset.created),
                                          atEndName(asset.atEnd), scalingName(asset.scaling), asset.stillMs})
        q.addBindValue(v);
}

// Sets one column of the asset's row and leaves the others alone. Fails when the asset was deleted.
MediaStore::Result setColumn(QSqlDatabase db, const QUuid &id, const QString &column, const QVariant &value)
{
    QSqlQuery q(db);
    q.prepare(QStringLiteral("UPDATE media_asset SET %1 = ? WHERE id = ?").arg(column));
    q.addBindValue(value);
    q.addBindValue(key(id));
    int rows = 0;
    if (MediaStore::Result r = write(db, q, &rows); !r.ok)
        return r;
    if (rows == 0)
        return {false, QStringLiteral("This media is no longer in the library.")};
    return {};
}
} // namespace

MediaStore::Result MediaStore::save(MediaAsset &asset)
{
    if (!isValidMediaFile(asset.file, asset.contentHash))
        return {false, QStringLiteral("A media asset needs its file.")};
    const bool isNew = asset.id.isNull();
    MediaAsset saved = asset;
    if (isNew) {
        saved.id = QUuid::createUuid();
        saved.created = QDateTime::currentDateTimeUtc();
    }
    QSqlQuery q(m_library.database());
    q.prepare(isNew ? insertStatement()
                    : QStringLiteral("UPDATE media_asset SET id = ?, content_hash = ?, file = ?, original_name = ?, "
                                     "kind = ?, width = ?, height = ?, duration_ms = ?, frame_rate = ?, codec = ?, "
                                     "created_at = ?, end_action = ?, scaling = ?, still_ms = ? WHERE id = ?"));
    bindColumns(q, saved);
    if (!isNew)
        q.addBindValue(key(saved.id));
    int rows = 0;
    if (Result r = write(m_library.database(), q, &rows); !r.ok)
        return r;
    if (!isNew && rows == 0)
        return {false, QStringLiteral("This media is no longer in the library.")};
    asset = saved;
    return {};
}

MediaStore::Result MediaStore::insert(const MediaAsset &asset)
{
    if (asset.id.isNull() || !isValidMediaFile(asset.file, asset.contentHash))
        return {false, QStringLiteral("A media asset needs its id and file.")};
    MediaAsset saved = asset;
    if (!saved.created.isValid())
        saved.created = QDateTime::currentDateTimeUtc();
    QSqlQuery q(m_library.database());
    q.prepare(insertStatement());
    bindColumns(q, saved);
    return write(m_library.database(), q);
}

MediaStore::Result MediaStore::setAtEnd(const QUuid &id, MediaAsset::AtEnd atEnd)
{
    if (const std::optional<MediaAsset> asset = load(id); asset && asset->kind != MediaAsset::Kind::Video)
        return {false, QStringLiteral("Only a video can loop, play once or go on when it ends.")};
    return setColumn(m_library.database(), id, QStringLiteral("end_action"), atEndName(atEnd));
}

MediaStore::Result MediaStore::setScaling(const QUuid &id, MediaAsset::Scaling scaling)
{
    return setColumn(m_library.database(), id, QStringLiteral("scaling"), scalingName(scaling));
}

MediaStore::Result MediaStore::setStillMs(const QList<QUuid> &ids, qint64 ms)
{
    if (!medialimits::isStillLength(ms))
        return {false, QStringLiteral("A still can stay up from 1 second to 1 hour.")};
    Library::Transaction tx(m_library, Library::Transaction::Lock::NowOrBusy);
    if (!tx.ok())
        return {false, tx.error(), tx.busy()};
    for (const QUuid &id : ids) {
        if (const std::optional<MediaAsset> asset = load(id); asset && asset->kind != MediaAsset::Kind::Image)
            return {false, QStringLiteral("Only a still can stay up for a set time.")};
        if (Result r = setColumn(m_library.database(), id, QStringLiteral("still_ms"), ms); !r.ok)
            return r;
    }
    if (const QString error = tx.commit(); !error.isEmpty())
        return {false, error};
    return {};
}

std::optional<MediaAsset> MediaStore::load(const QUuid &id) const
{
    return one(m_library.database(), QStringLiteral("id"), key(id));
}

std::optional<MediaAsset> MediaStore::findByHash(const QString &hash) const
{
    return one(m_library.database(), QStringLiteral("content_hash"), hash);
}

QList<MediaAsset> MediaStore::list() const
{
    QList<MediaAsset> out;
    QSqlQuery q(m_library.database());
    q.exec(QStringLiteral("SELECT %1 FROM media_asset ORDER BY original_name COLLATE NOCASE, created_at")
               .arg(QLatin1String(kColumns)));
    while (q.next())
        out << fromRow(q);
    return out;
}

std::optional<MediaStore::UsedBy> MediaStore::usedBy(const QUuid &id) const
{
    const auto names = [&](const QString &sql) -> std::optional<QStringList> {
        QSqlQuery q(m_library.database());
        if (!q.prepare(sql))
            return std::nullopt;
        q.bindValue(":id", key(id));
        if (!q.exec())
            return std::nullopt;
        QStringList out;
        while (q.next())
            out << q.value(0).toString();
        if (q.lastError().isValid())   // a read that stopped part way
            return std::nullopt;
        return out;
    };
    const std::optional<QStringList> services =
        names(QStringLiteral("SELECT s.title FROM service s WHERE s.default_background = :id OR EXISTS ("
                             " SELECT 1 FROM service_item i WHERE i.service_id = s.id AND ("
                             "  (i.kind = 'media' AND i.ref_id = :id) OR %1 = :id))"
                             " ORDER BY s.date DESC, s.title").arg(jsonBackgroundIdOf(QStringLiteral("i.overrides"))));
    // Slide overrides are searched as text: it's faster than parsing every slide's JSON on the GUI thread,
    // and a stray match only adds a song to the warning. LIKE ignores case and finds a braced id, as
    // QUuid::fromString does.
    const std::optional<QStringList> songs =
        names(QStringLiteral("SELECT s.title FROM song s WHERE s.default_background = :id OR s.artwork = :id OR EXISTS ("
                             " SELECT 1 FROM song_group g WHERE g.song_id = s.id"
                             "  AND (g.default_background = :id OR g.slide_overrides LIKE '%' || :id || '%'))"
                             " ORDER BY s.title COLLATE NOCASE"));
    const std::optional<QStringList> templates =
        names(QStringLiteral("SELECT name FROM template WHERE %1 = :id ORDER BY name COLLATE NOCASE")
                  .arg(jsonBackgroundIdOf(QStringLiteral("body"))));
    const SavedList<Prop> props = loadSavedList(m_library, savedProps());
    const SavedList<Macro> macros = loadSavedList(m_library, savedMacros());
    const Library::SettingRead logo = m_library.readSetting(kChurchLogoSetting);
    if (!services || !songs || !templates || !props.error.isEmpty() || !macros.error.isEmpty() || !logo.error.isEmpty())
        return std::nullopt;

    UsedBy out{.services = *services, .songs = *songs, .templates = *templates};
    for (const Prop &prop : props.items) {
        if (prop.kind == PropKind::Picture && prop.media == id)
            out.props << prop.name;
    }
    for (const Macro &macro : macros.items) {
        if (!id.isNull() && std::ranges::any_of(macro.steps, [&id](const MacroStep &s) { return s.backgroundAsset() == id; }))
            out.macros << macro.name;
    }
    out.churchLogo = !id.isNull() && QUuid::fromString(logo.value) == id;
    return out;
}

bool MediaStore::isReferenced(const QString &file) const
{
    QSqlQuery q(m_library.database());
    // A presentation's slide (#345) can share a file with an asset that has the same bytes.
    q.prepare("SELECT 1 FROM media_asset WHERE file = :file"
              " UNION ALL SELECT 1 FROM presentation_slide WHERE file = :file LIMIT 1");
    q.bindValue(":file", file);
    return !q.exec() || q.next() || q.lastError().isValid();
}

std::optional<QSet<QString>> MediaStore::contentHashes() const
{
    QSqlQuery q(m_library.database());
    if (!q.exec("SELECT content_hash FROM media_asset UNION SELECT content_hash FROM presentation_slide"))
        return std::nullopt;
    QSet<QString> out;
    while (q.next())
        out.insert(q.value(0).toString());
    if (q.lastError().isValid())   // a read that stopped part way
        return std::nullopt;
    return out;
}

std::optional<QSet<QUuid>> MediaStore::ids() const
{
    QSqlQuery q(m_library.database());
    if (!q.exec("SELECT id FROM media_asset"))
        return std::nullopt;
    QSet<QUuid> out;
    while (q.next())
        out.insert(QUuid::fromString(q.value(0).toString()));
    if (q.lastError().isValid())   // a read that stopped part way
        return std::nullopt;
    return out;
}

MediaStore::Result MediaStore::remove(const QUuid &id)
{
    const std::optional<MediaAsset> asset = load(id);
    if (!asset)
        return {false, QStringLiteral("This media is no longer in the library.")};
    QSqlQuery q(m_library.database());
    q.prepare("DELETE FROM media_asset WHERE id = ?");
    q.addBindValue(key(id));
    int rows = 0;
    if (Result r = write(m_library.database(), q, &rows); !r.ok)
        return r;
    if (rows == 0)
        return {false, QStringLiteral("This media is no longer in the library.")};
    // The row is the truth: a file left behind by a failed delete is harmless, and a file
    // another row still uses (hashes are unique, so only a hand-edited database) is kept.
    if (!asset->file.isEmpty() && !isReferenced(asset->file)) {
        if (const QString path = containedPath(m_library.mediaPath(), asset->file); !path.isEmpty())
            QFile::remove(path);
        if (const QString path = thumbnailPath(*asset); !path.isEmpty())
            QFile::remove(path);
    }
    return {};
}

QString MediaStore::thumbnailPath(const MediaAsset &asset) const
{
    return visualis::thumbnailPath(m_library.mediaPath(), asset.contentHash);
}

} // namespace visualis
