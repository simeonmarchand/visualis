#pragma once

#include "deck/deckimport.h"
#include "deck/deckimporter.h"
#include "fakesoffice.h"
#include "library/library.h"
#include "media/mediafiles.h"
#include "operatorharness.h"
#include "presentation/decksource.h"
#include "presentation/presentation.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QImage>
#include <QPageSize>
#include <QPainter>
#include <QPdfWriter>
#include <QTemporaryDir>
#include <QUrl>

// The operator harness, plus the setup the deck tests share (#345, #348). It has the importer
// set to the fake soffice, synthetic decks and PDFs, slides as DeckImport leaves them, and
// presentation items imported from a deck. The test binary uses FAKESOFFICE_TEST_MAIN as its
// main.
class DeckHarness : public OperatorHarness
{
protected:
    QString libraryFolder() const { return m_dir.filePath(QString::number(m_libraries)); }
    QString mediaFolder() const { return m_songs->library()->mediaPath(); }

    // Slide images as DeckImport leaves them, which are partial copies in media/.partial/.
    QList<visualis::DeckSlide> convertedSlides(const QStringList &names)
    {
        QList<visualis::DeckSlide> slides;
        for (const QString &name : names) {
            const visualis::PartialCopy c = visualis::writeToPartial(name.toUtf8(), mediaFolder(), visualis::kDeckSlideExtension);
            if (!c.ok())
                qFatal("couldn't write a partial slide");
            slides << visualis::DeckSlide{c.hash, c.path, QSize(1920, 1080)};
        }
        return slides;
    }

    // The importer, set to convert decks into small slides with the fake soffice. The fake
    // soffice is this test binary. It has no fonts, so a .pptx's font check finds none installed.
    DeckImporter *importer()
    {
        auto *importer = m_engine->singletonInstance<DeckImporter *>("Visualis.Ui", "DeckImporter");
        visualis::Converters fake;
        fake.libreOffice = {visualis::Converter::Kind::LibreOffice, fakesoffice::self(), "7.6"};
        importer->setConverters(fake);
        importer->deck()->setFontScan(fakesoffice::noInstalledFonts);
        importer->setOutputSize(QSize(320, 180));
        return importer;
    }

    // A synthetic PDF of `pages` pages, each a single color.
    QString writePdf(const QString &name, int pages)
    {
        const QString pdf = m_decks.filePath(name);
        QPdfWriter writer(pdf);
        writer.setResolution(72);
        writer.setPageMargins({});
        writer.setPageSize(QPageSize(QSizeF(960, 540), QPageSize::Point));
        QPainter painter(&writer);
        for (int i = 0; i < pages; ++i) {
            if (i > 0)
                writer.newPage();
            painter.fillRect(QRect(0, 0, 960, 540), QColor::fromHsv(i * 40 % 360, 200, 200));
        }
        painter.end();
        return pdf;
    }

    // Makes the fake soffice turn any deck into `slides` slides, by either route (#618).
    void convertDecksTo(int slides)
    {
        qputenv(fakesoffice::kPdf, QFile::encodeName(writePdf(QStringLiteral("deck%1.pdf").arg(slides), slides)));
        qputenv(fakesoffice::kImages, QFile::encodeName(imageFolder(QStringLiteral("deck%1").arg(slides), slides, QStringLiteral("slide")).toLocalFile()));
    }

    // A synthetic deck that the fake soffice converts into `pages` slides.
    QUrl deck(int pages)
    {
        convertDecksTo(pages);
        // An OpenDocument file, so the import skips the missing-fonts scan (#484). That scan
        // takes seconds.
        const QString path = m_decks.filePath("Sermon.odp");
        QFile f(path);
        if (!f.open(QIODevice::WriteOnly) || f.write("synthetic deck") < 0)
            qFatal("couldn't write the synthetic deck");
        return QUrl::fromLocalFile(path);
    }

    // A PDF exported from a presentation program. The import needs no converter (#344).
    QUrl pdf(int pages) { return QUrl::fromLocalFile(writePdf(QStringLiteral("Announcements.pdf"), pages)); }

    // A folder of `images` slide images, laid out as PowerPoint's File > Export > PNG writes them
    // (#515), or as the slide macro does with `prefix` "slide" (#618). The files are Slide1.png to Slide<images>.png, and each is one solid color.
    QUrl imageFolder(const QString &name, int images, const QString &prefix = QStringLiteral("Slide"))
    {
        const QString folder = m_decks.filePath(name);
        if (!QDir().mkpath(folder))
            qFatal("couldn't make the image folder");
        for (int i = 1; i <= images; ++i) {
            QImage image(640, 360, QImage::Format_RGB32);
            image.fill(QColor::fromHsv(i * 40 % 360, 200, 200));
            if (!image.save(folder + QStringLiteral("/%1%2.png").arg(prefix).arg(i)))
                qFatal("couldn't write a slide image");
        }
        return QUrl::fromLocalFile(folder);
    }

    QStringList partials() const { return QDir(mediaFolder() + "/.partial").entryList(QDir::Files); }

    QVariantMap row(int i) const { return m_services->items().value(i).toMap(); }

    // A presentation of `slides` converted from the current `deck`, built the same way
    // DeckImporter builds it.
    static std::pair<visualis::Presentation, QStringList> converted(const QString &deck, const QList<visualis::DeckSlide> &slides)
    {
        visualis::Presentation p;
        p.title = QFileInfo(deck).completeBaseName();
        p.sourcePath = deck;
        p.sourceStamp = visualis::stampOf(deck);
        QStringList partials;
        for (const visualis::DeckSlide &s : slides) {
            p.slides << visualis::PresentationSlide{s.contentHash, visualis::mediaFileFor(s.contentHash, visualis::kDeckSlideExtension), s.size};
            partials << s.partial;
        }
        return {p, partials};
    }

    // Adds a presentation item converted from `deck` at the end of the service. Returns the item's id.
    QString addImportedDeck(const QString &serviceId, const QString &deck, const QList<visualis::DeckSlide> &slides)
    {
        ServiceList::Placement end;
        end.atEnd = true;
        const auto [p, partials] = converted(deck, slides);
        if (!m_services->addPresentation(serviceId, p, partials, end).ok)
            qFatal("couldn't add the deck");
        return row(int(m_services->items().size()) - 1).value("id").toString();
    }

    QTemporaryDir m_decks;
};
