#pragma once

#include <QDateTime>
#include <QString>

// Keeps tests off the login Keychain (#274). visualis_add_test links it into every test that
// links visualis_ui. visualis_ui is the only code that reaches the Keychain. Before any test
// code runs, testkeychain.cpp does the following:
// - turns Keychain dialogs off for the process, so a call that would ask for a password fails at
//   once instead of waiting on a dialog no one answers;
// - makes a throwaway keychain file for this process, unlocked and never added to the user's
//   keychain list, and points every CredentialStore at it. It's deleted at exit, so a cancelled
//   run leaves nothing in the login Keychain;
// - removes the throwaway keychains that killed processes left behind, with removeStaleTestKeychains.
// Off macOS there's no throwaway store yet, so it stops the process if CredentialStore reaches a
// real one there.

// Returns the throwaway keychain file that this process's CredentialStores use.
QString testKeychainPath();

// Stops the process unless its stores use the throwaway keychain. Tests write and remove the
// app's own entries, such as the Planning Center sign-in, so code that does must call this
// first. It's defined only in testkeychain.cpp, so a test that doesn't link the guard fails to
// link instead of changing the login Keychain.
void requireTestKeychain();

// Removes the throwaway keychain folders in `folder` that last changed before `cutoff`. At
// startup, `folder` is the temp folder. A killed process, such as a cancelled CI job or
// tst_recovery's crash child, never deletes its own folder. This leaves every other file alone.
void removeStaleTestKeychains(const QString &folder, const QDateTime &cutoff);
