#include "scripture/translationstore.h"

#include "library/library.h"
#include "scripture/itempassage.h"

#include <QJsonDocument>
#include <QJsonObject>
#include <QSqlError>
#include <QSqlQuery>
#include <QUuid>
#include <QVariant>

#include <optional>

namespace visualis {

namespace {

constexpr char kColumns[] = "id, abbrev, name, source, source_config, license_basis, attribution_short, "
                            "attribution_full, enabled";

QString validate(const BibleTranslation &t)
{
    const QString who = t.abbrev.trimmed().isEmpty() ? QStringLiteral("A translation") : t.abbrev;
    if (t.licenseBasis.isEmpty())   // plan 4 acceptance: no translation without a recorded basis
        return QStringLiteral("%1 has no license basis; record why the church may use it.").arg(who);
    if (!kLicenseBases.contains(t.licenseBasis))
        return QStringLiteral("%1 has an unknown license basis \"%2\".").arg(who, t.licenseBasis);
    if (!kTranslationSources.contains(t.source))
        return QStringLiteral("%1 has an unknown source \"%2\".").arg(who, t.source);
    if (t.abbrev.trimmed().isEmpty() || t.name.trimmed().isEmpty())
        return QStringLiteral("A translation needs an abbreviation and a name.");
    if (t.attributionShort.trimmed().isEmpty())
        return QStringLiteral("%1 needs the attribution shown on slides.").arg(who);
    return {};
}

// A null QString binds as SQL NULL; the columns hold empty text instead.
QString notNull(const QString &s)
{
    return s.isNull() ? QStringLiteral("") : s;
}

void bind(QSqlQuery &q, const BibleTranslation &t)
{
    for (const QString &value : {t.id, t.abbrev, t.name, t.source, t.sourceConfig, t.licenseBasis,
                                 t.attributionShort, t.attributionFull})
        q.addBindValue(notNull(value));
    q.addBindValue(t.enabled ? 1 : 0);
}

TranslationStore::Result fromWrite(const Library::WriteNow &w, const QString &what)
{
    if (w.busy())
        return {false, QStringLiteral("%1: the library is in use by another program").arg(what), true};
    if (w.outcome == Library::WriteNow::Outcome::UniqueViolation)
        return {false, QStringLiteral("%1: another translation has that abbreviation.").arg(what)};
    if (!w.ok())
        return {false, QStringLiteral("%1: %2").arg(what, w.error)};
    return {};
}

constexpr char kBundledIdPrefix[] = "bundled:";

bool isBundledId(Library &library, const QString &id)
{
    QSqlQuery q(library.database());
    q.prepare(QStringLiteral("SELECT 1 FROM bible_translation WHERE id = ? AND source = 'bundled'"));
    q.addBindValue(id);
    return q.exec() && q.next();
}

TranslationStore::Result setSetting(Library &library, const char *key, const QString &abbrev)
{
    return fromWrite(library.setSetting(QString::fromLatin1(key), abbrev),
                     QStringLiteral("Couldn't choose %1").arg(abbrev));
}

} // namespace

QString BibleTranslation::apiBibleId() const
{
    return fromApiBible() ? QJsonDocument::fromJson(sourceConfig.toUtf8()).object()[QLatin1String("bibleId")].toString() : QString();
}

std::optional<BibleTranslation> findTranslation(const QList<BibleTranslation> &all, const QString &abbrev)
{
    for (const BibleTranslation &t : all)
        if (t.abbrev.compare(abbrev, Qt::CaseInsensitive) == 0)
            return t;
    return std::nullopt;
}

TranslationStore::TranslationStore(Library &library)
    : m_library(library)
{
}

QList<BibleTranslation> TranslationStore::list() const
{
    QSqlQuery q(m_library.database());
    q.exec(QStringLiteral("SELECT %1 FROM bible_translation ORDER BY source <> 'bundled', abbrev COLLATE NOCASE")
               .arg(QLatin1String(kColumns)));
    QList<BibleTranslation> out;
    while (q.next()) {
        BibleTranslation t;
        t.id = q.value(0).toString();
        t.abbrev = q.value(1).toString();
        t.name = q.value(2).toString();
        t.source = q.value(3).toString();
        t.sourceConfig = q.value(4).toString();
        t.licenseBasis = q.value(5).toString();
        t.attributionShort = q.value(6).toString();
        t.attributionFull = q.value(7).toString();
        t.enabled = q.value(8).toInt() != 0;
        out << t;
    }
    return out;
}

TranslationStore::Result TranslationStore::save(BibleTranslation &translation)
{
    if (translation.bundled() || translation.id.startsWith(QLatin1String(kBundledIdPrefix))
        || isBundledId(m_library, translation.id))
        return {false, QStringLiteral("%1 is bundled with Visualis and can't be changed.").arg(translation.abbrev)};
    BibleTranslation t = translation;
    t.abbrev = t.abbrev.trimmed();
    t.name = t.name.trimmed();
    if (const QString error = validate(t); !error.isEmpty())
        return {false, error};
    if (t.id.isEmpty())
        t.id = QUuid::createUuid().toString(QUuid::WithoutBraces);

    QSqlQuery q(m_library.database());
    q.prepare(QStringLiteral("INSERT INTO bible_translation (%1) VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?) "
                             "ON CONFLICT(id) DO UPDATE SET abbrev = excluded.abbrev, name = excluded.name, "
                             "source = excluded.source, source_config = excluded.source_config, "
                             "license_basis = excluded.license_basis, attribution_short = excluded.attribution_short, "
                             "attribution_full = excluded.attribution_full, enabled = excluded.enabled")
                  .arg(QLatin1String(kColumns)));
    bind(q, t);
    if (const Result r = fromWrite(Library::writeNow(m_library.database(), q),
                                   QStringLiteral("Couldn't save %1").arg(t.abbrev));
        !r.ok)
        return r;
    translation = t;
    return {};
}

TranslationStore::Result TranslationStore::remove(const QString &id)
{
    if (isBundledId(m_library, id))
        return {false, QStringLiteral("A bundled translation can't be removed.")};
    QSqlQuery q(m_library.database());
    q.prepare(QStringLiteral("DELETE FROM bible_translation WHERE id = ?"));
    q.addBindValue(id);
    const Library::WriteNow w = Library::writeNow(m_library.database(), q);
    if (const Result r = fromWrite(w, QStringLiteral("Couldn't remove the translation")); !r.ok)
        return r;
    if (w.rowsAffected == 0)
        return {false, QStringLiteral("That translation is no longer in the library.")};
    return {};
}

TranslationStore::Result TranslationStore::resetRemovedDefault(const QList<BibleTranslation> &before)
{
    const QString key = QString::fromLatin1(kDefaultSetting);
    const QString chosen = m_library.setting(key);
    if (!findTranslation(before, chosen) || findTranslation(list(), chosen))
        return {};
    const Library::WriteNow reset = m_library.setSetting(key, QString::fromLatin1(kDefaultTranslation));
    return {reset.ok(), reset.error, reset.busy()};
}

std::optional<QStringList> TranslationStore::usedBy(const QString &abbrev) const
{
    QStringList out;
    QString last;   // the last service listed, so it's listed once
    QSqlQuery q(m_library.database());
    if (!q.exec(QStringLiteral("SELECT s.id, s.title, i.passage FROM service s JOIN service_item i ON i.service_id = s.id "
                               "WHERE i.kind = 'scripture' ORDER BY s.date DESC, s.title, s.id")))
        return std::nullopt;
    while (q.next()) {
        const QString id = q.value(0).toString();
        if (id == last)
            continue;
        const QJsonObject passage = QJsonDocument::fromJson(q.value(2).toString().toUtf8()).object();
        if (itempassage::translations(passage).contains(abbrev, Qt::CaseInsensitive)) {
            out << q.value(1).toString();
            last = id;
        }
    }
    if (q.lastError().isValid())   // a read that stopped part way
        return std::nullopt;
    return out;
}

TranslationStore::Result TranslationStore::registerBundled(const QList<BundledTranslation> &bundled)
{
    QList<BibleTranslation> records;
    for (const BundledTranslation &b : bundled) {
        BibleTranslation t;
        t.id = QLatin1String(kBundledIdPrefix) + b.abbrev;
        t.abbrev = b.abbrev;
        t.name = b.name;
        t.source = QStringLiteral("bundled");
        t.licenseBasis = b.licenseBasis;
        t.attributionShort = b.attributionShort;
        t.attributionFull = b.attributionFull;
        if (const QString error = validate(t); !error.isEmpty())
            return {false, error};
        records << t;
    }

    Library::Transaction tx(m_library, Library::Transaction::Lock::NowOrBusy);
    if (!tx.ok())
        return {false, QStringLiteral("Couldn't register the bundled Bibles: %1").arg(tx.error()), tx.busy()};
    Result result;
    QSqlQuery taken(m_library.database());
    taken.prepare(QStringLiteral("SELECT 1 FROM bible_translation WHERE abbrev = ? COLLATE NOCASE AND id <> ?"));
    QSqlQuery q(m_library.database());
    // `enabled` is kept: it's the church's choice, not the bundle's.
    q.prepare(QStringLiteral("INSERT INTO bible_translation (%1) VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?) "
                             "ON CONFLICT(id) DO UPDATE SET abbrev = excluded.abbrev, name = excluded.name, "
                             "source = excluded.source, license_basis = excluded.license_basis, attribution_short = excluded.attribution_short, "
                             "attribution_full = excluded.attribution_full")
                  .arg(QLatin1String(kColumns)));
    for (const BibleTranslation &t : std::as_const(records)) {
        // The church's own translation keeps the abbreviation; this bundled one waits until it's renamed.
        taken.addBindValue(t.abbrev);
        taken.addBindValue(t.id);
        if (!taken.exec())
            return {false, QStringLiteral("Couldn't register %1: %2").arg(t.abbrev, taken.lastError().text())};
        if (taken.next()) {
            result.skipped << t.abbrev;
            continue;
        }
        bind(q, t);
        if (!q.exec())
            return {false, QStringLiteral("Couldn't register %1: %2").arg(t.abbrev, q.lastError().text())};
    }
    if (const QString error = tx.commit(); !error.isEmpty())
        return {false, QStringLiteral("Couldn't register the bundled Bibles: %1").arg(error)};
    return result;
}

// A choice that no longer holds (turned off, renamed, removed) reads as the built-in one, so
// scripture never asks for a translation the church no longer has.
QString TranslationStore::usableDefault(const QList<BibleTranslation> &all, const QString &chosen)
{
    const std::optional<BibleTranslation> t = findTranslation(all, chosen);
    return t && t->enabled ? t->abbrev : QString::fromLatin1(kDefaultTranslation);
}

// Always a bundled translation when one is registered: a "BSB" that's the church's own (the
// bundled one skipped for it) would need the network.
QString TranslationStore::usableFallback(const QList<BibleTranslation> &all, const QString &chosen)
{
    for (const QString &abbrev : {chosen, QString::fromLatin1(kFallbackTranslation)})
        if (const std::optional<BibleTranslation> t = findTranslation(all, abbrev); t && t->bundled())
            return t->abbrev;
    for (const BibleTranslation &t : all)   // bundled first
        if (t.bundled())
            return t.abbrev;
    return QString::fromLatin1(kFallbackTranslation);
}

TranslationStore::Result TranslationStore::setDefaultTranslation(const QString &abbrev)
{
    const std::optional<BibleTranslation> t = findTranslation(list(), abbrev);
    if (!t)
        return {false, QStringLiteral("%1 isn't one of the church's translations.").arg(abbrev)};
    if (!t->enabled)
        return {false, QStringLiteral("%1 is turned off; turn it on first.").arg(t->abbrev)};
    return setSetting(m_library, kDefaultSetting, t->abbrev);
}

TranslationStore::Result TranslationStore::setFallbackTranslation(const QString &abbrev)
{
    const std::optional<BibleTranslation> t = findTranslation(list(), abbrev);
    if (!t || !t->bundled())
        return {false, QStringLiteral("The fallback has to be a bundled translation, so it's there without the "
                                      "network.")};
    return setSetting(m_library, kFallbackSetting, t->abbrev);
}

} // namespace visualis
