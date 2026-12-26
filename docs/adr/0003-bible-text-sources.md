# 0003: Bible text comes from three sources: bundled, per-church API keys, and later publisher licenses

**Status:** Accepted, 2026-12-01 (Phase 4 spec). On 2026-12-25 we added a fourth source, translations the church installs from a file (#418).

## Context

The church reads from KJV, NLT, CSB, NKJV and sometimes ESV (D4). Plan 7.1 explains the problem. The publishers' free-quotation rules allow showing passages in a service, but they don't allow a presentation app to store a whole translation. The earlier plan was KJV stored locally and pasted passages for everything else, with an API source added "if the church gets a key".

Simeon checked what is available on 2026-12-01:

- **Open translations can ship with the app.**
  - KJV and WEB are public domain; BSB is believed to be dedicated to the public domain. The KJV is under Crown patent in the UK (plan 7.1).
  - LSV is believed to have an open license (CC BY-SA 4.0).
  - eBible.org is believed to publish all four in USFX.
  - The BSB, LSV and eBible.org points are confirmed on #202 before anything ships.
- **Each copyrighted translation has a free API that a church can sign up for:**

  | Translation | API | Terms |
  |---|---|---|
  | ESV | Crossway's api.esv.org | Non-commercial. At most 500 verses cached. |
  | NLT | Tyndale's api.nlt.to | |
  | NKJV, CSB | API.Bible's free plan | Up to 3 copyrighted Bibles and 5,000 calls a month. Cached text refreshed every 30 days. No modifying the text. |

  None of these APIs allows downloading a whole Bible.
- **Publisher distribution licenses**, like the ones ProPresenter has, are a separate agreement with each publisher. They require per-install licensing and encrypted text on disk.
  - Both requirements are harder to meet in an open-source app.
  - Some licenses forbid open-source distribution outright. The RSV/NRSV license is one example.

## Decision

1. **Ship KJV, BSB, WEB and LSV in the app.**
   - A build step turns the eBible.org USFX files into a read-only `bibles.sqlite` in the bundle.
   - Lookups work offline from first launch.
   - BSB is the default fallback, because it's modern and readable.
2. **Each church enters its own free API keys** for ESV, NLT, and API.Bible (NKJV, CSB).
   - The project never holds a key (plan 7.5).
   - The app fetches only the passages a service uses, when the plan is imported and when an item changes.
   - The app caches text within each provider's limits.
   - A preview lookup times out after 3 s. If text is missing, the item falls back to BSB or a pasted passage, and the app shows a warning before the service. **The output never waits on the network.**
3. **Pasted passages stay** as the manual route for any translation.
4. **Publisher full-text licenses come later**, once the app has users. Start with Tyndale. The `VerseSource` interface can take a licensed source, so adding one changes no code above that interface.

## Addition, 2026-12-25: translations installed from a file (#418)

eBible.org publishes hundreds of other translations that are public domain or openly licensed. Many are in languages the four bundled translations don't cover. A church can now install one from a USFX file it has downloaded.

- **The church records the license basis itself.** It chooses public domain or open license. An open license also needs an attribution, which shows on the slides. The app can't check the church's choice, so it shows the copyright notice from the file. The app has no choice for other copyrighted text and says that such a translation needs its publisher's permission.
- **The app downloads nothing and lists no catalog.** It links to eBible.org.
- **The text goes in `installed-bibles.sqlite` in the library folder.** This file has the same schema as `bibles.sqlite`. The translation's `bible_translation` row has the source `installed`. The app never shows a translation without a row.
- **Backups and exports leave the text out.** Where the text is missing, readings use the fallback translation and show a warning until the church installs the file again.
- **An installed translation can't be the fallback.** The fallback must always be present.

## Consequences

- No copyrighted text goes in the repository or the app bundle. Every translation records its license basis, and the app refuses to add a translation without one.
- **The app can't have a paid tier** while it relies on these keys, because the API terms require non-commercial use. The app is free under GPLv3, so this costs nothing.
- **Live API lookups need the network**, which the reliability rule forbids on Sunday. The design fetches ahead of time, falls back when text is missing, and never fetches on the go-live path.
- **The bundle grows** by about 45 MB for four translations. The P5 spike measured 22 MB for two.
- **Verify each provider's terms** against its own page before building its client. The terms above come from Simeon's research, and the Phase 4 API issue tracks them.

## Sources

- API.Bible FAQ and terms: https://api.bible
- ESV API and terms: https://api.esv.org
- NLT API: https://api.nlt.to
- faith.tools developer list: https://faith.tools
- Renewed Vision (ProPresenter) Bible store, for the publisher-license model
- OpenLP documentation on Bibles and copyright
- eBible.org translations (USFX): https://ebible.org
