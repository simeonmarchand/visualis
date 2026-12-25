#pragma once

#include "library/guardedsetting.h"

#include <QString>

#include <functional>

// A library setting that is one plain value, such as the church logo or the CCLI license number (#611). It
// holds the value that was last read or picked. When the setting can't be read, the value is "" and
// `problem` says why. The operator can pick a new value at any time, because the pick overwrites nothing
// else. That isn't true of the lists that GuardedSetting protects.
class SavedText
{
public:
    struct Change {
        bool value = false;   // the value changed; otherwise only the problem did
        bool late = false;    // a retry read it, so the operator did nothing, and what's live must stay as it is
    };

    // `name` starts the sentence in `problem`, such as "The saved logo". `library` returns the open library, or
    // null. `changed` is called after the value or the problem changes.
    SavedText(const QString &key, const QString &name, std::function<const visualis::Library *()> library,
              std::function<void(const Change &)> changed);

    // Reads the setting of a library that was just opened. If another program has locked the library, it
    // retries until it can read the setting.
    void open();
    // The operator picked `value`. The caller saves it.
    void replace(const QString &value);

    QString value() const { return m_value; }
    // Whether the setting is known to be `value`, so that picking `value` changes nothing.
    bool holds(const QString &value) const { return m_problem.isEmpty() && m_value == value; }
    // A sentence that tells the operator why the setting couldn't be read. It is "" when there is no problem.
    QString problem() const { return m_problem; }
    // Whether another program had locked the library, so a retry will read the setting soon.
    bool retrying() const { return m_setting.retrying(); }

private:
    void read(bool late);
    void set(const QString &value, const QString &problem, bool late);

    QString m_name;
    std::function<const visualis::Library *()> m_library;
    std::function<void(const Change &)> m_changed;
    GuardedSetting m_setting;
    QString m_value;
    QString m_problem;
};
