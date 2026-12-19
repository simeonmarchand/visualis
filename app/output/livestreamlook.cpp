#include "output/livestreamlook.h"
#include "library/hexcolor.h"

#include <QLoggingCategory>
#include <QSettings>

Q_LOGGING_CATEGORY(lcLivestream, "visualis.output.livestream")

namespace {

// A settings group of its own, separate from OutputController's outputs/<role> keys.
const QString kKeyedKey = QStringLiteral("outputs/livestream-look/keyed");
const QString kKeyColorKey = QStringLiteral("outputs/livestream-look/key-color");
const QString kLyricsKey = QStringLiteral("outputs/livestream-look/lyrics");
// Pure green, the color chroma keyers pick out by default.
const QString kDefaultKeyColor = QStringLiteral("#00FF00");

// Returns `color` as stored if it is "#RRGGBB", and nullopt for anything else, including no color.
std::optional<QString> keyColorOf(const QString &color)
{
    const std::optional<QString> stored = visualis::storedColor(color);
    return stored && !stored->isEmpty() ? stored : std::nullopt;
}

} // namespace

LivestreamLook::LivestreamLook(QObject *parent)
    : QObject(parent)
{
    QSettings settings;
    m_keyed = settings.value(kKeyedKey, false).toBool();
    m_showsLyrics = settings.value(kLyricsKey, true).toBool();
    m_keyColor = keyColorOf(settings.value(kKeyColorKey).toString()).value_or(kDefaultKeyColor);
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
    const std::optional<QString> stored = keyColorOf(color);
    if (!stored) {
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
