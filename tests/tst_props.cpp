#include "live/props.h"
#include "live/savedliststore.h"
#include "operatorharness.h"
#include "output/propbox.h"

#include <QImage>
#include <QQmlContext>
#include <QQmlProperty>
#include <QSignalSpy>

using namespace visualis;

// Tests for the saved props in the app (#376). They cover the list the library stores, how a text prop's
// box fits its words, and the rail and dialog that show, clear and edit the props. Set
// VISUALIS_SNAPSHOT_DIR to save a PNG of the rail and the dialog.
class PropsTest : public OperatorHarness
{
    Q_OBJECT

private slots:
    void init()
    {
        QVERIFY(initHarness());
        m_props = m_engine->singletonInstance<Props *>("Visualis.Ui", "Props");
        QVERIFY(m_props);
    }
    void cleanup() { m_engine.reset(); }

    void editsAreSavedInTheLibrary()
    {
        QVERIFY(m_props->add({{"name", " Giving "}, {"text", " Text GIVE\nto 12345 "}, {"color", "#ffcc00"}, {"place", 1}}));
        QVERIFY(m_props->add({{"name", "Logo"}, {"picture", true}, {"media", QUuid::createUuid().toString()}}));
        const Prop giving = m_props->props()[0], logo = m_props->props()[1];
        QCOMPARE(giving.name, "Giving");
        QCOMPARE(giving.text, "Text GIVE\nto 12345");
        QCOMPARE(giving.color, "#FFCC00");
        QCOMPARE(giving.place, PropPlace::Top);
        QCOMPARE(giving.size, kDefaultPropTextSize);
        QCOMPARE(logo.kind, PropKind::Picture);
        QCOMPARE(logo.size, kDefaultPropPictureSize);

        QVERIFY(m_props->edit(id(0), {{"text", "Give online"}, {"size", 9}}));
        QCOMPARE(m_props->props()[0].text, "Give online");
        QCOMPARE(m_props->props()[0].size, 0.3);   // the largest
        QCOMPARE(m_props->props()[0].place, PropPlace::Top);
        QCOMPARE(loadSavedList(*m_songs->library(), savedProps()).items, m_props->props());
        QVERIFY(m_props->report().isEmpty());
    }

    void badEditsAreRefusedWithAReason()
    {
        QVERIFY(!m_props->add({{"name", " "}, {"text", "Hello"}}));
        QVERIFY(m_props->report().contains("name"));
        QVERIFY(!m_props->add({{"name", "Giving"}, {"text", " "}}));
        QVERIFY(m_props->report().contains("text"));
        QVERIFY(!m_props->add({{"name", "Logo"}, {"picture", true}}));
        QVERIFY(m_props->report().contains("picture"));
        QCOMPARE(m_props->rowCount(), 0);
        QVERIFY(m_props->add({{"name", "Giving"}, {"text", "Hello"}}));
        QVERIFY(!m_props->edit(id(0), {{"text", ""}}));
        QCOMPARE(m_props->props()[0].text, "Hello");
    }

    void editsAndDeletesReachThePropThatIsUp()
    {
        QVERIFY(m_props->add({{"name", "Giving"}, {"text", "Hello"}}));
        QVERIFY(m_props->add({{"name", "Welcome"}, {"text", "Hi"}}));
        QVERIFY(m_live->props()->toggle(m_props->props()[0].id));
        QVERIFY(m_live->props()->toggle(m_props->props()[1].id));
        QVERIFY(m_props->edit(id(0), {{"text", "New words"}}));
        QCOMPARE(m_live->props()->live()[0].prop.text, "New words");
        QVERIFY(m_props->move(id(0), 1));
        QCOMPARE(m_live->props()->live()[1].prop.text, "New words");
        QVERIFY(m_props->remove(id(1)));
        QCOMPARE(m_live->props()->live().size(), 1);

        QVERIFY(m_songs->openLibrary(m_dir.filePath(QString::number(++m_libraries))));
        QCOMPARE(m_props->rowCount(), 0);
        QCOMPARE(m_live->props()->live().size(), 1);   // the audience still sees it
    }

    void aPictureThatsUpCantBeDeletedAndADeletedOneIsReported()
    {
        const QString asset = importLogo();
        QVERIFY(m_props->add({{"name", "Logo"}, {"picture", true}, {"media", asset}}));
        const auto role = [this](Props::Role r) { return m_props->data(m_props->index(0), r); };
        QVERIFY(role(Props::ProblemRole).toString().isEmpty());
        QVERIFY(!role(Props::FileRole).toUrl().isEmpty());
        QCOMPARE(media()->usedBy(asset), QStringList{QStringLiteral("the prop \u201cLogo\u201d")});

        m_live->props()->toggle(m_props->props()[0].id);
        QVERIFY(m_live->props()->drawsSomething());
        QVERIFY(!media()->removeAsset(asset));
        QVERIFY2(media()->report().contains("Take the prop off"), qPrintable(media()->report()));

        m_live->props()->clear();
        QSignalSpy changed(m_props, &Props::dataChanged);
        QVERIFY(media()->removeAsset(asset));
        QVERIFY(!changed.isEmpty());
        QCOMPARE(m_props->rowCount(), 1);
        QVERIFY(!role(Props::ProblemRole).toString().isEmpty());
        QVERIFY(role(Props::FileRole).toUrl().isEmpty());
    }

    void theBoxFitsTheWords()
    {
        const auto frame = [](const QString &text, PropPlace place, double aspect, double size = 0.05) {
            const Prop prop{.text = text, .fill = true, .place = place, .size = size};
            return PropBox::words({prop, {}}, aspect).regions.value("main").style.frame;
        };
        const double wide = 16.0 / 9;
        const QRectF one = frame("Text GIVE", PropPlace::BottomRight, wide);
        const QRectF two = frame("Text GIVE\nto 12345 now", PropPlace::BottomRight, wide);
        QVERIFY(one.width() > 0.05 && one.width() < 0.25);
        QVERIFY(two.width() > one.width());
        QVERIFY(two.height() > one.height() * 1.5);
        for (const QRectF &f : {one, two})
            QVERIFY2(qAbs(f.right() - 0.983125) < 1e-6 && qAbs(f.bottom() - 0.97) < 1e-6, qPrintable(QDebug::toString(f)));
        // Words too long for one line wrap, and too many of them get the whole output less the margin.
        const QRectF wrapped = frame(QString("word ").repeated(30).trimmed(), PropPlace::Top, 9.0 / 16);
        QVERIFY(wrapped.width() <= 0.94 && wrapped.height() > one.height() * 1.5);
        const QRectF full = frame(QString("word ").repeated(90).trimmed(), PropPlace::Center, wide, 0.3);
        QVERIFY(qAbs(full.height() - 0.94) < 1e-6);
        QVERIFY(PropBox::words({{.text = "x"}, {}}, 0).regions.isEmpty());   // a view with no size yet
    }

    void clickingAPropPutsItUpAndTakesItOff()
    {
        // With a box, the words have no shadow, which the offscreen platform can't draw.
        QVERIFY(m_props->add({{"name", "Giving"}, {"text", "Text GIVE"}, {"fill", true}}));
        QVERIFY(m_props->add({{"name", "Welcome"}, {"text", "Hello"}, {"fill", true}, {"place", 0}}));
        QQuickWindow *window = railWindow();
        QVERIFY(!item(window, "propUp1")->isVisible());
        click(window, "prop1");
        QTRY_COMPARE(m_live->props()->upIds(), QStringList{id(1)});
        QTRY_VERIFY(item(window, "propUp1")->isVisible());
        QVERIFY(!item(window, "propUp0")->isVisible());
        click(window, "prop0");
        QTRY_COMPARE(m_live->props()->count(), 2);
        saveSnapshot(window, "rail-props-up");
        click(window, "prop1");
        QTRY_COMPARE(m_live->props()->upIds(), QStringList{id(0)});

        // The live keys still work after a click in the rail.
        QTest::keyClick(window, Qt::Key_Right);
        QTRY_COMPARE(m_live->slideIndex(), 1);
        QCOMPARE(m_live->props()->count(), 1);
    }

    // The rail's live picture draws the props, and the cover hides them there too.
    void theRailsLivePictureShowsAPropThatIsUp()
    {
        const QString asset = importLogo();
        QVERIFY(m_props->add({{"name", "Logo"}, {"picture", true}, {"media", asset}, {"place", 4}, {"size", 0.4}}));
        QQuickWindow *window = railWindow();
        const QQuickItem *preview = item(window, "audiencePreview");
        const auto center = [window, preview] {
            const QPointF at = preview->mapToScene(QPointF(preview->width() / 2, preview->height() / 2));
            return window->grabWindow().pixelColor((at * window->devicePixelRatio()).toPoint());
        };
        m_live->clearText();
        QVERIFY(center() != QColor("#3388FF"));
        m_live->props()->toggle(m_props->props()[0].id);
        QTRY_COMPARE(center(), QColor("#3388FF"));
        m_live->goToBlack();
        QTRY_COMPARE(center(), QColor(Qt::black));
        m_live->clearAll();
        QTRY_VERIFY(!findItem(item(window, "audiencePreview"), "propsLayer"));
    }

    // With every layer cleared, a prop still counts as something to clear.
    void theRailClearsTheProps()
    {
        QVERIFY(m_props->add({{"name", "Giving"}, {"text", "Text GIVE"}}));
        QQuickWindow *window = railWindow();
        QQuickItem *clearProps = item(window, "clearPropsButton"), *clearAll = item(window, "clearAllButton");
        m_live->clearAll();
        QTRY_VERIFY(!clearAll->property("layerActive").toBool());
        QVERIFY(!clearProps->property("layerActive").toBool());
        m_live->props()->toggle(m_props->props()[0].id);
        QTRY_VERIFY(clearProps->property("layerActive").toBool());
        QVERIFY(clearAll->property("layerActive").toBool());
        QVERIFY(window->property("anyLive").toBool());
        click(window, "clearPropsButton");
        QTRY_COMPARE(m_live->props()->count(), 0);

        m_live->props()->toggle(m_props->props()[0].id);
        QTest::keyClick(window, Qt::Key_Escape);
        QTRY_COMPARE(m_live->props()->count(), 0);
    }

    // The narrowest rail has room for the two buttons' words, lit or not.
    void theClearButtonsFitTheNarrowestRail()
    {
        QVERIFY(m_props->add({{"name", "Giving"}, {"text", "Text GIVE"}}));
        QQuickWindow *window = railWindow();
        QQuickItem *lowerThird = item(window, "clearLowerThirdButton"), *props = item(window, "clearPropsButton");
        QQuickItem *rail = lowerThird;
        while (rail && !QByteArray(rail->metaObject()->className()).startsWith("RightRail"))
            rail = rail->parentItem();
        QVERIFY(rail);
        QCOMPARE(rail->width(), 300.0);
        saveSnapshot(window, "rail-300-none");
        QVERIFY(QQmlProperty(rail, "SplitView.preferredWidth", qmlContext(rail)).write(250));
        QTRY_COMPARE(rail->width(), 250.0);
        saveSnapshot(window, "rail-250-none");
        for (const bool up : {false, true}) {
            if (up) {
                m_live->props()->toggle(m_props->props()[0].id);
                ServiceItem speaker;
                speaker.id = QUuid::createUuid();
                speaker.kind = ServiceItem::Kind::Text;
                speaker.title = "Speaker";
                speaker.body = "Jane Doe";
                speaker.overrides = {{"template", builtInLowerThirdTemplateId().toString(QUuid::WithoutBraces)}};
                QVERIFY(m_live->show(liveItem(speaker, std::nullopt, templateSet({}), {}), 0));
            }
            QTRY_COMPARE(props->property("layerActive").toBool(), up);
            QTRY_COMPARE(lowerThird->property("layerActive").toBool(), up);
            QTest::qWait(0);
            for (QQuickItem *button : {lowerThird, props}) {
                forEachItem(button, [button](QQuickItem *i) {
                    if (i->isVisible() && i->property("truncated").toBool())
                        QFAIL(qPrintable(button->objectName() + " is cut off"));
                });
            }
        }
        saveSnapshot(window, "rail-250-up");
    }

    void theDialogAddsATextProp()
    {
        QQuickWindow *window = railWindow();
        click(window, "addProp");
        QQuickItem *name = item(window, "propName");
        QTRY_VERIFY(name->hasActiveFocus());
        QVERIFY(!item(window, "propSave")->isEnabled());
        for (const char c : {'c', ' ', 'b'})   // the live keys, which type here
            QTest::keyClick(window, c);
        QCOMPARE(name->property("text").toString(), "c b");
        item(window, "propText")->setProperty("text", "Text GIVE\nto 12345");
        click(window, "propPlace1");
        click(window, "propFill");
        click(window, "propBold");
        QTRY_VERIFY(item(window, "propSave")->isEnabled());
        QTRY_VERIFY(findItem(item(window, "propPreview"), "propA"));
        saveSnapshot(window, "dialog-text");
        QCOMPARE(m_live->props()->count(), 0);
        QVERIFY(!m_live->textCleared());

        click(window, "propSave");
        QTRY_COMPARE(m_props->rowCount(), 1);
        QTRY_VERIFY(!dialogOpen(window));
        const Prop saved = m_props->props()[0];
        QCOMPARE(saved.name, "c b");
        QCOMPARE(saved.text, "Text GIVE\nto 12345");
        QCOMPARE(saved.place, PropPlace::Top);
        QVERIFY(saved.fill && saved.bold);
        QCOMPARE(m_live->props()->count(), 0);   // saving doesn't put it up
    }

    // An edit of a prop that's up reaches the audience only when it's saved.
    void theDialogEditsAPictureProp()
    {
        const QString asset = importLogo();
        QVERIFY(m_props->add({{"name", "Logo"}, {"picture", true}, {"media", asset}}));
        m_live->props()->toggle(m_props->props()[0].id);
        QQuickWindow *window = railWindow();
        QTRY_VERIFY(item(window, "propThumbnail0")->isVisible());
        QVERIFY(pickFromMenu(window, 0, "propEdit"));
        QTRY_COMPARE(item(window, "propPictureName")->property("text").toString(), "Logo.png");
        QVERIFY(!item(window, "propText")->isVisible());
        click(window, "propPlace0");
        QTRY_VERIFY(findItem(item(window, "propPreview"), "propPicture")->width() > 0);
        saveSnapshot(window, "dialog-picture");
        QCOMPARE(m_live->props()->live()[0].prop.place, PropPlace::BottomRight);
        click(window, "propSave");
        QTRY_COMPARE(m_live->props()->live()[0].prop.place, PropPlace::TopLeft);
    }

    void theMenuMovesAndDeletes()
    {
        QVERIFY(m_props->add({{"name", "Giving"}, {"text", "Text GIVE"}}));
        QVERIFY(m_props->add({{"name", "Welcome"}, {"text", "Hello"}}));
        QQuickWindow *window = railWindow();
        QVERIFY(pickFromMenu(window, 1, "propUp"));
        QTRY_COMPARE(names(), (QStringList{"Welcome", "Giving"}));
        QVERIFY(pickFromMenu(window, 0, "propDown"));
        QTRY_COMPARE(names(), (QStringList{"Giving", "Welcome"}));
        QVERIFY(pickFromMenu(window, 0, "propDelete"));
        QTRY_COMPARE(names(), QStringList{"Welcome"});

        // One that's up asks first.
        m_live->props()->toggle(m_props->props()[0].id);
        QVERIFY(pickFromMenu(window, 0, "propDelete"));
        auto *dialog = window->findChild<QObject *>("propDeleteDialog");
        QTRY_VERIFY(dialog && dialog->property("opened").toBool());
        QVERIFY(dialog->property("title").toString().contains("Welcome"));
        QCOMPARE(m_props->rowCount(), 1);
        QVERIFY(QMetaObject::invokeMethod(dialog, "accept"));
        QTRY_COMPARE(m_props->rowCount(), 0);
        QCOMPARE(m_live->props()->count(), 0);
    }

    void aRowSaysWhyItsPictureDoesntShow()
    {
        QVERIFY(m_props->add({{"name", "Gone"}, {"picture", true}, {"media", QUuid::createUuid().toString()}}));
        m_live->props()->toggle(m_props->props()[0].id);
        QQuickWindow *window = railWindow();
        QTRY_VERIFY(item(window, "propNote0")->isVisible());
        QVERIFY(!item(window, "propNote0")->property("text").toString().isEmpty());
        QCOMPARE(item(window, "propUp0")->property("text").toString(), "Not showing");
    }

private:
    QStringList names() const
    {
        QStringList out;
        for (const Prop &p : m_props->props())
            out << p.name;
        return out;
    }
    QString id(int row) const { return m_props->data(m_props->index(row), Props::IdRole).toString(); }

    // Imports a blue disc on a transparent ground, and returns its id.
    QString importLogo()
    {
        QImage image(300, 200, QImage::Format_ARGB32);
        image.fill(Qt::transparent);
        for (int y = 0; y < 200; ++y) {
            for (int x = 0; x < 300; ++x) {
                if (QPointF(x - 150, y - 100).manhattanLength() < 95)
                    image.setPixelColor(x, y, QColor("#3388FF"));
            }
        }
        const QString file = m_dir.filePath("Logo.png");
        if (!image.save(file))
            qFatal("can't write a test picture");
        return importFile(file);
    }

    // The operator window with a 3-slide song live. It's tall enough for the whole rail.
    QQuickWindow *railWindow()
    {
        QQuickWindow *window = liveOperatorWindow();
        window->resize(1500, 1400);
        QTest::qWait(0);
        return window;
    }
    [[nodiscard]] bool pickFromMenu(QQuickWindow *window, int row, const QString &name) const
    {
        return pickFromRowMenu(window, "prop", m_props->rowCount(), row, name);
    }
    static void saveSnapshot(QQuickWindow *window, const QString &name)
    {
        const QString dir = qEnvironmentVariable("VISUALIS_SNAPSHOT_DIR");
        if (!dir.isEmpty()) {
            QTest::qWait(300);   // dialogs fade in
            window->grabWindow().save(dir + '/' + name + ".png");
        }
    }

    Props *m_props = nullptr;
};

QTEST_MAIN(PropsTest)
#include "tst_props.moc"
