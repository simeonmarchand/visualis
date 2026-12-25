#include "library/churchlogo.h"

#include "library/library.h"
#include "library/songlibrary.h"
#include "media/mediastore.h"

#include <QLoggingCategory>
#include <QQmlEngine>

using visualis::Library;

Q_LOGGING_CATEGORY(lcLogo, "visualis.logo")

ChurchLogo::ChurchLogo(SongLibrary *songs, QObject *parent)
    : QObject(parent)
    , m_songs(songs)
    , m_setting(visualis::kChurchLogoSetting, [this] { read(); })
{
    if (m_songs)
        connect(m_songs, &SongLibrary::libraryChanged, this, &ChurchLogo::reload);
    reload();
}

ChurchLogo *ChurchLogo::create(QQmlEngine *qml, QJSEngine *)
{
    return new ChurchLogo(qml->singletonInstance<SongLibrary *>("Visualis.Ui", "SongLibrary"));
}

Library *ChurchLogo::library() const
{
    return m_songs ? m_songs->library() : nullptr;
}

void ChurchLogo::reload()
{
    m_setting.forgetProblem();
    setReport({});   // a reason belongs to the library it happened in
    read();
}

void ChurchLogo::read()
{
    const std::optional<QString> id = m_setting.readText(library());
    if (!id)
        return;   // it still can't be read, and there's no logo already
    if (!readProblem().isEmpty())
        qCWarning(lcLogo).noquote() << "The church logo couldn't be read:" << readProblem();
    emit readProblemChanged();
    show(*id);
}

void ChurchLogo::show(const QString &id)
{
    if (id != m_assetId) {
        m_assetId = id;
        emit assetIdChanged();
    }
}

bool ChurchLogo::choose(const QString &id)
{
    Library *library = this->library();
    if (!library) {
        setReport(tr("The library isn't open, so the logo can't be changed."));
        return false;
    }
    if (id == m_assetId && readProblem().isEmpty()) {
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
    m_setting.forgetProblem();
    emit readProblemChanged();
    show(id);
    return true;
}

void ChurchLogo::setReport(const QString &why)
{
    if (m_report != why) {
        m_report = why;
        emit reportChanged();
    }
}
