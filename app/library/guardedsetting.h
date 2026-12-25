#pragma once

#include "library/library.h"

#include <QTimer>

#include <functional>
#include <optional>

// A library setting that a class shows, edits and writes back whole, such as the mapping profiles or the
// group list (#610). When it can't be read, the class uses a default. The class must then refuse every
// edit, because an edit would save the default over the stored setting. For a setting that is one plain
// value, use SavedText.
class GuardedSetting
{
public:
    // Calls `readAgain` a moment after a read that failed because another program had locked the library.
    GuardedSetting(const QString &key, std::function<void()> readAgain)
        : m_key(key)
    {
        m_retry.setSingleShot(true);
        m_retry.setInterval(500);
        m_retry.callOnTimeout(std::move(readAgain));
    }

    // Reads the setting without waiting for another program's lock. `parse` turns its text into a Saved. A
    // default-constructed Saved means the setting was never saved or couldn't be read. The `error` of a
    // Saved says why the text can't be used. Returns nothing if the problem is the same as at the last read.
    template <typename Saved>
    std::optional<Saved> read(const visualis::Library *library, Saved (*parse)(const QString &))
    {
        m_retry.stop();
        Saved saved;
        QString damagedText;
        if (library) {
            const visualis::Library::SettingRead stored = library->readSettingNow(m_key);
            if (stored.busy)
                m_retry.start();
            if (!stored.error.isEmpty())
                saved.error = reason(stored.busy, stored.error);
            else if (!stored.value.isEmpty())
                saved = parse(stored.value);
            if (stored.error.isEmpty() && !saved.error.isEmpty())
                damagedText = stored.value;
        }
        m_damagedText = damagedText;
        if (!saved.error.isEmpty() && saved.error == m_problem)
            return std::nullopt;
        m_problem = saved.error;
        return saved;
    }

    // Why the setting couldn't be read, or "".
    QString problem() const { return m_problem; }
    // Whether another program had locked the library, so a retry will read the setting soon.
    bool retrying() const { return m_retry.isActive(); }
    // Whether the text was read but can't be used, so reading it again won't help.
    bool damaged() const { return !m_damagedText.isEmpty(); }

    // Replaces the damaged text with `builtIn` (#612). It first copies the damaged text to a new key that ends in
    // the date and time, such as "group_list.damaged.2026-12-25 10:42:07.315". Nothing deletes that copy. It
    // makes both changes or neither. It doesn't wait for another program's lock. It replaces nothing if the
    // stored text has changed since the damaged text was last read. Returns why it replaced nothing, or "" if it
    // replaced the text. In both cases, the caller should then read the setting again.
    QString startOver(visualis::Library *library, const QString &builtIn);

    // Forgets the problem and cancels the retry. Call it when another library opens, so that the new library's
    // setting is always shown. Also call it when a SavedText is replaced.
    void forgetProblem()
    {
        m_retry.stop();
        m_problem.clear();
        m_damagedText.clear();
    }

private:
    // Why a read or a write failed, in words for the operator.
    static QString reason(bool busy, const QString &error)
    {
        return busy ? QStringLiteral("the library is in use by another program") : error;
    }

    QString m_key;
    QTimer m_retry;
    QString m_problem;
    QString m_damagedText;   // what was read, if it can't be used
};
