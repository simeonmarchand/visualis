# Visualis: Development Plan

Status: draft 5, 2026-12-14. The plan still sets direction and section numbers; progress is tracked in the GitHub milestones, one per phase.

Changes in draft 2: incorporated Simeon's answers to the open product decisions (section 8). macOS first with Windows and Linux as a plus, GPLv3 chosen, the church's translations recorded (KJV, NLT, CSB, NKJV, maybe ESV), PowerPoint conversion no longer assumes PowerPoint is installed, animations dropped, and lower thirds made configurable for the main screen, the livestream, or both.

Changes in draft 3: other churches may use the app (D8). Added section 7.5 on what that changes: Planning Center sign-in for many churches, per-church content licensing, signed downloads and updates, settings per church, and support. The first version still targets one church; the changes mostly add rules now so nothing has to be undone later.

Draft 4 adds the gaps found when Visualis was compared with ProPresenter screen by screen, using Simeon's screenshots (2026-12-10, #339). Each gap has an issue in a phase milestone, cited where the plan names it. Gaps in features already built refine 3.2 and the design sections they touch: 5.2, 5.4, 5.5, 5.6, and 5.8. Unstarted phases in section 4 gain the gaps that join their deliverables. New features go to 3.3. Exclusions stay in 3.4, which now names each one. The app still doesn't try to match ProPresenter feature for feature (section 1). The plan records the gaps so each one is planned or declined on purpose. Two decisions go to section 8: several libraries (D13, also noted in 5.9) and no separate Bible mode for now (D14).

Changes in draft 5 (2026-12-14, #511): recorded Simeon's v1 release-readiness scope decisions. Video playback includes a video's audio track with mute, volume and fade (#506). Pulled into v1: listing, reusing and deleting presentations in the library (#491), quick live scripture lookup without adding to a service (#416, updating D14), switching the active stage display's layout from the right rail (#396; multiple stage screens split to #510), editing text items after creation (#507), and a dedicated scripture section in Theme mode (#509). Confirmed v1 targets the church first (#359), church-Mac hardware checks and shadow services (#358) are decoupled from Phase 6, and Bible API translations (#208) wait on church API keys without blocking initial shadow runs.

Decisions move into `docs/adr/` (architecture decision records) as they are made.

Labels used in this document:

- **[Verified]**: checked against the cited official documentation on 2026-11-21.
- **[Third-party]**: from a non-official source; treat as likely but confirm.
- **[Unverified]**: an assumption or recollection that needs a prototype or doc check before relying on it.
- **[Assumption]**: a product assumption made so planning can proceed; listed in section 9 so it can be overturned.

---

## 1. Product goal and target users

**Goal.** A free, open-source desktop presentation app that runs a church's real Sunday workflow reliably, built first for one church and designed so other churches can install and use it: import the service order from Planning Center, show songs, scripture, sermon slides, and announcements on a main screen with lyric backgrounds, show a separate stage display, and follow MIDI cues from the band's playback rig. It does not try to match ProPresenter feature for feature. It runs alongside ProPresenter until it has earned trust.

**Target users.**

| User | What they need |
|---|---|
| Presentation operator (volunteer, often non-technical) | A clear service list, one obvious "next" action, no surprises during the service. |
| Service planner / worship leader | Songs and arrangements prepared in Planning Center show up correctly without retyping. |
| Developer/maintainer (solo, part-time) | A codebase that one person can understand, test, and fix on a Saturday night. |
| Musicians and pastor (indirect) | A stage display that shows current/next slide, clock, and notes. |
| Other churches' volunteers (after v1) | Install from a download, connect their own Planning Center and licenses, and get going from written docs without the developer's help. |

**Success measure for version 1:** the app runs three consecutive real Sunday services as the primary presentation system with ProPresenter on standby, and no failure is visible to the congregation.

**Success measure for a public release (after v1):** a second church installs it from the download page, connects its own Planning Center account, and runs a service using only the written documentation.

---

## 2. Workflows the application must support

Each workflow has an ID used later in the feature list and roadmap.

- **W1. Prepare service from Planning Center.** Operator picks a service type and a plan date. The app imports the ordered items (songs, headers, media, other items), their titles, and for songs the Planning Center song and arrangement identity. It shows the result as a service list.
- **W2. Match songs to the library.** Each imported song is matched to a library song, first by stored Planning Center song ID, then by CCLI number, then by fuzzy title. Unmatched items become visible **placeholders** that can be filled later (create a new song from pasted lyrics, link to an existing song, or leave as a blank slide). Re-importing the same plan updates order without destroying manual work.
- **W3. Edit songs and slides.** Edit lyrics by section (Verse 1, Chorus, Bridge), set the arrangement order (V1 C V2 C B C), split sections into slides, and preview the result in the assigned template.
- **W4. Edit templates (themes).** Define the text style (font, size, weight, color, shadow and outline), where each text box sits on the screen, the safe area, and the transitions (cut, fade, and others) for audience lyrics, scripture, lower thirds, and stage display. Change a template once and every song using it updates. A slide can override any of these for itself without changing the template (5.4).
- **W5. Show scripture.** Look up a passage (e.g. "John 3:16-18"), choose one or more translations, auto-split into slides by length, and show with reference and attribution.
- **W6. Import and show a sermon PowerPoint.** Import a `.pptx` received during the week (often late Saturday). It shows faithfully as slides on the audience screen and appears in the stage display with notes if available.
- **W7. Backgrounds.** Assign a still image or looping video background to a song, a section, or the whole service, or click a media item (motion or still) to put it up on its own. Lyrics change without restarting or glitching the background video. Slides are layered like a Photoshop file: a lyric slide that has no background of its own leaves the current background alone, so a motion clicked before a song keeps playing under every lyric slide (5.2).
- **W8. Live output.** Send the audience presentation to the main projector or TV and a different stage layout to the stage monitor, each fullscreen on its assigned display. Optionally show a lower third, routed per template to the main screen, the livestream output, or both.
- **W9. Operate the service.** Click slides, use the keyboard (arrows, space, number keys, clear shortcuts) and a presentation clicker (which usually sends keystrokes). Clear text, clear background, go to black, and go to logo with one action each.
- **W10. MIDI automation.** Playback (MultiTracks) or Ableton Live sends MIDI cues over a virtual or hardware MIDI port. The app maps them to actions such as next slide, go to slide N of the current song, jump to a song section, select a service item, or clear. The operator can always override.
- **W11. Recover.** If the app crashes or a display disconnects, restart and return to the same service and slide within seconds, with outputs restored to the right screens.

---

## 3. Prioritized features

### 3.1 First technical prototypes (throwaway or near-throwaway spikes)

These exist to answer the risks in section 6. They are not features.

| ID | Prototype | Answers |
|---|---|---|
| P1 | **Output spike:** two fullscreen windows on two physical displays (audience and stage), a looping 1080p video background, lyrics text crossfading over it, operator window on the laptop screen. | Multi-display, video, compositing, GPU load, hot-plug behavior. Also the main input to the framework decision. |
| P2 | **MIDI spike:** list MIDI inputs, open a CoreMIDI virtual destination and the IAC bus, log Note On, Program Change, and CC messages from Ableton and Playback with timestamps. | MIDI reliability, latency, message types Playback actually sends. |
| P3 | **Planning Center spike:** CLI that authenticates with a Personal Access Token, lists service types and upcoming plans, and dumps one plan's items, songs, and arrangements to JSON. | What data is available, auth flow, rate limits. |
| P4 | **PowerPoint spike:** convert five real sermon decks to PNG per slide through LibreOffice headless on a Mac without PowerPoint, and compare against PDFs exported from PowerPoint. | PowerPoint fidelity and conversion time. |
| P5 | **Scripture data spike:** load one public-domain translation (WEB in USFM or USFX) into SQLite and resolve references, including ranges across chapters. | Scripture data model. |

### 3.2 Usable first version (v1: can run a real service)

- Song library with sections, arrangements, CCLI number, copyright line, and Planning Center link ID (W3), plus artist, album, publisher, year, and artwork (#403). New songs follow one church-wide list of group names, colors, and hot keys (#429).
- Planning Center plan import with song matching and placeholders; re-import that merges changes (W1, W2).
- Service list with headers, songs, scripture, PowerPoint, media, and blank/placeholder items. Headers have a color and settings (#412). The audience and stage outputs never show headers. Headers appear only as dividers in the service list and in Show mode (#498). Text items can be edited after creation (#507). The list shows each media item's duration, the service's item count, and the service's total media time, and the library shows its item count (#409) and lists imported presentations so they can be reused across services and deleted when unused (#491). The list marks services imported from Planning Center (#413).
- Template system with a small set of templates: lyrics, scripture, title, lower third, and stage (W4). Only text items use the title template (#363). Theme mode has a dedicated section for scripture templates (#509).
- Text slide editor: text boxes in a template, without free-form design tools. Any template can gain or lose regions, boxes have their own stroke and shadow, the canvas has rulers (#406), and edits can be undone (5.4).
- Transitions per layer, set in the template and overridable per slide or live by the operator, with more kinds than cut and fade (5.4).
- Scripture: KJV, BSB, WEB and LSV ship in the app. CSB, NLT and NKJV come from API.Bible with the church's own key (#208), and ESV comes later (#638). The operator can also paste passages (see 7.1). A service shows one translation by default, with side-by-side or alternating slides as an option (W5). The operator can look up a passage and take it live without adding it to a service, and the app keeps a lookup history (#416). The operator chooses the verse look and the reference look separately (#417).
- PowerPoint import as **non-editable rendered slides** through LibreOffice, plus direct PDF import, with speaker notes extracted for the stage display (W6). See 5.7.
- Layered slides: background, content (lyrics, scripture, slides), and lower third are separate layers. A slide changes only the layers it carries, and each layer can be cleared on its own (W7, 5.2).
- The app shows still, video, and solid-color backgrounds (#399), and each template can set its own background (#535). Video playback has play, pause, scrubbing, fade in, and fade out (#361). A video can loop or play once (#495). Each image or video can fill the output or show whole with black bars (#420). The operator can mute a video's audio track, set its volume, and fade it, for announcement and sermon videos (#506). Backgrounds stay on screen through slide changes (W7). The app searches operator-chosen folders for missing media before the operator has to relink it (#421).
- Audience output, one stage output, and a livestream output window (W8). One click or key turns each output on or off (#422).
- A stage display whose boxes draw every style their template sets, show the current and next slide as text or as images, look ahead across the whole service, and include a clock, notes, and fixed labels (5.5). The operator can switch the active stage display's layout from the right rail during a service (#396).
- Lower thirds that can be routed to the main screen, the livestream output, or both, chosen per template and overridable per item. The livestream output can show lower thirds over a solid key color or a transparent-style black background for the encoder (W8).
- Keyboard, mouse, and clicker control; clear layers; go to black and go to logo (W9, #360).
- MIDI input with a mapping table and a learn mode; mappings stored per profile (W10). The same table maps keyboard keys, so the operator can change shortcuts (#381).
- Autosave, crash recovery to the last live item, and display reassignment by saved display identity (W11).
- Manual and scheduled library backup to a folder. The File menu exports and imports the whole library with media (#352). One service, song, presentation or template can be exported with everything it needs (#430).
- Export the slides of a service, a song or a presentation as PNG pictures (#606). Each slide becomes one PNG with the same shape as the audience output. The operator window draws the slides out of sight, so an export changes nothing on the outputs.
- Print a service's order, with or without its words, and a song (#432). Visualis makes a PDF and opens it in the computer's PDF app, which prints it. Song credits and a reading's attribution are always printed with the words. Speaker notes, stage notes and Planning Center descriptions never are.
- Operator preview (current, next) and a "panic" clear-all.
- Show mode tiles look like the output. Media items show a thumbnail, duration, and play state, and slides show their background (#407). The service grid has list and text views and a thumbnail size slider (#410).
- Settings are searchable and show the library folder (#433).

### 3.3 Later features

These wait until v1 is done at the end of Phase 7, unless Simeon moves one earlier.

**Platforms, outputs, and integrations**
- Editable PowerPoint conversion for simple text-on-background slides.
- Windows and Linux builds that are tested and packaged (CI compile checks start earlier; see D1).
- Key-and-fill pair outputs for hardware switchers, beyond the v1 livestream window.
- NDI or Syphon output to streaming software. NDI SDK licensing needs to be checked before committing [Unverified].
- Multiple simultaneous audience outputs with different looks (e.g. a lobby screen; #375).
- More than one stage screen, each with its own layout switchable from the right rail (#510).
- Done early: performance statistics on every output, in Settings under Displays (#425). They show the frames drawn, the longest gap between frames, a video's frame rate and dropped frames, and the app's video memory.
- Done early: a window on the operator screen that shows an output (#424). It is an extra view of the output. The operator opens it in Settings, under Displays.
- Done early: test patterns for checking a projector's focus, color and edges, in Settings under Displays (#426).
- Planning Center write-back, such as marking items or uploading media, and webhook-driven auto-refresh.
- CCLI SongSelect import, which depends on partner access (see 7.1, #369).
- Planning Center OAuth sign-in for other churches (7.5).
- Public release work: signed installers, automatic update checks, a documentation site, and an issue tracker (7.5, #371).
- Remote control from a phone on the local network, and a stage view for musicians' phones or tablets. Both are web pages, because mobile apps are out of scope (3.4; #374).

**Running a service**
- Stage timers are done (#372). A timer counts down from a duration, counts down to a time of day, or counts up. The operator starts, pauses, restarts and clears timers from a saved list in the right rail. Only one timer can be up at a time, and the stage template's Timer box shows it.
- The stage can show how long the live service item has run against its planned length, such as `3:10 / 5:00` (#562). The planned length comes from Planning Center or from the operator. The time appears in the stage template's Item time box. The Default template doesn't have this box. Showing how far behind the whole service is running is not done.
- The stage can show how much is left of a video that plays once (#563). The time appears in the stage template's Video time left box. The Default template doesn't have this box.
- Stage messages such as "Wrap up" are done (#373). The operator shows and clears them from a saved list in the right rail. A message can include the clock and the stage timer in its text and can clear itself after a set time. The stage template's Message box sets its look.
- Props are done (#376). A prop is a picture or a few words that stay on the audience's screen over every slide. The operator puts props up and takes them off from a saved list in the right rail. Clear Props clears all of them. Announcement loops do not need their own layer, because slide timers (#377) and playlists that advance automatically (#574) cover them.
- Masks are done (#436). A mask keeps the edges of the audience output or the stage output black, for a screen that isn't a full rectangle. Its shape is a rectangle, a rounded rectangle or an ellipse. The operator sets how much the mask cuts off on each side in Settings, under Displays. A mask is a setting of the output, not a layer (5.2).
- Slide timers are done (#377). A service item can advance through its slides automatically, using one time for all of them. You can also give a single slide its own time (#602). The item stores that time, so this works for a deck's slides too. After the last slide it stays there, starts over or goes to the next item. The operator can pause it from the right rail, a mapped key, or a MIDI cue. You cannot yet keep one slide up until someone presses Next.
- Macros are done (#428). One click, one key or one MIDI cue runs up to 20 saved commands in order. The outputs draw only the final result. No macro step is a toggle. A slide in a service can also run a macro when the slide goes live (#604). The service item stores that choice, the same way it stores a slide's own time.
- The next and previous background commands are done (#423). They step through the media playlist that the live background was started from. The operator can run them from the right rail, the Live menu, the keyboard (⌘→ and ⌘←), a mapped key, or a MIDI cue.
- Simeon decided on 2026-12-24 that a command that shows a slide only on stage screens isn't needed (#601).
- The song usage report for CCLI reporting is done (#378). Visualis records a song once its lyrics have been on the audience output for 10 seconds in total, once per service per day. File > Song Usage Report… lists the songs used in a range of dates and saves the list as a CSV file. The CSV is a plain list, not a format CCLI defines. Visualis doesn't upload it.

**Editing and templates**
- Several slide layouts inside one template, like the layouts a ProPresenter theme holds (#398).
- Each template can now have its own shape, such as 4:3. Stage layouts have had this since #437, and lyrics, scripture and title templates have had it since #603.
- Free-form objects on slides: shapes, images, video, and web pages (5.4). Video and web objects are #438.
- Rotating and flipping boxes is done (#401), on slides, in templates and on stage layouts. The Box tab has a rotation field in degrees and two flip buttons. The whole box turns and flips, including its text. A rotated box can extend past the edge of the screen as long as its center stays on the screen. Four parts are not done yet: a rotation dial, a rotate handle on the canvas, a warning when rotated text runs off the screen, and importing rotation from ProPresenter.
- A fill behind each line of text and text that grows to fill its box are done (#402), on slides and in templates. The fill goes behind the whole box or behind each line. Text set to Fill the Box takes the largest size that fits without adding a line break. The stage display has neither.
- Bulleted and numbered lists now work on slides and in templates (#600). Each line that the operator typed gets a bullet or a number. When the text is aligned left, a wrapped line aligns with the text above it, not with the marker. The numbers start at 1 on every slide. The stored text never includes the markers. Scripture passages and the stage's own text boxes do not support lists. Nested lists, other markers and a chosen first number are not done.
- Slides and templates now support scrolling (ticker) text (#599). The text in a box moves through it as one line, to the left or to the right. The operator sets the speed. All live outputs show the text at the same position at the same moment. Tiles and the editors show the line without movement. Scripture passages and the stage's own text boxes do not scroll. Text that moves up, like film credits, is not implemented.
- Slide labels are done (#405). A slide label gives a song slide a name, such as Instrumental or Spoken Word, and an optional color. Only the operator sees it, and it is separate from the slide's group. The operator sets it from the slide's menu in Show or Edit, on one slide or many, and edits the list in Settings. Three parts are not done yet: labels from a ProPresenter import, labels on slides that aren't song slides, and searching by label.

**Scripture and media**
- Installing more translations is done (#418). The operator installs a public domain or openly licensed translation from an eBible.org USFX file and records its license basis (7.1). Visualis downloads nothing itself. Right-to-left text is not tested. Book names stay in English. Visualis does not convert verse numbers between translations.
- Media playlists are done (#419). A playlist is a named list of images and videos in an order the operator sets. A file can be in several playlists.
- The media pane's list view and thumbnail size slider are done (#575). Visualis remembers the view and the thumbnail size on this Mac, and uses them for All Media and every playlist. Sorting and tags are not done.
- How long a still shows, and whether it then goes to the next item or loops (#574). Media playlists (#419) now give the items an order. The library doesn't record which playlist a live file was started from, so #574 has to decide how to find the next item.

**Library and files**
- Several libraries, each holding any kind of content (D13, #431).

### 3.4 Explicitly out of scope for now

- Writing ProPresenter file formats, such as `.pro` files, libraries, and playlists, or using the ProPresenter network API. Reading `.pro` files and library folders of `.pro` files is in scope, because reading them is the primary migration path (7.4).
- Live video input, camera switching, or acting as a video switcher.
- Audio playback beyond a video background's own audio track. Audio plays from Playback or Ableton.
- Cloud sync, multi-user editing, and linking several computers that run the app (ProPresenter's Network Link).
- Full PowerPoint authoring, and animation or build playback in imported decks or native slides (confirmed not needed).
- Built-in streaming or recording, and capture status on the stage display.
- Edge blending, multi-projector warping, LED-wall pixel mapping.
- Timecode, DMX lighting control, and Planning Center Live.
- A content store (like ProContent), user accounts, and app licensing or activation. The app is free and has no sign-in of its own.
- Mobile apps.

---

## 4. Phased roadmap

Estimates assume about 6 to 10 focused hours per week. They are rough and mainly show relative size. Every phase ends with something runnable and a short written note of what was learned. Refinements from the draft 4 ProPresenter comparison go in the milestone of the phase that built the feature, even when that phase is otherwise done, or of the unstarted phase whose deliverable they join. The deliverables below change only for phases not yet started.

### Phase 0: Spikes and framework decision (about 4 to 6 weeks)

Deliverables:
- P1 built in the **two** front-runner frameworks (see 5.1): Qt 6 (Qt Quick plus C++) and Avalonia (.NET) with LibVLCSharp. Both build from the same spec in `spikes/output/README.md`.
- P2, P3, P4, P5 built in whatever is quickest, since they mostly exercise OS or HTTP APIs and their findings carry over.
- P1 also compiled and smoke-tested once on a Windows machine and a Linux machine (or VM) if one is available, so cross-platform blockers show up before the framework decision.
- `docs/adr/0001-ui-framework.md` with benchmark numbers from section 6.1.
- `docs/benchmarks/` with raw measurements from at least the church's presentation Mac.

Acceptance criteria:
- P1 runs for 2 hours on the church presentation machine with a 1080p30 H.264 loop and a 4K HEVC loop. It drops no more frames than the measured threshold (target: 0 visible drops, measured by a frame counter). It survives unplugging and replugging the stage display.
- P2 receives cues from Ableton and Playback over IAC or a virtual port. Measured cue-to-photon latency is under 100 ms on the church machine [Assumption about the target].
- P3 dumps a real upcoming plan, including song IDs, arrangement IDs, and CCLI numbers where present.
- P4 produces a fidelity scorecard for the five decks through LibreOffice on a Mac **without** PowerPoint installed (fonts, layout, images, and what is lost), and a note on which fonts the presentation machine must have installed.
- A framework is chosen, and the ADR records why.

### Phase 1: Library, editor skeleton, and basic output (about 6 to 8 weeks)

Deliverables: project skeleton in the chosen stack, `LICENSE` (GPLv3) and `THIRD_PARTY_NOTICES`, CI build on macOS plus compile-only CI jobs on Windows and Linux, data model (5.2) with migrations, song CRUD with sections and arrangements, one lyrics template, audience and stage windows, keyboard navigation.

Acceptance criteria:
- Create a song by pasting lyrics with section labels. It auto-splits into slides and displays on a real projector and stage screen.
- Arrow keys and space step through slides. Output updates in under 50 ms from the key press, measured with a high-speed phone camera or frame log.
- Kill the process mid-song, relaunch, and it returns to the same slide within 10 seconds with outputs on the right displays.
- 50 automated tests cover parsing, arrangement expansion, and slide splitting.

### Phase 2: Services and Planning Center import (about 4 to 6 weeks)

Deliverables: service list, Planning Center authentication (Personal Access Token first), plan picker, import, the song matching UI, placeholders, re-import merge, and offline cache of the last import.

Acceptance criteria:
- Importing next Sunday's real plan produces the right order. At least 90% of songs auto-match once the library is seeded, and unmatched songs show as placeholders that can be resolved in under 30 seconds each.
- Re-importing after a planner reorders items in Planning Center updates order and keeps local edits (custom slide splits, backgrounds).
- With the network disconnected, the last imported service still opens and runs.
- The token is stored in the macOS Keychain, never in the library file.

### Phase 3: Templates and backgrounds (about 5 to 7 weeks)

Deliverables: template editor (font, size, weight, color, shadow and outline, alignment, each text box's position and size on screen, safe areas), per-slide overrides of those, per-layer transitions (cut by default, fade, and others) set per template and overridable per slide, still-image backgrounds, media items that set the background layer, per-item and per-service background assignment, video loop engine from the winning P1 approach, and a media library with thumbnails.

Acceptance criteria:
- Changing the lyrics template's font updates every song in the open service, except properties a slide overrides.
- A motion or still image clicked before a song stays up, unchanged and without restarting, through every lyric slide of that song.
- Moving the lyrics text box in the template moves it on every slide that uses the template.
- A 2-hour run of a real service, with lyrics changing every 5 to 15 seconds over looping video, shows no background restart and no visible stutter.
- Missing media shows a clear warning before the service, not a black screen during it.

### Phase 4: Scripture (about 3 to 4 weeks)

The full spec is [docs/specs/phase-4-scripture.md](specs/phase-4-scripture.md). The text sources are decided in [ADR 0003](adr/0003-bible-text-sources.md).

Deliverables:
- KJV, BSB, WEB and LSV built from USFX and shipped in the app.
- Per-church API keys for API.Bible (CSB, NLT, NKJV) and ESV. The app fetches passages ahead of time and caches them within each provider's terms. If a passage is missing, the app shows BSB.
- A paste-in passage tool.
- A reference parser and a passage-to-slides splitter.
- A built-in scripture template with reference and attribution regions.
- Single, side-by-side and alternating layouts.
- A translation licensing record in the library.
- Scripture items from Planning Center import.

Acceptance criteria: the spec lists them in full. In short:
- "Rom 8:28-39" gives correctly split slides in KJV plus one API or pasted translation in under 2 seconds.
- Each slide shows the translation's required attribution.
- Only translations with a recorded license basis can be added (see 7.1).
- A reading never makes an output wait for the network. Text that's missing falls back to BSB, with a warning before the service.

### Phase 5: PowerPoint import (about 3 to 5 weeks)

Deliverables: LibreOffice-based import pipeline (PowerPoint for Mac used instead when it happens to be installed), direct PDF import, LibreOffice detection with a clear install prompt, rendered-slide presentation item, speaker notes on stage, re-import when the deck changes, and a conversion progress and error UI.

Acceptance criteria:
- The five Phase 0 reference decks plus five new decks import with no layout differences a pastor would notice when compared to PowerPoint's own slideshow.
- A 40-slide deck imports in under 60 seconds on the church machine.
- On a Mac without PowerPoint, importing works end to end with only LibreOffice installed.
- A PDF exported from PowerPoint, Keynote, or Google Slides imports with no conversion step.
- Notes appear on the stage display.

### Phase 6: MIDI automation and lower thirds (about 3 to 4 weeks)

Deliverables: MIDI device selection, a mapping table for MIDI messages and keyboard keys, learn mode, activity monitor, a cue log, lower-third templates and layer, the livestream output window, and lower-third routing (main screen, livestream, or both).

Acceptance criteria:
- A full song with Playback cues advances every slide correctly in 10 consecutive rehearsal runs.
- Disconnecting and reconnecting the MIDI device or restarting Playback recovers without restarting the app.
- The operator can disable MIDI with one click during a service.
- A lower third set to "both" appears on the main screen and the livestream output at the same moment; one set to "livestream" never appears on the main screen.

### Phase 7: Hardening and shadow services (about 4 to 8 weeks, calendar-bound)

Deliverables: backup and restore UI, library export and import from the File menu, first-run setup that asks for nothing church-specific until needed, pre-service check ("all media present, displays assigned, MIDI connected, plan up to date"), logging, installer or signed build, searchable settings that show the library folder, an operator quick-start guide.

Acceptance criteria:
- **Shadow mode:** run the app in parallel with ProPresenter for 4 services (outputs to a spare screen or a recording) with no blocking defect.
- Then run 3 services as primary with ProPresenter on standby and no audience-visible failure. This is the v1 definition of done.
- A restore from a backup made the previous week succeeds on a second Mac.

---

## 5. High-level architecture

### 5.1 Desktop application and UI framework

#### Requirements that drive the choice

1. Two or more fullscreen windows on specific physical displays, kept in sync, surviving display hot-plug.
2. Hardware-decoded, looping video composited **under** animated text, ideally decoded once and shown on more than one output.
3. A rich operator UI (lists, drag and drop, thumbnails, editors).
4. Native MIDI input (CoreMIDI first).
5. Packaging for macOS first, with other platforms as an option.
6. Licensing compatible with an open-source project.
7. Maintainable by one part-time developer for years.

#### Comparison

| Criterion | Qt 6 (C++, Qt Quick/QML) | Avalonia (C#/.NET) | Tauri 2 (Rust plus web UI) | wxWidgets (C++) |
|---|---|---|---|---|
| macOS / Windows / Linux | All three, first-class. | All three [Verified: avaloniaui.net FAQ]. | All three. Each OS uses a different system webview: WKWebView on macOS, WebView2 on Windows, WebKitGTK on Linux [Verified: Tauri webview versions]. | All three, using native widgets. |
| Multi-display output | `Window.screen` puts a window on a chosen screen; `visibility: FullScreen` [Verified: Qt Window QML type]. | `Screens` API with bounds, scaling, and change events. Fullscreen on a chosen screen is not explicitly documented [Verified: Avalonia window management]. | `availableMonitors()`, `setPosition`, `setFullscreen` [Verified: @tauri-apps/api window.d.ts]. | `wxDisplay` enumerates displays [Unverified detail]. |
| Video playback | Qt Multimedia with an FFmpeg backend as the default on desktop, plus native backends (AVFoundation, WMF) [Verified: Qt Multimedia 6.8]. Hardware decode backends include VideoToolbox, D3D11VA, and VAAPI [Verified: Advanced FFmpeg Configuration]. One `QMediaPlayer` has one video output at a time [Verified: QMediaPlayer docs], so sharing frames across outputs needs a custom sink (prototype). | No built-in player in the open-source framework. Avalonia's Media Player is a paid Pro component [Verified: FAQ]. LibVLCSharp.Avalonia (LGPL-2.1+) works on Win/macOS/Linux [Verified: NuGet], but native video views sit in a separate layer and can't be overlapped by Avalonia content [Verified: Avalonia macOS guide on NativeControlHost], so lyrics-over-video needs LibVLC's frame-callback path, which copies frames through the CPU [Unverified: performance]. | The HTML `<video>` element in each window. Codec support varies by webview, and each window decodes its own copy [Unverified]. Linux WebKitGTK media depends on GStreamer packages [Unverified]. | `wxMediaCtrl` backends are old (DirectShow; QuickTime/AVFoundation; GStreamer) [Verified: wxPython MediaCtrl docs, which may lag wxWidgets 3.2]. Realistically needs libmpv or FFmpeg plus custom OpenGL/Metal rendering. |
| GPU acceleration of UI | Qt Quick scene graph on Metal, D3D, Vulkan, or OpenGL through the RHI [Unverified: needs a doc check]. | Skia with Metal as default on macOS, then OpenGL, then software [Verified: Avalonia macOS guide]. | Webview compositor (GPU in practice; not controlled by the app). | Native widgets; custom drawing needs your own GL or Metal code. |
| MIDI | No core Qt MIDI module. Use RtMidi (MIT-style; CoreMIDI, WinMM/UWP, ALSA, JACK; virtual ports on CoreMIDI, ALSA, and JACK) [Verified: RtMidi docs]. | DryWetMIDI device API covers Windows and macOS only, not Linux [Verified: DryWetMIDI supported OS]. Linux would need another library. | `midir` in Rust: CoreMIDI, WinMM, WinRT, ALSA, JACK; virtual ports except on Windows [Verified: docs.rs midir]. Web MIDI in WKWebView should not be relied on [Unverified]. | RtMidi, same as Qt. |
| Packaging | `macdeployqt`/`windeployqt`; signing and notarization are your own job. | `dotnet publish` plus app-bundle tooling; native macOS views require the `net10.0-macos` target and building on a Mac [Verified: Avalonia macOS guide]. | Built-in bundler for .app/.dmg, .msi/NSIS, .deb/AppImage [Unverified detail]. | Manual. |
| Licensing | Qt Multimedia is LGPLv3/GPLv2 or commercial [Verified: Qt Multimedia page]. Qt Quick is not on the GPL-only list, and is believed to be LGPLv3 [Unverified: confirm per module]. Some modules are **GPL-only** in the open-source edition, including Qt Quick 3D, Qt Graphs, Qt Network Authorization, Qt Virtual Keyboard, and Qt Quick Timeline [Verified: Qt Licensing]. FFmpeg in Qt's binaries is LGPL-compatible and dynamically linked [Verified]. Codec patent royalties (e.g. H.264) are not covered by Qt's license [Verified]. | MIT [Verified]. LibVLC is LGPL-2.1+ [Verified]. | MIT/Apache-2.0 [Unverified: check repo LICENSE]. | wxWindows Library Licence: LGPL plus an exception allowing binary distribution on your own terms [Verified]. |
| Long-term maintenance | Large, stable, commercially backed. Open-source users don't get later LTS patch releases. For example, Qt 6.8.8 is commercial-only, so open-source users must follow newer minor versions [Verified: Qt Releases, Qt LTS page]. C++ costs more developer time. | Active, MIT core, commercially backed company. The video stack depends on a third party. | Active. Three different webviews means three sets of rendering and media bugs. Two languages (Rust plus TypeScript). | Mature but smaller momentum. You would write most of the hard parts (rendering, video) yourself. |

#### Assessment

- **Tauri** gives the best operator-UI productivity, and React experience transfers directly. But the hardest requirement here is synchronized, glitch-free video under text on several fullscreen outputs. In Tauri that depends on three different system webviews' media pipelines, which the app can't control. Moving video out of the webview (native video layer from Rust) puts you in the same overlap problem as Avalonia's native views, and the Rust video ecosystem would need its own evaluation. **Not a front-runner**, unless P1 surprisingly shows the webview handling it well.
- **wxWidgets** is a capable native-widget toolkit, but it offers nothing for the output compositor and video. Those would be written from scratch on top of it. **Not a front-runner.**
- **Qt 6** is the only option where an animated GPU scene graph, video-as-a-texture, multi-screen windows, and the operator UI all live in one officially supported framework. Costs: C++ (and QML), compile times, packaging by hand, and the LTS gap for open-source users. **Front-runner.**
- **Avalonia** matches the C# experience and is MIT-licensed. The open question is video: lyrics have to render over video, and native video views can't be overlapped. The workable path is LibVLC's software frame callbacks into an Avalonia bitmap or GPU texture. Its performance at 1080p60 and 4K on the church Mac is unknown. **Second front-runner, conditional on P1.**

Windows and Linux being a plus, not a requirement, favors Qt slightly more: it has first-party multimedia and windowing on all three platforms, while Avalonia's MIDI library (DryWetMIDI) has no Linux device support and Tauri's video quality would differ by OS webview.

**Recommendation:** build P1 in Qt 6 first. Build the Avalonia version of P1 only if Qt shows a blocker or if C++ productivity feels unworkable after two weeks. Commit after the benchmarks in 6.1, and record it in ADR 0001.

#### Qt licensing and LTS, specifically

- An open-source, personal-use project can use Qt under LGPLv3 with no fee. Because the project is licensed GPLv3 (decision D3), the GPL-only modules (e.g. Qt Network Authorization for OAuth) are also usable.
- LTS: a new LTS every two years, five years of maintenance starting with Qt 6.8 (standard support until 2029-10-08) [Verified: Qt Releases]. Open-source users get early LTS patch releases but not the later commercial-only ones [Verified]. **Practical policy:** target the newest Qt minor release (6.11 or 6.12 at the time of writing; check current), upgrade once or twice a year in a quiet season (not before Easter or Christmas), and pin the exact version in CI.
- FFmpeg ships as LGPL-compatible dynamic libraries [Verified]. Don't enable GPL-only FFmpeg components if the project is to stay LGPL-compatible.

### 5.2 Service and song data model

These are the core entities as planned for v1. Each issue that adds a field or entity owns its schema. IDs are UUIDs, and timestamps are UTC.

```
Library
 ├─ Song { id, title, aliases[], ccli_number?, authors, copyright, pco_song_id?,
 │         default_template_id?, default_background_id? }
 │    ├─ Section { id, label (Verse 1, Chorus...), color, lyrics_text, slide_breaks[] }
 │    └─ Arrangement { id, name, pco_arrangement_id?, sequence: [section_id...] }
 ├─ ScriptureTranslation { id, abbrev, name, license_basis, attribution_text, source }
 ├─ Presentation { id, kind: rendered_pptx | native, source_file_hash, slides[] }
 ├─ Template { id, kind: lyrics|scripture|title|lower_third|stage, layout json,
 │             lower_third_route?: main|livestream|both }
 ├─ MediaAsset { id, content_hash, original_name, kind: image|video, duration?, probe info }
 └─ MidiProfile { id, name, mappings[] }

Service { id, title, date, pco_plan_id?, pco_service_type_id?, last_imported_at }
 └─ ServiceItem { id, position, kind: header|song|scripture|presentation|media|text|placeholder,
                  ref_id?, pco_item_id?, arrangement_id?, overrides { template, background, slide edits },
                  import_snapshot (raw PCO fields for diffing) }

SongUsage { id, shown_at, last_shown_at, day (4:00 to 4:00 local), service_id?, song_id, title, authors, ccli_number? }
```

**Groups.** A `Section` is what ProPresenter calls a group: a labeled, colored block of slides (Verse 1, Chorus, Bridge), and an arrangement is an ordered list of groups that may repeat one ("V1 C V2 C B C C"). Operators work in groups: the slide list shows each group's label and color, a group can be jumped to directly by key or MIDI cue ("go to Chorus", even when the arrangement doesn't have it next), and editing a group's lyrics changes every place the arrangement uses it. Imports map onto groups: ProPresenter groups and arrangements directly (7.4), Planning Center arrangement sections and sequences (5.3), and pasted lyrics by their section labels. Group names, colors, and hot keys come from one church-wide list (#429). Song credits (CCLI number, copyright) are optional; a church that doesn't use CCLI leaves them empty, and the credit line is a template setting (5.4).

Rendering pipeline (shared by preview and live output):
`ServiceItem → expand (arrangement or passage or deck) → Slide[] → apply Template → Layers {background, content, lower_third} → Output(role)`.

**Layers.** A slide is layered like a Photoshop file, and each layer is live on its own:

| Layer | Holds | Set by |
|---|---|---|
| `background` | a video, a still image, or a solid color | a media item; a song, section, or service default; or a template or slide background (precedence in 5.4) |
| `content` | lyrics, scripture, a text or presentation slide | each slide |
| `lower_third` | a name or announcement bar | lower-third items (Phase 6) |
| `props` | pictures or words that stay over every slide (#376) | the operator only, from the right rail |

The rule: **a slide changes only the layers it carries.** A lyric slide with no background of its own leaves the live background alone, so a motion clicked before a song keeps playing, unrestarted, under every lyric slide. A song or section with a default background sets it when it goes live; clicking a media item replaces it. Each layer clears on its own (`clear_text` clears `content`, `clear_background` clears `background`), and each layer changes with its own transition (5.4). No slide carries `props`, so only the operator changes them, with `toggle_prop` and `clear_props`. Clear All also clears `props`. A mask (#436) isn't a layer. It belongs to one output's screen, and the app saves it on this computer. No clear removes a mask. If one did, the light beside the screen would come back in the middle of a service. Go to logo and go to black cover every layer on the audience output until the next slide or a second press (#360).

The key rule is that **outputs are views of one live state**. The live state holds the current item, slide index, and layer contents. The audience, stage, and lower-third outputs each render that state through their own layout. Nothing in an output window owns state, so a crashed or reopened window just re-renders.

### 5.3 Planning Center import

- **Auth, phase 2:** Personal Access Token (application ID and secret, HTTP Basic). Planning Center documents this for apps that only access your own organization's data [Verified: planningcenter/developers README]. Store it in the OS keychain. This keeps working for other churches too: each church creates its own token in its own Planning Center account, so it's supported permanently as the "advanced" option.
- **Auth, for other churches:** OAuth 2 with a registered application is Planning Center's documented method for apps used by many organizations [Verified: planningcenter/developers README]. See 7.5 for the design question it raises in an open-source desktop app (keeping the client secret secret). Build the auth layer behind an interface from Phase 2 so OAuth can be added without touching import code.
- **API:** JSON:API 1.0 at `https://api.planningcenteronline.com/services/v2/` [Verified]. Path: service types → plans (filter future) → items with `include=song,arrangement,key` [Item relationships listed in a third-party generated client, so treat as Third-party until checked against the official docs]. Item fields include `title`, `item_type`, `sequence`, `length`, `description`, `html_details`, and `key_name` [Third-party].
- **Rate limits:** reported as 100 requests per 20 seconds, with 429 and `Retry-After` on excess and `X-PCO-API-Request-Rate-*` headers [Third-party: usecarly.com]. Implement header-driven backoff instead of hardcoding numbers. One plan import is only a handful of requests, so this mainly matters for bulk song-library sync.
- **Lyrics:** whether arrangement lyrics or chord charts come through the API in a usable form is **Unverified**, and P3 must check it. If they do, matching can seed new songs from Planning Center automatically.
- **Matching order:** stored `pco_song_id` → CCLI number → normalized title plus author fuzzy match (operator confirms) → placeholder.
- **Merge on re-import:** match items by `pco_item_id`. Update order and titles, keep local overrides, flag removed items instead of deleting them silently, and show a diff before applying.
- **Never** scrape the Planning Center web UI or reuse ProPresenter's Planning Center integration.

### 5.4 Slide editor and template system

- Templates are declarative JSON: named text regions, each with a frame (where it sits on screen and how big it is), font family, size range, weight, color, alignment, shadow/outline, line-height, and auto-shrink; plus a background slot, safe-area margins, and a transition per layer. Stored in the library and versioned.
- **Regions and boxes.** In Theme mode, users can add, remove, rename, and reorder the text regions of every kind of template, not only stage templates (#397). A text region added to a lyrics, scripture, or title template shows fixed text set in the template, the same on every slide. Issue #504 will let a slide set its own text for that region. Renaming a region keeps its id, so slide overrides still apply to it. Lyrics stay in "main", and users can't remove "main". Regions draw in list order, so a later region draws on top. A box has its own fill, opacity, stroke, and shadow, separate from its text's, and can resize with its aspect ratio locked (#400). Lyrics templates have a credit region for the copyright and CCLI line. The template sets whether it shows on a song's first or last slide. It includes the church's CCLI license number from Settings (#362).
- **Theme mode's layout.** Theme mode has the same three panes as Edit mode's slide editor. Both modes hide the sidebar and the right rail to make room for the panes (#554). The left pane lists the templates in one collapsible section per kind. Below the list, an Objects panel shows the selected template's boxes. The middle pane is the canvas. It zooms, and it has a safe-area guide, a grid, rulers along the top and left edges (#406), and a readout of the selected box's position. The rulers and the readout measure in reference pixels from the slide's top-left corner. The right pane has three tabs: Template, Box, and Text. The Template tab holds the settings for the whole template. The Box and Text tabs hold the settings for the selected box. The sample text opens in a drawer below the tabs.
- **Backgrounds.** A template's background slot holds a media item or a solid color (#535). A song's background and a slide's background can also hold a media item or a solid color (#399). The app stores a solid color as `#RRGGBB` in the asset id field and creates no media item for it. Backgrounds follow the layer rule in section 5.2. A slide shows the first background that is set, checked in this order: the service item's background, the slide's background, the section's default background, the song's default background, and the template's background (#535). The service default fills the background layer only when none of these is set. A stage template doesn't use the background slot. It has its own background color.
- **Transitions** are set per layer in the template, and a slide can override them. The options are `cut`, `fade`, `dip` and `push`. `cut` is the default, because Simeon prefers direct cuts. The other three take a duration. `fade` crossfades the old slide into the new one. `dip` fades the old slide out, then fades the new one in. `push` slides the new slide in from the right (#414). Wipes and push directions are for later. The background layer has its own transition, separate from the text layer's. In Show mode the operator can set a transition and its duration per layer for whatever goes live next, without editing templates (#414). That setting overrides every slide's transition until the operator sets it back to Template. The app starts with no override set.
- **Size.** A lyrics, scripture or title template can have its own shape (#603). The list of shapes is the same as for a stage layout (#437). Every view centers the template's boxes and draws them as large as fits. The app measures text at that shape when it splits a reading, checks for cut text and sets the speed of scrolling text. The background, a presentation slide's picture, props and lower thirds keep the output's shape. The default is Audience output, which fills the output. During a transition, each slide keeps its own shape.
- **Per-slide overrides:** a slide can override any template property (font, size, weight, color, position, transition) for itself. Overridden properties stick; everything else still follows the template, so changing the template updates every slide except what each slide overrides. The editor shows which properties a slide overrides and can reset them. Slide and template edits go on an undo stack, not only the focused text field's. These edits include moving a box, changing a style, and splitting or deleting a slide (#404).
- Free-form design and text effects come later (3.3). Free-form design means shapes, images, video, and web pages as objects on the content layer. Styling and positioning text regions, per template and per slide, is in scope.
- Lyrics editing is text-first: a plain-text editor with `[Verse 1]` style headers and blank-line slide breaks, with a live preview. This is fast for volunteers and easy to import from Planning Center, SongSelect exports, or ProPresenter text exports.
- Text rendering must handle auto-fit, explicit line breaks, and non-Latin scripts. Qt Quick Text and Skia both do shaping via HarfBuzz [Unverified for Avalonia].

### 5.5 Audience, stage, and lower-third outputs

- **Output roles:** `audience`, `stage`, `livestream`. Each lower-third template has a route setting: `main`, `livestream`, or `both`, overridable per service item. The `livestream` output renders the lower-third layer over a configurable background (solid key color for chroma keying, or black), optionally with the lyrics layer too, so it can feed a capture card or streaming encoder. Later: key/fill output pairs and NDI/Syphon.
- **Display assignment:** Visualis saves each assignment by the display's name, resolution and position. It also saves the OS display ID where one is available. An output window must never cover the operator window. If an assigned display is missing, its output waits. Visualis never places that output on the operator screen.
- **Output in a window:** The operator can open any output in a normal window on the operator screen (#424). The option is in Settings, under Displays. The operator can use it to rehearse or to check a stage layout with no second display connected. The window is an extra view of the live state. The output's display, status and warnings don't change. Visualis doesn't reopen the window at the next launch.
- **Stage layout:** boxes for the current and next slide's text, item title, group, clock, timer, speaker notes, and a message line. The ProPresenter comparison added these refinements:
  - The stage draws every style its template holds, including box fill, shadow, opacity, and text styles. Theme mode sets them all with the same controls as Edit's inspector, including Copy Style and Paste Style (#390).
  - Every "next" box looks ahead across the service. At a song's last slide it shows the next item's first slide, or the next item's title when that item's first slide has no text. Next-slide notes, the next group, and the next group in the arrangement are also box sources (#391).
  - Boxes can show the current slide and the next slide as the audience would see them, or mirror the audience output. These boxes use the audience output's aspect ratio. The current slide image keeps its text when the audience output is cleared or covered. Like the other "next" boxes, the next slide image can come from a later item in the service. These boxes render with the audience output's components, so each video is still decoded once (#392).
  - The stage template sets the clock's format: 12 or 24 hours, AM/PM, and with or without seconds (#394).
  - A stage layout has its own background color, and a box can hold fixed text such as a "NEXT" label (#395).
  - A stage layout can have its own shape (#437). Theme mode offers 16:9, 16:10, 4:3, 3:2, 5:4, 21:9, 32:9 and 9:16. A template file can hold any other width:height ratio up to 10:1 or 1:10. Every view centers the whole layout and draws it as large as fits. The layout's background color fills the space around it. The default shape is Stage screen, which fills the screen the layout is on. With Stage screen, Theme mode's canvas takes the shape of the stage's display. If the stage has no display now, the canvas takes the shape of the last display the stage was on.
  - The operator can switch the active stage display's layout from the right rail during a service (#396).
  - The Message box shows the stage message the operator put up (#373). Clear All, black, the logo, new slides and service changes don't clear the message, because they act on the audience output. After a crash, the restart brings the message back for the time it had left.
  - The Timer box shows the stage timer that's up (#372). The same clears and changes leave it running. The timer follows the Mac's clock, so a restart after a crash brings it back where it would have been.
  - The Video time left box shows how much is left of a video that plays once (#563). It keeps its reading while the video is paused. It keeps counting under black and the logo, because they don't stop the video. It is empty for a looping video, after the last frame, and while the background is cleared.
  - The Item time box shows how long the live service item has run, then its planned length (#562). The time starts when the item goes live and keeps counting past the planned length. Clears, black, the logo and edits to the service don't stop it. Neither does showing a library song or looked-up passage in between. If the operator goes back to an item within a minute of leaving it, its time continues, and the items the operator went back over start over, so an accidental Next doesn't count. After a minute, the item the operator goes back to starts over instead. After a crash, the time comes back and includes the time the app was closed. An item with no slides can't go live, so the item before it keeps counting.
- **Frame pacing:** outputs render on vsync. Transitions are GPU animations. Measure dropped frames in every benchmark.
- **Mac specifics to verify:** fullscreen windows vs. borderless windows sized to the display, macOS Spaces/Mission Control behavior, and "Displays have separate Spaces" settings [Unverified; P1 tests both modes].

### 5.6 Still-image and video backgrounds

- The background layer is independent of the content layer, so changing slides never touches the video. A background stays until something replaces or clears it: anything in the layer table's "Set by" column, or `clear_background` (5.2, Layers).
- **Stills, video, and color:** the background layer shows a video, a still image, or a solid color. Switching between them uses the background layer's transition. Video playback supports play once or loop (#495) and a video's audio track with mute, volume, and fade (#506) so announcement and sermon videos play with sound while looping motion backgrounds stay silent unless unmuted.
- **Decode once, show many:** where possible, one decoder feeds every output that shows the same background. In Qt, `QMediaPlayer` has a single output [Verified], so P1 must test a `QVideoSink` that fans frames out to several scene-graph textures, versus one player per window kept roughly in sync.
- **Seamless looping:** `QMediaPlayer.loops = Infinite` exists [Verified], but whether the loop point is gapless is not documented. Test it in P1. A fallback is two players crossfading.
- **Media pipeline:** on import, probe the codec, resolution, frame rate, and duration. Generate thumbnails. Warn about codecs that won't hardware-decode on the target machine. Optionally offer to transcode to a known-good profile (e.g. H.264 or HEVC 1080p) with an external FFmpeg, as a later feature.
- Separate **framework overhead** from **decode and render cost**. Video cost comes from codec, resolution, bitrate, hardware decoder availability, color conversion, and the number of composited outputs, regardless of framework. Framework choice mainly affects how frames get to the GPU (zero-copy texture vs. CPU copy). See 6.1.

### 5.7 PowerPoint import

Two strategies:

| | A. Faithful rendered import (non-editable) | B. Editable conversion |
|---|---|---|
| How | Render each slide to an image (or PDF page) at output resolution and show it as a slide. Extract notes and slide text from the `.pptx` XML for the stage display and search. | Parse PresentationML (slides, layouts, masters, text runs, images) [Verified: Open XML SDK docs describe the structure] and map it into native slides and templates. |
| Fidelity | As good as the renderer. With PowerPoint itself, very high. | Low to medium. Themes, placeholders inheritance, SmartArt, charts, WordArt, and effects are hard to reproduce faithfully. |
| Editable in app | No. Edit in PowerPoint and re-import. | Yes, for text. |
| Animations and builds | Lost (each slide shows its final state). Acceptable: confirmed not needed. | Possible in theory, expensive in practice. |
| Embedded video | Lost; needs separate handling. | Could be extracted. |
| Effort | Small. | Large and open-ended. |

**Renderers available:**
1. **PowerPoint for Mac** (optional, only when installed) exports every slide as PNG/JPEG at a chosen width and height, or as PDF [Verified: Microsoft support]. Scripting it (AppleScript) needs PowerPoint installed and licensed on that Mac, and exact automation commands are **Unverified**. Highest fidelity.
2. **LibreOffice headless** draws each slide to a PNG with a macro the app puts in its own LibreOffice profile (#618), because `--convert-to png` writes only the first slide. Free and runs on macOS, Windows, and Linux, which matches D1. Fidelity depends on fonts installed and LibreOffice's PPTX import, so expect differences with custom fonts.
3. **Keynote** can open `.pptx` and export PDF, but it's Mac-only and unattended automation is unverified, so it's a manual fallback rather than a pipeline [Unverified].

**Recommendation (updated for draft 2):** PowerPoint is often not installed on the presentation computer, so v1 uses A with **LibreOffice headless as the primary renderer**, straight to PNG. PDF was the intermediate until #618, when macOS drew some of LibreOffice's pages cropped. There are three entry paths:

1. **`.pptx` through LibreOffice** (primary). The app finds an installed LibreOffice and runs it as a separate process. It doesn't bundle or link it, which keeps the app small and sidesteps license mixing (LibreOffice is MPL-2.0 [Unverified: confirm]). If LibreOffice is missing, the import screen says so and links to the download.
2. **PDF import** (always available, no converter). The pastor or operator exports a PDF from PowerPoint, Keynote, or Google Slides on any computer. This gives exact fidelity whenever the deck's author has PowerPoint, and is the recommended fallback when LibreOffice renders a deck badly.
3. **PowerPoint for Mac** (optional). Used automatically when present, because its fidelity is highest.
4. **Folder of slide images** (always available, no converter). PowerPoint, Keynote, and Google Slides can all export every slide as PNG or JPEG. Exact fidelity like PDF, and simpler to show. Costs: the images are fixed at the exported size, so they must be exported at the output's resolution (a PDF scales), and they carry no slide text or notes, so the stage display and search need the `.pptx` imported alongside. P4 tests one deck this way.

The main fidelity risk with LibreOffice is fonts: a deck using a font the presentation machine doesn't have will reflow. Mitigations: show a list of missing fonts after import (read from the `.pptx` theme and runs), keep the church's common sermon fonts installed on the presentation machine, and fall back to PDF import. Animations and builds are out of scope (confirmed not needed). B starts later and only for simple text slides (title plus body on a plain background), where a pastor would benefit from editing in the app.

PDF files are drawn with Qt PDF, which is LGPLv3 and includes PDFium (BSD 3-Clause and Apache 2.0) (#618). Only the macOS build has it so far. CoreGraphics drew them until then, but it cropped pages whose drawings don't restore the graphics state.

### 5.8 Keyboard, mouse, and MIDI input

- **Command layer:** every operator action is a named command (`next_slide`, `prev_slide`, `goto_slide(n)`, `goto_section(label)`, `goto_item(n)`, `show_background(media)`, `clear_text`, `clear_background`, `fade_background`, `play_pause_background`, `mute_background`, `next_background`, `prev_background`, `play_pause_slides`, `toggle_prop(prop)`, `clear_props`, `clear_all`, `black`, `logo`). Keyboard shortcuts, mouse clicks, clicker keys, and MIDI all dispatch the same commands. This gives one place for logging, testing, and an "ignore external input" safety switch. `set_background(media)`, `set_stage_layout(template)`, `show_prop(prop)`, `hide_prop(prop)`, `show_black`, `show_logo` and `uncover` each set one state, so a macro can use them. `run_macro(macro)` runs a saved list of commands (3.3, #428).
- **Keyboard:** shortcuts work when the operator window is focused. Keys go through the same mapping table as MIDI (#381), and group hot keys come from the church-wide group list (5.2). Global hotkeys when other apps are focused are a later item and need macOS Accessibility permission [Unverified].
- **MIDI:** CoreMIDI through RtMidi (C++) or the chosen stack's equivalent. The app listens on chosen sources and optionally creates its own virtual destination (supported on CoreMIDI) [Verified: RtMidi docs]. On macOS the IAC Driver lets apps on the same Mac exchange MIDI over named buses [Verified: Apple Audio MIDI Setup guide]. Ableton can send Program Change messages [Verified: Ableton help article title; read the article during P2].
- **What Playback sends:** cues have an editable MIDI bus, message type, value, and velocity [Verified: MultiTracks help center], but the exact message types available must be confirmed in P2. Their default cues are designed for ProPresenter playlists; the app must define its **own** mapping scheme rather than copying ProPresenter's.
- **Proposed default mapping (to confirm):** Note On on a chosen channel, note number = slide index within the current item; Program Change = service item index; specific CCs for clear/black/next. Fully remappable in a learn mode.
- **Safety:** ignore duplicates within a short window, show a MIDI activity light, log every cue with timestamp and resulting action, and offer one-click "MIDI off."
- Windows later: Windows MIDI Services adds built-in loopback endpoints and multi-client ports on Windows 11 [Verified: Windows Experience blog, Feb 2026]. RtMidi's Windows backends would need testing against it [Unverified].

### 5.9 Persistence, media storage, and backup and recovery

- **Library:** a folder containing `library.sqlite` (songs, services, templates, translations metadata, settings) and a `media/` directory of content-addressed files (`media/ab/abcdef….mp4`). Content addressing stops duplicates and broken links when files are renamed. Several libraries come later (D13).
- SQLite in WAL mode with schema migrations, plus integrity check on start.
- **Autosave:** every edit commits immediately. There's no "Save" button to forget.
- **Live state journal:** current service, item, slide, and layer state written on every change to a small file, read on crash restart.
- **Backup:** by hand or daily or weekly, to a user-chosen folder (e.g. a synced cloud folder or external drive): a dated folder per backup with a consistent snapshot of the database (`VACUUM INTO`) and a media manifest. Media is copied incrementally into a folder all backups share. Keep the last N (#350).
- **Export format:** human-readable JSON/plain-text export of songs and services, so data never depends on this app's database. Also doubles as the test fixture format.
- **Recovery test** is part of Phase 7 acceptance.

---

## 6. Highest-risk technical questions and how to answer them

### 6.1 Multiple displays and video playback (highest risk; P1)

Questions:
1. Can the chosen framework put fullscreen windows on two specific external displays reliably on macOS, including after sleep, display hot-plug, and resolution changes?
2. Can it composite text over hardware-decoded video with zero dropped frames at 1080p60 and 4K30 on the church's actual Mac?
3. Can one decode feed two outputs, or do two decoders stay in sync well enough?
4. Is looping gapless?

What to measure, on each candidate framework, on the church machine and the dev machine:
- Idle CPU, GPU, and memory with operator UI plus two output windows and **no video** (framework overhead).
- The same with one video background on one output, then on two outputs (decode and render cost).
- Dropped or late frames over 30 minutes (frame callback counter plus a visible frame counter filmed with a phone camera).
- Time from key press to the new slide being visible.
- Loop-point gap in milliseconds.
- Behavior when the stage display is unplugged and replugged, and when the laptop sleeps.

Test media: 1080p30 H.264, 1080p60 H.264, 4K30 HEVC, and one ProRes file, since many motion background packs ship in these codecs [Assumption].

### 6.2 PowerPoint fidelity (P4)

- Collect five real recent sermon decks, including any with custom fonts or embedded video.
- Render each through LibreOffice on a Mac without PowerPoint (the primary path), and through a PDF exported from PowerPoint as the reference. Compare against PowerPoint slideshow screenshots.
- Record which fonts each deck uses and which are missing on the presentation machine.
- Run the same conversion on Windows and Linux LibreOffice once, to see whether output differs by platform.
- Record conversion time, failures, and what is lost. - Low priority: confirm whether PowerPoint for Mac can be automated unattended (AppleScript dictionary) for the optional path [Unverified].

### 6.3 MIDI input (P2)

- Confirm the message types and channels Playback and the church's Ableton set actually send.
- Measure delivery latency through IAC versus a hardware interface versus network MIDI [Verified that network MIDI exists in Audio MIDI Setup].
- Confirm behavior when the source app restarts mid-service (port disappears and reappears).
- Confirm that timing jitter with cues placed close together (fast lyrics) doesn't reorder actions.

### 6.4 Planning Center integration (P3)

- Confirm on the official docs (developer.planning.center) the auth options, PKCE status for a future OAuth flow, rate limits, and the item, song, and arrangement attributes.
- Check whether arrangement lyrics and sequence data come through the API, and what "item_type" values a real plan uses.
- Check how the operator's Planning Center permissions affect what the token can read (a low-permission token may return less data [Third-party]).

### 6.5 Smaller risks

- Text auto-fit quality and font rendering parity between preview and output.
- Color management: whether video and images look the same on projector outputs as in preview [Unverified].
- macOS permissions needed (Accessibility for global hotkeys, local network for future remote control) [Unverified].
- Code signing and notarization for distribution to the church machine. Ad-hoc signing may be enough for personal use [Unverified].

---

## 7. Data, licensing, privacy, reliability, and migration

### 7.1 Content licensing

- **Bible translations.** The church normally uses KJV, NLT, CSB, NKJV, and possibly ESV.
  - **The key distinction:** publishers' free-quotation rules cover *showing passages* in a service, but a presentation app normally wants the *whole translation* stored locally, which those rules don't cover. NKJV's gratis use explicitly excludes "an entire translation" and requires a permission request for use in apps or digital products [Verified: HarperCollins Christian permissions].
  - **KJV:** public domain in most countries, but under Crown patent in the UK [see eBible.org KJV copyright page]. The app can store and ship the full text. This is the development and default translation.
  - **NLT (Tyndale):** up to 500 verses without permission if under 25% of the work and no complete book. Screen projections and church bulletins need only "(NLT)" after each quotation, without a full notice [Verified: Tyndale permissions]. Tyndale directs Bible app requests to API.Bible [Verified].
  - **NKJV (Thomas Nelson / HarperCollins):** up to 500 verses, under 25% of the work, not a whole book. Churches may show quotations on screens without permission if accurately cited. Full notice text is specified [Verified: HarperCollins Christian permissions]. App use needs a permission request [Verified].
  - **CSB (Holman / Lifeway):** permission terms not yet checked against the publisher's own page [Unverified]. Treat it like NLT and NKJV until confirmed.
  - **ESV (Crossway):** up to 500 verses with conditions; non-saleable church media need "(ESV)" after each quotation [Verified: Crossway permissions]. The ESV API allows free non-commercial use in websites and apps with registration [Verified]. The guide doesn't specifically address projection software [Unverified].
  - API.Bible requires apps to refresh cached content at least every 30 days and forbids modifying the text [Verified: API.Bible help center]. Its free plan covers up to 3 copyrighted Bibles and 5,000 calls a month [Simeon's research, 2026-12-01; Phase 4 confirms that NKJV and CSB are among them]. Tyndale's own NLT API (api.nlt.to) closed on 2027-01-01, so NLT comes from API.Bible too. The ESV API allows at most 500 cached verses [Simeon's research, 2026-12-01]. None of these APIs may be used to download a whole Bible.
  - **Plan for the app** (decided 2026-12-01, [ADR 0003](adr/0003-bible-text-sources.md); detail in the [Phase 4 spec](specs/phase-4-scripture.md)):
    1. **Ship open translations in the app (Phase 4):** KJV, BSB, WEB and LSV, built from eBible.org USFX. They work offline. BSB is the modern fallback when another translation can't be reached.
    2. **Per-church API keys (Phase 4)** for CSB, NLT and NKJV (API.Bible), and for ESV (api.esv.org). The app fetches only the passages a service needs, when the plan is imported. It caches them within each provider's limits and never fetches when a slide goes live. If the text is missing, the item falls back to BSB or a pasted passage, and the app warns the operator before the service.
    3. **Paste-in passages** for any translation. The operator pastes from a licensed source; the app splits the text into verses and slides and adds the attribution.
    4. **Translations the church installs from a file** (#418, 2026-12-25). These are public domain or openly licensed translations from eBible.org. The church records the license basis itself. An open license needs an attribution. The app offers no choice for other copyrighted text.
    5. **Publisher distribution licenses** (full local text, as ProPresenter has) once the app has users, starting with Tyndale. These need a separate agreement with each publisher, and some forbid open-source distribution. The design leaves room for this source but doesn't depend on it.
  - The app never ships copyrighted translation text, records each translation's license basis and attribution, and shows the attribution on screen automatically. Because the API terms require non-commercial use, the app can't have a paid tier while it relies on these keys.
- **Song lyrics.** Projecting lyrics needs the church's own CCLI (or equivalent) license; the app does not grant rights. Store CCLI numbers and copyright lines and show them on the first or last slide as the license requires. SongSelect import depends on CCLI's integration program and is not assumed to be open [Unverified].
- **Media backgrounds.** Purchased motion backgrounds have their own licenses. The app stores but never redistributes them. Never commit media to the source repository.
- **Project license: GPLv3.** Reasons: (1) every likely dependency is compatible with it: Qt (LGPLv3, and its GPL-only modules), FFmpeg (LGPL), LibVLC (LGPL), RtMidi (MIT-style), SQLite (public domain); (2) it unlocks Qt's GPL-only modules, such as Network Authorization for a future Planning Center OAuth flow, without a commercial Qt license; (3) it keeps improvements open if other churches fork it; (4) there's no plan to sell the app or ship it closed, which is the main reason to prefer a permissive license. Tradeoff: a later switch to a permissive license would need agreement from every contributor, and app stores that restrict GPL software (such as Apple's Mac App Store) are effectively off the table [Unverified: App Store terms]. Neither matters for a church tool distributed as a download.
- **Third-party libraries.** Keep a `THIRD_PARTY_NOTICES` file from day one (Qt LGPL, FFmpeg LGPL, RtMidi MIT, etc.), and keep FFmpeg dynamically linked as Qt's binaries do.
- **Codec patents.** Qt's docs note that codec patent royalties are separate from Qt's license [Verified]. For personal church use relying on the OS's licensed decoders (VideoToolbox) this is low practical risk, but it is not legal advice.

### 7.2 Planning Center authorization and privacy

- Use only the documented API with a Personal Access Token or OAuth. Don't scrape and don't reuse other apps' credentials.
- Request and store the minimum: plans, items, songs, arrangements. Don't import people, schedules, or contact data, even though the API offers them.
- Tokens live in the OS keychain, never in the library, backups, logs, or the repository.
- Logs never contain tokens or personal data. Planning Center responses saved for debugging must be scrubbed.

### 7.3 Reliability

- Outputs never show OS dialogs, notifications, or the desktop. Disable macOS notifications on the presentation Mac during services (operator checklist item).
- A crash in any non-output component (import, editor) must not affect the outputs. In v1 this means careful exception boundaries; a separate output process is a later option if crashes happen.
- The pre-service check (Phase 7) catches missing media, unassigned displays, and stale plans before the service starts.
- Keep ProPresenter installed and ready during the evaluation period. Write down a 30-second fallback procedure.

### 7.4 Migration from ProPresenter

Changed 2026-11-21: this section first ruled out reading ProPresenter files. The ProPresenter spike (`spikes/propresenter/`) read all 151 files of the church's library in 0.25 s with no failures, and P3 showed Planning Center usually has no lyrics as text, so `.pro` import is now the primary path.

- Migration paths:
  1. **ProPresenter 7 `.pro` import** (primary): songs with their groups (names and colors), slides, and arrangements. The format is undocumented protobuf; field numbers come from the MIT-licensed reverse-engineered schema (github.com/greyshirtguy/ProPresenter7-Proto), so the importer must fail soft and report files it can't read. Use the file name as the title (the name stored inside is often "Untitled").
  2. Plain-text lyrics import with section headers (covers copy-paste from any source).
  3. Manual entry.
- Each week, Planning Center supplies the order: the import matches each song to the library, then matches Planning Center's sequence labels ("Pre Chorus 1") to the song's groups ("PreChorus") forgivingly, and lists what didn't match for the operator (5.2, 5.3).
- ProPresenter text presentations (sermon notes, pasted scripture such as "Acts 16 22-26 NLT") import as plain text slides.
- Media files are reused from their original folders by importing them into the library.
- Templates are rebuilt by hand. There are usually only a few.

### 7.5 Use by other churches

Simeon said other churches may use the app (D8). Version 1 still targets one church, but these rules apply from the start so nothing has to be torn out later.

**Planning Center sign-in**
- Personal Access Tokens are tied to the organization that creates them [Verified: planningcenter/developers README]. Any church can create its own and paste it in, so this works from day one and stays as the fallback.
- OAuth 2 gives a "Sign in with Planning Center" button. The catch: the standard authorization-code flow uses a client secret, and anything compiled into an open-source desktop app is public. Options, to settle with a spike once OAuth is needed:
  1. **PKCE without a secret**, if Planning Center supports public clients. Not confirmed in the docs I could read [Unverified]; ask in the planningcenter/developers GitHub issues if the docs don't say.
  2. **A tiny token-exchange service** run by the project that holds the secret and swaps codes for tokens. Works with any OAuth provider, but adds a server to host, secure, and pay for.
  3. **Each church registers its own OAuth app** and enters its own client ID and secret. No server, but no better than a token for volunteers.
- Default: ship with tokens only, add option 1 if Planning Center supports it, otherwise decide between 2 and staying with tokens based on how many churches are actually using it.
- Rate limits are per user [Third-party], so many churches don't share one limit. A project-run exchange service (option 2) would only handle sign-in, not API traffic.
- Planning Center may have rules for apps used by many organizations (app listing, branding, review) [Unverified]; check before advertising the integration.

**Content licensing is always per church**
- The app ships **no** copyrighted song lyrics or Bible text, and no shared song library between churches. Each church brings its own CCLI license, Bible permissions, and API keys.
- Each church enters its Bible API keys (API.Bible, the ESV API) in settings. The app never has a key built in. A shared project key would make the project the licensee for every church's usage, which the providers' terms may not allow [Unverified]. ESV's API is limited to non-commercial use [Verified: Crossway permissions].
- Settings hold the church's CCLI license number so the credit region (5.4) can show it [Assumption about what CCLI's license requires on screen; confirm].
- Translation records carry their license basis per library, so a library moved to another church doesn't carry permissions with it. The export screen warns when a library contains copyrighted translation text.

**Distribution and updates**
- macOS: other churches need a Developer ID-signed and notarized build, or Gatekeeper will block or warn on launch. That needs an Apple Developer Program membership (annual fee) [Unverified: current price and terms]. For the one church, an unsigned local build is fine.
- Windows: unsigned installers trigger SmartScreen warnings; a code-signing certificate costs money each year [Unverified: current options]. Only matters once Windows is supported.
- Updates: an "update available" check against GitHub Releases, with release notes, and never auto-installing during a service window. Automatic install can come later.
- Version the library format and migrate it on open; never let a newer library silently open in an older app.

**Settings and data per church**
- Everything church-specific (name, logo, CCLI number, Planning Center connection, API keys, default templates, MIDI mappings, display assignments) lives in the church's library or the OS keychain, never in the app bundle or source code.
- Display assignments and MIDI mappings are per computer, since churches (and campuses) have different hardware.
- No telemetry. If crash reports are added, they're opt-in, show what will be sent, and contain no service content or tokens.

**Support and project health**
- Written docs become a deliverable: install, connect Planning Center, add translations, set up outputs, MIDI setup with Playback and Ableton, and backup and restore.
- Public issue tracker with templates for bug reports, plus a support policy that says plainly this is volunteer-maintained with no guaranteed response time.
- Contributions: GPLv3 stays (7.1). Add a `CONTRIBUTING.md` and decide whether to require a Developer Certificate of Origin sign-off, which keeps relicensing questions clear [Assumption: DCO rather than a CLA, which is lighter for volunteers].
- Hardware variety matters more: Windows support (D1) moves up in priority if interested churches run Windows, and the Phase 0 benchmarks should be repeated on an older or lower-end machine.
- Localization: the UI isn't translated in v1, but strings are kept translatable from Phase 1 so another language can be added later.

---

## 8. Product decisions

Decided by Simeon on 2026-11-21 unless marked open.

| ID | Decision | Answer |
|---|---|---|
| D1 | Platforms | **macOS first.** Windows and Linux are a plus. Keep the code portable, run compile-only CI on Windows and Linux from Phase 1, and test and package those platforms after v1. |
| D2 | Final UI framework | **Qt 6** ([ADR 0001](adr/0001-ui-framework.md)), pending confirmation on the church Mac (#1). |
| D3 | Project license | **GPLv3** ("whatever makes the most sense"; reasoning in 7.1). |
| D4 | Bible translations | **KJV, NLT, CSB, NKJV, maybe ESV.** Updated 2026-12-01 ([ADR 0003](adr/0003-bible-text-sources.md)): KJV, BSB, WEB and LSV ship in the app. The church enters its own API keys for ESV, NLT, NKJV and CSB. Paste-in covers any translation. Publisher licenses for full local text come later (7.1). |
| D5 | Sermon slides | **Non-editable import is fine and animations don't matter.** |
| D6 | PowerPoint availability | **Often not installed** on the presentation computer. LibreOffice is the primary converter and PDF import is always available (5.7). |
| D7 | Lower thirds | **Configurable: main screen, livestream, or both** (5.5). |
| D8 | Use by other churches | **Possibly.** v1 targets your church; the rules in 7.5 apply from the start (no bundled content, per-church keys and licenses, auth behind an interface). Public release work comes after v1. |
| D9 | Which presentation computer and displays the church uses | **Open.** Record the model, macOS version, and display models during Phase 0. |
| D10 | Planning Center sign-in for other churches | **Open, later.** Tokens first; OAuth approach (PKCE, exchange service, or per-church app) decided after checking Planning Center's support (7.5). |
| D11 | Paying for code signing (Apple Developer Program, later a Windows certificate) | **Open, later.** Only needed when other churches start downloading builds. |
| D12 | Slide layers and template editing | **Layered like Photoshop**: a slide changes only the layers it carries, so a background clicked before a song survives its lyric slides (5.2). Users edit font, size, weight, position, and transitions per template, and can override them per slide (5.4). **Cuts by default**, fade and others as options. |
| D13 | Libraries | **Several, after v1** (2026-12-10). Each library can hold any kind of content: songs, presentations, media, and readings. v1 opens one library. Issue #431 settles what libraries share, such as templates, settings, and the group list, and how an item in one library refers to another. An ADR records that decision before the feature is built. |
| D14 | A separate Bible mode | **Not for now** (2026-12-10; updated 2026-12-14). Readings are added through the service list and search ([Phase 4 spec](specs/phase-4-scripture.md), section 6), and a quick lookup with history that takes a passage live without adding it to a service (#416) is in v1. |

---

## 9. Explicit assumptions

- One presentation Mac, Apple Silicon, with at least two external displays (projector or TV plus stage monitor) [Assumption; record actual models and macOS version in Phase 0].
- Playback or Ableton run on a separate machine or the same Mac and connect via IAC, a USB MIDI interface, or network MIDI.
- Typical service: 4 to 7 songs, 1 to 3 scripture readings, 1 sermon deck, a few announcements.
- One operator per service, often a volunteer.
- ProPresenter remains available as a fallback throughout development.
- Target cue-to-screen latency under 100 ms and slide-change latency under 50 ms; these are design targets, not measured values.

---

## 10. Recommended first prototype

**P1, the output spike, in Qt 6 (Qt Quick plus C++).** It is the riskiest and most framework-dependent part of the whole system, and it decides the stack. Scope it to about two weekends:

1. An operator window with buttons and keyboard shortcuts for next, previous, and clear.
2. Two output windows, each assigned to a chosen display and fullscreen, with saved display assignment.
3. A looping video background (test files from 6.1) under centered lyric text that crossfades between ten hard-coded slides. The stage window shows current and next text without video.
4. An on-screen frame counter and a log of dropped frames, CPU, and memory.
5. A test of one decoder feeding both windows versus one decoder per window.

Run it for two hours on the church's presentation Mac, then unplug and replug the stage display. If it passes the criteria in Phase 0, commit to Qt. If it fails in a way that Qt can't work around, build the same spike in Avalonia with LibVLCSharp before considering anything else.

---

## Sources

Official documentation unless noted.

- Qt Releases and LTS: https://doc.qt.io/qt-6/qt-releases.html, https://www.qt.io/development/qt-framework/qt-lts
- Qt Licensing (GPL-only modules): https://doc.qt.io/qt-6/licensing.html
- Qt Multimedia (backends, FFmpeg licensing, codec patents): https://doc.qt.io/qt-6.8/qtmultimedia-index.html
- Qt FFmpeg hardware decoding configuration: https://doc.qt.io/qt-6/advanced-ffmpeg-configuration.html
- QMediaPlayer (single output, loops): https://doc.qt.io/qt-6/qmediaplayer.html
- Qt Quick Window (screen, visibility): https://doc.qt.io/qt-6/qml-qtquick-window.html
- Avalonia FAQ (license, Pro Media Player): https://avaloniaui.net/FAQ
- Avalonia window management (Screens API): https://docs.avaloniaui.net/docs/app-development/window-management
- Avalonia macOS guide (Metal rendering, NativeControlHost layering): https://docs.avaloniaui.net/docs/platform-specific-guides/macos
- LibVLCSharp.Avalonia: https://www.nuget.org/packages/LibVLCSharp.Avalonia/
- Tauri webview versions: https://v2.tauri.app/reference/webview-versions/
- Tauri window API typings: https://cdn.jsdelivr.net/npm/@tauri-apps/api@2.10.1/window.d.ts
- wxWidgets licence: https://wxwidgets.org/about/licence/
- wxMediaCtrl backends (wxPython docs, may lag wxWidgets): https://docs.wxpython.org/wx.media.MediaCtrl.html
- RtMidi: https://caml.music.mcgill.ca/~gary/rtmidi/index.html
- midir: https://docs.rs/crate/midir/
- DryWetMIDI supported OS: https://melanchall.github.io/drywetmidi/articles/dev/Supported-OS.html
- Windows MIDI Services announcement: https://blogs.windows.com/windowsexperience/2026/02/17/making-music-with-midi-just-got-a-real-boost-in-windows-11/
- Apple IAC Driver: https://support.apple.com/guide/audio-midi-setup/transfer-midi-information-between-apps-ams1013/mac
- Ableton Program Change: https://help.ableton.com/hc/en-us/articles/209070489-Sending-Program-Change-messages-from-Ableton-Live
- MultiTracks Playback MIDI cues: https://helpcenter.multitracks.com/en/articles/5354415-midi-out-series-5-build-midi-cues-in-playback
- Planning Center developers (auth): https://github.com/planningcenter/developers ; API docs: https://developer.planning.center/docs/
- Planning Center rate limits (third-party): https://www.usecarly.com/blog/planning-center-api/
- Planning Center item fields (third-party generated client): https://pub.dev/documentation/planningcenter_api/latest/planningcenter_api/PcoServicesItem-class.html
- PowerPoint for Mac export: https://support.microsoft.com/en-us/powerpoint/export-your-powerpoint-for-mac-presentation-as-a-different-file-format
- PowerPoint Slide.Export (Windows VBA): https://learn.microsoft.com/office/vba/api/powerpoint.slide.export
- PresentationML structure: https://learn.microsoft.com/en-us/office/open-xml/presentation/structure-of-a-presentationml-document
- LibreOffice soffice options: https://dyn.manpages.debian.org/testing/libreoffice-common/soffice.1
- ESV permissions: https://www.crossway.org/permissions/
- API.Bible caching: https://care.api.bible/article/401-caching-content
- World English Bible: https://ebible.org/details.php?all=1&id=engwebp
- KJV copyright notes: https://ebible.org/KJV/copr.htm
- NLT permissions (Tyndale): https://www.tyndale.com/permissions
- NKJV permissions (HarperCollins Christian): https://www.harpercollinschristian.com/permissions/
