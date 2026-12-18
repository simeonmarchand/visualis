# Visualis

A free, open-source desktop presentation app for church services: Planning Center import, lyrics over video backgrounds, scripture, sermon slides, a stage display, and MIDI cues.

**Status.** Visualis is in development and has not run a live service yet. It runs only on macOS for now. CI compiles it on Linux and Windows, but nobody runs it there.

## What works

### On `main` today

- **Songs.** Import ProPresenter 7 songs, paste lyrics with section labels, or import songs exported as Visualis JSON. Edit groups, arrangements, slides, and song metadata (artist, album, publisher, year, CCLI, copyright, artwork), and set church-wide group names, colors and hot keys. Show a copyright and CCLI credit line on a song's first or last slide.
- **Services and Planning Center.** Build a service by hand, or sign in to Planning Center with a Personal Access Token and import a plan. Imported songs match songs in the library automatically, and unmatched songs show as placeholders. Re-importing a plan keeps your local edits. Services imported from Planning Center are marked in the list, headers have colors and settings, and each service shows its item count and total media length.
- **Running a service.** Show mode lays out the whole service as slide tiles (with media thumbnails and slide backgrounds), a list view, or a text view, with a thumbnail size slider. Move through slides with the arrow keys, the space bar and group hot keys. Clear text, clear background, go to black, or go to your logo with one action. Edit mode edits slides, Reflow mode edits lyrics or reading breaks, and Theme mode edits templates. One search box finds songs, lyrics, media and Bible verses by reference or by words. [docs/operator-quick-start.md](docs/operator-quick-start.md) walks an operator through a service.
- **Outputs.** Visualis shows borderless audience and stage outputs on the displays you choose. One click turns each output on or off. The outputs come back when you unplug and replug a display. They keep the displays from sleeping. After a crash, Visualis reopens on the same slide.
- **Templates and backgrounds.** Theme mode edits lyrics, title, and stage templates: fonts, colors, text shadows and outlines, box fills and opacity, text box positions, and adding, removing, renaming and reordering regions. Each slide can override its template. Still and looping video backgrounds come from a media library with thumbnails, with play/pause, scrub, and fade in/out controls in the right rail. Slide changes are cuts by default, and a template or a slide can use a fade instead. A pre-service check warns about missing media, and Visualis can search chosen folders to restore missing files automatically.
- **Stage display.** Design stage layouts with styled boxes and text, a layout background color, static labels, customizable clock formats (12/24-hour, AM/PM, seconds), look-ahead across the service (next slide, notes, group, and arrangement), and current/next slide images or an audience output mirror.
- **Scripture.** KJV, BSB, WEB and LSV ship with the app. Type a reference, or paste in a passage from another translation. Show one translation, or show two side by side or alternating. Import readings from Planning Center.
- **PowerPoint.** Drop a PowerPoint, Keynote or OpenDocument deck, or a PDF of one, on a service, or choose Presentation… from the service's + menu. LibreOffice converts a deck in the background with a progress and error UI, reports missing fonts, extracts speaker notes for the stage display, and watches the source file so a changed deck can be re-imported. A PDF needs no converter. A folder of PNG or JPEG slides also needs no converter, and when the program that made the deck exports the slides, they keep the deck's fonts. Show mode displays presentation slides as tiles over the background.
- **MIDI.** Settings lists connected MIDI inputs, remembers disconnected ones, and recovers when devices disconnect and reconnect.

### Not yet tested at the church

Everything above has automated tests on a development Mac. Nobody has run any of it on the church's presentation Mac, projector or stage screen. Four sets of checks are still open:

- The [Phase 0](https://github.com/simeonmarchand/visualis/milestone/1) checks on the church's Mac, MIDI rig and sermon decks.
- The [Phase 1 acceptance run](https://github.com/simeonmarchand/visualis/milestone/2) on the real projector and stage screen.
- The [Phase 2 acceptance run](https://github.com/simeonmarchand/visualis/milestone/3) with the church's real Planning Center plan.
- A 2-hour soak test over looping video, part of [Phase 3](https://github.com/simeonmarchand/visualis/milestone/4).

[docs/church-visit-checklist.md](docs/church-visit-checklist.md) lists the steps for every check except the soak test.

### In progress and next

- **[Phase 3: Templates and backgrounds](https://github.com/simeonmarchand/visualis/milestone/4).** Undo/redo for slide and template edits, box stroke/shadow and aspect-ratio lock, solid-color and template backgrounds, per-slide text in added template boxes, live transitions, video loop vs. play-once and audio playback, right-rail stage layout switching, and the 2-hour video soak.
- **[Phase 4: Scripture](https://github.com/simeonmarchand/visualis/milestone/5).** Quick live scripture lookup without adding to a service, separate verse and reference templates, a dedicated Scripture section in Theme mode, and API translations (ESV, NLT, API.Bible — waiting on church API keys; non-blocking for initial shadow runs).
- **[Phase 5: PowerPoint import](https://github.com/simeonmarchand/visualis/milestone/6).** List, reuse, and delete presentations in the library; optional PowerPoint for Mac conversion when installed; acceptance across ten real sermon decks.
- **[Phase 6: MIDI automation and lower thirds](https://github.com/simeonmarchand/visualis/milestone/9).** MIDI and keyboard mapping table, learn mode, activity monitor and cue log, one-click MIDI disable, lower-third templates and layer, and a livestream output window with per-template routing.
- **[Phase 7: Hardening and shadow services](https://github.com/simeonmarchand/visualis/milestone/8).** Disk I/O throttling for background workers, backup and restore, library export and import, editing text items, rotating app log, a fuller pre-service check (displays, MIDI, plan, scripture, decks), first-run setup, searchable settings, a signed macOS build, and test-suite stabilization. Then run Visualis beside ProPresenter for four shadow services before running three primary services on its own.

The [Later (after v1)](https://github.com/simeonmarchand/visualis/milestone/10) milestone holds the work planned after Phase 7. Section 4 of [docs/DEVELOPMENT_PLAN.md](docs/DEVELOPMENT_PLAN.md) has the full roadmap.

## Build

Requires macOS, Qt 6.8 or newer, CMake 3.21+, and Ninja (`brew install qt cmake ninja`).

Run `scripts/fetch-bibles.sh` once first, or the app builds without the bundled Bibles.

```sh
cmake --preset debug
cmake --build --preset debug
open build/debug/app/Visualis.app
```

The tests build only from the test presets:

```sh
cmake --preset debug-tests
cmake --build --preset debug-tests
ctest --preset debug-tests
```

To install a self-contained build in `/Applications`, double-click `install-mac.command` in Finder, or run `./scripts/package-mac.sh --install`.

## Layout

- `app/`: the application and its QML UI.
- `core/`: data model, parsing, and storage, with no UI.
- `tests/`: automated tests.
- `docs/DEVELOPMENT_PLAN.md`: product goal, roadmap, architecture.
- `docs/operator-quick-start.md`: how to run a service, for volunteer operators.
- `docs/adr/`: architecture decision records.
- `spikes/`: throwaway prototypes that answer the risks in plan section 6.

## License

GPLv3. See [LICENSE](LICENSE) and [THIRD_PARTY_NOTICES](THIRD_PARTY_NOTICES).
