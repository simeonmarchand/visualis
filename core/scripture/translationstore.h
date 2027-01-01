#pragma once

#include "scripture/bundledsource.h"

#include <QList>
#include <QString>
#include <QStringList>

#include <optional>

namespace visualis {

class Library;

// A translation the church can use, and why it may (Phase 4 spec section 2). Only the
// record: the text comes from a VerseSource.
struct BibleTranslation {
    QString id;                 // "bundled:KJV" for a bundled translation; a UUID otherwise
    QString abbrev;             // "ESV"; unique, ignoring case
    QString name;
    QString source;             // one of kTranslationSources
    QString sourceConfig = QStringLiteral("{}");   // JSON, e.g. the API.Bible bible id
    QString licenseBasis;       // one of kLicenseBases
    QString attributionShort;   // on slides: "ESV"
    QString attributionFull;    // the full notice, for translations that require one
    bool enabled = true;

    bool bundled() const { return source == QLatin1String("bundled"); }
    // From a file the church chose (installedbibles.h, #418).
    bool installed() const { return source == QLatin1String("installed"); }
    // Whether the translation comes from API.Bible, with the church's key (#208).
    bool fromApiBible() const { return source == QLatin1String("api_bible"); }
    // Its API.Bible id, from `sourceConfig`: {"bibleId": "de4e12af7f28f599-02"}. Empty for any other translation.
    QString apiBibleId() const;
    bool operator==(const BibleTranslation &) const = default;
};

inline const QStringList kTranslationSources = {"bundled", "installed", "api_esv", "api_nlt", "api_bible", "pasted", "licensed"};
inline const QStringList kLicenseBases = {"public_domain", "open_license", "api_terms", "quotation_limits",
                                          "publisher_license"};

// The translation in `all` called `abbrev`, ignoring case.
std::optional<BibleTranslation> findTranslation(const QList<BibleTranslation> &all, const QString &abbrev);

// The library's translation registry (bible_translation, migration 9). Bundled translations
// are registered from bibles.sqlite and can't be edited or removed; the store refuses any
// translation without a license basis (plan 4 acceptance). Writes never wait on another
// program's lock: they report `busy` instead (#88).
class TranslationStore
{
public:
    explicit TranslationStore(Library &library);

    struct Result {
        bool ok = true;
        QString error;      // for the operator
        bool busy = false;  // another program holds the library's write lock; try again
        QStringList skipped;   // registerBundled: abbreviations the church already uses for another translation
    };

    // The church's choices, by abbreviation, as library settings.
    static constexpr char kDefaultSetting[] = "scripture.defaultTranslation";
    static constexpr char kFallbackSetting[] = "scripture.fallbackTranslation";
    static constexpr char kDefaultTranslation[] = "KJV";
    static constexpr char kFallbackTranslation[] = "BSB";

    // Every registered translation: bundled first, then by abbreviation.
    QList<BibleTranslation> list() const;

    // Adds or replaces a translation that isn't bundled (nor has a "bundled:" id). Gives a new
    // one an id; on failure the caller's translation is left as it was.
    Result save(BibleTranslation &translation);
    // Not ok for a bundled translation, or if there was no such translation.
    Result remove(const QString &id);

    // Makes kDefaultTranslation the church's default when the chosen default was in `before` and is no longer
    // registered. Otherwise, adding that translation again later would make it the default without telling anyone.
    Result resetRemovedDefault(const QList<BibleTranslation> &before);

    // The titles of the services with a reading that chose `abbrev`, newest first. A reading that shows the
    // church's default doesn't count. Nullopt when the library couldn't be read.
    std::optional<QStringList> usedBy(const QString &abbrev) const;

    // Adds the bundled translations that aren't registered yet and refreshes the record of
    // those that are, all or nothing. One without a license basis fails the whole call. One
    // whose abbreviation the church already uses for another translation is left out and
    // named in `skipped`.
    Result registerBundled(const QList<BundledTranslation> &bundled);

    // Returns the translation to use when `chosen` is stored under kDefaultSetting or kFallbackSetting and `all`
    // holds the library's translations. It returns `chosen` if that is valid. A valid default is registered and
    // enabled. A valid fallback is registered and bundled. Otherwise the default is KJV, and the fallback is the
    // bundled BSB, or else the first registered bundled translation. The caller reads the setting, so that the
    // caller can detect a failed read (#611).
    static QString usableDefault(const QList<BibleTranslation> &all, const QString &chosen);
    static QString usableFallback(const QList<BibleTranslation> &all, const QString &chosen);
    // A registered, enabled translation.
    Result setDefaultTranslation(const QString &abbrev);
    // A registered bundled translation: the fallback has to be there with no network.
    Result setFallbackTranslation(const QString &abbrev);

private:
    Library &m_library;
};

} // namespace visualis
