#pragma once

#include <QDateTime>
#include <QString>

// Keeps tests off the login Keychain (#274). Linked by visualis_add_test into every test that links
// visualis_ui, the only code that reaches the Keychain. Before any test code runs,
// testkeychainguard.cpp:
// - turns Keychain dialogs off for the process, so a call that would ask for a password fails at
//   once instead of waiting on a dialog no one answers;
// - makes a throwaway keychain file for this process, unlocked and never added to the user's
//   keychain list, and points every CredentialStore at it. It's deleted at exit, so a cancelled
//   run leaves nothing in the login Keychain;
// - removes the throwaway keychains of killed processes (removeStaleTestKeychains).

// The throwaway keychain file this process's CredentialStores use.
QString testKeychainPath();

// False once the guard has run (and on systems with no Keychain).
bool keychainDialogsAllowed();

// Whether the throwaway keychain holds an entry for `service`. Reads attributes only.
bool testKeychainHasEntry(const QString &service);

// Removes the throwaway keychain folders in `folder` (the temp folder at startup) last changed
// before `cutoff`. A process that's killed (a cancelled CI job, tst_recovery's crash child) never
// deletes its own. Leaves every other file alone.
void removeStaleTestKeychains(const QString &folder, const QDateTime &cutoff);
