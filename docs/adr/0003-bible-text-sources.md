# 0003: Bible text comes from three sources: bundled, per-church API keys, and later publisher licenses

**Status:** Accepted, 2026-12-01 (Phase 4 spec).

## Context

The church reads from KJV, NLT, CSB, NKJV and sometimes ESV (D4). Plan 7.1 explains the problem. The publishers' free-quotation rules allow showing passages in a service, but they don't allow a presentation app to store a whole translation. The earlier plan was KJV stored locally and pasted passages for everything else, with an API source added "if the church gets a key".

Simeon looked at what is actually available (2026-12-01):

- **Open translations can ship with the app.**
  - KJV, WEB and BSB are public domain. The KJV is under Crown patent in the UK (plan 7.1).
  - LSV has an open license.
  - All four are published in USFX on eBible.org.
- **Each copyrighted translation has a free API that a church can sign up for:**

  | Translation | API | Terms |
  |---|---|---|
  | ESV | Crossway's api.esv.org | Non-commercial. At most 500 verses cached. |
  | NLT | Tyndale's api.nlt.to | |
  | NKJV, CSB | API.Bible's free plan | Up to 3 copyrighted Bibles and 5,000 calls a month. Cached text refreshed every 30 days. No modifying the text. |

  None of these APIs allows downloading a whole Bible.
- **Publisher distribution licenses**, as ProPresenter has, are a separate agreement with each publisher. They need per-install licensing and encrypted text on disk.
  - Being open source makes that harder.
  - Some licenses forbid open-source distribution outright. The RSV/NRSV license is one example.

## Decision

1. **Ship KJV, BSB, WEB and LSV in the app.**
   - The text is built from eBible.org USFX into a read-only `bibles.sqlite` in the bundle.
   - Lookups work immediately and offline.
   - BSB is the default fallback, because it's modern and readable.
2. **Each church enters its own free API keys** for ESV, NLT, and API.Bible (NKJV, CSB).
   - The project never holds a key (plan 7.5).
   - The app fetches only the passages a service uses, when the plan is imported and when an item changes.
   - Text is cached within each provider's limits.
   - A preview lookup times out after 3 s. If text is missing, the item falls back to BSB or a pasted passage, with a warning before the service. **The output never waits on the network.**
3. **Pasted passages stay** as the manual route for any translation.
4. **Publisher full-text licenses come later**, once the app has users. Start with Tyndale. The `VerseSource` interface keeps room for a licensed source, so adding one changes nothing above it.

## Consequences

- No copyrighted text goes in the repository or the app bundle. Every translation records its license basis, and the app refuses to add one without it.
- **The app can't have a paid tier** while it relies on these keys, because the API terms require non-commercial use. That fits a free GPLv3 app.
- **Live API lookups need the network**, which the reliability rule forbids on Sunday. So the design fetches ahead of time and falls back, and never fetches on the go-live path.
- **The bundle grows** by about 45 MB for four translations (the P5 spike measured 22 MB for two).
- **Verify each provider's terms** against its own page before building its client. The terms above come from Simeon's research, and they are tracked on the Phase 4 API issue.

## Sources

- API.Bible FAQ and terms: https://api.bible
- ESV API and terms: https://api.esv.org
- NLT API: https://api.nlt.to
- faith.tools developer list: https://faith.tools
- Renewed Vision (ProPresenter) Bible store, for the publisher-license model
- OpenLP documentation on Bibles and copyright
- eBible.org translations (USFX): https://ebible.org
