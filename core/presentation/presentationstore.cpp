#include "presentation/presentationstore.h"

#include "library/library.h"
#include "media/mediafiles.h"

#include <QSqlError>
#include <QSqlQuery>
#include <QVariant>

namespace visualis {

namespace {
QString key(const QUuid &id) { return id.toString(QUuid::WithoutBraces); }
QString text(const QString &s) { return s.isNull() ? QStringLiteral("") : s; }
QString timestamp(const QDateTime &t) { return t.toUTC().toString(Qt::ISODateWithMs); }

// A stamp with no valid time is no stamp: a row from before #347, or one written by hand.
DeckStamp stampFrom(const QVariant &size, const QVariant &modified)
{
    const QDateTime time = QDateTime::fromString(modified.toString(), Qt::ISODateWithMs);
    if (size.toLongLong() < 0 || !time.isValid())
        return {};
    return {size.toLongLong(), time.toUTC()};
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

std::optional<PresentationStore::Source> PresentationStore::source(const QUuid &id) const
{
    QSqlQuery q(m_library.database());
    q.prepare("SELECT source_path, source_size, source_modified FROM presentation WHERE id = ?");
    q.addBindValue(key(id));
    if (!q.exec() || !q.next())
        return std::nullopt;
    return Source{q.value(0).toString(), stampFrom(q.value(1), q.value(2))};
}

} // namespace visualis
