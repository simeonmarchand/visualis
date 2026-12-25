#pragma once

#include "library/library.h"

#include <QTimer>

#include <functional>
#include <optional>

// A library setting that may fail to be read (#610, #611). The class that owns it then uses a default, and
// says why in the place where the setting is edited. How it's edited decides what an edit may do meanwhile:
// - A list that is edited in part and written back whole, such as the mapping profiles, must refuse every
//   edit, because an edit would save the default over the stored list.
// - A single value, such as the church logo, can be replaced by the operator's pick, because nothing else
//   is lost. Call forgetProblem() once the pick is saved.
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
        bool damaged = false;
        if (library) {
            const visualis::Library::SettingRead stored = library->readSettingNow(m_key);
            if (stored.busy)
                m_retry.start();
            if (!stored.error.isEmpty())
                saved.error = stored.busy ? QStringLiteral("the library is in use by another program") : stored.error;
            else if (!stored.value.isEmpty())
                saved = parse(stored.value);
            damaged = stored.error.isEmpty() && !saved.error.isEmpty();
        }
        if (!saved.error.isEmpty() && saved.error == m_problem)
            return std::nullopt;
        m_problem = saved.error;
        m_damaged = damaged;
        return saved;
    }

    // The same for a setting that is plain text, which is never damaged.
    std::optional<QString> readText(const visualis::Library *library)
    {
        struct Text {
            QString value;
            QString error;
        };
        const std::optional<Text> saved = read<Text>(library, [](const QString &text) { return Text{text, {}}; });
        return saved ? std::optional(saved->value) : std::nullopt;
    }

    // Why the setting couldn't be read, or "".
    QString problem() const { return m_problem; }
    // Whether another program had locked the library, so the setting will be read again soon.
    bool retrying() const { return m_retry.isActive(); }
    // Whether the text was read but can't be used, so reading it again won't help.
    bool damaged() const { return m_damaged; }
    // Forgets the problem and doesn't try again. For when another library opens, so that library's setting is
    // always shown, and for when the operator's pick replaces the setting.
    void forgetProblem()
    {
        m_retry.stop();
        m_problem.clear();
        m_damaged = false;
    }

private:
    QString m_key;
    QTimer m_retry;
    QString m_problem;
    bool m_damaged = false;
};
