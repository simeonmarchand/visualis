#include "pco/itemmedia.h"

#include "reimportplans.h"
#include "template/overrides.h"

#include <QtTest>

using namespace visualis;
using namespace visualis::testing;
using Kind = ServiceItem::Kind;

// Which service items can show a file the operator chooses, and what giving and clearing it does (#622).
class ItemMediaTest : public QObject
{
    Q_OBJECT

private slots:
    void onlyAMediaItemOrAPlainPlanItemTakesAFile()
    {
        const Service plan = local({plain("1", "Worship", PcoItemType::Header), plain("2", "Countdown", PcoItemType::Media),
                                    plain("3", "Welcome"), song("4", "Amazing Grace"), plain("5", "John 3:16"),
                                    plain("6", "Special music", PcoItemType::Song)});
        QList<bool> takes;
        for (const ServiceItem &item : plan.items)
            takes << canTakeMedia(item);
        QCOMPARE(takes, (QList<bool>{false, true, true, false, false, false}));

        ServiceItem item;
        item.kind = Kind::Media;   // added by hand, with a file to change
        item.ref = QUuid::createUuid();
        QVERIFY(canTakeMedia(item));
        for (const Kind kind : {Kind::Header, Kind::Song, Kind::Scripture, Kind::Presentation, Kind::Text}) {
            item.kind = kind;
            QVERIFY2(!canTakeMedia(item), qPrintable(kindName(kind)));
        }
        // This item's song or deck was added by hand and then deleted from the library.
        item.kind = Kind::Placeholder;
        item.ref = QUuid();
        QVERIFY(!canTakeMedia(item));
    }

    // The pre-service check, the printed sheet, the slide export and the service list all use this rule (#623).
    void aPlannedSongNeedsALibrarySongAndAMediaItemNeedsAFile()
    {
        const Service plan = local({plain("1", "Worship", PcoItemType::Header), plain("2", "Countdown", PcoItemType::Media),
                                    plain("3", "Welcome"), song("4", "Amazing Grace"), plain("5", "John 3:16"),
                                    plain("6", "Special music", PcoItemType::Song)});
        QList<MissingPart> needs;
        for (const ServiceItem &item : plan.items)
            needs << missingPart(item);
        QCOMPARE(needs, (QList<MissingPart>{MissingPart::None, MissingPart::File, MissingPart::None, MissingPart::Song,
                                          MissingPart::None, MissingPart::Song}));

        ServiceItem countdown = plan.items[1];
        setItemMedia(countdown, QUuid::createUuid());
        QCOMPARE(missingPart(countdown), MissingPart::None);
        ServiceItem blank = plan.items[3];   // the operator left the song as a blank slide
        blank.kind = Kind::Text;
        QCOMPARE(missingPart(blank), MissingPart::None);
        ServiceItem linked = plan.items[3];
        linked.kind = Kind::Song;
        linked.ref = QUuid::createUuid();
        QCOMPARE(missingPart(linked), MissingPart::None);
        QCOMPARE(missingPart(ServiceItem{}), MissingPart::None);   // what a deleted song or deck added by hand leaves
    }

    void theFileChangesOnlyWhatTheItemShows()
    {
        ServiceItem welcome = local({plain("1", "Welcome")}).items[0];
        welcome.servicePosition = "pre";
        overrides::setOwnPlannedSeconds(welcome.overrides, 90);
        const QUuid file = QUuid::createUuid();
        ServiceItem expected = welcome;
        expected.kind = Kind::Media;
        expected.ref = file;
        setItemMedia(welcome, file);
        QCOMPARE(welcome, expected);
    }

    // "Welcome" is a plain item again, not an empty media item.
    void clearingGivesBackTheItemAsThePlanMadeIt()
    {
        const Service plan = local({plain("1", "Welcome"), plain("2", "Countdown", PcoItemType::Media)});
        for (ServiceItem item : plan.items) {
            overrides::setOwnPlannedSeconds(item.overrides, 90);
            const ServiceItem before = item;
            QVERIFY(!canClearMedia(item));   // no file yet
            setItemMedia(item, QUuid::createUuid());
            QVERIFY(canClearMedia(item));
            clearItemMedia(item);
            QCOMPARE(item, before);
        }
    }

    void aMediaItemAddedByHandHasNothingToGoBackTo()
    {
        ServiceItem item;
        item.kind = Kind::Media;
        item.ref = QUuid::createUuid();
        QVERIFY(!canClearMedia(item));
    }
};

QTEST_GUILESS_MAIN(ItemMediaTest)
#include "tst_itemmedia.moc"
