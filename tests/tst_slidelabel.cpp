#include "live/savedliststore.h"
#include "live/slidelabel.h"

#include <QTemporaryDir>
#include <QTest>

using namespace visualis;

// Tests for the library's list of slide labels (#405) as the library stores it.
class SlideLabelTest : public QObject
{
    Q_OBJECT

private slots:
    void init()
    {
        m_dir = std::make_unique<QTemporaryDir>();
        m_library = Library::open(m_dir->path()).library;
        QVERIFY(m_library);
    }
    void cleanup() { m_library.reset(); }

    void aLibraryStartsWithProPresentersLabels()
    {
        const SavedList<SlideLabel> list = load();
        QVERIFY(list.unsaved && list.error.isEmpty());
        QCOMPARE(names(list.items), (QStringList{"Blank Slide", "Instrumental", "Repeat", "Spoken Word"}));
        QSet<QUuid> ids;
        for (const SlideLabel &label : list.items) {
            QVERIFY(label.color.isEmpty());
            ids << label.id;
        }
        QVERIFY(!ids.contains(QUuid()));
        QCOMPARE(ids.size(), 4);
        // Songs refer to these ids, so they can never change.
        QCOMPARE(list.items[1].id, QUuid("5b1de1a0-0405-4000-8000-000000000002"));
    }

    void anEditKeepsTheOtherBuiltIns()
    {
        SavedList<SlideLabel> list = load();
        list.items[2].color = "#FF8800";
        QVERIFY(saveSavedList(*m_library, kind(), list, list.items).ok());
        const SavedList<SlideLabel> saved = load();
        QVERIFY(!saved.unsaved);
        QCOMPARE(saved.items, list.items);
    }

    void anEmptiedListStaysEmpty()
    {
        QVERIFY(saveSavedList(*m_library, kind(), load(), {}).ok());
        const SavedList<SlideLabel> list = load();
        QVERIFY(list.items.isEmpty() && list.error.isEmpty() && !list.unsaved);
        // Labels added to it later don't bring the built-ins back.
        const SlideLabel solo{QUuid::createUuid(), "Solo", {}, {}};
        QCOMPARE(addToSavedList(*m_library, kind(), {solo}).added, 1);
        QCOMPARE(load().items, QList<SlideLabel>{solo});
    }

    void addingUntouchedBuiltInsChangesNothing()
    {
        const AddedToSavedList r = addToSavedList(*m_library, kind(), builtInSlideLabels());
        QCOMPARE(r.added, 0);
        QCOMPARE(r.alreadyThere, 0);
        QVERIFY(load().unsaved);
    }

    void fieldsThisVersionDoesntKnowAreKept()
    {
        const QString id = QUuid::createUuid().toString(QUuid::WithoutBraces);
        const SavedList<SlideLabel> list = savedListFromJson(
            kind(), QStringLiteral(R"([{"id":"%1","name":" Solo ","color":"#aabbcc","icon":"star"}])").arg(id));
        QCOMPARE(list.warnings, QStringList());
        QCOMPARE(list.items.value(0).name, "Solo");
        QCOMPARE(list.items.value(0).color, "#AABBCC");
        QVERIFY(savedListToJson(kind(), list.items).contains(QStringLiteral(R"("icon":"star")")));
    }

private:
    static const SavedListKind<SlideLabel> &kind() { return savedSlideLabels(); }
    SavedList<SlideLabel> load() const { return loadSavedList(*m_library, kind()); }
    static QStringList names(const QList<SlideLabel> &labels)
    {
        QStringList out;
        for (const SlideLabel &label : labels)
            out << label.name;
        return out;
    }

    std::unique_ptr<QTemporaryDir> m_dir;
    std::unique_ptr<Library> m_library;
};

QTEST_GUILESS_MAIN(SlideLabelTest)
#include "tst_slidelabel.moc"
