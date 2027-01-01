# Phase 4 spec: Scripture

**Status:** Accepted, 2026-12-01. Milestone: "Phase 4: Scripture".

**This spec replaces two things.** It replaces the Phase 4 deliverables in [DEVELOPMENT_PLAN.md](../DEVELOPMENT_PLAN.md) (plan 4) and the "Plan for the app" list in plan 7.1. [ADR 0003](../adr/0003-bible-text-sources.md) records the decision behind the change.

## Goals

- **Fast passages.** The operator types or imports a reference and gets split slides with attribution in under 2 s, in any translation the church has rights to.
- **Sunday safety.** Scripture never blocks an output. Missing text shows as a warning before the service, and BSB or a pasted passage replaces it.
- **Licensing.** No copyrighted text goes in the repository or the app bundle, and every translation has a recorded license basis.

## Non-goals for Phase 4

- **Publisher full-text licenses and encrypted text on disk.** Phase 4 only leaves room for them in the source interface (ADR 0003).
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
| Search | `GlobalSearch` (`app/library/globalsearch.h`), `SearchPanel.qml` | A comment reserves a place for a Bible group. |
| Slide editor | #181 (SlideEditorShell, with a `PassageDocumentPanel`) | Open. |
| Secrets | `CredentialStore`, `app/pco/credentialstore.h` | Uses the Keychain, but stores only `PcoCredentials`. |
| Spike | `spikes/scripture/` (P5) | Schema, parser rules, USFX importer, and findings on gaps, merged verses, psalm titles and markup. |

---

## 1. Where the text comes from

Core has a `VerseSource` interface. Code above it calls `verses(translation, ranges)` and gets back a `Passage` or an error. No code above it knows where the text came from.

| Source | Translations | Where the text lives | In Phase 4 |
|---|---|---|---|
| `bundled` | KJV, BSB, WEB, LSV | `bibles.sqlite` in the app bundle's Resources, read-only | yes |
| `installed` | public domain or openly licensed ones the church installs from a file (#418) | `installed-bibles.sqlite` in the library folder | added later |
| `api` | CSB, NLT, NKJV and others from API.Bible (#208); ESV from api.esv.org (#638) | memory, and `api-bibles.sqlite` in the library folder, for at most 30 days | API.Bible; ESV later |
| `pasted` | any | the service item | yes |
| `licensed` | future publisher agreements | an imported file in the library folder | interface only |

### 1.1 Bundled translations

- **Build:**
  - `scripts/fetch-bibles.sh` downloads USFX from eBible.org into a git-ignored folder and checks each file against a pinned SHA-256.
  - `tools/bible-build` is a small C++ tool that uses the core USFX importer to write `bibles.sqlite`. CMake runs it when the downloads are present.
  - CI runs the same script.
  - No Bible database, downloaded file or whole book is ever committed (project rule), public domain included, so one process alone decides what goes into the bundle. Tests may commit short public-domain excerpts of a few verses as fixtures.
- **Schema.** Use the spike's `translation`, `book` and `verse` tables (`spikes/scripture/import_usfx.py`), which have:
  - `verse_end` greater than `verse` for merged verses (spike finding 4)
  - an empty row for each verse a translation omits (finding 3)
  - verse 0 for psalm titles (finding 6)
  - a paragraph flag
  - `markup` with `<wj> <i> <sc> <br>` (finding 7)
- **Size.** The spike's two translations took 22 MB, so four come to about 45 MB. If that is too large, measure the size when the database stores only `markup` and derives the plain text from it.
- **Checks before bundling,** tracked on the S2 issue:
  - Confirm that eBible.org publishes USFX for BSB and LSV.
  - Confirm that BSB is dedicated to the public domain.
  - Confirm that the LSV license, believed to be CC BY-SA 4.0, allows shipping the LSV next to a GPLv3 app as a separate work. Record the attribution it requires.
  - Add notes for all four translations to `THIRD_PARTY_NOTICES`, including the KJV's Crown patent in the UK (plan 7.1).

### 1.2 API translations

Each church enters its own keys (plan 7.5). The API.Bible terms were read on 2027-01-01 for #208, from its [terms](https://api.bible/terms-and-conditions), [guides](https://docs.api.bible) and [help center](https://care.api.bible). The ESV terms come from Simeon's research on 2026-12-01, and #638 has to confirm them.

| Provider | Translations | Terms to respect |
|---|---|---|
| Crossway, api.esv.org | ESV | Non-commercial use. At most 500 verses cached. |
| API.Bible, Starter plan (free) | CSB, NLT, NKJV and others | Non-commercial use, up to 3 copyrighted Bibles and 5,000 calls a month. Stored text is refreshed at least every 30 days. The text is never changed, punctuation included. |

Tyndale's own API (api.nlt.to) closed on 2027-01-01, so NLT comes from API.Bible.

API.Bible has more terms, and the app handles them as follows:
- **Credit (section 7).** A slide shows the abbreviation that the API gives. Settings > Bibles shows the translation's name, its full notice, a link to the publisher, and the link to https://api.bible that the Starter plan requires.
- **Usage reports (FUMS, section 14).** Only web apps have to send them, and the guide exempts mobile apps. No page mentions desktop apps. Visualis isn't a web app, so it sends none.
- **Protection of the text (section 12).** The terms ask for DRM, which an open-source app can't really have. Each church accepts the terms with its own key (Simeon, 2027-01-01). Visualis lets only the Mac's user read the stored text and keeps it out of backups and exports. It prints at most 100 verses of it at a time.

The app must not use any of these APIs to download a whole Bible. It fetches only the passages a service uses.

### 1.3 Pasted passages

The service item that uses a pasted passage stores it. No shared cache holds pasted text, so the library never builds up a full translation over time (plan 7.1). See section 7.

### 1.4 Licensed full text (later)

A `licensed` source reads an imported file from the library folder and implements the same `VerseSource` interface. It's out of scope for Phase 4. The design passes if adding it later changes no code above `VerseSource`.

## 2. Translation registry and licensing record

Library migration **v9** (`Library::migrations()`, S3) adds `bible_translation`. Migrations are fixed numbered steps. The later table in this spec (`service_item.passage` in S6) therefore comes in the next migration its slice ships, not in v9.

| Column | Values |
|---|---|
| `id`, `abbrev`, `name` | |
| `source` | `bundled`, `installed`, `api_esv`, `api_nlt`, `api_bible`, `pasted`, `licensed` |
| `source_config` | JSON, for example `{"bibleId": "…"}` for an API.Bible translation |
| `license_basis` | `public_domain`, `open_license`, `api_terms`, `quotation_limits`, `publisher_license` |
| `attribution_short` | for example "NLT" |
| `attribution_full` | optional full notice, for translations that require one |
| `enabled` | |

- The app registers bundled translations on first run. The operator can't edit or remove them.
- **The store refuses a translation without a `license_basis`.** This is acceptance criterion 3, carried over from plan 4.
- **API keys go in the Keychain, never in the library.**
  - `CredentialStore` becomes a store for generic secrets. The Planning Center credentials become one entry in it and keep the service name `org.visualis.Visualis.planning-center`, so an existing token isn't lost. Each provider gets its own service name, for example `org.visualis.Visualis.bible.<provider>`.
  - As today, no Keychain call runs on the GUI thread.
- **The Bibles page in Settings:**
  - lists each translation with its source and status
  - takes the keys and has a "Test key" button
  - sets the church's **default translation** (KJV unless changed) and its **fallback translation** (BSB)

## 3. Reference parsing

Port `spikes/scripture/refparse.py` into `core/scripture/`. `findScriptureReference` stays as it is.

### API

- `parseReference(QString)` returns either a list of `VerseRange { book, startChapter, startVerse?, endChapter, endVerse? }` or a `ReferenceError` with a message the operator can read.
- `formatReference(ranges)` returns the display form, for example "Romans 8:28–39", "Psalm 23" or "Jude 3–5".
- The book table moves from the anonymous namespace in `reference.cpp` into `core/scripture/books.h`, so the recognizer and the parser share one table.

### Parsing rules (spike finding 8)

- After a comma, a bare number is a verse ("John 3:16, 18"). After a semicolon, it's a chapter ("John 3:16; 4").
- In a one-chapter book, "Jude 1" is the whole book and "Jude 3" is verse 3. When other verses of the same book follow a "1", that "1" is verse 1: "Jude 1, 2", "Jude 1; 3-5" (#311), and "Jude 1; Jude 3" (#326).
- For an ambiguous abbreviation, the parser asks instead of guessing, for example "'Ju' could be Judges or Jude".
- A range can cross chapters ("John 3:16-4:2").
- Overlapping ranges show as written (#307). For example, "John 3:16-18; 3:17-20" shows 16, 17, 18, then 17, 18, 19, 20, from the bundled Bibles and from pasted text alike. Only reference comparison merges overlapping ranges, so that reference still names the same verses as "John 3:16-20" (#297).

### Validating against a translation

When the app resolves a reference, it checks that the translation has the book, the chapters and the start verse. Error messages name the translation. For example, "John 3:40-42" gives the error "John 3 has 36 verses in KJV, not 40".

An end verse past the end of its chapter isn't an error. The range ends at that translation's last verse, and the item shows no note (#340). For example, "John 3:16-40" in KJV shows John 3:16-36. Chapters end at different verses in different translations. 3 John 1 has 15 verses in modern translations and 14 in the KJV. In side-by-side layout, the columns can end on different verses.

The bundled Bibles and pasted text follow this rule. The API sources must follow it too, because the rule is part of the `VerseSource::verses` contract in `core/scripture/versesource.h`.

Pasted text has no verse count of its own, so the app uses the bundled Bible's verse count. If the typed end verse is past that count, the app checks the reference like a whole chapter. The pasted text must reach the counted last verse, with no verse missing up to the last pasted verse, and the range ends at the last pasted verse. A range whose start verse is past the count also ends at the last pasted verse. So a paste cut short past the count looks like a translation that ends the chapter there: the app can't tell them apart, and shows the verses that were pasted.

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

**`TextMeasure` is an interface, because core links only Qt Core.** It has two implementations:
- Core has one with a budget of characters and lines, for tests.
- The app has one built on `QTextLayout`. It measures against the `main` frame of the template the item will use, resolved with the same `chooseTemplate`, item overrides and `effectiveStyle` that `liveItem` applies, at the audience output's aspect ratio.

### Splitting rules

1. Fill each slide with whole verses that fit at the region's `maxSize`. Break at a paragraph mark rather than squeeze one more verse onto the last line. (The output can still shrink text toward `minSize`, but filling to `maxSize` keeps scripture slides at a readable size.)
2. If one verse doesn't fit even at `minSize`, split it at sentence punctuation. If that isn't enough, split at `;`, `:` or `,`.
3. Verse numbers appear inline as superscripts. A template option turns them off.
4. A missing verse appears as its number with nothing after it. The splitter never fills it with text from a neighboring verse.

### Operator adjustments

The operator can move slide breaks in Reflow mode (`ReflowView.qml`). The item saves each moved break, keyed by verse id, so the break survives when the app splits the passage again.

## 5. Expansion, templates and outputs

### Resolution happens before `liveItem`

`liveItem` is pure. It takes an item and a `Song` it already has, and recovery relies on that. The live journal saves the service item and the live `Song`. On relaunch, `app/live/recovery.cpp` calls `liveItem(item, song)` again.

So for scripture:
1. `ServiceList` resolves the passage (source lookup and split) into a **synthetic `Song`**, the same way it loads a song from the library today.
2. The `Scripture` case in `liveItem` renders that Song the same way it renders a Song item.

After a crash on a scripture slide, the app recovers the slide with no network and without `bibles.sqlite` (acceptance criterion 5).

### The synthetic Song

- **Groups.** Each slide chunk gets one group. The group label is the verse range ("Romans 8:28–30"), and the stage display shows it as the group name.
- **No arrangement.** Play order is group order.
- **Each group carries its text for the `reference` and `attribution` regions** in `Group::regionText` (below). It lives on `Group`, the stored model, because the journal saves the `Song` through `songToJson`. Anything only on `SongSlide` or `LiveSlide` would be lost on recovery.
- **Template.** The synthetic Song's `defaultTemplate` is `builtInScriptureTemplateId()` unless the item or church picks another scripture template. The `Scripture` case in `liveItem` reads it as the `Song` case does.

### More than one region

- `Group` gains `QHash<QString, QString> regionText`, one chunk per group. `songjson` reads and writes it as an optional key, `Group::operator==` compares it, and `songLimitError` and the journal's size check cover it.
- `songSlides()` copies it into `SongSlide`, and `render()` fills every region it has text for, not only `main`. `LiveSlide` needs no copy, because `content.regions[id].text` already holds it.
- `AudienceLyrics.qml` draws every text region in the template.
- Scripture uses these regions:

  | Region | Text |
  |---|---|
  | `main` | the passage |
  | `reference` | "Romans 8:28–30" |
  | `attribution` | `attribution_short`, or the full notice where the translation needs one |
  | `main_2`, `attribution_2` | the second translation, side-by-side layout only |

  In side-by-side layout, verses pair by number and the splitter measures the longer column of each pair. Alternating layout splits each translation on its own and shows each chunk once per translation.

### Built-in scripture template

`builtInScriptureTemplate()` has the regions `main`, `reference` and `attribution`. A side-by-side variant adds `main_2` and `attribution_2`. Both go in `builtInTemplates()`, so `templateSet()` and recovery's built-in check find them.

**A separate reference look (#417).** The item menu's Reference submenu picks a second scripture template for a reading. That template's `reference` region draws the reference on top of the verse template's regions. The passage and attribution stay with the verse template. The default choice, "Same as the verse", uses the verse template's own `reference` region. If the chosen template is gone or has no `reference` region, the verse template's `reference` region draws the reference, and the item gets a warning.

**Attribution can't silently disappear.** If the template chosen for a Scripture item has no `attribution` region (a lyrics template, say), expansion appends the attribution to the end of `main` and the item gets a warning.

| Template option | Default |
|---|---|
| Verse numbers | on |
| Words of Jesus in red | off |
| KJV italics for words the translators added | on |
| LORD in small caps | on |
| Psalm titles | on |
| Attribution | every slide (acceptance criterion 2), with "last slide only" as an option |

### Markup

Expansion turns the spike's markup into Qt `StyledText`.
- `StyledText` has no small caps, so expansion draws LORD in uppercase at about 80% size.
- Expansion turns KJV paragraph marks (`¶`) into the paragraph flag and doesn't draw them.

## 6. Scripture items in the operator UI

### Adding a reading

- **Service list.** Add `ServiceList::addScripture(serviceId, reference, at)`. The add menu in `ServicePane.qml` gets "Scripture…".
- **Global search.** Search gets a **Bible group**. When the query parses as a reference, it offers "Add Romans 8:28–39 (KJV)" in the church's default translation. This fills the place reserved in `GlobalSearch`.
- **Another translation (#637, added 2026-12-31).** Search and "Scripture…" show the enabled translations under the reference. The operator chooses one by clicking it, pressing ⌘T, or typing it after the reference, as in "John 3:16 BSB". The choice applies to that lookup only. A reading in the default translation stores no translation, so it follows the default. `BibleLibrary::whyNotShown` reports whether a translation can show a passage now.

### Looking up a passage (#416)

Added 2026-12-15. D14 still rules out a separate Bible mode. In search, the Bible and Verses rows have a Show action, as song rows do. Show puts the passage live in the church's default translation and does not add it to the service. Show mode lists the passage's slides with an "Add to service" button. When the search field is empty, search lists the last 20 passages the user looked up. The app keeps this list across launches. If a reference has no text to show, the app refuses it and reports the error, and whatever is live stays live.

### Editing

This builds on #181. `PassageDocumentPanel` in `SlideEditorShell` has:
- a reference field that parses again as the operator types and shows errors inline
- a translation picker that selects one translation by default and can select several
- a layout choice of **single** (default), **side by side** or **alternating**
- "Paste passage…" (section 7)
- the status of each translation, which is one of:
  - bundled
  - cached until a date
  - needs fetching
  - showing the fallback

### Storage

`ServiceItem` gains `passage` (a `QJsonObject`), stored by servicejson and `ServiceStore` in a `service_item.passage` column that S6's migration adds. The live journal saves it with the item. It holds:
- the translations
- the layout
- pasted text for each translation
- slide breaks the operator moved
- the reference template, if the item has one (#417)

`body` stays the reference as written. The keys, and the only code that reads or writes them, are in `core/scripture/itempassage.h`; the column came in migration v10 (#206).

## 7. Pasted passages

### Spike first

The P5 spike left this out on purpose ("Not covered"). Text copied from Bible Gateway, YouVersion, a publisher's site or Planning Center notes arrives in different formats.

- Collect real samples and keep them locally in `spikes/scripture/paste-samples/`, which is git-ignored.
- Record what each format contains, such as:
  - inline verse numbers
  - footnote letters like `[a]`
  - section headings
  - a trailing "Romans 8:28 NLT" line or URL
  - copyright lines

### Parser

`parsePastedPassage(text, expectedRanges)` lives in core. It returns a `Passage` plus notes for the operator.
- The parser matches verse numbers against the reference the item already has.
- The parser drops headings and footnote markers and reports each one as a warning, as `lyricspaste` does.

### Dialog

`PastePassageDialog` follows `PasteSongDialog.qml`. Its preview shows each verse with its number so the operator can confirm the parse.

### Fixtures

Test fixtures use public-domain text (KJV, WEB, BSB) laid out in each site's format. No fixture contains copyrighted text.

## 8. API translations

This section describes API.Bible (#208). ESV has its own rules and comes with #638.

### Where the code goes

- **Core parses the responses** (`core/scripture/apibible.h`) into the same `Verse`s as the bundled Bibles. Its tests use responses that hold public-domain or made-up text.
- **Core keeps the fetched chapters** (`core/scripture/apibibletext.h`), and `BibleSource` reads them.
- **The app keeps the file** (`ApiBibleStore`). It writes all the text at once and tries again if that fails. On a library switch and at quit, it writes whatever is not yet saved. If another program has the file at launch, it keeps trying to read it, and saves nothing until it has.
- **The app requests the chapters.** `ApiBibles` decides what to fetch and when, one chapter at a time. `ApiBibleClient` sends the requests.

### What is stored

- The app fetches **whole chapters**, and only those that a reading or a lookup names. It needs a chapter's real end to apply the rules in section 3 ("Validating against a translation").
- Readings use the chapters in memory, so they still work if the file is locked or damaged. The file, `api-bibles.sqlite` in the library folder, keeps the chapters for the next start. The text isn't in the library itself, so it never goes into a backup or an export. Another Mac fetches it with its own key.
- The app fetches a chapter again after 14 days if a service or a passage in the lookup history still needs it. After 30 days the app stops showing the chapter's text and deletes it.
- Removing the key deletes all the fetched text in the open library. Removing a translation deletes that translation's text.

### When the app fetches text

1. when a library opens, for the open service and the services of the next 14 days
2. after a Planning Center import or re-import, and when a reading, its translation or the default changes
3. when the operator chooses "Refresh scripture" in the service's menu
4. when the operator looks up a passage in search or "Scripture…". The fetch starts half a second after the last key press, or at once after a click on a translation. Typing a whole book, or more than 10 chapters, doesn't start a fetch.

The app reads the key from the Keychain once, and only when there's a chapter to fetch. After an error the app waits before it tries again, and each wait is longer than the last. After a server error only that chapter waits, for up to 3 hours. Without a connection every chapter waits, for up to 10 minutes. When the key's requests are used up, every chapter waits: 30 seconds, 2 minutes, 10 minutes, then 3 hours each time. A chapter that wasn't needed before, such as one from a new import, is still tried at once. A known limit: if API.Bible answers every chapter with a server error for weeks, a long queue can use up the key's requests for the month, because each chapter tries again by itself. A chapter that API.Bible refuses, or whose answer can't be read, isn't asked for again until a restart, a new key or "Refresh scripture". After a rejected key it stops until the key changes or the operator chooses "Refresh scripture".

### Rules

- While the app fetches a looked-up passage, the passage's row says so and Show live is off. The operator can add the passage to a service without waiting. After **3 s**, or at once after an error, the row offers the default or the fallback, whichever can show the passage.
- Show live never puts the fallback on screen in place of an API.Bible translation that the row names. It refuses, and says why.
- Verse search looks in the fallback while the default comes from API.Bible, and its heading says so. This is because the Mac has only the chapters that readings and lookups name.
- **The app never fetches when a slide goes live,** and text that arrives never changes what's live. A live reading shows the new text the next time it goes live.
- The app uses the text exactly as the provider sent it (API.Bible terms). It may split the text into slides but never changes a word.

### Fallback

Expansion uses only text the app already has. For each translation on an item it takes, in order:
1. pasted text on the item
2. bundled or installed text, or fetched text that is under 30 days old
3. the fallback translation (below)

If a translation's text is missing or expired:
- the item expands in the fallback translation (BSB), with BSB's attribution
- the item shows a warning badge
- the pre-service check lists the item, and says when the key or the connection is the cause

## 9. Planning Center import and re-import

### Import

Import already creates Scripture items. Phase 4 adds these steps:
- parse `body` with `parseReference`
- leave the translations empty, so the reading follows the church's default translation
- fetch any API translation ahead of time (section 8; built with #208)
- keep a reference that can't be parsed as written, and say so in the import report ("Couldn't read reference '…'"), so a bad reference never fails the import. The note comes from the service (`unreadReferenceNotes`), so after a re-import a reference the operator has fixed isn't reported again

### Re-import

| The reference in Planning Center | What happens |
|---|---|
| Unchanged | Re-import keeps local `passage` edits: translations, layout, pasted text and slide breaks. |
| Changed to other verses | The diff shows the change. Re-import keeps pasted text but it doesn't show, and resets slide breaks. The same verses written another way count as unchanged. |

Pasted text records the reference it was pasted for, and shows only while the reading names those verses: the paste parser checks verse numbers only, so it can't tell John 3:16 from John 4:16. This holds however the reference changes (typed by the operator, re-imported, or the item a plain item for a week), and the text fits again once the reading is back at its verses.

The scripture fields join the property test in `tests/tst_reimportproperties.cpp`, which checks that re-import never loses local edits.

## Phase 4 acceptance criteria

These replace the list in plan 4.

1. "Rom 8:28-39" gives correctly split slides in KJV plus one API or pasted translation in under 2 s. A bundled lookup takes under 50 ms, and the spike measured about 1 ms.
2. Each slide shows the attribution the translation requires.
3. The app refuses to add a translation without a recorded license basis.
4. With the network off, a service imported the day before shows its NLT reading from the cache. A reading with nothing cached shows BSB, and a warning appears before the service. The output never waits on a fetch.
5. If the app is killed on a scripture slide and relaunched with the network off, it returns to the same slide.
6. A scripture slide goes live as fast as a lyric slide. The Phase 1 target is under 50 ms.
7. Re-import keeps local scripture edits, as the property test checks.

## Slices

Each slice gets one GitHub issue. Work them in about this order.

| # | Slice | Depends on | What to test |
|---|---|---|---|
| S1 (#201) | Reference parser: port `refparse`, shared book table, display form | none | `parseReference`, `formatReference` |
| S2 (#202) | USFX importer, `bibles.sqlite` build (KJV, BSB, WEB, LSV), `BundledSource`, license checks, notices | S1 | importer on a tiny synthetic USFX fixture; `verses()` with gaps, merged verses, psalm titles |
| S3 (#203) | Translation registry (v9), license-basis rule, Bibles page in Settings, generic Keychain secrets | S2 | the registry refuses a translation without a basis |
| S4 (#204) | Passage splitter (`TextMeasure`, with budget and `QTextLayout` measures) | S1 | `splitPassage` rules |
| S5 (#205) | Scripture expansion: synthetic Song, `Group::regionText`, built-in scripture template, multi-region output, markup | S2, S3, S4 | `liveItem` Scripture case; `render` regions; journal round trip |
| S6 (#206) | Scripture items in the UI: `addScripture`, add menu, search Bible group, `PassageDocumentPanel`, moving slide breaks | S5, #181 | `ServiceList::addScripture`; QML tests |
| S7 (#207) | Paste-in: sample spike, `parsePastedPassage`, `PastePassageDialog` | S5 | parser on public-domain fixtures in each site's format |
| S8 (#208) | API.Bible: parser, stored chapters with expiry, prefetch, fallback, pre-service check (ESV is #638) | S3, S5 | parser, stored chapters, when it fetches, fallback expansion |
| S9 (#209) | More than one translation: side by side (verses paired, gaps, Romans 16:25–27 moved) and alternating | S5 | pairing in expansion |
| S10 (#210) | Planning Center import and re-import for scripture, plus the property test | S6, S8 | `planimport`; re-import property test |
| S11 (#211, stretch) | Full-text Bible search: #238 builds an FTS5 index into `bibles.sqlite` and adds `BundledSource::findVerses`; #239 adds a Verses group to global search | S2, S6 | `findVerses` on synthetic verses; search find step |

### Labels

- Every slice gets `area: scripture`.
- S8 also gets `needs-church`. The label covers only testing with real keys. The rest of S8 can be built and tested against canned responses.

## Open checks

The issue that depends on each check tracks it.

| Check | Issue |
|---|---|
| BSB and LSV: availability on eBible.org, their licenses, and the attribution each needs | S2 |
| Bundle size with four translations | S2 |
| The ESV 500-verse cache rule | #638 |
