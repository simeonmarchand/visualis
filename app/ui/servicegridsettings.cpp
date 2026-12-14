#include "ui/servicegridsettings.h"

#include <QMetaEnum>
#include <QSettings>

#include <algorithm>

namespace {

// The settings file stores the view by name, so a person can read it and renumbering the enum
// doesn't change the saved view.
constexpr auto kViewKey = "show/service-view";
constexpr auto kTileWidthKey = "show/service-tile-width";
constexpr int kSaveDelayMs = 500;

const QMetaEnum &viewNames()
{
    static const QMetaEnum names = QMetaEnum::fromType<ServiceGridSettings::View>();
    return names;
}

int clampedWidth(int width)
{
    return std::clamp(width, ServiceGridSettings::kMinTileWidth, ServiceGridSettings::kMaxTileWidth);
}

} // namespace

ServiceGridSettings::ServiceGridSettings(QObject *parent)
    : QObject(parent)
{
    const QSettings settings;
    bool known = false;
    const int view = viewNames().keyToValue(settings.value(kViewKey).toString().toUtf8().constData(), &known);
    if (known)
        m_view = View(view);
    bool isNumber = false;
    const int width = settings.value(kTileWidthKey).toInt(&isNumber);
    if (isNumber)
        m_tileWidth = clampedWidth(width);

    m_saveTileWidth.setSingleShot(true);
    m_saveTileWidth.setInterval(kSaveDelayMs);
    connect(&m_saveTileWidth, &QTimer::timeout, this, &ServiceGridSettings::saveTileWidth);
}

ServiceGridSettings::~ServiceGridSettings()
{
    if (m_saveTileWidth.isActive())
        saveTileWidth();
}

void ServiceGridSettings::setView(View view)
{
    if (view == m_view || !viewNames().valueToKey(view))
        return;
    m_view = view;
    QSettings().setValue(kViewKey, QString::fromLatin1(viewNames().valueToKey(view)));
    emit viewChanged();
}

void ServiceGridSettings::setTileWidth(int width)
{
    width = clampedWidth(width);
    if (width == m_tileWidth)
        return;
    m_tileWidth = width;
    m_saveTileWidth.start();
    emit tileWidthChanged();
}

void ServiceGridSettings::saveTileWidth()
{
    QSettings().setValue(kTileWidthKey, m_tileWidth);
}
