#include "library/churchlogo.h"

#include "library/library.h"
#include "library/songlibrary.h"
#include "media/mediastore.h"

#include <QQmlEngine>

using visualis::Library;

ChurchLogo::ChurchLogo(SongLibrary *songs, QObject *parent)
    : QObject(parent)
    , m_songs(songs)
{
    if (m_songs)
        connect(m_songs, &SongLibrary::libraryChanged, this, &ChurchLogo::reload);
    reload();
}

ChurchLogo *ChurchLogo::create(QQmlEngine *qml, QJSEngine *)
{
    return new ChurchLogo(qml->singletonInstance<SongLibrary *>("Visualis.Ui", "SongLibrary"));
}

void ChurchLogo::reload()
{
    const Library *library = m_songs ? m_songs->library() : nullptr;
    const QString id = library ? library->setting(visualis::kChurchLogoSetting) : QString();
    setReport({});   // a reason belongs to the library it happened in
    if (id != m_assetId) {
        m_assetId = id;
        emit assetIdChanged();
    }
}

bool ChurchLogo::choose(const QString &id)
{
    Library *library = m_songs ? m_songs->library() : nullptr;
    if (!library) {
        setReport(tr("The library isn't open, so the logo can't be changed."));
        return false;
    }
    if (id == m_assetId) {
        setReport({});   // nothing left unsaved
        return true;
    }
    const Library::WriteNow saved = library->setSetting(visualis::kChurchLogoSetting, id);
    if (!saved.ok()) {
        setReport(saved.busy() ? tr("Couldn't save the logo: the library is in use by another program. Try again.")
                               : tr("Couldn't save the logo: %1").arg(saved.error));
        return false;
    }
    setReport({});
    m_assetId = id;
    emit assetIdChanged();
    return true;
}

void ChurchLogo::setReport(const QString &why)
{
    if (m_report != why) {
        m_report = why;
        emit reportChanged();
    }
}
