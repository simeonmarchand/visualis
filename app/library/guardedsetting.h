#pragma once

#include "library/library.h"

#include <QTimer>

#include <functional>
#include <optional>

// A library setting that a class shows, edits and writes back whole, such as the mapping profiles or the
// group list (#610). While it can't be read, a default stands in, and the class must refuse every edit, or
// it would save the default over what's stored.
class GuardedSetting
{
public:
    // After a read that failed because another program had the library, calls `readAgain` a moment later.
    GuardedSetting(const QString &key, std::function<void()> readAgain)
        : m_key(key)
    {
        m_retry.setSingleShot(true);
        m_retry.setInterval(500);
        m_retry.callOnTimeout(std::move(readAgain));
    }

    // Reads the setting without waiting on another program's lock. `parse` turns its text into a Saved. A
    // default-constructed Saved stands for a setting never saved, or one that couldn't be read, and its
    // `error` says why the text can't be used. Returns nothing if the problem is the same as at the last read.
    template <typename Saved>
    std::optional<Saved> read(const visualis::Library *library, Saved (*parse)(const QString &))
    {
        m_retry.stop();
        Saved saved;
        if (library) {
            const visualis::Library::SettingRead stored = library->readSettingNow(m_key);
            if (stored.busy)
                m_retry.start();
            if (!stored.error.isEmpty())
                saved.error = stored.busy ? QStringLiteral("the library is in use by another program") : stored.error;
            else if (!stored.value.isEmpty())
                saved = parse(stored.value);
        }
        if (!saved.error.isEmpty() && saved.error == m_problem)
            return std::nullopt;
        m_problem = saved.error;
        return saved;
    }

    // Why the setting couldn't be read, or "".
    QString problem() const { return m_problem; }
    // Forgets the problem when another library opens, so that library's list is always shown.
    void forgetProblem() { m_problem.clear(); }

private:
    QString m_key;
    QTimer m_retry;
    QString m_problem;
};
