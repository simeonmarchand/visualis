#include "previewlayout.h"

#include "library/library.h"
#include "library/songlibrary.h"
#include "library/templatelibrary.h"
#include "outputcontroller.h"
#include "stagelayout.h"

#include <QCoreApplication>
#include <QQmlEngine>

#include <algorithm>

using namespace visualis;

namespace {

// A library setting beside the operator's last open service.
const QString kSettingKey = QStringLiteral("operator.preview");
constexpr int kFirstRetryMs = 250;
constexpr int kMaxRetryMs = 2000;   // how far retries back off while the library is busy

} // namespace

PreviewLayout::PreviewLayout(SongLibrary *songs, QObject *parent)
    : QObject(parent)
    , m_songs(songs)
    , m_setting(kSettingKey, [this] {
        readChoice();
        refresh();
    })
{
    m_retry.setSingleShot(true);
    connect(&m_retry, &QTimer::timeout, this, &PreviewLayout::save);
    connect(qApp, &QCoreApplication::aboutToQuit, this, &PreviewLayout::finish);
    TemplateLibrary *templates = songs->templateLibrary();
    // Another library's templates follow at once, with templatesChanged.
    connect(templates, &TemplateLibrary::libraryChanged, this, &PreviewLayout::reload);
    connect(templates, &TemplateLibrary::templatesChanged, this, &PreviewLayout::refresh);
    connect(templates, &TemplateLibrary::entriesChanged, this, &PreviewLayout::listOptions);
    reload();
    listOptions();
}

// A pick still unsaved here missed finish(): the library may be gone, so it's only logged.
PreviewLayout::~PreviewLayout()
{
    dropPending(QStringLiteral("the app quit before the library was free"));
}

// At quit the outputs are closing too, so the last pick waits out another program's lock
// instead of being lost. Picks made while running never wait (save()).
void PreviewLayout::finish()
{
    if (!m_pending)
        return;
    Library *library = m_songs ? m_songs->library() : nullptr;
    if (!library) {
        dropPending(QStringLiteral("no library is open"));
        return;
    }
    Library::Transaction write(*library, Library::Transaction::Lock::Wait);
    QString error = write.ok() ? QString() : write.error();
    if (write.ok()) {
        const Library::WriteNow saved = library->setSetting(kSettingKey, m_chosen);
        error = saved.ok() ? write.commit() : saved.error;
    } else if (error.isEmpty()) {
        error = QStringLiteral("the library is in use by another program");
    }
    if (error.isEmpty()) {
        m_pending = false;
        m_retry.stop();
    } else {
        dropPending(error);
    }
}

PreviewLayout *PreviewLayout::create(QQmlEngine *qml, QJSEngine *)
{
    return new PreviewLayout(qml->singletonInstance<SongLibrary *>("Visualis.Ui", "SongLibrary"));
}

void PreviewLayout::choose(const QString &id)
{
    if (id == m_chosen && readProblem().isEmpty())
        return;
    m_setting.forgetProblem();   // the pick replaces the choice that couldn't be read
    emit readProblemChanged();
    m_chosen = id;
    refresh();
    m_pending = true;
    m_retryMs = kFirstRetryMs;
    save();
}

void PreviewLayout::save()
{
    m_retry.stop();
    if (!m_pending)
        return;
    Library *library = m_songs ? m_songs->library() : nullptr;
    if (!library) {
        dropPending(QStringLiteral("no library is open"));
        return;
    }
    // setSetting logs a failure. Shown either way: the choice lasts until quit.
    if (library->setSetting(kSettingKey, m_chosen).busy()) {
        m_retry.start(m_retryMs);
        m_retryMs = std::min(m_retryMs * 2, kMaxRetryMs);
        return;
    }
    m_pending = false;
}

void PreviewLayout::dropPending(const QString &why)
{
    if (m_pending)
        qCWarning(lcOutput).noquote() << QStringLiteral("The preview's choice wasn't saved: %1.").arg(why);
    m_pending = false;
    m_retry.stop();
}

void PreviewLayout::listOptions()
{
    m_options = QVariantList{QVariantMap{{"id", QString()}, {"name", tr("Audience")}}}
                + m_songs->templateLibrary()->stageEntries();
    emit optionsChanged();
}

void PreviewLayout::reload()
{
    // The library the pending choice was made in is closed by now; it isn't saved in this one.
    dropPending(QStringLiteral("another library was opened"));
    m_setting.forgetProblem();
    readChoice();
    refresh();
}

void PreviewLayout::readChoice()
{
    const std::optional<QString> chosen = m_setting.readText(m_songs ? m_songs->library() : nullptr);
    if (!chosen)
        return;   // it still can't be read, and the audience is shown already
    if (!readProblem().isEmpty())
        qCWarning(lcOutput).noquote() << "The preview's saved choice couldn't be read:" << readProblem();
    m_chosen = *chosen;
    emit readProblemChanged();
}

void PreviewLayout::refresh()
{
    const QUuid id = QUuid::fromString(m_chosen);
    Template drawn;   // a null id: the audience
    if (!id.isNull() && m_songs) {
        // Short of the pick, the stage output would draw Default; the preview shows the audience.
        const TemplateChoice choice = chooseStageTemplate(m_songs->templateLibrary()->templates(), m_chosen);
        if (choice.tmpl.id == id)
            drawn = choice.tmpl;
    }
    if (drawn == m_drawn)
        return;
    m_drawn = drawn;
    m_regions = m_drawn.id.isNull() ? QVariantList() : stageRegionMaps(m_drawn);
    emit changed();
}
