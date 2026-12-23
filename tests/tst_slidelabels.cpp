#include "contrast.h"
#include "live/savedliststore.h"
#include "live/slidelabels.h"
#include "operatorharness.h"

#include <QQmlComponent>
#include <QSignalSpy>

using namespace visualis;

// Tests for the slide labels (#405) in the app. They cover the list that Settings edits and what a
// labelled slide shows.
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

    // A slide shows the list's name and color for its label's id. If the list has no such label, the slide
    // shows the name it stored.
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

    // The label uses only the space that the row's other parts leave. Even in the narrowest tile, with every
    // mark showing and long names, every part stays inside the row. Where there's more room, the group's
    // name isn't cut shorter than the label.
    void aLongLabelLeavesRoomForTheRestOfTheRow_data()
    {
        QTest::addColumn<int>("width");
        QTest::addColumn<bool>("marked");
        QTest::addColumn<QString>("group");
        QTest::newRow("narrowest tile, every mark") << 146 << true << "Pre-Chorus 2";
        QTest::newRow("narrowest tile") << 146 << false << "Pre-Chorus 2";
        QTest::newRow("usual tile, every mark") << 240 << true << "Verse 1";
        QTest::newRow("text view") << 900 << true << "Verse 1";
    }
    void aLongLabelLeavesRoomForTheRestOfTheRow()
    {
        QFETCH(int, width);
        QFETCH(bool, marked);
        QFETCH(QString, group);
        QVERIFY(m_labels->setName(id(1), "Instrumental, eight bars, then wait for the drums"));
        QQuickWindow window;
        std::unique_ptr<QQuickItem> row(create("SlideHeaderRow { height: 18 }"));
        QVERIFY(row);
        row->setParentItem(window.contentItem());
        row->setWidth(width);
        row->setProperty("groupLabel", group);
        row->setProperty("slideNumber", 12);
        row->setProperty("groupStart", true);
        row->setProperty("isCurrent", marked);
        row->setProperty("inSelection", marked);
        row->setProperty("slideLabel", QVariantMap{{"id", id(1)}, {"name", "Instrumental"}});
        window.show();
        QVERIFY(QTest::qWaitForWindowExposed(&window));

        QQuickItem *name = findItem(row.get(), "groupName"), *chip = findItem(row.get(), "slideLabelChip"),
                   *live = findItem(row.get(), "liveBadge"), *key = findItem(row.get(), "hotKeyBadge");
        QVERIFY(name && chip && live && key);
        QTRY_VERIFY(chip->isVisible() && chip->width() >= 8);
        QVERIFY(key->isVisible());
        QCOMPARE(live->isVisible(), marked);
        QQuickItem *last = marked ? live : chip;
        QTRY_VERIFY2(last->x() + last->width() <= width + 0.5, qPrintable(QString::number(last->x() + last->width())));
        QVERIFY(chip->x() >= name->x() + name->width());
        QVERIFY(!marked || live->x() >= chip->x() + chip->width());
        if (!marked || width > 146)
            QVERIFY2(name->width() >= std::min(name->implicitWidth(), chip->width()), qPrintable(QString::number(name->width())));
        QCOMPARE(findItem(chip, "slideLabelName")->isVisible(), chip->width() >= 24);
        if (width == 900)
            QCOMPARE(chip->width(), chip->implicitWidth());
    }

    void aLabelsNameReadsOnPaleAndDarkColors()
    {
        std::unique_ptr<QQuickItem> chip(create("SlideLabelChip {}"));
        QVERIFY(chip);
        QQuickWindow window;
        chip->setParentItem(window.contentItem());
        QVERIFY(!chip->isVisible());
        chip->setProperty("slideLabel", QVariantMap{{"id", id(1)}, {"name", "Instrumental"}});
        QVERIFY(chip->isVisible());
        for (const char *color : {"", "#FFF7C2", "#1A1030", "#FFFFFF", "#000000"}) {
            QVERIFY(m_labels->setColor(id(1), color));
            const QColor fill = chip->property("color").value<QColor>();
            const QColor text = findItem(chip.get(), "slideLabelName")->property("color").value<QColor>();
            QVERIFY2(contrastRatio(text, fill) >= 4.5, qPrintable(QStringLiteral("%1: %2").arg(color).arg(contrastRatio(text, fill))));
        }
    }

private:
    QQuickItem *create(const QByteArray &qml)
    {
        QQmlComponent component(m_engine.get());
        component.setData("import QtQuick\nimport Visualis.Ui\n" + qml, QUrl("qrc:/tst_slidelabels/item.qml"));
        auto *item = qobject_cast<QQuickItem *>(component.create());
        if (!item)
            qWarning() << component.errorString();
        return item;
    }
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
