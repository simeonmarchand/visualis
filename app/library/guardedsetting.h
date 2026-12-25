#pragma once

#include "library/library.h"

#include <QDate>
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
                saved.error = stored.busy ? QStringLiteral("the library is in use by another program") : stored.error;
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

    struct StartOver {
        // Changed means that the stored text is no longer the damaged text that was last read. The caller
        // should read the setting again.
        enum class Outcome { Done, Changed, Failed };
        Outcome outcome = Outcome::Done;
        QString error;   // why it failed
    };
    // Replaces the damaged text with `builtIn` (#612). It first copies the damaged text to a new key with
    // today's date, such as "group_list.damaged.2026-12-25", and nothing deletes that copy. It makes both
    // changes or neither, and it doesn't wait for another program's lock.
    StartOver startOver(visualis::Library *library, const QString &builtIn)
    {
        using Outcome = StartOver::Outcome;
        const auto failed = [](bool busy, const QString &error) {
            return StartOver{Outcome::Failed, busy ? QStringLiteral("the library is in use by another program") : error};
        };
        if (!library || !damaged())
            return failed(false, QStringLiteral("the saved text isn't damaged"));
        visualis::Library::Transaction change(*library, visualis::Library::Transaction::Lock::NowOrBusy);
        if (!change.ok())
            return failed(change.busy(), change.error());
        const visualis::Library::SettingRead stored = library->readSettingNow(m_key);
        if (!stored.error.isEmpty())
            return failed(stored.busy, stored.error);
        if (stored.value != m_damagedText)
            return {Outcome::Changed, {}};

        const QString dated = QStringLiteral("%1.damaged.%2").arg(m_key, QDate::currentDate().toString(Qt::ISODate));
        QString copy = dated;
        for (int n = 2;; ++n) {
            const visualis::Library::SettingRead earlier = library->readSettingNow(copy);
            if (!earlier.error.isEmpty())
                return failed(earlier.busy, earlier.error);
            if (earlier.value.isEmpty())
                break;
            copy = QStringLiteral("%1-%2").arg(dated).arg(n);
        }
        if (const visualis::Library::WriteNow kept = library->copySetting(m_key, copy); !kept.ok())
            return failed(kept.busy(), kept.error);
        if (const visualis::Library::WriteNow saved = library->setSetting(m_key, builtIn); !saved.ok())
            return failed(saved.busy(), saved.error);
        if (const QString error = change.commit(); !error.isEmpty())
            return failed(false, error);
        return {};
    }

    // Forgets the problem and cancels the retry. Call it when another library opens, so that the new library's
    // setting is always shown. Also call it when a SavedText is replaced.
    void forgetProblem()
    {
        m_retry.stop();
        m_problem.clear();
        m_damagedText.clear();
    }

private:
    QString m_key;
    QTimer m_retry;
    QString m_problem;
    QString m_damagedText;   // what was read, if it can't be used
};
