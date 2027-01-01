#pragma once

#include "scripture/apibible.h"
#include "scripture/translationstore.h"

#include <QUrl>

namespace visualis {

// Handles which of the Bibles that the church's API.Bible key can use (#208) are registered as translations.

// Whether the Bible's notice reserves the rights. Other Bibles are in the public domain or openly licensed.
bool isLicensed(const ApiBible &bible);

// Tells the operator why `bible` can't be registered beside `all`. Empty when it can be, or already is.
QString apiBibleProblem(const QList<BibleTranslation> &all, const ApiBible &bible);

// The publisher's site, which API.Bible's terms require beside the full notice. This is the site that the notice
// names, or the one in appendix B of the terms when the notice names none. Empty when neither has one.
QUrl publisherSite(const QString &abbreviation, const QString &notice);

// Registers the Bibles in `chosen`, or updates their records, and removes the translations whose Bible ids are in
// `removed`. If any step fails, nothing changes. A translation that was registered for pasted text becomes the
// API.Bible one and keeps its id. Removing the church's default restores the standard default.
TranslationStore::Result saveApiBibles(Library &library, const QList<ApiBible> &chosen, const QStringList &removed);

} // namespace visualis
