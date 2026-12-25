#include "library/cclilicense.h"

#include "library/library.h"
#include "library/songlibrary.h"

#include <QJSEngine>
#include <QQmlEngine>

using visualis::Library;

namespace {
const QString kSettingKey = QStringLiteral("ccli_license");
}

CcliLicense::CcliLicense(SongLibrary *songs)
    : QObject(songs)
    , m_songs(songs)
    , m_number(kSettingKey, tr("The saved license number"), [this] { return m_songs->library(); },
               [this](const SavedText::Change &change) {
                   emit reportChanged();
                   if (change.value)   // the services are rendered again for it
                       emit numberChanged(change.late || !readProblem().isEmpty() || !m_songs->library());
               })
{
    connect(songs, &SongLibrary::libraryChanged, this, &CcliLicense::reload);
    reload();
}

CcliLicense *CcliLicense::create(QQmlEngine *qml, QJSEngine *)
{
    CcliLicense *license = qml->singletonInstance<SongLibrary *>("Visualis.Ui", "SongLibrary")->ccliLicenseSetting();
    QJSEngine::setObjectOwnership(license, QJSEngine::CppOwnership);   // SongLibrary's child
    return license;
}

void CcliLicense::reload()
{
    setReport({});   // a reason belongs to the library it happened in
    m_number.open();
}

bool CcliLicense::setNumber(const QString &number)
{
    const QString next = number.simplified();
    if (next.size() > kMaxLength) {
        setReport(tr("A license number can be at most %1 characters.").arg(kMaxLength));
        return false;
    }
    Library *library = m_songs->library();
    if (!library) {
        setReport(tr("The library isn't open, so the license number can't be changed."));
        return false;
    }
    if (m_number.holds(next)) {
        setReport({});   // nothing left unsaved
        return true;
    }
    const Library::WriteNow saved = library->setSetting(kSettingKey, next);
    if (!saved.ok()) {
        setReport(saved.busy() ? tr("Couldn't save the license number: the library is in use by another program. Try again.")
                               : tr("Couldn't save the license number: %1").arg(saved.error));
        return false;
    }
    setReport({});
    m_number.replace(next);
    return true;
}

void CcliLicense::setReport(const QString &why)
{
    if (m_report != why) {
        m_report = why;
        emit reportChanged();
    }
}
