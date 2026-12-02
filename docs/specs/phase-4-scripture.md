# Phase 4 spec: Scripture

**Status:** Draft for review, 2026-12-01. Milestone: "Phase 4: Scripture".

**This spec replaces two things:** the Phase 4 deliverables in [DEVELOPMENT_PLAN.md](../DEVELOPMENT_PLAN.md) (plan 4), and the "Plan for the app" list in plan 7.1. The decision behind the change is recorded in [ADR 0003](../adr/0003-bible-text-sources.md).

## Goals

- **Fast passages:** type or import a reference and get split slides with attribution in under 2 s, in any translation the church has rights to.
- **Sunday safety:** scripture never blocks an output. Missing text shows as a warning before the service, and BSB or a pasted passage takes its place.
- **Licensing:** no copyrighted text goes in the repository or the app bundle, and every translation has a recorded license basis.

## Non-goals for Phase 4

- **Publisher full-text licenses and encrypted text on disk.** The source interface leaves room for them; nothing more (ADR 0003).
- **Deuterocanonical books.** The reference parser covers the 66-book canon.
- **Converting ProPresenter scripture presentations** ("Acts 16 22-26 NLT", spike finding 7) into Scripture items. This belongs to plan 7.4.
- **Scripture on the lower third.** That is Phase 6.

## What exists today

| Piece | Where | State |
|---|---|---|
| Scripture service item | `ServiceItem::Kind::Scripture`, `core/service/service.h` | Exists. `body` is the reference as written. |
| Scripture template kind | `TemplateKind::Scripture`, `core/template/template.h` | Exists, but there's no built-in scripture template, so it falls back to Lyrics. |
| Reference recognizer | `findScriptureReference`, `core/scripture/reference.{h,cpp}` | Recognizes a reference inside a title. Doesn't parse it into ranges. Its 66-book table is private to the file. |
| Planning Center import | `importedItem`, `core/pco/planimport.cpp` | Turns titles that hold a reference into Scripture items. |
| Expansion | `liveItem`, `core/live/liveitem.cpp` | Scripture takes the `default:` branch and gets no slides. `render()` puts text only in the `main` region. |
| Audience output | `app/qml/AudienceLyrics.qml` | Draws only `content.regions.main`. |
| Search | `GlobalSearch` (`app/library/globalsearch.h`), `SearchPanel.qml` | A comment saves a place for a Bible group. |
| Slide editor | #181 (SlideEditorShell, with a `PassageDocumentPanel`) | Open. |
| Secrets | `CredentialStore`, `app/pco/credentialstore.h` | Keychain, but typed to `PcoCredentials`. |
| Spike | `spikes/scripture/` (P5) | Schema, parser rules, USFX importer, and findings on gaps, merged verses, psalm titles and markup. |

---

## 1. Where the text comes from

Core has a `VerseSource` interface. Everything above it asks for `verses(translation, ranges)` and gets back a `Passage` or an error. Nothing above it knows where the text came from.

| Source | Translations | Where the text lives | In Phase 4 |
|---|---|---|---|
| `bundled` | KJV, BSB, WEB, LSV | `bibles.sqlite` in the app bundle's Resources, read-only | yes |
| `api` | ESV (api.esv.org), NLT (api.nlt.to), NKJV and CSB (API.Bible) | the `scripture_cache` table in the library, with expiry | yes |
| `pasted` | any | the service item | yes |
| `licensed` | future publisher agreements | an imported file in the library folder | interface only |

### 1.1 Bundled translations

- **Build:**
  - `scripts/fetch-bibles.sh` downloads USFX from eBible.org into a git-ignored folder and checks each file against a pinned SHA-256.
  - `tools/bible-build` is a small C++ tool that uses the core USFX importer to write `bibles.sqlite`. CMake runs it when the downloads are present.
  - CI runs the same script.
  - Bible text is never committed (project rule). That applies to public-domain text too, so that only one process decides what goes into the bundle.
- **Schema:** the spike's `translation`, `book` and `verse` tables (`spikes/scripture/import_usfx.py`):
  - `verse_end` greater than `verse` for merged verses (spike finding 4)
  - an empty row for each verse a translation omits (finding 3)
  - verse 0 for psalm titles (finding 6)
  - a paragraph flag
  - `markup` with `<wj> <i> <sc> <br>` (finding 7)
- **Size:** the spike's two translations took 22 MB, so four come to about 45 MB. If that is too large, measure storing only `markup` and deriving the plain text from it.
- **Checks before bundling** (tracked on the S2 issue):
  - eBible.org publishes USFX for BSB and LSV.
  - BSB is dedicated to the public domain.
  - The LSV license (believed to be CC BY-SA 4.0) allows shipping it next to a GPLv3 app as a separate work, and record the attribution it requires.
  - Add notes for all four to `THIRD_PARTY_NOTICES`, including the KJV's Crown patent in the UK (plan 7.1).

### 1.2 API translations

Each church enters its own keys (plan 7.5). These terms come from Simeon's research on 2026-12-01. Each one has to be confirmed against the provider's terms page before S8 starts.

| Provider | Translations | Terms to respect |
|---|---|---|
| Crossway, api.esv.org | ESV | Non-commercial use. At most 500 verses cached. |
| Tyndale, api.nlt.to | NLT | Limits and on-screen notice to confirm. |
| API.Bible, free plan | NKJV, CSB | Up to 3 copyrighted Bibles and 5,000 calls a month. Cached text refreshed within 30 days. Text never modified. Whether FUMS usage reporting is required is to confirm. |

None of these APIs may be used to download a whole Bible. The app fetches only the passages a service uses.

### 1.3 Pasted passages

Pasted text is kept on the service item that uses it, not in a shared cache, so the library never collects a translation over time (plan 7.1). See section 7.

### 1.4 Licensed full text (later)

A `licensed` source reads an imported file from the library folder and uses the same `VerseSource` interface. It's out of scope for Phase 4. The test of the design is that adding it later changes no code above `VerseSource`.

## 2. Translation registry and licensing record

Library migration **v9** (`Library::migrations()`) adds `bible_translation`:

| Column | Values |
|---|---|
| `id`, `abbrev`, `name` | |
| `source` | `bundled`, `api_esv`, `api_nlt`, `api_bible`, `pasted`, `licensed` |
| `source_config` | JSON, e.g. the API.Bible bible id |
| `license_basis` | `public_domain`, `open_license`, `api_terms`, `quotation_limits`, `publisher_license` |
| `attribution_short` | e.g. "NLT" |
| `attribution_full` | optional full notice, for translations that require one |
| `enabled` | |

- Bundled translations are registered on first run and can't be edited or removed.
- **The store refuses a translation without a `license_basis`.** This is the Phase 4 acceptance criterion from plan 4.
- **API keys go in the Keychain, never in the library.**
  - `CredentialStore` becomes a store for generic secrets, keeping the Planning Center use as one entry. Each provider gets its own service name: `org.visualis.Visualis.bible.<provider>`.
  - The same rule applies as today: no Keychain calls on the GUI thread.
- **Settings → Bibles:**
  - lists each translation with its source and status
  - takes the keys and has a "Test key" button
  - sets the church's **default translation** (KJV unless changed) and its **fallback translation** (BSB)

## 3. Reference parsing

Port `spikes/scripture/refparse.py` into `core/scripture/`. `findScriptureReference` stays as it is.

### API

- `parseReference(QString)` returns either a list of `VerseRange { book, startChapter, startVerse?, endChapter, endVerse? }` or a `ReferenceError` whose message is fit to show the operator.
- `formatReference(ranges)` gives the display form: "Romans 8:28–39", "Psalm 23", "Jude 3–5".
- The book table moves from `reference.cpp`'s anonymous namespace into `core/scripture/books.h`, so the recognizer and the parser share one table.

### Parsing rules (spike finding 8)

- After a comma, a bare number is a verse ("John 3:16, 18"). After a semicolon, it's a chapter ("John 3:16; 4").
- In a one-chapter book, "Jude 1" is the whole book and "Jude 3" is verse 3.
- An ambiguous abbreviation asks instead of guessing: "'Ju' could be Judges or Jude".
- A range can cross chapters ("John 3:16-4:2").

### Validating against a translation

Resolving a reference checks the request against the translation: that the chapter and verse exist, and that the translation has the book. Error messages name the translation: "John 3 has 36 verses in KJV, not 40".

### Tests

The cases in `spikes/scripture/test_refparse.py` become data-driven rows in `tests/tst_scripture.cpp`.

## 4. Passages and slide splitting

```
Passage { translation, ranges, verses[] }
Verse   { book, chapter, verse, verseEnd, paragraph, text, markup, missing }
```

`missing` marks a verse the translation leaves out, such as Acts 8:37 in WEB, NLT and ESV.

### Splitter

`splitPassage(passage, TextMeasure&, options)` returns `QList<PassageSlide>`. It lives in core.

**`TextMeasure` is an interface, because core links only Qt Core.** There are two implementations:
- core has one with a budget of characters and lines, for tests
- the app has one built on `QTextLayout`, which measures against the template's `main` frame at the region's target size

### Splitting rules

1. Fill each slide with whole verses. Break at a paragraph mark rather than squeeze one more verse onto the last line.
2. If one verse doesn't fit even at `minSize`, split it at sentence punctuation. If that isn't enough, split at `;`, `:` or `,`.
3. Verse numbers appear inline as superscripts. A template option turns them off.
4. A missing verse appears as its number with nothing after it. It never borrows text from a neighboring verse.

### Operator adjustments

The operator can move slide breaks in Reflow mode (`ReflowView.qml`). Breaks they move are saved on the item, keyed by verse id, so they survive when the passage is split again.

## 5. Expansion, templates and outputs

### Resolution happens before `liveItem`

`liveItem` is pure: it takes an item and a `Song` it already has. Recovery relies on that. The live journal saves the service item and the live `Song`, and on relaunch calls `liveItem(item, song)` again (`app/live/recovery.cpp`).

So for scripture:
1. `ServiceList` resolves the passage (source lookup and split) into a **synthetic `Song`**, the same way it loads a song from the library today.
2. `liveItem`'s `Scripture` case renders that Song in the same way as a Song item.

The result is that a crash on a scripture slide comes back with no network and no Bible database (acceptance criterion 5).

### The synthetic Song

- **Groups:** one group per slide chunk. The group label is the verse range ("Romans 8:28–30"), which the stage display shows as the group name.
- **No arrangement:** play order is group order.
- **Each slide carries its text for the `reference` and `attribution` regions.** That needs `regionText` (below), and `songjson` has to save it so the journal keeps it.

### More than one region

- **Slides:** `SongSlide` / `LiveSlide` gain `QHash<QString, QString> regionText`.
- **`render()`:** fills every region it has text for, not only `main`.
- **`AudienceLyrics.qml`:** draws every text region in the template.
- **Scripture regions:**

  | Region | Text |
  |---|---|
  | `main` | the passage |
  | `reference` | "Romans 8:28–30" |
  | `attribution` | `attribution_short`, or the full notice where the translation needs one |
  | `main_2`, `attribution_2` | the second translation, side-by-side layout only |

### Built-in scripture template

`builtInScriptureTemplate()` has the regions `main`, `reference` and `attribution`. A side-by-side variant adds `main_2` and `attribution_2`.

| Template option | Default |
|---|---|
| Verse numbers | on |
| Words of Jesus in red | off |
| KJV italics for words the translators added | on |
| LORD in small caps | on |
| Psalm titles | on |
| Attribution | every slide (Phase 4 acceptance criterion); "last slide only" is an option |

### Markup

Expansion turns the spike's markup into Qt `StyledText`.
- `StyledText` has no small caps, so LORD is drawn uppercase at about 80% size.
- KJV paragraph marks (`¶`) become the paragraph flag. They are not drawn.

## 6. Scripture items in the operator UI

### Adding a reading

- **Service list:** `ServiceList::addScripture(serviceId, reference, at)`. The add menu in `ServicePane.qml` gets "Scripture…".
- **Global search:** gets a **Bible group**. When the query parses as a reference, it offers "Add Romans 8:28–39 (KJV)" in the church's default translation. This fills the place reserved in `GlobalSearch`.

### Editing

This builds on #181. `PassageDocumentPanel` in `SlideEditorShell` has:
- a reference field that re-parses as the operator types and shows errors inline
- a translation picker, one translation by default, with multi-select as an option
- a layout choice: **single** (default), **side by side**, or **alternating**
- "Paste passage…" (section 7)
- the status of each translation:
  - bundled
  - cached until a date
  - needs fetching
  - showing the fallback

### Storage

Migration v9 also adds `service_item.passage`, a JSON column that holds:
- the translations
- the layout
- pasted text for each translation
- slide breaks the operator moved

`body` stays the reference as written.

## 7. Pasted passages

### Spike first

The P5 spike left this out on purpose ("Not covered"). Text copied from Bible Gateway, YouVersion, a publisher's site or Planning Center notes comes in different shapes.

- Collect real samples and keep them locally in `spikes/scripture/paste-samples/`, which is git-ignored.
- Note each shape:
  - inline verse numbers
  - footnote letters like `[a]`
  - section headings
  - a trailing "Romans 8:28 NLT" line or URL
  - copyright lines

### Parser

`parsePastedPassage(text, expectedRanges)` lives in core. It returns a `Passage` plus notes for the operator.
- Verse numbers are matched against the reference the item already has.
- Headings and footnote markers are dropped, and the notes report each one, as `lyricspaste` does.

### Dialog

`PastePassageDialog` follows `PasteSongDialog.qml`. Its preview shows each verse with its number so the operator can confirm the parse.

### Fixtures

Test fixtures are public-domain text (KJV, WEB, BSB) laid out in each site's shape. Copyrighted text is never a fixture.

## 8. API translations

### Where the code goes

- **Core parses each provider's responses into a `Passage`.** Its tests use canned JSON and HTML that hold public-domain text.
- **The app does the networking** with an async `QNetworkAccessManager`, as `PcoClient` does.

### Cache

`scripture_cache(translation_id, book, chapter, verse, verse_end, text, markup, fetched_at, expires_at)` is part of migration v9.

| Provider | Cache rule |
|---|---|
| API.Bible | Expires 30 days after it was fetched. |
| ESV | At most 500 verses. The oldest go first, but never a verse used by a service in the next 14 days. If the cap can't be met, the fetch is refused with a warning. |

### When text is fetched

1. after a Planning Center import or re-import, for every Scripture item whose translation comes from an API
2. when an item's reference or translation changes
3. from "Refresh scripture" on a service

### Rules

- A lookup in the operator's preview times out after **3 s**.
- **Nothing fetches when a slide goes live.**
- The text is used exactly as the provider sent it (API.Bible terms). Splitting into slides is allowed; changing words is not.

### Fallback

Expansion uses only text that's already on hand. If a translation's text is missing or expired:
- the item expands in the fallback translation (BSB), with BSB's attribution
- the item shows a warning badge
- the service's readiness check lists it, as missing media does in Phase 3

## 9. Planning Center import and re-import

### Import

Import already makes Scripture items. Phase 4 adds:
- parsing `body` with `parseReference`
- attaching the church's default translation
- fetching any API translation ahead of time (section 8)
- a note in `PlanImport.notes` when a reference can't be parsed ("Couldn't read reference '…'"), so a bad reference never fails the import

### Re-import

| The reference in Planning Center | What happens |
|---|---|
| Unchanged | Local `passage` edits stay: translations, layout, pasted text, slide breaks. |
| Changed | The diff shows the change. Pasted text is marked stale but kept. Slide breaks are reset. |

The scripture fields join the property test that re-import never loses local edits (`tests/tst_reimportproperties.cpp`).

## Phase 4 acceptance criteria

These replace plan 4's list.

1. "Rom 8:28-39" gives correctly split slides in KJV plus one API or pasted translation in under 2 s. A bundled lookup takes under 50 ms; the spike measured about 1 ms.
2. Each slide shows the translation's required attribution.
3. A translation without a recorded license basis can't be added.
4. With the network off, a service imported the day before shows its NLT reading from the cache. A reading that has nothing cached shows BSB, with a warning visible before the service. The output never waits on a fetch.
5. Killing the app on a scripture slide and relaunching returns to the same slide, with the network off.
6. A scripture slide goes live as fast as a lyric slide (Phase 1 target: under 50 ms).
7. Re-import keeps local scripture edits (property test).

## Slices

One GitHub issue per slice, worked roughly in this order.

| # | Slice | Depends on | Seams to test |
|---|---|---|---|
| S1 (#201) | Reference parser: port `refparse`, shared book table, display form | none | `parseReference`, `formatReference` |
| S2 (#202) | USFX importer, `bibles.sqlite` build (KJV, BSB, WEB, LSV), `BundledSource`, license checks, notices | S1 | importer on a tiny synthetic USFX fixture; `verses()` with gaps, merged verses, psalm titles |
| S3 (#203) | Translation registry (v9), license-basis rule, Settings → Bibles, generic Keychain secrets | S2 | the registry refuses a translation without a basis |
| S4 (#204) | Passage splitter (`TextMeasure`, with budget and `QTextLayout` measures) | S1 | `splitPassage` rules |
| S5 (#205) | Scripture expansion: synthetic Song, `regionText`, built-in scripture template, multi-region output, markup | S2, S4 | `liveItem` Scripture case; `render` regions; journal round trip |
| S6 (#206) | Scripture items in the UI: `addScripture`, add menu, search Bible group, `PassageDocumentPanel`, moving slide breaks | S5, #181 | `ServiceList::addScripture`; QML tests |
| S7 (#207) | Paste-in: sample spike, `parsePastedPassage`, `PastePassageDialog` | S5 | parser on public-domain fixtures in each site's shape |
| S8 (#208) | API translations: ESV, NLT, API.Bible parsers, cache with expiry and cap, prefetch, fallback, readiness warnings | S3, S5 | response parsers, cache eviction, fallback expansion |
| S9 (#209) | More than one translation: side by side (verses paired, gaps, Romans 16:25–27 moved) and alternating | S5 | pairing in expansion |
| S10 (#210) | Planning Center import and re-import for scripture, plus the property test | S6, S8 | `planimport`; re-import property test |
| S11 (#211, stretch) | Full-text Bible search (SQLite FTS5 on `bibles.sqlite`) in global search | S2, S6 | search find step |

### Labels

- Every slice gets `area: scripture`.
- S8 also gets `needs-church`, but only for testing with real keys. It can be built and tested against canned responses.

## Open checks

Each check is tracked on the issue that depends on it.

| Check | Issue |
|---|---|
| BSB and LSV: availability on eBible.org, their licenses, and the attribution each needs | S2 |
| Bundle size with four translations | S2 |
| API.Bible free plan covers NKJV and CSB; whether it requires FUMS reporting | S8 |
| On-screen copyright text required by each API provider | S8 |
| NLT API limits and terms | S8 |
| The ESV 500-verse cache rule | S8 |
