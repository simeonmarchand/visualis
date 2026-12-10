#pragma once

#include <QDateTime>
#include <QString>
#include <QStringList>

// Keeps tests from showing Keychain dialogs, and their throwaway Keychain entries from piling up
// in the login Keychain (#274). Linked into every test by visualis_add_test.
//
// testkeychainguard.cpp turns Keychain dialogs off for the whole test process before any test
// code runs, so a locked Keychain, or an entry made by an older build of a test, fails the call
// at once instead of waiting on a password no one types.

// Every test Keychain entry's service starts with this; nothing else is ever swept.
inline constexpr char kTestServicePrefix[] = "org.visualis.tests.";

// False once the startup guard has run (and on systems with no Keychain).
bool keychainDialogsAllowed();

struct KeychainSweep {
    int removed = 0;
    QStringList errors;   // entries left in place, e.g. ones that would need a dialog to delete
};

// Deletes the generic passwords whose service starts with `prefix` and that were last modified
// before `modifiedBefore`. `prefix` must start with kTestServicePrefix, or nothing is touched.
// A failed delete is reported and left, never retried.
KeychainSweep sweepTestKeychainEntries(const QString &prefix, const QDateTime &modifiedBefore);
