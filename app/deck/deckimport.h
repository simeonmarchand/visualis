#pragma once

#include "deck/converterfinder.h"
#include "deck/deckconvert.h"
#include "deck/installedfonts.h"
#include "presentation/decksource.h"

#include <QList>
#include <QObject>
#include <QSize>
#include <QString>
#include <QThreadPool>
#include <QtQml/qqmlregistration.h>

#include <atomic>
#include <functional>

namespace visualis {

// More slides than any sermon deck, so a broken or hostile file can't fill the disk.
inline constexpr int kMaxDeckSlides = 500;

// One slide image, written but not yet published. Its file in the media folder will be
// mediaFileFor(contentHash, kDeckSlideExtension).
struct DeckSlide {
    QString contentHash;   // SHA-256 of the PNG, lower-case hex
    QString partial;       // absolute, in media/.partial/
    QSize size;
    QString notes;         // its speaker notes, for the stage display (#346)
};

inline const QString kDeckSlideExtension = QStringLiteral("png");

// How LibreOffice turns a deck into slides (#618). Only DeckKind::Deck uses it.
enum class DeckRoute {
    Direct,       // LibreOffice draws each slide to a PNG
    ThroughPdf,   // LibreOffice makes a PDF, and PdfPages draws its pages
};

struct DeckRequest {
    QString deck;
    DeckKind kind = DeckKind::None;
    DeckRoute route = DeckRoute::Direct;
    QString soffice;
    QString mediaFolder;
    QSize outputSize;
    PdfOptions pdf;
};

struct DeckResult {
    QList<DeckSlide> slides;
    DeckFailure failure = DeckFailure::None;
    QString error;   // for the operator
    FontReport fonts;   // once ok()
    // Once ok(): why the slides have no notes, when a deck's couldn't be placed, or which slides'
    // notes were cut at the slide-notes limit or couldn't be read.
    QString notesProblem;
    DeckStamp source;   // the deck as it was before it was read (#347)
    QStringList skipped;   // a folder of slide images' other files, by name (#515)
    bool ok() const { return failure == DeckFailure::None; }
};

// Turns a deck into one PNG per slide (#343). LibreOffice draws the slides itself, or makes a PDF
// whose pages PdfPages draws, as `request.route` says (#618). First the deck's fonts are checked
// against `request.pdf.installedFonts` (#484). Each slide is drawn at `outputSize`, and writeToPartial writes each image to media/.partial/. Each slide gets the
// speaker notes read from the deck (#346), but only when there's one set of notes per slide, so
// notes never show with the wrong slide. A PDF has no notes. For a PDF, DeckImport
// skips LibreOffice and the font check and draws the pages as they are (#344). A folder of PNG
// and JPEG slide images (slideimages.h) needs no LibreOffice either. DeckImport fits each image
// to `outputSize` the same way it fits a PDF page, and lists the folder's other files in
// `skipped` (#515). Calls
// `onPage(done, total)` with done 0 once the slide count is known, then again after each slide
// is written. The import stamps the deck before reading it, so a save during the conversion
// shows as a change later (#347). A failed or cancelled conversion removes the files it wrote. Blocks for seconds, so
// call it off the GUI thread.
DeckResult convertDeck(const DeckRequest &request, const std::atomic_bool &cancel,
                       const std::function<void(int done, int total)> &onPage = {});

} // namespace visualis

// Converts a deck off the GUI thread and reports progress (#343). The presentation item (#345)
// and the progress and error UI (#348) use it. It stops at partial copies. Whoever keeps the
// slides publishes them and saves their rows in one step on the GUI thread, as MediaLibrary
// does (mediafiles.h). removeStalePartialCopies removes partial copies that nobody keeps.
class DeckImport : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("DeckImporter.deck is the one the service pane shows")
    Q_PROPERTY(Status status READ status NOTIFY statusChanged)
    Q_PROPERTY(QString error READ error NOTIFY statusChanged)
    Q_PROPERTY(int slidesDone READ slidesDone NOTIFY progressChanged)
    // 0 until LibreOffice has finished.
    Q_PROPERTY(int slideCount READ slideCount NOTIFY progressChanged)
    // Set once Finished. Holds the fonts the deck uses that this computer doesn't have (#484),
    // or the reason they couldn't be checked.
    Q_PROPERTY(QStringList missingFonts READ missingFonts NOTIFY statusChanged)
    Q_PROPERTY(QString fontCheckError READ fontCheckError NOTIFY statusChanged)
    // Why the slides have no speaker notes, when a deck's notes couldn't be read or placed, or
    // which slides' notes were cut at the slide-notes limit or couldn't be read (#346). Set once
    // Finished.
    Q_PROPERTY(QString notesProblem READ notesProblem NOTIFY statusChanged)

public:
    enum Status {
        Idle,
        Converting,   // LibreOffice is running; the slide count isn't known yet
        Rendering,    // drawing and storing slides; see slidesDone and slideCount
        Finished,
        Failed,
        Cancelled,
    };
    Q_ENUM(Status)

    explicit DeckImport(QObject *parent = nullptr);
    ~DeckImport() override;

    // Converts `deck`, a source of `kind`, with the LibreOffice in `converters`, and draws slides
    // at `outputSize`. A PDF or a folder of slide images needs no converter. Its status goes
    // straight to Rendering, and no font check runs.
    // Does nothing while a conversion is running.
    void start(const QString &deck, visualis::DeckKind kind, const visualis::Converters &converters,
               const QString &mediaFolder, QSize outputSize, visualis::DeckRoute route = visualis::DeckRoute::Direct);
    // The status turns Cancelled once the conversion has stopped and removed what it wrote.
    // QML cancels through DeckImporter::cancel, so the importer updates its job too.
    void cancel();

    Status status() const { return m_status; }
    // Converting or Rendering.
    bool isRunning() const { return m_status == Converting || m_status == Rendering; }
    QString error() const { return m_error; }
    visualis::DeckFailure failure() const { return m_failure; }
    int slidesDone() const { return m_slidesDone; }
    int slideCount() const { return m_slideCount; }
    // Once the status is Finished, holds one image per slide, in order, in media/.partial/, each
    // with its notes.
    QList<visualis::DeckSlide> slides() const { return m_slides; }
    visualis::FontReport fonts() const { return m_fonts; }
    QStringList missingFonts() const { return m_fonts.missing; }
    QString fontCheckError() const { return m_fonts.error; }
    QString notesProblem() const { return m_notesProblem; }
    // The deck's stamp from before it was read (#347). Valid once Finished.
    visualis::DeckStamp sourceStamp() const { return m_source; }
    // Set once Finished. For a folder of slide images, the files in it that weren't slide
    // images (#515).
    QStringList skipped() const { return m_skipped; }

    // How long LibreOffice may take. Only tests set it.
    void setTimeout(int ms) { m_timeoutMs = ms; }
    // Lists the fonts LibreOffice can draw with, for a PowerPoint deck's font check (#484).
    using FontScan = std::function<QList<visualis::FontFace>(const QString &soffice, const std::atomic_bool *cancel)>;
    // installedFontFaces by default. Only tests set it, because the real scan takes over a minute
    // under asan with other tests running (#501).
    void setFontScan(FontScan scan) { m_fontScan = std::move(scan); }

signals:
    void statusChanged();
    void progressChanged();

private:
    void finish(visualis::DeckResult result);
    void setStatus(Status status, visualis::DeckFailure failure = visualis::DeckFailure::None, const QString &error = {});

    std::atomic_bool m_cancel = false;
    Status m_status = Idle;
    visualis::DeckFailure m_failure = visualis::DeckFailure::None;
    QString m_error;
    int m_slidesDone = 0;
    int m_slideCount = 0;
    QList<visualis::DeckSlide> m_slides;
    visualis::FontReport m_fonts;
    QString m_notesProblem;
    visualis::DeckStamp m_source;
    QStringList m_skipped;
    int m_timeoutMs = visualis::kDeckConversionTimeoutMs;
    FontScan m_fontScan = visualis::installedFontFaces;
    // Declared last, so it's destroyed first. Its destructor waits for the conversion, which
    // still uses this object.
    QThreadPool m_pool;
};
