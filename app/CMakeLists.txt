set_source_files_properties(
    qml/components/Theme.qml
    qml/components/Icons.qml
    qml/components/OpenDialogs.qml
    qml/components/RightClick.qml
    PROPERTIES QT_QML_SINGLETON_TYPE TRUE
)

# The UI is a QML module library so tests can load it without the app executable.
qt_add_library(visualis_ui STATIC)
qt_add_qml_module(visualis_ui
    URI Visualis.Ui
    VERSION 1.0
    # Qt's QML tooling (qmllint) expects the build folder to match the module name.
    OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/qml/Visualis/Ui
    QML_FILES
        qml/components/Theme.qml
        qml/components/Icons.qml
        qml/components/VIcon.qml
        qml/components/VTooltip.qml
        qml/components/VButton.qml
        qml/components/VIconButton.qml
        qml/components/VSegmentedControl.qml
        qml/components/VSearchField.qml
        qml/components/VTextField.qml
        qml/components/VScrollBar.qml
        qml/components/VSplitHandle.qml
        qml/components/VSectionHeader.qml
        qml/components/VBadge.qml
        qml/components/VCallout.qml
        qml/components/VListRowBackground.qml
        qml/components/VObjectsHeader.qml
        qml/components/VObjectRow.qml
        qml/components/VInspectorRow.qml
        qml/components/VStepper.qml
        qml/components/VLengthField.qml
        qml/components/VSlider.qml
        qml/components/VCheckBox.qml
        qml/components/VRadioButton.qml
        qml/components/VToggleIndicator.qml
        qml/components/VColorSwatch.qml
        qml/components/VComboBox.qml
        qml/components/OpenDialogs.qml
        qml/components/CountsAsOpen.qml
        qml/components/DeleteShortcut.qml
        qml/components/SecondClickGuard.qml
        qml/components/VDialog.qml
        qml/components/VDialogFooter.qml
        qml/components/VColorDialog.qml
        qml/components/RightClick.qml
        qml/components/MenuMark.qml
        qml/components/MenuTarget.qml
        qml/components/MenuRow.qml
        qml/components/CopyMenu.qml
        qml/components/CopyTarget.qml
        qml/components/VMenu.qml
        qml/components/VMenuItem.qml
        qml/components/VMenuSeparator.qml
        qml/components/TextMenu.qml
        qml/components/TextMenuTarget.qml
        qml/Main.qml
        qml/ArrangementBar.qml
        qml/OutputWindow.qml
        qml/OutputPicture.qml
        qml/OutputMask.qml
        qml/OutputMaskControls.qml
        qml/PerformancePanel.qml
        qml/OutputInWindow.qml
        qml/OutputsInWindows.qml
        qml/LivestreamDisplay.qml
        qml/LiveCover.qml
        qml/PropsLayer.qml
        qml/PropView.qml
        qml/AudienceLyrics.qml
        qml/BoxShape.qml
        qml/ListMarkers.qml
        qml/ScrollingText.qml
        qml/ScrollClock.qml
        qml/TypedListMarkers.qml
        qml/RegionBox.qml
        qml/ShadowEffect.qml
        qml/BackgroundNext.qml
        qml/BackgroundPicker.qml
        qml/BackgroundTransport.qml
        qml/BackgroundView.qml
        qml/FittedStageView.qml
        qml/ShapedArea.qml
        qml/StageDisplay.qml
        qml/StageRegions.qml
        qml/StageView.qml
        qml/SlideImage.qml
        qml/OutputSettings.qml
        qml/StageList.qml
        qml/StageRow.qml
        qml/StageRowText.qml
        qml/MacroList.qml
        qml/MacroDialog.qml
        qml/CommandArgumentField.qml
        qml/PropList.qml
        qml/PropDialog.qml
        qml/StageMessageList.qml
        qml/StageMessageDialog.qml
        qml/StageMessageStrip.qml
        qml/StageTimerList.qml
        qml/StageTimerDialog.qml
        qml/StageTimerStrip.qml
        qml/SlideTimerRow.qml
        qml/StageTimerReading.qml
        qml/SideWindow.qml
        qml/SettingsWindow.qml
        qml/AppMenuBar.qml
        qml/AboutDialog.qml
        qml/ConverterDialog.qml
        qml/PlanningCenterPane.qml
        qml/BiblesPane.qml
        qml/InstallTranslationDialog.qml
        qml/ChooseBiblesDialog.qml
        qml/RemoveTranslationDialog.qml
        qml/DisplaysPane.qml
        qml/OutputDisplayChoice.qml
        qml/MidiPane.qml
        qml/MappingsPane.qml
        qml/KeyCaptureButton.qml
        qml/GeneralPane.qml
        qml/BackupPane.qml
        qml/GroupsPane.qml
        qml/SlideLabelsPane.qml
        qml/PlanPickerDialog.qml
        qml/PreserviceCallout.qml
        qml/PreserviceDialog.qml
        qml/ReimportDialog.qml
        qml/SongListPane.qml
        qml/SongPicker.qml
        qml/SongRow.qml
        qml/ServiceDropArea.qml
        qml/ServiceMenu.qml
        qml/ServicePane.qml
        qml/ItemActions.qml
        qml/ItemMenu.qml
        qml/ResolveMenu.qml
        qml/HeaderMenu.qml
        qml/AddItemMenu.qml
        qml/NewServiceMenu.qml
        qml/OpenServiceMenu.qml
        qml/ItemTemplateMenu.qml
        qml/ItemReferenceMenu.qml
        qml/LengthDialog.qml
        qml/PlannedLengthDialog.qml
        qml/SlideTimeDialog.qml
        qml/SlideTimeItem.qml
        qml/SlideTimerDialog.qml
        qml/ChoiceMenu.qml
        qml/TemplateChoiceMenu.qml
        qml/DeckImportStatus.qml
        qml/ReportLine.qml
        qml/ServiceReportLine.qml
        qml/NameDialog.qml
        qml/AddReadingDialog.qml
        qml/ConfirmDialog.qml
        qml/HeldTypingDialog.qml
        qml/DeleteConfirm.qml
        qml/StartOverDialog.qml
        qml/LiveQuestionDialog.qml
        qml/OutputOffDialog.qml
        qml/ArrangementDeleteDialog.qml
        qml/ArrangementBarMenu.qml
        qml/ArrangementGroupMenu.qml
        qml/ArrangementStepMenu.qml
        qml/ArrangementDefaultDialog.qml
        qml/AirEditDialog.qml
        qml/UndoDialog.qml
        qml/PasteSongDialog.qml
        qml/PastePassageDialog.qml
        qml/ImportReportDialog.qml
        qml/ExportDialog.qml
        qml/SlideExportCanvas.qml
        qml/PrintDialog.qml
        qml/SongUsageDialog.qml
        qml/ImportLibraryDialog.qml
        qml/FirstRunDialog.qml
        qml/MediaDeleteDialog.qml
        qml/UsageCallout.qml
        qml/ReadProblemCallout.qml
        qml/PresentationDeleteDialog.qml
        qml/SongDeleteDialog.qml
        qml/LibraryDrag.qml
        qml/LibraryEmptyState.qml
        qml/LibraryTile.qml
        qml/MediaDrag.qml
        qml/PresentationDrag.qml
        qml/SongDrag.qml
        qml/MediaPane.qml
        qml/MediaTile.qml
        qml/MediaTileMenu.qml
        qml/MediaPlaylistBar.qml
        qml/StillLengthDialog.qml
        qml/AddToPlaylistMenu.qml
        qml/PresentationsPane.qml
        qml/PercentField.qml
        qml/RegionFrameOverlay.qml
        qml/CanvasBoxMenus.qml
        qml/AlignMenu.qml
        qml/SlideBoxMenu.qml
        qml/TemplateBoxMenu.qml
        qml/SlideSurfaceMenu.qml
        qml/TemplateSurfaceMenu.qml
        qml/AddBoxMenu.qml
        qml/PasteBoxItem.qml
        qml/BoxStylePanel.qml
        qml/CollapsibleHeader.qml
        qml/ShadowSection.qml
        qml/TextStylePanel.qml
        qml/CanvasRuler.qml
        qml/EditorCanvas.qml
        qml/EditorSplit.qml
        qml/InspectorDrawer.qml
        qml/InspectorFrame.qml
        qml/SlideGrid.qml
        qml/SlideCanvas.qml
        qml/SlideEditorShell.qml
        qml/SlideInspector.qml
        qml/SlideHeaderRow.qml
        qml/LiveBadge.qml
        qml/CutTextBadge.qml
        qml/InCloudMark.qml
        qml/IconChip.qml
        qml/OnScreenBar.qml
        qml/SlideLabelChip.qml
        qml/SlideLabelMenu.qml
        qml/SlideMacroBadge.qml
        qml/SlideMacroMenu.qml
        qml/SlideStrip.qml
        qml/SlideTile.qml
        qml/ShowSlideMenu.qml
        qml/EditTarget.qml
        qml/PickedSlide.qml
        qml/PickedBox.qml
        qml/QuickEditPopup.qml
        qml/ThumbnailSizeControl.qml
        qml/ThumbnailSizeItem.qml
        qml/SongDocumentPanel.qml
        qml/PassageDocumentPanel.qml
        qml/SongPreview.qml
        qml/SongSessionView.qml
        qml/TransitionControls.qml
        qml/Banners.qml
        qml/ExportBanner.qml
        qml/EditView.qml
        qml/ItemHeaderRow.qml
        qml/ReflowView.qml
        qml/RightRail.qml
        qml/LayerClearPill.qml
        qml/ButtonItem.qml
        qml/ChoiceItems.qml
        qml/SearchPanel.qml
        qml/TranslationChips.qml
        qml/ServiceGridView.qml
        qml/ServiceSlideRow.qml
        qml/ShowView.qml
        qml/Sidebar.qml
        qml/SourceList.qml
        qml/TemplateCanvas.qml
        qml/TemplateInspector.qml
        qml/TemplateList.qml
        qml/TemplateObjectsList.qml
        qml/ThemeView.qml
        qml/Toolbar.qml
    SOURCES
        output/outputcontroller.h output/outputcontroller.cpp
        output/platformdisplay.h
        output/latencyprobe.h output/latencyprobe.cpp
        output/previewlayout.h output/previewlayout.cpp
        output/stagelayout.h output/stagelayout.cpp
        output/stagestatus.h output/stagestatus.cpp
        output/livestreamlook.h output/livestreamlook.cpp
        output/outputmasks.h output/outputmasks.cpp
        output/outputcontent.h output/outputcontent.cpp
        output/regionlayout.h output/regionlayout.cpp
        output/textlist.h output/textlist.cpp
        output/scrollline.h output/scrollline.cpp
        output/lineplacement.h output/lineplacement.cpp
        output/regionfit.h output/regionfit.cpp
        output/propbox.h output/propbox.cpp
        output/testpattern.h output/testpattern.cpp
        output/testpatternitem.h output/testpatternitem.cpp
        output/airquestions.h output/airquestions.cpp
        output/performancestats.h output/performancestats.cpp
        video/videoengine.h video/videoengine.cpp
        video/videoplayer.h video/videoplayer.cpp
        background/backgroundplayer.h background/backgroundplayer.cpp
        background/backgroundsequence.h background/backgroundsequence.cpp
        background/backgroundsource.h background/backgroundsource.cpp
        live/livestateqml.h
        live/livemark.h live/livemark.cpp
        live/cuttext.h live/cuttext.cpp
        live/airguard.h live/airguard.cpp
        live/livedocument.h live/livedocument.cpp
        live/livetemplates.h live/livetemplates.cpp
        live/audienceview.h live/audienceview.cpp
        live/commandsqml.h live/commandsqml.cpp
        live/savedlistmodel.h live/savedlistmodel.cpp
        live/stagemessages.h live/stagemessages.cpp
        live/macros.h live/macros.cpp
        live/commanditems.h live/commanditems.cpp
        live/props.h live/props.cpp
        live/stagetimers.h live/stagetimers.cpp
        live/slidetimer.h live/slidetimer.cpp
        live/countdown.h live/countdown.cpp
        live/textscroll.h live/textscroll.cpp
        live/slidelabels.h live/slidelabels.cpp
        live/plancomparison.h live/plancomparison.cpp
        live/preservicecheckqml.h live/preservicecheckqml.cpp
        live/recovery.h live/recovery.cpp
        live/songusagerecorder.h live/songusagerecorder.cpp
        live/awakeclock.h live/awakeclock.cpp
        live/applog.h live/applog.cpp
        live/reveallog.h
        pco/credentialstore.h pco/credentialstore.cpp
        pco/keychaincalls.h pco/keychaincalls.cpp
        pco/poolcall.h
        pco/planningcenter.h pco/planningcenter.cpp
        pco/pcoclient.h pco/pcoclient.cpp
        pco/planimporter.h pco/planimporter.cpp
        deck/convertercheck.h deck/convertercheck.cpp
        deck/deckimport.h deck/deckimport.cpp
        deck/deckimporter.h deck/deckimporter.cpp
        deck/deckreport.h deck/deckreport.cpp
        deck/installedfonts.h
        deck/pdfpages.h
        scripture/layouttextmeasure.h scripture/layouttextmeasure.cpp
        scripture/biblekeys.h scripture/biblekeys.cpp
        scripture/apibibleclient.h scripture/apibibleclient.cpp
        scripture/apibiblestore.h scripture/apibiblestore.cpp
        scripture/apibibles.h scripture/apibibles.cpp
        scripture/apibiblechooser.h scripture/apibiblechooser.cpp
        scripture/biblelibrary.h scripture/biblelibrary.cpp
        scripture/bibleinstaller.h scripture/bibleinstaller.cpp
        scripture/scriptureexpander.h scripture/scriptureexpander.cpp
        scripture/passagepastepreview.h scripture/passagepastepreview.cpp
        scripture/passageeditor.h scripture/passageeditor.cpp
        scripture/passagelookup.h scripture/passagelookup.cpp
        scripture/passagequery.h scripture/passagequery.cpp
        library/arrangementeditor.h library/arrangementeditor.cpp
        library/boxplacement.h
        library/cclilicense.h library/cclilicense.cpp
        library/churchlogo.h library/churchlogo.cpp
        library/deckwatch.h library/deckwatch.cpp
        library/diskio.h
        library/globalsearch.cpp
        library/globalsearch.h
        library/grouplibrary.h library/grouplibrary.cpp
        library/guardedsetting.h library/guardedsetting.cpp
        library/savedtext.h library/savedtext.cpp
        library/listdiff.h
        library/librarybackup.h library/librarybackup.cpp
        library/exportjob.h library/exportjob.cpp
        library/libraryexporter.h library/libraryexporter.cpp
        library/libraryimporter.h library/libraryimporter.cpp
        library/libraryworker.h library/libraryworker.cpp
        library/librarylocation.h library/librarylocation.cpp
        library/libraryrestore.h library/libraryrestore.cpp
        library/syncedfolder.h
        library/syncedfolderwarning.h library/syncedfolderwarning.cpp
        library/mediadownload.cpp
        library/mediadownload.h
        library/medialibrary.cpp
        library/medialibrary.h
        library/mediaplaylists.cpp
        library/mediaplaylists.h
        library/mediapreflight.cpp
        library/mediapreflight.h
        library/presentationlibrary.h library/presentationlibrary.cpp
        library/missingmediasearch.cpp
        library/missingmediasearch.h
        library/servicemediacheck.cpp
        library/servicemediacheck.h
        library/servicegridmodel.cpp
        library/servicegridmodel.h
        library/showselection.h library/showselection.cpp
        library/songlibrary.h library/songlibrary.cpp
        library/slidedrawer.h library/slidedrawer.cpp
        library/slideexporter.h library/slideexporter.cpp
        library/slidesession.h
        library/sheetpdf.h library/sheetpdf.cpp
        library/sheetprinter.h library/sheetprinter.cpp
        library/songeditor.h library/songeditor.cpp
        library/heldtyping.h library/heldtyping.cpp
        library/heldtypingfile.h library/heldtypingfile.cpp
        library/reflowtyping.h library/reflowtyping.cpp
        library/songusagereportqml.h library/songusagereportqml.cpp
        library/servicelist.h library/servicelist.cpp
        library/unsavedreferences.h library/unsavedreferences.cpp
        library/templateeditor.cpp
        library/templateeditor.h
        library/templatelibrary.cpp
        library/templatelibrary.h
        media/mediaprobe.cpp
        media/mediaprobe.h
        midi/midibackend.h midi/midibackend.cpp
        midi/midiinputs.h midi/midiinputs.cpp
        midi/midicuelog.h midi/midicuelog.cpp
        input/inputmappings.h input/inputmappings.cpp
        ui/clipboard.h ui/clipboard.cpp
        ui/deletekey.h ui/deletekey.cpp
        ui/fieldfocus.h ui/fieldfocus.cpp
        ui/mediapanesettings.h ui/mediapanesettings.cpp
        ui/rulerticks.h ui/rulerticks.cpp
        ui/secondclickfilter.h ui/secondclickfilter.cpp
        ui/servicegridsettings.h ui/servicegridsettings.cpp
        ui/slidepick.h ui/slidepick.cpp
        ui/settingssearch.h ui/settingssearch.cpp
        ui/textfieldclicks.h ui/textfieldclicks.cpp
        ui/viewsetting.h ui/viewsetting.cpp
)
# Embedded Controls configuration so both the Visualis executable and offscreen Qt tests
# deterministically run with the Basic style across macOS, Linux, and Windows.
qt_add_resources(visualis_ui "visualis_quickcontrols_conf"
    PREFIX "/"
    FILES qtquickcontrols2.conf
)

# The generated QML type registrations include headers by file name alone.
target_include_directories(visualis_ui PRIVATE ${CMAKE_CURRENT_SOURCE_DIR} ${CMAKE_CURRENT_SOURCE_DIR}/output
    ${CMAKE_CURRENT_SOURCE_DIR}/video ${CMAKE_CURRENT_SOURCE_DIR}/live
    ${CMAKE_CURRENT_SOURCE_DIR}/library ${CMAKE_CURRENT_SOURCE_DIR}/pco ${CMAKE_CURRENT_SOURCE_DIR}/deck ${CMAKE_CURRENT_SOURCE_DIR}/scripture
    ${CMAKE_CURRENT_SOURCE_DIR}/background ${CMAKE_CURRENT_SOURCE_DIR}/midi ${CMAKE_CURRENT_SOURCE_DIR}/input ${CMAKE_CURRENT_SOURCE_DIR}/ui)
# GuiPrivate for QRhi: the video hub's own GPU context (ADR 0001, kept in videoengine.cpp).
target_link_libraries(visualis_ui PRIVATE Qt6::Quick Qt6::QuickControls2 Qt6::Multimedia Qt6::Network Qt6::GuiPrivate visualis_core)
# A new stage box must say here whether it draws something live, or a test pattern would cover it
# without asking (#426).
if(NOT MSVC)
    set_source_files_properties(output/outputcontent.cpp PROPERTIES COMPILE_OPTIONS "-Werror=switch")
endif()
if(APPLE)
    enable_language(OBJCXX)
    find_package(Qt6 REQUIRED COMPONENTS Pdf)   # draws PDF pages (deck/pdfpages.h)
    target_link_libraries(visualis_ui PRIVATE Qt6::Pdf)
    target_sources(visualis_ui PRIVATE
        deck/installedfonts_mac.mm
        deck/pdfpages_qtpdf.cpp
        library/diskio_mac.cpp
        library/syncedfolder_mac.mm
        live/reveallog_mac.mm
        media/mediaprobe_mac.mm
        midi/midibackend_mac.mm
        output/platformdisplay_mac.mm
        pco/credentialstore_mac.cpp
        ui/sessionend_mac.mm
    )
    target_link_libraries(visualis_ui PRIVATE
        "-framework AVFoundation"
        "-framework AppKit"
        "-framework CoreGraphics"
        "-framework CoreMedia"
        "-framework CoreMIDI"
        "-framework CoreText"
        "-framework IOKit"
        "-framework Metal"
        "-framework Security"
        "-framework VideoToolbox"
    )
    # The probe hands AVFoundation objects between blocks; ARC keeps them alive.
    set_source_files_properties(media/mediaprobe_mac.mm PROPERTIES COMPILE_OPTIONS "-fobjc-arc")
else()
    target_sources(visualis_ui PRIVATE
        deck/installedfonts_other.cpp
        deck/pdfpages_other.cpp
        library/diskio_other.cpp
        library/syncedfolder_other.cpp
        live/reveallog_other.cpp
        media/mediaprobe_other.cpp
        midi/midibackend_other.cpp
        output/platformdisplay_other.cpp
        pco/credentialstore_other.cpp
        ui/sessionend_other.cpp
    )
endif()

# Rendered from assets/visualis-logo.svg; regenerate it when the logo changes.
set(VISUALIS_ICON ${CMAKE_CURRENT_SOURCE_DIR}/resources/Visualis.icns)
set_source_files_properties(${VISUALIS_ICON} PROPERTIES MACOSX_PACKAGE_LOCATION Resources)

# The bundled Bibles (docs/specs/phase-4-scripture.md 1.1): tools/bible-build turns the
# downloads from scripts/fetch-bibles.sh into bibles.sqlite in the bundle's Resources. Without
# the downloads the app still builds, and scripture lookups report the Bibles missing.
set(VISUALIS_BIBLE_DOWNLOADS "${CMAKE_SOURCE_DIR}/data/bibles" CACHE PATH "Where scripts/fetch-bibles.sh put the USFX files")
set(VISUALIS_BIBLES)
if(EXISTS "${VISUALIS_BIBLE_DOWNLOADS}/fetched.stamp")
    set(VISUALIS_BIBLES ${CMAKE_CURRENT_BINARY_DIR}/bibles.sqlite)
    add_custom_command(OUTPUT ${VISUALIS_BIBLES}
        COMMAND bible-build "${VISUALIS_BIBLE_DOWNLOADS}" "${VISUALIS_BIBLES}"
        DEPENDS bible-build "${VISUALIS_BIBLE_DOWNLOADS}/fetched.stamp"
        COMMENT "Building bibles.sqlite"
        VERBATIM)
    set_source_files_properties(${VISUALIS_BIBLES} PROPERTIES MACOSX_PACKAGE_LOCATION Resources)
else()
    # CI's Linux and Windows jobs only compile and never fetch them, so a warning there would
    # always show.
    if(APPLE)
        message(WARNING "Bundled Bibles: not built, so the app will have no Bibles. Run scripts/fetch-bibles.sh, then configure again.")
    else()
        message(STATUS "Bundled Bibles: not built. Run scripts/fetch-bibles.sh, then configure again.")
    endif()
endif()

qt_add_executable(Visualis MACOSX_BUNDLE WIN32 main.cpp ${VISUALIS_ICON} ${VISUALIS_BIBLES})
set_target_properties(Visualis PROPERTIES
    MACOSX_BUNDLE_GUI_IDENTIFIER org.visualis.Visualis
    MACOSX_BUNDLE_ICON_FILE Visualis.icns
    MACOSX_BUNDLE_BUNDLE_VERSION ${PROJECT_VERSION}
    MACOSX_BUNDLE_SHORT_VERSION_STRING ${PROJECT_VERSION}
)
target_link_libraries(Visualis PRIVATE Qt6::Quick Qt6::QuickControls2 Qt6::Multimedia visualis_ui visualis_uiplugin visualis_core)
target_compile_definitions(Visualis PRIVATE VISUALIS_VERSION="${PROJECT_VERSION}")
target_include_directories(Visualis PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
