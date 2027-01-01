#include "scripture/apibiblechoice.h"

#include "library/library.h"

#include <QHash>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>

#include <algorithm>

namespace visualis {

namespace {

// Appendix B of API.Bible's terms (https://api.bible/terms-and-conditions), read on 2027-01-01.
QString siteFromTheTerms(const QString &abbreviation)
{
    static const QHash<QString, QString> sites{
        {"AMP", "lockman.org"}, {"NASB", "lockman.org"}, {"CSB", "bhpublishinggroup.com"}, {"NLT", "tyndale.com"},
        {"MSG", "tyndale.com"}, {"NIV", "biblica.com"}, {"NKJV", "harpercollins.com"}, {"GNT", "americanbible.org"},
    };
    return sites.value(abbreviation.toUpper());
}

} // namespace

bool isLicensed(const ApiBible &bible)
{
    static const QRegularExpression open(QStringLiteral("public domain|creative commons|\\bCC[ -]BY\\b|no copyright"),
                                         QRegularExpression::CaseInsensitiveOption);
    return !bible.copyright.isEmpty() && !open.match(bible.copyright).hasMatch();
}

QString apiBibleProblem(const QList<BibleTranslation> &all, const ApiBible &bible)
{
    const std::optional<BibleTranslation> taken = findTranslation(all, bible.abbreviation);
    if (!taken || taken->source == QLatin1String("pasted") || (taken->fromApiBible() && taken->apiBibleId() == bible.id))
        return {};
    if (taken->bundled())
        return QStringLiteral("%1 comes with Visualis.").arg(taken->abbrev);
    if (taken->installed())
        return QStringLiteral("%1 is installed from a file. Remove that one first.").arg(taken->abbrev);
    if (taken->fromApiBible())
        return QStringLiteral("Another %1 is chosen.").arg(taken->abbrev);
    return QStringLiteral("The library already has another translation called %1.").arg(taken->abbrev);
}

QUrl publisherSite(const QString &abbreviation, const QString &notice)
{
    static const QRegularExpression link(QStringLiteral("\\bhttps?://[^\\s<>\"]*[^\\s<>\".,;:)]"));
    static const QRegularExpression name(QStringLiteral("\\b(?:[a-z0-9-]+\\.)+(?:com|org|net|bible)\\b"));
    if (const auto m = link.match(notice); m.hasMatch())
        return QUrl(m.captured());
    const auto m = name.match(notice);
    const QString site = m.hasMatch() ? m.captured() : siteFromTheTerms(abbreviation);
    return site.isEmpty() ? QUrl() : QUrl(QStringLiteral("https://") + site);
}

TranslationStore::Result saveApiBibles(Library &library, const QList<ApiBible> &chosen, const QStringList &removed)
{
    Library::Transaction tx(library, Library::Transaction::Lock::NowOrBusy);
    if (!tx.ok())
        return {false, QStringLiteral("Couldn't save the translations: %1").arg(tx.error()), tx.busy()};
    TranslationStore store(library);
    const QList<BibleTranslation> before = store.list();
    for (const BibleTranslation &t : before)
        if (t.fromApiBible() && removed.contains(t.apiBibleId()))
            if (const TranslationStore::Result r = store.remove(t.id); !r.ok)
                return r;
    for (const ApiBible &bible : chosen) {
        const QList<BibleTranslation> all = store.list();
        if (const QString problem = apiBibleProblem(all, bible); !problem.isEmpty())
            return {false, problem};
        const auto same = std::find_if(all.cbegin(), all.cend(),
                                       [&bible](const BibleTranslation &t) { return t.fromApiBible() && t.apiBibleId() == bible.id; });
        BibleTranslation row = same != all.cend() ? *same : findTranslation(all, bible.abbreviation).value_or(BibleTranslation{});
        row.abbrev = row.attributionShort = bible.abbreviation;
        row.name = bible.name;
        row.source = QStringLiteral("api_bible");
        row.sourceConfig = QString::fromUtf8(QJsonDocument(QJsonObject{{"bibleId", bible.id}}).toJson(QJsonDocument::Compact));
        row.licenseBasis = QStringLiteral("api_terms");
        row.attributionFull = bible.copyright;
        row.enabled = true;
        if (const TranslationStore::Result r = store.save(row); !r.ok)
            return r;
    }
    // Otherwise, choosing it again later would make it the default again without telling anyone.
    const QString key = QString::fromLatin1(TranslationStore::kDefaultSetting);
    const QString chosenDefault = library.setting(key);
    if (findTranslation(before, chosenDefault) && !findTranslation(store.list(), chosenDefault))
        if (const Library::WriteNow reset = library.setSetting(key, QString::fromLatin1(TranslationStore::kDefaultTranslation)); !reset.ok())
            return {false, reset.error, reset.busy()};
    if (const QString error = tx.commit(); !error.isEmpty())
        return {false, QStringLiteral("Couldn't save the translations: %1").arg(error)};
    return {};
}

} // namespace visualis
