#include "library/itemexport.h"
#include "library/library.h"
#include "media/mediafiles.h"
#include "media/mediastore.h"
#include "presentation/presentationstore.h"
#include "scripture/itempassage.h"
#include "service/servicestore.h"
#include "song/songstore.h"
#include "template/overrides.h"
#include "template/templatestore.h"

#include <QCryptographicHash>
#include <QTemporaryDir>
#include <QtTest>

#include <functional>
#include <memory>

using namespace visualis;

namespace {

QString sha256Of(const QByteArray &bytes)
{
    return QString::fromLatin1(QCryptographicHash::hash(bytes, QCryptographicHash::Sha256).toHex());
}

// Its media and slides are rows only, with no files, because itemNeeds reads only the database.
struct TestLibrary {
    QTemporaryDir dir;
    std::unique_ptr<Library> library = Library::open(dir.path()).library;

    Song addSong(const QString &title, const QStringList &slides = {QStringLiteral("line")})
    {
        Song s;
        s.title = title;
        s.groups = {Group{QUuid::createUuid(), QStringLiteral("Verse 1"), {}, slides}};
        save(s);
        return s;
    }
    Service addService(const QString &title, QDate date)
    {
        Service s{.title = title, .date = date};
        save(s);
        return s;
    }
    MediaAsset addMedia(const QByteArray &bytes, const QString &extension, const QString &originalName)
    {
        MediaAsset a;
        a.contentHash = sha256Of(bytes);
        a.file = mediaFileFor(a.contentHash, extension);
        a.originalName = originalName;
        a.kind = extension == u"mp4" ? MediaAsset::Kind::Video : MediaAsset::Kind::Image;
        a.width = 1920;
        a.height = 1080;
        MediaStore(*library).save(a);
        return a;
    }
    Presentation addPresentation(const QString &title, const QList<QByteArray> &slides)
    {
        Presentation p;
        p.title = title;
        for (const QByteArray &bytes : slides) {
            const QString hash = sha256Of(bytes);
            p.slides << PresentationSlide{hash, mediaFileFor(hash, QStringLiteral("png")), QSize(1280, 720), {}};
        }
        Library::Transaction tx(*library);
        PresentationStore(*library).write(p);
        tx.commit();
        return p;
    }
    Template addTemplate(const QString &name, const BackgroundRef &background = {})
    {
        Template t = builtInLyricsTemplate();
        t.id = QUuid();
        t.name = name;
        t.background = background;
        TemplateStore(*library).save(t, TemplateStore::Lock::Wait);
        return t;
    }
    void save(Song &song) { SongStore(*library).saveAlone(song, Library::Transaction::Lock::Wait); }
    void save(Service &service) { ServiceStore(*library).save(service, Library::Transaction::Lock::Wait); }
};

ExportItem exportItem(const Service &s) { return {ExportItem::Kind::Service, s.id, s.title}; }
ExportItem exportItem(const Song &s) { return {ExportItem::Kind::Song, s.id, s.title}; }
ExportItem exportItem(const Presentation &p) { return {ExportItem::Kind::Presentation, p.id, p.title}; }
ExportItem exportItem(const Template &t) { return {ExportItem::Kind::Template, t.id, t.name}; }

ServiceItem serviceItem(ServiceItem::Kind kind, const QString &title, const QUuid &ref = {})
{
    ServiceItem item;
    item.kind = kind;
    item.title = title;
    item.ref = ref;
    return item;
}

// Adds items to a library and returns the one to export with what it should need.
struct NeedsCase {
    ExportItem item;
    ItemNeeds needs;   // the sets and the problems
};
using MakeNeedsCase = std::function<NeedsCase(TestLibrary &)>;

} // namespace

// Tests which items and media a single export takes along (#430). tst_libraryexport tests what it writes.
class ItemExportTest : public QObject
{
    Q_OBJECT

private slots:
    // #430. One row per place where an item refers to another, and the cases around them.
    void anItemNeedsWhatItRefersTo_data()
    {
        using Kind = ServiceItem::Kind;
        QTest::addColumn<MakeNeedsCase>("make");
        const auto row = [](const char *name, const MakeNeedsCase &make) { QTest::newRow(name) << make; };

        row("a service's song", [](TestLibrary &lib) {
            const Song song = lib.addSong("Song");
            Service s{.title = "Sunday", .items = {serviceItem(Kind::Song, "Song", song.id)}};
            lib.save(s);
            return NeedsCase{exportItem(s), {.services = {s.id}, .songs = {song.id}}};
        });
        row("a service's presentation", [](TestLibrary &lib) {
            const Presentation deck = lib.addPresentation("Sermon", {"slide"});
            Service s{.title = "Sunday", .items = {serviceItem(Kind::Presentation, "Sermon", deck.id)}};
            lib.save(s);
            return NeedsCase{exportItem(s), {.services = {s.id}, .presentations = {deck.id}}};
        });
        row("a service's media item", [](TestLibrary &lib) {
            const MediaAsset asset = lib.addMedia("clip", "mp4", "Clip.mp4");
            Service s{.title = "Sunday", .items = {serviceItem(Kind::Media, "Clip", asset.id)}};
            lib.save(s);
            return NeedsCase{exportItem(s), {.services = {s.id}, .media = {asset.id}}};
        });
        row("a service's default background", [](TestLibrary &lib) {
            const MediaAsset asset = lib.addMedia("sky", "png", "Sky.png");
            Service s{.title = "Sunday", .defaultBackground = BackgroundRef::media(asset.id)};
            lib.save(s);
            return NeedsCase{exportItem(s), {.services = {s.id}, .media = {asset.id}}};
        });
        row("a service item's own template and background", [](TestLibrary &lib) {
            const MediaAsset asset = lib.addMedia("sky", "png", "Sky.png");
            const Template t = lib.addTemplate("Readings");
            ServiceItem item = serviceItem(Kind::Scripture, "John 3:16");
            overrides::setTemplate(item.overrides, t.id);
            overrides::setBackground(item.overrides, BackgroundRef::media(asset.id));
            Service s{.title = "Sunday", .items = {item}};
            lib.save(s);
            return NeedsCase{exportItem(s), {.services = {s.id}, .templates = {t.id}, .media = {asset.id}}};
        });
        row("a reading's reference template", [](TestLibrary &lib) {
            const MediaAsset asset = lib.addMedia("sky", "png", "Sky.png");
            const Template t = lib.addTemplate("Reference", BackgroundRef::media(asset.id));
            ServiceItem reading = serviceItem(Kind::Scripture, "John 3:16");
            itempassage::setReferenceTemplate(reading.passage, t.id);
            ServiceItem other = serviceItem(Kind::Scripture, "John 3:17");
            itempassage::setReferenceTemplate(other.passage, QUuid::createUuid());
            Service s{.title = "Sunday", .items = {reading, other}};
            lib.save(s);
            return NeedsCase{exportItem(s),
                             {.services = {s.id}, .templates = {t.id}, .media = {asset.id},
                              .problems = {"Service \"Sunday\", \"John 3:17\": its reference template is no longer in the "
                                           "library, or can't be read"}}};
        });
        row("a song's template", [](TestLibrary &lib) {
            const Template t = lib.addTemplate("Lyrics");
            Song song = lib.addSong("Song");
            song.defaultTemplate = t.id;
            lib.save(song);
            return NeedsCase{exportItem(song), {.songs = {song.id}, .templates = {t.id}}};
        });
        row("a song's background", [](TestLibrary &lib) {
            const MediaAsset asset = lib.addMedia("sky", "png", "Sky.png");
            Song song = lib.addSong("Song");
            song.defaultBackground = BackgroundRef::media(asset.id);
            lib.save(song);
            return NeedsCase{exportItem(song), {.songs = {song.id}, .media = {asset.id}}};
        });
        row("a song's artwork", [](TestLibrary &lib) {
            const MediaAsset asset = lib.addMedia("cover", "png", "Cover.png");
            Song song = lib.addSong("Song");
            song.artwork = asset.id;
            lib.save(song);
            return NeedsCase{exportItem(song), {.songs = {song.id}, .media = {asset.id}}};
        });
        row("a group's background", [](TestLibrary &lib) {
            const MediaAsset asset = lib.addMedia("sky", "png", "Sky.png");
            Song song = lib.addSong("Song");
            song.groups[0].defaultBackground = BackgroundRef::media(asset.id);
            lib.save(song);
            return NeedsCase{exportItem(song), {.songs = {song.id}, .media = {asset.id}}};
        });
        row("a slide's own template and background", [](TestLibrary &lib) {
            const MediaAsset asset = lib.addMedia("sky", "png", "Sky.png");
            const Template t = lib.addTemplate("Bridge");
            Song song = lib.addSong("Song", {"one", "two"});
            song.groups[0].fitSlideOverrides();
            overrides::setTemplate(song.groups[0].slideOverrides[1], t.id);
            overrides::setBackground(song.groups[0].slideOverrides[1], BackgroundRef::media(asset.id));
            lib.save(song);
            return NeedsCase{exportItem(song), {.songs = {song.id}, .templates = {t.id}, .media = {asset.id}}};
        });
        row("a presentation", [](TestLibrary &lib) {
            const Presentation deck = lib.addPresentation("Sermon", {"slide"});
            return NeedsCase{exportItem(deck), {.presentations = {deck.id}}};
        });
        row("a template's background", [](TestLibrary &lib) {
            const MediaAsset asset = lib.addMedia("sky", "png", "Sky.png");
            const Template t = lib.addTemplate("Lyrics", BackgroundRef::media(asset.id));
            return NeedsCase{exportItem(t), {.templates = {t.id}, .media = {asset.id}}};
        });
        row("through a song and its template, and only once each", [](TestLibrary &lib) {
            const MediaAsset asset = lib.addMedia("sky", "png", "Sky.png");
            const Template t = lib.addTemplate("Lyrics", BackgroundRef::media(asset.id));
            Song song = lib.addSong("Song");
            song.defaultTemplate = t.id;
            song.defaultBackground = BackgroundRef::media(asset.id);
            lib.save(song);
            const ServiceItem item = serviceItem(Kind::Song, "Song", song.id);
            Service s{.title = "Sunday", .items = {item, item}};
            lib.save(s);
            return NeedsCase{exportItem(s),
                             {.services = {s.id}, .songs = {song.id}, .templates = {t.id}, .media = {asset.id}}};
        });
        row("no media for a color, no file for a built-in template", [](TestLibrary &lib) {
            Song song = lib.addSong("Song");
            song.defaultTemplate = builtInLyricsTemplateId();
            song.defaultBackground = BackgroundRef::solid("#112233");
            lib.save(song);
            return NeedsCase{exportItem(song), {.songs = {song.id}}};
        });
        row("nothing that it doesn't refer to", [](TestLibrary &lib) {
            lib.addSong("Another song");
            lib.addTemplate("Another template");
            lib.addMedia("other", "png", "Other.png");
            lib.addPresentation("Another deck", {"slide"});
            lib.addService("Another service", QDate(2026, 12, 13));
            const Song song = lib.addSong("Song");
            return NeedsCase{exportItem(song), {.songs = {song.id}}};
        });
        row("what is gone is reported and the rest listed", [](TestLibrary &lib) {
            const MediaAsset asset = lib.addMedia("sky", "png", "Sky.png");
            const Song gone = lib.addSong("Gone");
            Song song = lib.addSong("Song", {"one", "two"});
            song.defaultTemplate = QUuid::createUuid();
            song.defaultBackground = BackgroundRef::media(asset.id);
            song.artwork = QUuid::createUuid();
            song.groups[0].defaultBackground = BackgroundRef::media(QUuid::createUuid());
            song.groups[0].fitSlideOverrides();
            overrides::setTemplate(song.groups[0].slideOverrides[1], QUuid::createUuid());
            lib.save(song);
            Service s{.title = "Sunday", .items = {serviceItem(Kind::Song, "Gone", gone.id),
                                                   serviceItem(Kind::Song, "Song", song.id),
                                                   serviceItem(Kind::Media, "Clip", QUuid::createUuid())}};
            lib.save(s);
            SongStore(*lib.library).remove(gone.id);
            return NeedsCase{exportItem(s),
                             {.services = {s.id}, .songs = {song.id}, .media = {asset.id},
                              .problems = {"Service \"Sunday\", \"Gone\": what it shows is no longer in the library, or can't be read",
                                           "Song \"Song\": its template is no longer in the library, or can't be read",
                                           "Song \"Song\": its artwork is no longer in the library, or can't be read",
                                           "Song \"Song\", Verse 1: its background is no longer in the library, or can't be read",
                                           "Song \"Song\", Verse 1, slide 2: its template is no longer in the library, or can't be read",
                                           "Service \"Sunday\", \"Clip\": what it shows is no longer in the library, or can't be read"}}};
        });
    }
    void anItemNeedsWhatItRefersTo()
    {
        QFETCH(MakeNeedsCase, make);
        TestLibrary lib;
        const auto [item, expected] = make(lib);

        const ItemNeeds needs = itemNeeds(*lib.library, item);

        QCOMPARE(needs.error, QString());
        QCOMPARE(needs.services, expected.services);
        QCOMPARE(needs.songs, expected.songs);
        QCOMPARE(needs.presentations, expected.presentations);
        QCOMPARE(needs.templates, expected.templates);
        QCOMPARE(needs.media, expected.media);
        QCOMPARE(needs.problems, expected.problems);
    }

    void anItemThatIsGoneIsAnErrorThatNamesIt()
    {
        TestLibrary lib;
        const Song song = lib.addSong("Amazing Grace");
        QVERIFY(SongStore(*lib.library).remove(song.id).ok);

        const ItemNeeds needs = itemNeeds(*lib.library, exportItem(song));

        QCOMPARE(needs.error, QStringLiteral("the song \"Amazing Grace\" is no longer in the library, or can't be read"));
        QVERIFY(needs.songs.isEmpty());
    }
};

QTEST_GUILESS_MAIN(ItemExportTest)
#include "tst_itemexport.moc"
