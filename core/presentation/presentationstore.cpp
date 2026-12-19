#include "presentation/presentationstore.h"

#include "library/library.h"
#include "media/mediafiles.h"
#include "media/mediastore.h"

#include <QFile>
#include <QSet>
#include <QSqlError>
#include <QSqlQuery>
#include <QVariant>

namespace visualis {

namespace {
QString key(const QUuid &id) { return id.toString(QUuid::WithoutBraces); }
QString text(const QString &s) { return s.isNull() ? QStringLiteral("") : s; }
QString timestamp(const QDateTime &t) { return t.toUTC().toString(Qt::ISODateWithMs); }

// A row from before #347 reads as a null stamp.
DeckStamp stampFrom(const QVariant &size, const QVariant &modified)
{
    const DeckStamp stamp{size.toLongLong(), QDateTime::fromString(modified.toString(), Qt::ISODateWithMs).toUTC()};
    return stamp.isNull() ? DeckStamp{} : stamp;
}

QString run(QSqlQuery &q)
{
    return q.exec() ? QString() : q.lastError().text();
}
} // namespace

PresentationStore::PresentationStore(Library &library)
    : m_library(library)
{
}

QString PresentationStore::write(Presentation &presentation)
{
    for (const PresentationSlide &s : std::as_const(presentation.slides)) {
        if (!isValidMediaFile(s.file, s.contentHash))
            return QStringLiteral("A slide's image isn't in the media folder under its hash.");
    }
    Presentation saved = presentation;
    const QDateTime now = QDateTime::currentDateTimeUtc();
    if (saved.id.isNull())
        saved.id = QUuid::createUuid();
    if (!saved.created.isValid())
        saved.created = now;
    saved.updated = now;

    QSqlQuery q(m_library.database());
    q.prepare("INSERT INTO presentation (id, title, source_path, source_size, source_modified, created_at, updated_at)"
              " VALUES (?, ?, ?, ?, ?, ?, ?)"
              " ON CONFLICT(id) DO UPDATE SET title = excluded.title, source_path = excluded.source_path,"
              " source_size = excluded.source_size, source_modified = excluded.source_modified,"
              " updated_at = excluded.updated_at");
    const DeckStamp &stamp = saved.sourceStamp;
    for (const QVariant &v : QVariantList{key(saved.id), text(saved.title), text(saved.sourcePath),
                                          stamp.isNull() ? qint64(-1) : stamp.size,
                                          stamp.isNull() ? QString("") : timestamp(stamp.modified),
                                          timestamp(saved.created), timestamp(saved.updated)})
        q.addBindValue(v);
    if (QString error = run(q); !error.isEmpty())
        return error;
    q.prepare("DELETE FROM presentation_slide WHERE presentation_id = ?");
    q.addBindValue(key(saved.id));
    if (QString error = run(q); !error.isEmpty())
        return error;
    q.prepare("INSERT INTO presentation_slide (presentation_id, position, content_hash, file, width, height, notes)"
              " VALUES (?, ?, ?, ?, ?, ?, ?)");
    for (qsizetype i = 0; i < saved.slides.size(); ++i) {
        const PresentationSlide &s = saved.slides[i];
        for (const QVariant &v : QVariantList{key(saved.id), int(i), s.contentHash, s.file, s.size.width(),
                                              s.size.height(), text(s.notes)})
            q.addBindValue(v);
        if (QString error = run(q); !error.isEmpty())
            return error;
    }
    presentation = saved;
    return {};
}

std::optional<Presentation> PresentationStore::load(const QUuid &id) const
{
    QSqlQuery q(m_library.database());
    q.prepare("SELECT title, source_path, source_size, source_modified, created_at, updated_at FROM presentation"
              " WHERE id = ?");
    q.addBindValue(key(id));
    if (!q.exec() || !q.next())
        return std::nullopt;
    Presentation p;
    p.id = id;
    p.title = q.value(0).toString();
    p.sourcePath = q.value(1).toString();
    p.sourceStamp = stampFrom(q.value(2), q.value(3));
    p.created = QDateTime::fromString(q.value(4).toString(), Qt::ISODateWithMs);
    p.updated = QDateTime::fromString(q.value(5).toString(), Qt::ISODateWithMs);
    q.prepare("SELECT content_hash, file, width, height, notes FROM presentation_slide WHERE presentation_id = ?"
              " ORDER BY position");
    q.addBindValue(key(id));
    if (!q.exec())
        return std::nullopt;
    while (q.next()) {
        PresentationSlide s{q.value(0).toString(), q.value(1).toString(), QSize(q.value(2).toInt(), q.value(3).toInt()),
                            q.value(4).toString()};
        if (!isValidMediaFile(s.file, s.contentHash))
            s.file.clear();   // never joined to the media folder
        p.slides << s;
    }
    if (q.lastError().isValid())   // a read that stopped part way
        return std::nullopt;
    return p;
}

QList<PresentationStore::Summary> PresentationStore::list() const
{
    QList<Summary> out;
    QSqlQuery q(m_library.database());
    q.exec("SELECT p.id, p.title, p.created_at,"
           " (SELECT COUNT(*) FROM presentation_slide s WHERE s.presentation_id = p.id),"
           " (SELECT s.content_hash FROM presentation_slide s WHERE s.presentation_id = p.id ORDER BY s.position LIMIT 1),"
           " (SELECT s.file FROM presentation_slide s WHERE s.presentation_id = p.id ORDER BY s.position LIMIT 1),"
           " COALESCE(u.services, 0)"
           " FROM presentation p"
           // One pass over the items: ref_id has no index, and this runs on every service edit.
           " LEFT JOIN (SELECT ref_id, COUNT(DISTINCT service_id) AS services FROM service_item"
           "  WHERE kind = 'presentation' GROUP BY ref_id) u ON u.ref_id = p.id"
           " ORDER BY p.title COLLATE NOCASE, p.created_at");
    while (q.next()) {
        Summary s;
        s.id = QUuid::fromString(q.value(0).toString());
        s.title = q.value(1).toString();
        s.created = QDateTime::fromString(q.value(2).toString(), Qt::ISODateWithMs);
        s.slideCount = q.value(3).toInt();
        if (const QString file = q.value(5).toString(); isValidMediaFile(file, q.value(4).toString()))
            s.firstSlideFile = file;
        s.services = q.value(6).toInt();
        out << s;
    }
    return out;
}

QStringList PresentationStore::usedBy(const QUuid &id) const
{
    QStringList out;
    QSqlQuery q(m_library.database());
    q.prepare("SELECT s.title FROM service s WHERE EXISTS ("
              " SELECT 1 FROM service_item i WHERE i.service_id = s.id AND i.kind = 'presentation' AND i.ref_id = ?)"
              " ORDER BY s.date DESC, s.title");
    q.addBindValue(key(id));
    q.exec();
    while (q.next())
        out << q.value(0).toString();
    return out;
}

QString PresentationStore::publishAndWrite(Presentation &presentation, const QStringList &partials)
{
    if (partials.size() != presentation.slides.size())
        return QStringLiteral("The slides and their copies don't match.");
    const QString mediaFolder = m_library.mediaPath();
    for (qsizetype n = 0; n < partials.size(); ++n) {
        if (const Publish p = publishPartial(partials[n], mediaFolder, presentation.slides[n].file); !p.ok())
            return QStringLiteral("slide %1 couldn't be stored in the library: %2").arg(n + 1).arg(p.error);
    }
    return write(presentation);
}

PresentationStore::Result PresentationStore::replaceSlides(const QUuid &id, Presentation fresh, const QStringList &partials)
{
    Library::Transaction tx(m_library, Library::Transaction::Lock::NowOrBusy);
    if (!tx.ok())
        return {false, tx.error(), tx.busy()};
    const std::optional<Presentation> stored = load(id);
    if (!stored)
        return {false, QStringLiteral("its slides aren't in the library any more.")};
    fresh.id = stored->id;
    fresh.title = stored->title;
    fresh.created = stored->created;
    if (const QString error = publishAndWrite(fresh, partials); !error.isEmpty())
        return {false, error};
    if (const QString error = tx.commit(); !error.isEmpty())
        return {false, error};
    return {};
}

PresentationStore::Result PresentationStore::remove(const QList<QUuid> &ids)
{
    QSet<QString> files;
    {
        Library::Transaction tx(m_library, Library::Transaction::Lock::NowOrBusy);
        if (!tx.ok())
            return {false, tx.error(), tx.busy()};
        QSqlQuery q(m_library.database());
        for (const QUuid &id : ids) {
            const std::optional<Presentation> p = load(id);
            if (!p)
                continue;
            for (const PresentationSlide &s : p->slides) {
                if (!s.file.isEmpty())   // load() empties a file that isn't its hash's
                    files.insert(s.file);
            }
            q.prepare("DELETE FROM presentation WHERE id = ?");   // its slides go with it
            q.addBindValue(key(id));
            if (const QString error = run(q); !error.isEmpty())
                return {false, error};
        }
        if (const QString error = tx.commit(); !error.isEmpty())
            return {false, error};
    }
    // The rows are the truth: a file left behind by a failed delete goes in the next sweep.
    const MediaStore media(m_library);
    for (const QString &file : std::as_const(files)) {
        if (media.isReferenced(file))
            continue;
        if (const QString path = containedPath(m_library.mediaPath(), file); !path.isEmpty())
            QFile::remove(path);
    }
    return {};
}

} // namespace visualis
