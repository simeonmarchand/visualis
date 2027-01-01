# Visualis core: data model, parsing, storage. Qt Core and Qt SQL only, no UI, so it's
# testable on its own.
qt_add_library(visualis_core STATIC
    library/library.h library/library.cpp
    library/backup.h library/backup.cpp
    library/libraryexport.h library/libraryexport.cpp
    library/itemexport.h library/itemexport.cpp
    library/libraryimport.h library/libraryimport.cpp
    library/libraryfiles.h library/libraryfiles.cpp
    library/rotatinglog.h library/rotatinglog.cpp
    library/searchtext.h library/searchtext.cpp
    library/fileswap.h library/fileswap.cpp
    library/hexcolor.h library/hexcolor.cpp
    library/edithistory.h
    song/song.h song/song.cpp
    song/labels.h song/labels.cpp
    song/grouplist.h song/grouplist.cpp
    song/lyricspaste.h song/lyricspaste.cpp
    song/slidelist.h song/slidelist.cpp
    song/songlimits.h song/songlimits.cpp
    song/songmatch.h song/songmatch.cpp
    song/songimport.h song/songimport.cpp
    song/songjson.h song/songjson.cpp
    song/songtext.h song/songtext.cpp
    import/protobuf.h import/protobuf.cpp
    import/rtf.h import/rtf.cpp
    import/propresenter.h import/propresenter.cpp
    deck/converterfinder.h deck/converterfinder.cpp
    deck/deckconvert.h deck/deckconvert.cpp
    deck/deckfonts.h deck/deckfonts.cpp
    deck/decknotes.h deck/decknotes.cpp
    deck/pptxpackage.h deck/pptxpackage.cpp
    deck/process.h deck/process.cpp
    deck/slideimages.h deck/slideimages.cpp
    deck/slidemacro.h deck/slidemacro.cpp
    deck/zipreader.h deck/zipreader.cpp
    song/songstore.h song/songstore.cpp
    template/overrides.h template/overrides.cpp
    template/boxgeometry.h template/boxgeometry.cpp
    template/boxcopy.h template/boxcopy.cpp
    template/template.h template/template.cpp
    template/templatejson.h template/templatejson.cpp
    template/templatestore.h template/templatestore.cpp
    live/liveitem.h live/liveitem.cpp
    live/livestate.h live/livestate.cpp live/livelookahead.cpp live/livebatch.cpp
    live/slidechange.h live/slidechange.cpp
    live/savedlist.h live/savedliststore.h
    live/slidelabel.h live/slidelabel.cpp
    live/macro.h live/macro.cpp
    live/prop.h live/prop.cpp
    live/propstate.h live/propstate.cpp
    live/stagemessage.h live/stagemessage.cpp
    live/stagemessagestate.h live/stagemessagestate.cpp
    live/stagetimer.h live/stagetimer.cpp
    live/stagetimerstate.h live/stagetimerstate.cpp
    live/itemtiming.h live/itemtiming.cpp
    live/songusage.h live/songusage.cpp
    live/rendereditem.h live/rendereditem.cpp
    live/slidepictures.h live/slidepictures.cpp
    live/songusagereport.h live/songusagereport.cpp
    live/songusagestore.h live/songusagestore.cpp
    live/commands.h live/commands.cpp
    live/livejournal.h live/livejournal.cpp
    live/preflight.h live/preflight.cpp
    live/preservicecheck.h live/preservicecheck.cpp
    live/wordlist.h
    midi/midimessage.h midi/midimessage.cpp
    input/mappingprofile.h input/mappingprofile.cpp
    media/backgroundref.cpp
    media/backgroundref.h
    media/mediaasset.h
    media/mediafiles.cpp
    media/mediafiles.h
    media/mediajson.cpp
    media/mediajson.h
    media/mediaplaylist.cpp
    media/mediaplaylist.h
    media/mediasequence.cpp
    media/mediasequence.h
    media/mediaresolve.cpp
    media/mediaresolve.h
    media/mediasearch.cpp
    media/mediasearch.h
    media/medialimits.h
    media/mediastore.cpp
    media/mediastore.h
    presentation/presentation.h
    presentation/decksource.h presentation/decksource.cpp
    presentation/presentationstore.h presentation/presentationstore.cpp
    presentation/presentationjson.h presentation/presentationjson.cpp
    presentation/presentationsong.h presentation/presentationsong.cpp
    service/service.h service/service.cpp
    service/slideadvance.h service/slideadvance.cpp
    service/servicestore.h service/servicestore.cpp
    service/servicejson.h service/servicejson.cpp
    service/servicetotals.h service/servicetotals.cpp
    service/itemorder.h service/itemorder.cpp
    print/printsheet.h print/printsheet.cpp
    pco/pcoauth.h pco/pcoauth.cpp
    pco/pcotypes.h
    pco/pcojson.h pco/pcojson.cpp
    pco/planimport.h pco/planimport.cpp
    pco/itemlink.h
    pco/itemmedia.h pco/itemmedia.cpp
    pco/reimport.h pco/reimport.cpp
    pco/reimportproposal.h pco/reimportproposal.cpp
    pco/songlink.h pco/songlink.cpp
    text/htmltext.h text/htmltext.cpp
    scripture/books.h scripture/books.cpp
    scripture/reference.h scripture/reference.cpp
    scripture/usfx.h scripture/usfx.cpp
    scripture/biblefile.h scripture/biblefile.cpp
    scripture/apibible.h scripture/apibible.cpp
    scripture/apibibletext.h scripture/apibibletext.cpp
    scripture/versesource.h
    scripture/rangebounds.h scripture/rangebounds.cpp
    scripture/bundledsource.h scripture/bundledsource.cpp
    scripture/biblesource.h scripture/biblesource.cpp
    scripture/passage.h scripture/passage.cpp
    scripture/passagepaste.h scripture/passagepaste.cpp
    scripture/pastedsource.h scripture/pastedsource.cpp
    scripture/expansion.h scripture/expansion.cpp
    scripture/pairing.h scripture/pairing.cpp
    scripture/itempassage.h scripture/itempassage.cpp
    scripture/translationstore.h scripture/translationstore.cpp
    scripture/apibiblechoice.h scripture/apibiblechoice.cpp
    scripture/installedbibles.h scripture/installedbibles.cpp
    output/displaykeys.h
    output/displayplacement.h output/displayplacement.cpp
    output/displaysettle.h output/displaysettle.cpp
    output/frametally.h output/frametally.cpp
    video/framewatchdog.h video/framewatchdog.cpp
)
target_include_directories(visualis_core PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(visualis_core PUBLIC Qt6::Core Qt6::Sql)
# deck/zipreader.cpp inflates .pptx parts with zlib and caps their inflated size (#488).
find_package(ZLIB REQUIRED)
target_link_libraries(visualis_core PRIVATE ZLIB::ZLIB)
