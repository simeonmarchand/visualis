#include "output/livestreamlook.h"
#include "library/hexcolor.h"

#include <QLoggingCategory>
#include <QSettings>

Q_LOGGING_CATEGORY(lcLivestream, "visualis.output.livestream")

namespace {

const QString kKeyedKey = QStringLiteral("outputs/livestream-keyed");
const QString kKeyColorKey = QStringLiteral("outputs/livestream-key-color");
const QString kLyricsKey = QStringLiteral("outputs/livestream-lyrics");
// Pure green: what chroma keyers pick out by default.
const QString kDefaultKeyColor = QStringLiteral("#00FF00");

} // namespace

LivestreamLook::LivestreamLook(QObject *parent)
    : QObject(parent)
{
    QSettings settings;
    m_keyed = settings.value(kKeyedKey, false).toBool();
    m_showsLyrics = settings.value(kLyricsKey, true).toBool();
    const std::optional<QString> saved = visualis::storedColor(settings.value(kKeyColorKey).toString());
    m_keyColor = saved && !saved->isEmpty() ? *saved : kDefaultKeyColor;
}

QString LivestreamLook::backgroundColor() const
{
    return m_keyed ? m_keyColor : QStringLiteral("#000000");
}

void LivestreamLook::setKeyed(bool keyed)
{
    if (keyed == m_keyed)
        return;
    m_keyed = keyed;
    QSettings().setValue(kKeyedKey, keyed);
    qCInfo(lcLivestream).noquote() << "livestream background:" << backgroundColor();
    emit changed();
}

void LivestreamLook::setKeyColor(const QString &color)
{
    const std::optional<QString> stored = visualis::storedColor(color);
    if (!stored || stored->isEmpty()) {
        qCWarning(lcLivestream).noquote() << "not a key color, kept" << m_keyColor << ":" << color;
        return;
    }
    if (*stored == m_keyColor)
        return;
    m_keyColor = *stored;
    QSettings().setValue(kKeyColorKey, m_keyColor);
    qCInfo(lcLivestream).noquote() << "livestream key color:" << m_keyColor;
    emit changed();
}

void LivestreamLook::setShowsLyrics(bool shows)
{
    if (shows == m_showsLyrics)
        return;
    m_showsLyrics = shows;
    QSettings().setValue(kLyricsKey, shows);
    qCInfo(lcLivestream) << (shows ? "livestream shows the slide text" : "livestream hides the slide text");
    emit changed();
}
