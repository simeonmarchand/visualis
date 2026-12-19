# Glossary

Terms used across the code, issues, and plan. Plan sections are in `docs/DEVELOPMENT_PLAN.md`.

**LiveSlide**: a slide as it will show: its place in the song plus the layers it carries, each optional. A slide changes only the layers it carries: one with no content leaves the text up, one with no background leaves the background alone. Built by `liveItem()` and `liveSong()` (`core/live/liveitem.h`) for the outputs, the previews, and recovery alike.

**Content layer**: a slide's text layer: the template's regions with the item's and the slide's overrides applied, a presentation slide's image under them, and the transition it changes with. `Content` in `core/live/liveitem.h`.

**Region text**: a group's text for the template's regions other than its slides' own, as Qt StyledText: a scripture slide's reference and attribution, and its passage with markup. `Group::regionText` in `core/song/song.h`.

**Group list**: the church's list of group names, added in #429. Each entry has a color and a hot key. New groups with that name get the entry's color. While a song is live, pressing Shift plus the hot key jumps to that group. Users edit the list on the Groups page in Settings. A label matches the entry with the same kind and number. If no such entry exists, the label matches the entry with the same kind and no number. Matching works in any language, so "Spanish - Chorus" takes Chorus's key. Before #429, its key was S. A label with no matching entry keeps its first letter as its key. Only song groups show their key on the grid's tiles. Existing songs keep their colors. `GroupList` and `GroupMatcher` are defined in `core/song/grouplist.h`. `GroupLibrary`, defined in `app/library/grouplibrary.h`, stores the list in the library.

**Reading**: a scripture item in a service: its reference as written in `body`, and its passage. `ServiceList::addScripture` adds one; `PassageEditor` (`app/scripture/passageeditor.h`) edits it in Edit and Reflow.

**Item passage**: the data a reading keeps besides its reference. It holds the reading's translations, layout, pasted text, the slide breaks the operator moved, and its reference template (#417). The reference template is the template whose `reference` region draws the reading's reference. The item passage is stored in `ServiceItem::passage`. Code reads and writes it only through `core/scripture/itempassage.h`, which documents the keys.

**Expansion**: turning a scripture item into a Song before `liveItem` runs: the passage looked up, split into slides, one group per slide. The journal keeps that Song, so recovery needs no lookup. `expandScripture` in `core/scripture/expansion.h`.

**Passage lookup**: Search can send a passage live without adding it to a service (#416). The passage goes live as a reading that belongs to no service, so it expands and recovers the same way a service reading does. Next stops at the end of the passage. When the search box is empty, search lists the 20 most recent lookups. The code is `PassageLookup` in `app/scripture/passagelookup.h`.

**Override**: a stored partial set of template properties, on a service item or a slide. An overridden property sticks and everything else follows the template. Written only through `core/template/overrides.h`, which documents the format.

**Media snapshot**: the library's assets and media folder as a value, safe to read on any thread. `MediaSnapshot` in `core/media/mediaresolve.h`.

**Media check**: the quick, show-time check that an asset's file is there (`checkMedia`).

**Media verification**: the full preflight check: the media check plus hash and decode (`verifyMedia`).

**Preflight**: every asset a service will show, verified on a worker before the service so a missing or damaged file shows as a warning on its item, not on Sunday (#100). `core/live/preflight.h`.

**Backup**: a copy of the library that Visualis writes to the folder the church picks in the Backup tab of Settings. Issue #350 tracks this feature. Each backup is a dated folder inside "Visualis Backups" that holds a `library.sqlite` snapshot and a manifest of the media files the library needs. Visualis copies each media file once into a `media/` folder that all backups share, so a new backup copies only the files that are not there yet. Each backup records the id of the library it came from, and the library's settings store that id. Visualis keeps the newest N backups of each library. The church can run a backup by hand or schedule one daily or weekly, and a scheduled backup runs only while Visualis is open. A scheduled backup waits while a slide or background is on an output. `backUpLibrary` in `core/library/backup.h` makes the backup, and `LibraryBackup` in `app/library/librarybackup.h` runs it on a worker thread. Issue #351 covers restoring.

**Search folders**: folders on this Mac that the user picks in the General section of Settings. When a library file is missing, the app looks in these folders for a file with the same name. The search runs after the preflight, or when the user clicks Search now. The app uses a found file only when its SHA-256 matches the asset's SHA-256 (#421). The code is `MissingMediaSearch` in `app/library/missingmediasearch.h`.

**Background layer**: the live asset id, whether it's cleared, and the transition it arrived with. `BackgroundLayer` in `core/live/liveitem.h`; outputs are views of it.

**Operator transition**: the transition that the operator sets for the text layer or the background layer in the bottom bar of Show mode (#414). While an operator transition is set, it replaces the slide and template transitions for everything that goes on or off that layer. The slide and template transitions do not change, so setting the layer back to Template restores them. An operator transition is not an override in the sense defined above. Nothing saves it, and the app starts with no operator transition set. `LiveState::setOperatorTransition` in `core/live/livestate.h` sets it.

**Presentation**: a deck stored as rendered slides (#345). It can also come from a PDF (#344) or a folder of PNG or JPEG slide images (#515). Each slide has one PNG in `media/`, named by its hash. Each slide also has the deck's speaker notes for that slide (#346). The library stores presentations in the `presentation` and `presentation_slide` tables. A presentation can't be edited. To change one, the pastor edits the deck and the operator imports it again. Each presentation stores a `DeckStamp`, which holds the deck's size and modified time when it was converted. The service list marks an item when its deck's size or modified time no longer matches the `DeckStamp` (#347). `DeckWatch` in `app/library/deckwatch.h` checks the decks of the open service on a background thread, not the GUI thread. The item's menu has a re-import action that converts the deck again and keeps the item, its position in the service list, and its settings. The type is `Presentation` in `core/presentation/presentation.h`.

**Presentation item**: a service item that shows a presentation. Its kind is `ServiceItem::Kind::Presentation`, and its `ref` is the presentation. Like a reading, it expands into a Song before `liveItem` runs. `presentationSong` does the expansion. It makes one blank Song slide for each presentation slide and sets that slide's notes as the Song slide's `notes` override, so the stage display shows them. The item then steps through its slides like a song, and the content layer shows each slide's image. `DeckImporter` in `app/deck/deckimporter.h` converts a deck and adds a presentation item.

**Media item**: a service item showing a media asset (`ServiceItem::Kind::Media`, `ref` = the asset). It goes live as one slide that carries the asset as its background and no content, so the text on screen stays.

**Service default background**: the background a service fills an empty layer with when a slide carries none (`Service::defaultBackground`). It never replaces a background that's up or cleared.

**Output off**: an output that the operator turned off (#422). Its window stays on its display and shows black, so the display never shows the desktop. The setting applies per output and lasts for the session only. `OutputController::turnedOff` stores it, and the live state does not. Go to black (#360) is different because it is a live-state command.

**Cover**: The cover puts black or the church logo over every layer of the audience output. It comes from #360, go to black and go to logo. The cover is live state, stored in `LiveState::cover`. The layers keep changing under it. A second press or any slide taken live removes it. The church logo is an image asset stored in the library setting `church_logo` through `ChurchLogo`. The stage display ignores the cover.

**Background player**: the app module that plays the background layer through the video or still adapter, in two slots so a fade can overlap them. `BackgroundPlayer` in `app/background/`.

**Fixed text**: a box that shows text saved in its template instead of text from a live source or the slide. Every slide shows the same text unless the slide sets its own text, as described below. Examples are a stage's "NEXT" label (#395) and a box added to a lyrics template (#397). Its source is `RegionSource::FixedText`, stored as `"fixed_text"`. Its text is `TextRegion::text`, stored in the region's `"text"` key. Users edit the text in Theme mode's box controls. In a lyrics or scripture template, a user can set a slide's own text for the box in Edit mode (#504). Edit mode stores that text in the slide's override. The slide's text replaces the template's text on that slide only. The text is stored under the box's id, so it shows in any added box with that id in the song's template, such as another template's box or a new box that reuses a removed box's id.

**MIDI input**: a MIDI source that Visualis can listen to for cues. It can be Playback, a USB MIDI interface, an IAC bus, or the Visualis virtual destination (#380). Visualis keys each input by its name, so it finds a picked input again after the input disconnects or its app restarts. The operator picks inputs on the MIDI page in Settings, and Visualis saves the pick per computer. `MidiInputs` in `app/midi/midiinputs.h` keeps the pick. It emits each message from a picked input as a `MidiMessage`, defined in `core/midi/midimessage.h`, which carries the time the message arrived.

**Virtual destination**: the MIDI destination named "Visualis" that Visualis creates while it runs. Playback or Ableton can send cues to it by name without an IAC bus. Visualis lists it as a MIDI input. Like the IAC bus, it is on until the operator turns it off.

**Mapping profile**: a named table that maps keys and MIDI messages to operator commands (#381). A row is either a key or a MIDI message. A MIDI row has a message type, a channel and a number. The type is Note On, Program Change or Control Change. The channel can be a single channel or any channel. A MIDI row can take its command's number from the message. That number can be the note number, the program number or a control change's value. A row can also take the item from the note and the slide from the velocity, as ProPresenter's slide controls do. The library keeps every profile. The first profile, "Default", has the keys Visualis always had. Each computer picks the profile it uses, as it picks its MIDI inputs. `core/input/mappingprofile.h` defines `MappingProfile`. `InputMappings` in `app/input/inputmappings.h` stores the profiles and runs MIDI cues. Users edit profiles on the Mappings page in Settings.
