#pragma once

#include "pco/planningcenter.h"
#include "scripture/biblekeys.h"

#include <QUuid>

// For tests that load the UI: its PlanningCenter and BibleKeys use throwaway Keychain entries,
// never the real ones (#73). Call before loading any QML.
inline QString useTestKeychainEntry()
{
    const QString service = "org.visualis.tests.ui." + QUuid::createUuid().toString(QUuid::WithoutBraces);
    PlanningCenter::setQmlStore(std::make_shared<CredentialStore>(service));
    BibleKeys::setQmlServicePrefix(service + ".bible.");
    return service;
}
