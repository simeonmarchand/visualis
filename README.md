# Visualis

A free, open-source desktop presentation app for church services: Planning Center import, lyrics over video backgrounds, scripture, sermon slides, a stage display, and MIDI cues.

**Status:** in development, and not yet used in a live service. It runs on macOS only for now; CI compiles it on Linux and Windows, but nobody runs it there.

## What works

### On `main` today

- **Songs:** import ProPresenter 7 songs, paste lyrics with section labels, or export and import songs as JSON. Edit groups, arrangements and slides, with church-wide group names, colors and hot keys.
- **Services and Planning Center:** build services by hand, or sign in to Planning Center with a Personal Access Token and import a plan. Songs match the library automatically or show as placeholders. Re-importing a plan keeps your local edits. A service shows its item count and total media length.
- **Running a service:** Show mode lays out the whole service as slide tiles. Use the arrow keys, space, and group hot keys to move through it, and go to black or to your logo. Edit, Reflow and Theme modes edit slides, lyrics and templates. One search covers songs, lyrics, media and Bible verses, by reference or by words.
- **Outputs:** borderless audience and stage outputs on the displays you choose, each turned on and off with one click. They survive unplugging and replugging a display. They keep the displays awake, and after a crash Visualis comes back on the same slide.
- **Templates and backgrounds:** a template editor for fonts, colors, text shadows and outlines, and text box positions, with per-slide overrides. Still and looping video backgrounds come from a media library with thumbnails. Changes are cuts by default, with a fade as a template or slide option. A check before the service warns about missing media.
- **Stage display:** layouts you design, showing the current and next slide's text, item title, group name, notes and a clock.
- **Scripture:** KJV, BSB, WEB and LSV ship with the app. Type a reference or paste in a passage from another translation, show one translation or two side by side or alternating, and import readings from Planning Center.
- **PowerPoint:** File › Import PowerPoint finds LibreOffice, or says how to install it. Converting a deck to slide images and reporting missing fonts work under the hood, but you can't add a deck to a service yet, so sermon slides can't be shown today.

### Not yet tested at the church

Everything above has automated tests on a development Mac, but none of it has been run on the church's presentation Mac, projector or stage screen. The open checks are the [Phase 1 acceptance run](https://github.com/simeonmarchand/visualis/milestone/2) (real projector and stage screen), the [Phase 2 acceptance run](https://github.com/simeonmarchand/visualis/milestone/3) (the church's real Planning Center plan), and a 2-hour soak over looping video ([Phase 3](https://github.com/simeonmarchand/visualis/milestone/4)), as well as the [Phase 0](https://github.com/simeonmarchand/visualis/milestone/1) checks on the church's Mac, MIDI rig and sermon decks. [docs/church-visit-checklist.md](docs/church-visit-checklist.md) lists the steps for all of them except the soak.

### In progress and next

- **[Phase 3: Templates and backgrounds](https://github.com/simeonmarchand/visualis/milestone/4):** finishing the slide editor, stage layouts, video playback controls and an on-screen copyright line.
- **[Phase 4: Scripture](https://github.com/simeonmarchand/visualis/milestone/5):** ESV, NLT and API.Bible translations with per-church keys, cached ahead of the service.
- **[Phase 5: PowerPoint import](https://github.com/simeonmarchand/visualis/milestone/6):** decks and PDFs as presentation items in a service, speaker notes on stage, re-import when a deck changes.
- **[Phase 6: MIDI automation and lower thirds](https://github.com/simeonmarchand/visualis/milestone/9):** slide cues from Ableton and Playback over MIDI, lower thirds, and a livestream output.
- **[Phase 7: Hardening and shadow services](https://github.com/simeonmarchand/visualis/milestone/8):** backup and restore, a fuller pre-service check (displays, MIDI and the plan), logging, a signed build, and running beside ProPresenter for several Sundays before it runs services on its own.

[Later (after v1)](https://github.com/simeonmarchand/visualis/milestone/10) collects what comes after that. [docs/DEVELOPMENT_PLAN.md](docs/DEVELOPMENT_PLAN.md) section 4 has the full roadmap.

## Build

Requires macOS, Qt 6.8 or newer, CMake 3.21+, and Ninja (`brew install qt cmake ninja`).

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
