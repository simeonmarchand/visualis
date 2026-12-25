#include "library/savedtext.h"

#include <QLoggingCategory>

Q_LOGGING_CATEGORY(lcSettings, "visualis.settings")

namespace {

// Any text is a usable value, so only a failed read sets the error.
struct PlainText {
    QString value;
    QString error;
};

PlainText plainText(const QString &stored)
{
    return {stored, {}};
}

} // namespace

SavedText::SavedText(const QString &key, const QString &name, std::function<const visualis::Library *()> library,
                     std::function<void(const Change &)> changed)
    : m_name(name)
    , m_library(std::move(library))
    , m_changed(std::move(changed))
    , m_setting(key, [this] { read(true); })
{
}

void SavedText::open()
{
    m_setting.forgetProblem();
    read(false);
}

void SavedText::replace(const QString &value)
{
    m_setting.forgetProblem();
    set(value, {}, false);
}

void SavedText::read(bool late)
{
    const std::optional<PlainText> stored = m_setting.read(m_library(), &plainText);
    if (!stored)
        return;   // it still can't be read, for the same reason
    QString problem;
    if (!m_setting.problem().isEmpty()) {
        problem = QStringLiteral("%1 couldn't be read: %2.").arg(m_name, m_setting.problem());
        qCWarning(lcSettings).noquote() << problem;
    }
    set(stored->value, problem, late);
}

void SavedText::set(const QString &value, const QString &problem, bool late)
{
    const Change change{.value = value != m_value, .late = late};
    if (!change.value && problem == m_problem)
        return;
    m_value = value;
    m_problem = problem;
    m_changed(change);
}
