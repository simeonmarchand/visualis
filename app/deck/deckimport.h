#pragma once

#include "deck/converterfinder.h"
#include "deck/deckconvert.h"

#include <QList>
#include <QObject>
#include <QSize>
#include <QString>
#include <QThreadPool>

#include <atomic>
#include <functional>

namespace visualis {

// More slides than any sermon deck, so a broken or hostile file can't fill the disk.
inline constexpr int kMaxDeckSlides = 500;

struct DeckSlide {
    QString contentHash;   // SHA-256 of the PNG, lower-case hex
    QString partial;       // absolute, in media/.partial/; empty once published
    QString file;          // relative to media/ once published: "ab/<hash>.png"
    QSize size;
};

struct DeckRequest {
    QString deck;
    QString soffice;
    QString mediaFolder;
    QSize outputSize;
    PdfOptions pdf;   // its `cancel` is ignored: convertDeck passes its own
};

struct DeckResult {
    QList<DeckSlide> slides;
    DeckFailure failure = DeckFailure::None;
    QString error;   // for the operator
    bool ok() const { return failure == DeckFailure::None; }
};

// Turns a deck into one PNG per slide (#343): LibreOffice converts it to PDF, each page is drawn
// at `outputSize`, and each image is written to media/.partial/ under a new name, with its hash.
// Publishing the files is the GUI thread's (DeckImport). `onPage(done, total)` is called once the
// slide count is known, with done 0, then after each slide is written. A failed or cancelled
// conversion removes what it wrote. Blocks for seconds, so call it off the GUI thread.
DeckResult convertDeck(const DeckRequest &request, const std::atomic_bool &cancel,
                       const std::function<void(int done, int total)> &onPage = {});

} // namespace visualis

// Converts a deck off the GUI thread and reports progress (#343), for the presentation item
// (#345) and the progress and error UI (#348). Its slides are published into the media folder
// but have no database rows: whoever keeps them saves the rows, and files no row uses are
// removed at the next start (removeUnusedMediaFiles).
class DeckImport : public QObject
{
    Q_OBJECT
    Q_PROPERTY(Status status READ status NOTIFY statusChanged)
    Q_PROPERTY(QString error READ error NOTIFY statusChanged)
    Q_PROPERTY(int slidesDone READ slidesDone NOTIFY progressChanged)
    // 0 until the PDF is open.
    Q_PROPERTY(int slideCount READ slideCount NOTIFY progressChanged)

public:
    enum Status {
        Idle,
        Converting,   // LibreOffice is making the PDF; the slide count isn't known yet
        Rendering,    // drawing and storing slides; see slidesDone and slideCount
        Finished,
        Failed,
        Cancelled,
    };
    Q_ENUM(Status)

    explicit DeckImport(QObject *parent = nullptr);
    ~DeckImport() override;

    // Converts `deck` with the LibreOffice in `converters`, drawing slides at `outputSize`.
    // Does nothing while a conversion is running.
    void start(const QString &deck, const visualis::Converters &converters, const QString &mediaFolder,
               QSize outputSize);
    // The status turns Cancelled once the conversion has stopped and removed what it wrote.
    Q_INVOKABLE void cancel();

    Status status() const { return m_status; }
    QString error() const { return m_error; }
    visualis::DeckFailure failure() const { return m_failure; }
    int slidesDone() const { return m_slidesDone; }
    int slideCount() const { return m_slideCount; }
    // Once Finished: one per slide, in order, published.
    QList<visualis::DeckSlide> slides() const { return m_slides; }

    // For tests: how long LibreOffice may take.
    void setTimeout(int ms) { m_timeoutMs = ms; }

signals:
    void statusChanged();
    void progressChanged();

private:
    void finish(visualis::DeckResult result, const QString &mediaFolder);
    void setStatus(Status status, visualis::DeckFailure failure = visualis::DeckFailure::None, const QString &error = {});

    std::atomic_bool m_cancel = false;
    Status m_status = Idle;
    visualis::DeckFailure m_failure = visualis::DeckFailure::None;
    QString m_error;
    int m_slidesDone = 0;
    int m_slideCount = 0;
    QList<visualis::DeckSlide> m_slides;
    int m_timeoutMs = visualis::kDeckConversionTimeoutMs;
    // Declared last, so it's destroyed first. Its destructor waits for the conversion, which
    // still uses this object.
    QThreadPool m_pool;
};
