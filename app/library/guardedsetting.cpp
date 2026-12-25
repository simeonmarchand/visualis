#include "library/guardedsetting.h"

#include <QDateTime>

using namespace visualis;

QString GuardedSetting::startOver(Library *library, const QString &builtIn)
{
    if (!library || !damaged())
        return QStringLiteral("the saved list isn't damaged");
    Library::Transaction change(*library, Library::Transaction::Lock::NowOrBusy);
    if (!change.ok())
        return reason(change.busy(), change.error());
    const Library::SettingRead stored = library->readSettingNow(m_key);
    if (!stored.error.isEmpty())
        return reason(stored.busy, stored.error);
    if (stored.value != m_damagedText)
        return QStringLiteral("the saved list changed in the meantime");

    const QString now = QDateTime::currentDateTime().toString(QStringLiteral("yyyy-MM-dd HH:mm:ss.zzz"));
    if (const Library::WriteNow kept = library->copySetting(m_key, QStringLiteral("%1.damaged.%2").arg(m_key, now)); !kept.ok())
        return reason(kept.busy(), kept.error);
    if (const Library::WriteNow saved = library->setSetting(m_key, builtIn); !saved.ok())
        return reason(saved.busy(), saved.error);
    return change.commit();
}
