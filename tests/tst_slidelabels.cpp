#include "live/savedliststore.h"
#include "live/slidelabels.h"
#include "operatorharness.h"

#include <QSignalSpy>

using namespace visualis;

// Tests for the slide labels (#405) in the app: the list that Settings edits, and what a labelled slide
// shows.
class SlideLabelsTest : public LibraryHarness
{
    Q_OBJECT

private slots:
    void init()
    {
        QVERIFY(initHarness());
        m_labels = m_engine->singletonInstance<SlideLabels *>("Visualis.Ui", "SlideLabels");
        QVERIFY(m_labels);
    }
    void cleanup() { m_engine.reset(); }

    void editsAreSavedInTheLibrary()
    {
        QCOMPARE(rows(), (QStringList{"Blank Slide", "Instrumental", "Repeat", "Spoken Word"}));
        QVERIFY(m_labels->setColor(id(1), "#aabbcc"));
        QVERIFY(m_labels->setName(id(2), " Again "));
        QVERIFY(m_labels->add());
        QVERIFY(m_labels->add());
        QVERIFY(m_labels->move(id(1), -1));
        QVERIFY(m_labels->remove(id(3)));
        QCOMPARE(rows(), (QStringList{"Instrumental #AABBCC", "Blank Slide", "Again", "New Label", "New Label 2"}));
        QVERIFY(m_labels->setColor(id(0), ""));
        QVERIFY(m_labels->report().isEmpty());

        const QList<SlideLabel> saved = m_labels->labels();
        const QString folder = m_songs->library()->folder();
        QVERIFY(m_songs->openLibrary(m_dir.filePath(QString::number(++m_libraries))));
        QCOMPARE(m_labels->labels(), builtInSlideLabels());
        QVERIFY(m_songs->openLibrary(folder));
        QCOMPARE(m_labels->labels(), saved);
    }

    void anEmptiedListStaysEmpty()
    {
        while (m_labels->rowCount() > 0)
            QVERIFY(m_labels->remove(id(0)));
        const QString folder = m_songs->library()->folder();
        QVERIFY(m_songs->openLibrary(m_dir.filePath(QString::number(++m_libraries))));
        QVERIFY(m_songs->openLibrary(folder));
        QCOMPARE(m_labels->rowCount(), 0);
    }

    void badEditsAreRefusedWithAReason()
    {
        QVERIFY(!m_labels->setName(id(0), "  "));
        QVERIFY(m_labels->report().contains("name"));
        QVERIFY(!m_labels->setName(id(0), QString(SlideLabels::maxNameLength() + 1, 'a')));
        QVERIFY(!m_labels->setName(id(0), "repeat"));   // the menus couldn't tell them apart
        QVERIFY(m_labels->report().contains("already"));
        QVERIFY(!m_labels->setColor(id(0), "not a color"));
        QVERIFY(!m_labels->setName("not-an-id", "A"));
        QCOMPARE(m_labels->labels(), builtInSlideLabels());
        QVERIFY(m_labels->setName(id(2), "REPEAT"));   // its own name in capitals
        QVERIFY(m_labels->report().isEmpty());

        const QList<SlideLabel> before = m_labels->labels();
        OtherProgram other(m_songs->library()->folder());
        QVERIFY(other.holdWriteLock());
        QVERIFY(!m_labels->add());
        QVERIFY2(m_labels->report().contains("in use by another program"), qPrintable(m_labels->report()));
        QCOMPARE(m_labels->labels(), before);
    }

    // An edit replaces only the rows it changes, so Settings keeps the field that Tab moved to.
    void anEditChangesOnlyItsRow()
    {
        QSignalSpy changed(m_labels, &QAbstractItemModel::dataChanged);
        QSignalSpy inserted(m_labels, &QAbstractItemModel::rowsInserted);
        QSignalSpy removed(m_labels, &QAbstractItemModel::rowsRemoved);
        QSignalSpy reset(m_labels, &QAbstractItemModel::modelReset);
        QVERIFY(m_labels->setName(id(2), "Again"));
        QCOMPARE(changed.count(), 1);
        QCOMPARE(changed[0][0].toModelIndex().row(), 2);
        QCOMPARE(inserted.count() + removed.count(), 0);
        QVERIFY(m_labels->add());
        QCOMPARE(inserted.count(), 1);
        QCOMPARE(inserted[0][1].toInt(), 4);
        QVERIFY(m_labels->remove(id(1)));
        QCOMPARE(removed.count(), 1);
        QCOMPARE(removed[0][1].toInt(), 1);
        QCOMPARE(changed.count(), 1);
        QVERIFY(m_labels->move(id(0), 1));
        QCOMPARE(rows(), (QStringList{"Again", "Blank Slide", "Spoken Word", "New Label"}));
        QCOMPARE(reset.count(), 0);
    }

    // A slide shows the list's name and color for its label's id. If the list has no such label, it shows
    // the name it stored.
    void aSlideShowsTheListsNameAndColor()
    {
        const QVariantMap label{{"id", id(2)}, {"name", "Old name"}};
        QCOMPARE(m_labels->shown(label), (QVariantMap{{"name", "Repeat"}, {"color", ""}}));
        const int before = m_labels->revision();
        QVERIFY(m_labels->setColor(id(2), "#102030"));
        QVERIFY(m_labels->revision() > before);
        QCOMPARE(m_labels->shown(label), (QVariantMap{{"name", "Repeat"}, {"color", "#102030"}}));
        QVERIFY(m_labels->remove(id(2)));
        QCOMPARE(m_labels->shown(label), (QVariantMap{{"name", "Old name"}, {"color", ""}}));
        QCOMPARE(m_labels->shown({}), QVariantMap());
    }

private:
    QString id(int row) const { return m_labels->data(m_labels->index(row), SlideLabels::IdRole).toString(); }
    QStringList rows() const
    {
        QStringList out;
        for (const SlideLabel &label : m_labels->labels())
            out << (label.name + u' ' + label.color).trimmed();
        return out;
    }

    SlideLabels *m_labels = nullptr;
};

QTEST_MAIN(SlideLabelsTest)
#include "tst_slidelabels.moc"
