#include "live/recovery.h"

#include "live/livejournal.h"
#include "live/livestate.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QLoggingCategory>
#include <QStandardPaths>

using namespace visualis;

Q_LOGGING_CATEGORY(lcRecovery, "visualis.recovery")

QString Recovery::defaultJournalPath()
{
    return QDir(QStandardPaths::writableLocation(QStandardPaths::AppDataLocation)).filePath("live-journal.json");
}

bool Recovery::start(const QString &journalPath, LiveState *live)
{
    m_path = journalPath;
    m_live = live;
    QDir().mkpath(QFileInfo(m_path).absolutePath());

    bool restored = false;
    const SnapshotResult found = readJournal(m_path);
    if (!found.error.isEmpty()) {
        qCWarning(lcRecovery).noquote() << "journal not used:" << found.error;
    } else if (found.snapshot) {
        if (found.snapshot->skippedBackgroundUrl) {
            // Logged here: a journal holding only that background counts as empty below.
            qCInfo(lcRecovery) << "the journal's background is a file URL from before #98; not restored";
        }
        for (const QString &w : found.snapshot->warnings)
            qCWarning(lcRecovery).noquote() << "journal:" << w;
    }
    LiveSnapshot s = found.snapshot.value_or(LiveSnapshot{});
    if (s.stageMessage.hasRunOut(QDateTime::currentDateTimeUtc()))
        s.stageMessage = {};   // so a journal holding only that counts as empty
    if (!s.stageTimer.isNull() && !s.stageTimer.canRestore(QDateTime::currentDateTimeUtc())) {
        qCWarning(lcRecovery).noquote() << "the journal's stage timer is more than a day from its time; not restored";
        s.stageTimer = {};
    }
    if (!s.isEmpty()) {
        const qint64 ageSecs = s.savedAt.isValid() ? s.savedAt.secsTo(QDateTime::currentDateTimeUtc()) : -1;
        if (ageSecs < 0 || ageSecs > kMaxAgeHours * 3600) {
            qCInfo(lcRecovery) << "journal from an earlier service, not restored; saved" << s.savedAt;
        } else {
            // A journal holding a song too big to expand (#83) is refused, not allocated.
            QString refusal;
            const auto onRefused = connect(live, &LiveState::refused, this, [&refusal](const QString &r) { refusal = r; });
            if (s.song || s.serviceItem) {
                // Renders it again as it was, with the same expansion and the journal's templates.
                const TemplateSet templates = templateSet(s.templates);
                LiveItem item = s.serviceItem ? liveItem(*s.serviceItem, s.song, templates, s.ccliLicense)
                                              : liveSong(*s.song, s.arrangement, templates, s.ccliLicense);
                if (!s.serviceItem && !s.item.isNull()) {   // a journal from before #93
                    item.source = ServiceItem{.id = s.item, .kind = ServiceItem::Kind::Song, .arrangement = s.arrangement};
                    // Its song, so the item renders again as shown (#176). Not for a "This
                    // service" order (the arrangement is the item's own id): the journal
                    // doesn't hold the order, so the source can't render it.
                    if (s.arrangement != s.item)
                        item.source->ref = s.song->id;
                }
                for (const QString &w : item.warnings)
                    qCWarning(lcRecovery).noquote() << w;
                live->restore(item, s.slideIndex, s.textCleared, s.background, s.service, s.heldContent, s.liveService,
                              s.cover, s.fromNoService, s.heldLowerThird, s.lowerThirdCleared);
            } else {
                live->restore(LiveItem{}, -1, false, s.background, s.service, std::nullopt, {}, s.cover, false,
                              s.heldLowerThird, s.lowerThirdCleared);
            }
            disconnect(onRefused);
            // The rail that shows these may be hidden, so the banner says what came back.
            QStringList stageParts;
            if (live->stageMessage()->restore(s.stageMessage))
                stageParts << QStringLiteral("message");
            if (live->stageTimer()->restore(s.stageTimer))
                stageParts << QStringLiteral("timer");
            // "stage message", "stage timer" or "stage message and timer"; "" when neither did.
            const QString onStage = stageParts.isEmpty() ? QString()
                                                         : QStringLiteral("stage ") + stageParts.join(QStringLiteral(" and "));
            if (!refusal.isEmpty()) {   // the song stays out; its background needn't
                live->restoreBackground(s.background);
                // What the cover hid stays hidden: black, which one press takes down (#360).
                if (s.cover != LiveState::Cover::None && live->cover() == LiveState::Cover::None)
                    live->goToBlack();
            }
            restored = true;
            if (!refusal.isEmpty()) {
                m_message = QStringLiteral("Visualis didn't quit normally last time, and what was live wasn't restored: %1%2")
                                .arg(refusal, onStage.isEmpty() ? QString()
                                              : QStringLiteral(" The %1 %2 still up.")
                                                    .arg(onStage, stageParts.size() > 1 ? QStringLiteral("are") : QStringLiteral("is")));
                qCWarning(lcRecovery).noquote() << "not restored:" << refusal;
            } else {
                const QString slide = QStringLiteral("slide %1 of %2").arg(live->slideIndex() + 1).arg(live->slideCount());
                const QString title = live->songTitle();
                const bool onlyStage = !onStage.isEmpty() && !live->hasSlide() && s.background.background.isNull()
                                       && live->lowerThird().regions.isEmpty();
                const QString where = onlyStage ? QStringLiteral("the ") + onStage
                    : live->hasSlide()
                    ? (title.isEmpty() ? slide : QStringLiteral("\"%1\", %2").arg(title, slide))
                    : !live->background().background.isNull() ? QStringLiteral("the background")
                    : !live->lowerThird().regions.isEmpty() ? QStringLiteral("the lower third")
                                                            : QStringLiteral("no background (its file is missing)");
                const QString covered = live->cover() == LiveState::Cover::Black ? QStringLiteral(", under black")
                                      : live->cover() != LiveState::Cover::Logo ? QString()
                                      : live->logoSource().isEmpty()
                                          ? QStringLiteral(", under the logo (its file is missing, so it shows black)")
                                          : QStringLiteral(", under the logo");
                const QString withStage = onStage.isEmpty() || onlyStage ? QString()
                                                                        : QStringLiteral(", with the %1 up").arg(onStage);
                m_message = QStringLiteral("Visualis didn't quit normally last time. Back on %1%2%3 as of %4.")
                                .arg(where, covered, withStage, s.savedAt.toLocalTime().toString("h:mm:ss AP"));
                qCInfo(lcRecovery).noquote() << "restored after a crash:" << where;
            }
            emit messageChanged();
        }
    }

    connect(live, &LiveState::changed, this, &Recovery::write);
    connect(live->stageMessage(), &StageMessageState::changed, this, &Recovery::write);
    connect(live->stageTimer(), &StageTimerState::changed, this, &Recovery::write);
    connect(qApp, &QCoreApplication::aboutToQuit, this, &Recovery::finish);
    write();
    return restored;
}

void Recovery::write()
{
    if (!m_live || m_path.isEmpty())
        return;
    LiveSnapshot s;
    if (!m_live->songTitle().isEmpty() || !m_live->song().groups.isEmpty())
        s.song = m_live->song();
    s.arrangement = m_live->arrangementId();
    s.slideIndex = m_live->slideIndex();
    s.textCleared = m_live->textCleared();
    s.background = m_live->storedBackground();
    s.service = m_live->serviceId();
    s.item = m_live->itemId();
    if (m_live->liveServiceId() != m_live->serviceId())
        s.liveService = m_live->liveServiceId();
    s.fromNoService = m_live->fromNoService();
    s.serviceItem = m_live->item().source;
    // The journal doesn't store built-ins because recovery's templateSet already has them.
    const LiveItem &shown = m_live->item();
    if (s.song || s.serviceItem) {
        for (const Template &t : shown.templatesUsed()) {
            if (!isBuiltInTemplate(t.id))
                s.templates << t;
        }
    }
    s.ccliLicense = m_live->item().ccliLicense;
    s.heldContent = m_live->heldContent();
    s.heldLowerThird = m_live->heldLowerThird();
    s.lowerThirdCleared = m_live->lowerThirdCleared();
    s.cover = m_live->cover();
    s.stageMessage = m_live->stageMessage()->live();
    s.stageTimer = m_live->stageTimer()->live();
    s.savedAt = QDateTime::currentDateTimeUtc();

    if (s.isEmpty() && !s.background.cleared) {
        QFile::remove(m_path);   // nothing live: nothing to come back to
        return;
    }
    QString error;
    if (!writeJournal(m_path, s, &error) && !m_warnedWriteFailure) {
        // Recovery is a safety net; the service carries on without it.
        m_warnedWriteFailure = true;
        qCWarning(lcRecovery).noquote() << "can't write the journal" << m_path << ":" << error;
    }
}

void Recovery::finish()
{
    if (m_live) {
        disconnect(m_live, nullptr, this, nullptr);
        disconnect(m_live->stageMessage(), nullptr, this, nullptr);
        disconnect(m_live->stageTimer(), nullptr, this, nullptr);
    }
    if (!m_path.isEmpty())
        QFile::remove(m_path);
}

void Recovery::dismiss()
{
    m_message.clear();
    emit messageChanged();
}
