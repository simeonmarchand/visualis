#include "library/reflowtyping.h"

#include "library/songlibrary.h"

#include <QQmlEngine>
#include <QTextDocument>

#include <utility>

using namespace visualis;

namespace {
// Pauses within this time of each other make one undo step, as in SongEditor.
constexpr int kTypingMergeMs = 5000;
}

ReflowTyping::ReflowTyping(QObject *parent)
    : QObject(parent)
    , m_history([](const QString &a, const QString &b) { return a == b; })
{
    m_pause.setSingleShot(true);
    m_pause.setInterval(kPauseMs);
    connect(&m_pause, &QTimer::timeout, this, &ReflowTyping::settle);
}

ReflowTyping::ReflowTyping(HeldTyping *heldTyping, SongEditor *session, QObject *parent)
    : ReflowTyping(parent)
{
    m_session = session;
    follow(heldTyping);
}

void ReflowTyping::componentComplete()
{
    if (QQmlEngine *engine = qmlEngine(this); engine && !m_held)
        follow(engine->singletonInstance<HeldTyping *>("Visualis.Ui", "HeldTyping"));
}

void ReflowTyping::follow(HeldTyping *heldTyping)
{
    m_held = heldTyping;
    connect(m_held, &HeldTyping::settleWanted, this, &ReflowTyping::settle);
    connect(m_held, &HeldTyping::sessionTook, this, &ReflowTyping::sessionTook);
    connect(m_held, &HeldTyping::changed, this, &ReflowTyping::changed);
    connect(m_held, &HeldTyping::changed, this, &ReflowTyping::historyChanged);   // canUndo follows `held`
    connect(m_held, &HeldTyping::discarded, this, [this](const QString &songId) {
        if (songId != m_from.songId)
            return;
        m_history.commit(m_from.base, 0, {});
        emit historyChanged();
        emit textReset();
    });
    connect(m_session, &SongEditor::leavingDocument, this, &ReflowTyping::settle);
    connect(m_session, &SongEditor::lyricsReset, this, &ReflowTyping::followSession);
    connect(m_session, &SongEditor::historyChanged, this, &ReflowTyping::historyChanged);
    m_held->setSession(m_session);
    followSession();
}

bool ReflowTyping::sessionHasSong() const
{
    return m_held && m_session->loaded() && m_session->songId() == m_from.songId;
}

// The session has another song, or this song's lyrics aren't the ones that the operator typed into.
void ReflowTyping::followSession()
{
    m_pause.stop();
    // Typing that is still waiting for the pause belongs to the song as it was. leavingDocument usually
    // settles it first, but an edit from elsewhere or a delete doesn't send leavingDocument.
    if (const std::optional<QString> typed = std::exchange(m_pending, std::nullopt);
        typed && *typed != m_clean && *typed != m_from.base) {
        m_from.text = *typed;
        m_held->hold(m_from);
    }
    const SongLibrary *library = m_held->songLibrary();
    m_from = {.songId = m_session->songId(), .title = m_session->title(), .folder = library->folder(),
              .text = {}, .base = m_session->lyrics()};
    m_clean = m_from.base;
    m_held->sessionReset();
    m_history.reset(m_clean);
    if (const std::optional<QString> held = m_held->heldText(m_from.songId))
        m_history.commit(*held, 0, {});
    emit changed();
    emit historyChanged();
    emit textReset();
}

QString ReflowTyping::text() const
{
    return m_held ? m_held->heldText(m_from.songId).value_or(m_session->lyrics()) : QString();
}

void ReflowTyping::typed(const QString &text)
{
    if (!sessionHasSong())
        return;
    m_pending = text;
    m_pause.start();
}

void ReflowTyping::settle()
{
    m_pause.stop();
    if (!m_pending)
        return;
    const QString text = *std::exchange(m_pending, std::nullopt);
    if (!sessionHasSong())
        return;
    m_history.commit(text, 0, QStringLiteral("typing"), kTypingMergeMs);
    take(text);
    emit historyChanged();
}

// Saves or holds `text` as the song's lyrics.
void ReflowTyping::take(const QString &text)
{
    if (text == m_clean || text == m_from.base) {
        m_held->drop(m_from.songId);
    } else if (m_held->mustHold(m_from.songId)) {
        m_from.text = text;
        m_held->hold(m_from);
    } else {
        m_session->applyLyrics(text);
        sessionTook(text);
    }
}

void ReflowTyping::sessionTook(const QString &text)
{
    m_clean = text;
    m_from.base = m_session->lyrics();
    m_history.reset(text);
    emit historyChanged();
}

void ReflowTyping::endTypingStep()
{
    settle();
    m_history.breakMerge();
    if (m_session)
        m_session->endTypingStep();
}

bool ReflowTyping::canUndo() const
{
    return m_history.canUndo() || (!held() && m_session && m_session->canUndo());
}

bool ReflowTyping::canRedo() const
{
    return m_history.canRedo() || (!held() && m_session && m_session->canRedo());
}

void ReflowTyping::undo()
{
    settle();
    if (m_history.canUndo())
        showStep(m_history.undo({text(), 0})->doc);
    else if (!held() && m_session)
        m_session->undo();
}

void ReflowTyping::redo()
{
    settle();
    if (m_history.canRedo())
        showStep(m_history.redo({text(), 0})->doc);
    else if (!held() && m_session)
        m_session->redo();
}

void ReflowTyping::showStep(const QString &text)
{
    take(text);
    emit historyChanged();
    emit textReset();
}

void ReflowTyping::apply(QQuickTextDocument *document)
{
    settle();
    if (!held())
        return;
    m_held->apply(m_from.songId);
    if (!held() && document && document->textDocument())
        document->textDocument()->clearUndoRedoStacks();
}

void ReflowTyping::discard()
{
    if (m_held)
        m_held->discard(m_from.songId);
}
