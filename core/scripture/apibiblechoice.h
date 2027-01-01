#pragma once

#include "scripture/apibible.h"
#include "scripture/translationstore.h"

#include <QUrl>

namespace visualis {

// The church's choice among the Bibles that its API.Bible key can use (#208): which ones are registered as
// translations.

// Whether its notice reserves the rights. The others are in the public domain or openly licensed.
bool isLicensed(const ApiBible &bible);

// Why `bible` can't be registered beside `all`, for the operator. Empty when it can, or already is.
QString apiBibleProblem(const QList<BibleTranslation> &all, const ApiBible &bible);

// The publisher's site, which API.Bible's terms ask for beside the full notice: the one that the notice names, or
// else the one in appendix B of the terms. Empty when neither has one.
QUrl publisherSite(const QString &abbreviation, const QString &notice);

// Registers `chosen`, or refreshes their records, and removes the translations whose Bible ids are in `removed`, all
// or nothing. A translation that was registered for pasted text becomes the API.Bible one and keeps its id.
// Removing the default makes the standard default the church's again.
TranslationStore::Result saveApiBibles(Library &library, const QList<ApiBible> &chosen, const QStringList &removed);

} // namespace visualis
