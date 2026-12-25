#include "library/cclilicense.h"

#include "library/library.h"
#include "library/songlibrary.h"

#include <QJSEngine>
#include <QLoggingCategory>
#include <QQmlEngine>

using visualis::Library;

Q_LOGGING_CATEGORY(lcLicense, "visualis.license")

namespace {
const QString kSettingKey = QStringLiteral("ccli_license");
}

CcliLicense::CcliLicense(SongLibrary *songs)
    : QObject(songs)
    , m_songs(songs)
    , m_setting(kSettingKey, [this] { read(true); })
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
    m_setting.forgetProblem();
    setReport({});   // a reason belongs to the library it happened in
    read(false);
}

void CcliLicense::read(bool late)
{
    const std::optional<QString> number = m_setting.readText(m_songs->library());
    if (!number)
        return;   // it still can't be read, and there's no number already
    if (!readProblem().isEmpty())
        qCWarning(lcLicense).noquote() << "The CCLI license number couldn't be read:" << readProblem();
    emit readProblemChanged();
    show(*number, late);
}

void CcliLicense::show(const QString &number, bool late)
{
    if (number != m_number) {
        m_number = number;
        emit numberChanged(late);
    }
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
    if (next == m_number && readProblem().isEmpty()) {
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
    m_setting.forgetProblem();
    emit readProblemChanged();
    show(next, false);
    return true;
}

void CcliLicense::setReport(const QString &why)
{
    if (m_report != why) {
        m_report = why;
        emit reportChanged();
    }
}
