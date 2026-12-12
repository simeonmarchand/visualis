# Visualis

A free, open-source desktop presentation app for church services: Planning Center import, lyrics over video backgrounds, scripture, sermon slides, a stage display, and MIDI cues.

**Status.** Visualis is in development and has not run a live service yet. It runs only on macOS for now. CI compiles it on Linux and Windows, but nobody runs it there.

## What works

### On `main` today

- **Songs.** Import ProPresenter 7 songs, paste lyrics with section labels, or import songs exported as Visualis JSON. Edit groups, arrangements and slides, and set church-wide group names, colors and hot keys.
- **Services and Planning Center.** Build a service by hand, or sign in to Planning Center with a Personal Access Token and import a plan. Imported songs match songs in the library automatically, and unmatched songs show as placeholders. Re-importing a plan keeps your local edits. Each service shows its item count and total media length.
- **Running a service.** Show mode lays out the whole service as slide tiles. Move through it with the arrow keys, the space bar and group hot keys. You can also go to black or to your logo. Edit mode edits slides, Reflow mode edits lyrics, and Theme mode edits templates. One search box finds songs, lyrics, media and Bible verses. It finds verses by reference or by words.
- **Outputs.** Visualis shows borderless audience and stage outputs on the displays you choose. One click turns each output on or off. The outputs come back when you unplug and replug a display. They keep the displays from sleeping. After a crash, Visualis reopens on the same slide.
- **Templates and backgrounds.** The template editor sets fonts, colors, text shadows and outlines, and text box positions. Each slide can override its template. Still and looping video backgrounds come from a media library with thumbnails. Slide changes are cuts by default, and a template or a slide can use a fade instead. A pre-service check warns about missing media.
- **Stage display.** Design stage layouts that show the current and next slide's text, the item title, the group name, notes and a clock.
- **Scripture.** KJV, BSB, WEB and LSV ship with the app. Type a reference, or paste in a passage from another translation. Show one translation, or show two side by side or alternating. Import readings from Planning Center.
- **PowerPoint.** Drop a PowerPoint, Keynote or OpenDocument deck, or a PDF of one, on a service. You can also choose Presentation… from the service's + menu. LibreOffice converts a deck in the background. A PDF needs no converter. Both become a presentation item. Show mode displays its slides as tiles. You step through the slides the same way you step through a song, and each slide appears on the audience output over the background. The Import PowerPoint command in the File menu finds LibreOffice, or tells you how to install it if it isn't installed. The app detects a deck's missing fonts but doesn't list them yet.

### Not yet tested at the church

Everything above has automated tests on a development Mac. Nobody has run any of it on the church's presentation Mac, projector or stage screen. Four sets of checks are still open:

- The [Phase 0](https://github.com/simeonmarchand/visualis/milestone/1) checks on the church's Mac, MIDI rig and sermon decks.
- The [Phase 1 acceptance run](https://github.com/simeonmarchand/visualis/milestone/2) on the real projector and stage screen.
- The [Phase 2 acceptance run](https://github.com/simeonmarchand/visualis/milestone/3) with the church's real Planning Center plan.
- A 2-hour soak test over looping video, part of [Phase 3](https://github.com/simeonmarchand/visualis/milestone/4).

[docs/church-visit-checklist.md](docs/church-visit-checklist.md) lists the steps for every check except the soak test.

### In progress and next

- **[Phase 3: Templates and backgrounds](https://github.com/simeonmarchand/visualis/milestone/4).** Finish the slide and template editors, Show mode, stage layouts, video playback controls and an on-screen copyright line.
- **[Phase 4: Scripture](https://github.com/simeonmarchand/visualis/milestone/5).** Add ESV, NLT and API.Bible translations. Each church supplies its own keys, and Visualis caches the text before the service.
- **[Phase 5: PowerPoint import](https://github.com/simeonmarchand/visualis/milestone/6).** Show a deck's conversion progress, errors and missing fonts. Show speaker notes on the stage display. Re-import a deck when it changes.
- **[Phase 6: MIDI automation and lower thirds](https://github.com/simeonmarchand/visualis/milestone/9).** Let Ableton and Playback cue slides over MIDI. Add lower thirds and a livestream output.
- **[Phase 7: Hardening and shadow services](https://github.com/simeonmarchand/visualis/milestone/8).** Add backup and restore, library export, logging, a signed build, and a fuller pre-service check that covers displays, MIDI and the plan. Then run Visualis beside ProPresenter for several Sundays before it runs services on its own.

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
- `docs/adr/`: architecture decision records.
- `spikes/`: throwaway prototypes that answer the risks in plan section 6.

## License

GPLv3. See [LICENSE](LICENSE) and [THIRD_PARTY_NOTICES](THIRD_PARTY_NOTICES).
