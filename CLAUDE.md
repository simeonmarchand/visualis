# Visualis

Free, open-source (GPLv3) church presentation app for macOS first: Planning Center import, song lyrics over video backgrounds, scripture, sermon slides, a stage display, and MIDI cues. Built first for one church; other churches may use it later (plan 7.5).

## Where things are

- `docs/DEVELOPMENT_PLAN.md`: product goals, roadmap, architecture. Section numbers (e.g. "plan 5.2") are referenced everywhere.
- `GLOSSARY.md`: the domain terms such as LiveSlide, override, preflight, and background layer. Use these names in code and issues.
- `docs/adr/`: decisions, listed in `docs/adr/README.md`. ADR 0001: C++ and QML on Qt 6; outputs are borderless windows raised above the menu bar; one video decoder per background with its own `QRhi`; AVFoundation (`darwin`) multimedia backend on macOS.
- `docs/specs/`: phase specs that break a phase into issue-sized slices (e.g. `phase-4-scripture.md`).
- `docs/benchmarks/`: measured results. Cite numbers from here, not from memory.
- `docs/church-visit-checklist.md`: the live checks that need the church's Mac, displays, or Planning Center account.
- `core/`: data model, parsing, storage. Qt Core only, no UI.
- `app/`: the executable and the `Visualis.Ui` QML module (a library, so tests can load it).
- `tests/`: Qt Test, one `tst_*.cpp` per area, registered in `tests/CMakeLists.txt`.
- `spikes/`: Phase 0 throwaway prototypes. Read them for findings and edge cases (each README has a Findings section); don't import from them or extend them. Port what's needed into `core/` or `app/` with tests.

## Build and test

```sh
cmake --preset debug          # Qt from Homebrew (/opt/homebrew/opt/qt)
cmake --build --preset debug
ctest --preset debug          # runs offscreen; no display needed
cmake --build --preset debug --target all_qmllint   # CI fails on QML lint warnings
```

Run the tests before calling any work done, and say plainly if any fail. Before pushing, run `ctest --preset debug -j8 --repeat until-fail:3`: GitHub's runners are slower than a dev Mac, and the self-hosted Mac may be busy with local builds, so wait for something to happen with `QTRY_*`, and use a fixed `qWait` only to show that something doesn't happen. Timing checks must survive a cold or loaded runner: drop a warm-up sample, or take the median or best of several (#108, #173). Code that reads files from outside (imports) should also pass under the `asan` preset (`cmake --preset asan && cmake --build --preset asan && ctest --preset asan`).

## Workflow

Work is tracked as GitHub issues on `simeonmarchand/visualis`, grouped by phase milestone.

1. Read the issue and the plan sections and spike findings it links to.
2. Plan before writing code, in plan mode. For a large or unclear issue, get a plan from `/improve` first. It runs as a senior advisor in its own session: it only reads code and writes plans to `plans/`, which is git-ignored, and it never implements. The implementer follows that plan.
3. Branch from `main`: `<issue number>-<short-slug>`, e.g. `12-song-data-model`.
4. Build it test-first with `/tdd`: name the seams you'll test in the plan, then work red to green one behavior at a time.
5. Commit in Conventional Commits style (`feat:`, `fix:`, `test:`, `docs:`, `chore:`, `refactor:`), explaining why.
6. Before opening the pull request, run `/thermo-nuclear-code-quality-review` on the branch and make the fixes it finds. Then run `/pstack:unslop` on the pull request body and on any docs or comments you wrote.
7. Open a pull request whose body says `Closes #<n>`, summarizes what changed and how it was tested, and lists anything left for later. `gh pr edit` fails on this repo (Projects classic); change a body with `gh api -X PATCH repos/simeonmarchand/visualis/pulls/<n> -F body=@file`.
8. A second reviewer with no context from the implementation reviews the pull request read-only, against the issue and this file. Fix the valid findings, and request another review after big fixes: follow-up rounds have caught regressions in fix commits before.
9. Simeon reviews and merges; never merge or push to `main` directly.
   CI (`.github/workflows/ci.yml`) builds, tests, and lints every pull request on macOS, and compiles it on Linux and Windows. The macOS job runs on Simeon's Mac (a self-hosted runner); Linux and Windows run on GitHub. A macOS check stuck in the queue means the Mac is asleep or logged out, its runner is stopped, or the runner is busy with another job (another pull request's, or a push to main). A check that waits over 24 hours fails with no code cause: re-run it. GitHub can't enforce it on this private repo, so the rule is a convention: don't ask for a merge while the check is red, and wait for it to finish before saying a pull request is ready.
10. If an issue turns out bigger or different than written, say so on the issue before going further.

At the start of each feature area or phase, run `/improve-codebase-architecture` on the code that work will touch. Simeon picks which of its suggestions to take on.

Labels: `type:` and `area:` describe the work; `needs-church`, `needs-hardware`, and `needs-decision` mean it's blocked on Simeon, the church, or hardware. Don't start those without asking.

## Rules specific to this project

- **Never commit church content or secrets.** Planning Center tokens live in `~/.config/visualis/pco.env` (and later the Keychain), never in the repo. Song files, decks, plan dumps, and Bible downloads stay in the git-ignored folders under `spikes/` or outside the repo. Tests use synthetic data.
- **Copyrighted text:** the app ships no song lyrics, and only public-domain or openly licensed Bible text: KJV, BSB, WEB and LSV (ADR 0003, plan 7.1).
- **Outputs are views of one live state** (plan 5.2). Nothing in an output window owns state.
- **Reliability over features:** this runs live on Sunday mornings. Fail soft on bad input files, report what was skipped, and never block the output on an import or a network call. Never lose an edit silently: save it, or log or show what wasn't saved.
- **Transitions are cuts by default.** Fades and other transitions are template or slide options.

## Code conventions

- **No blocking writes on the GUI thread.** Write through `Library::writeNow` or a transaction opened with `Library::Transaction::Lock::NowOrBusy` (`Transaction` defaults to `Wait`, so pass it). `ServiceStore::save` and `TemplateStore::save` default to `NowOrBusy`; for songs use `SongStore::saveAlone(song, NowOrBusy)` or `saveSlideOverrides`, since `SongStore::save` runs only inside a transaction you've already opened. These report "busy" instead of blocking. The one exception is the final save at quit, which may wait and logs what it couldn't save.
- **Schema migrations:** a new migration is main's highest version + 1 at merge time; renumber it when you merge main. `Library::open` refuses a list with gaps or duplicates, but a library that already ran a branch's v<N> silently skips main's different v<N>. Don't open a real library with an unmerged migration.
- **Shared lists** (CMake sources, `tests/CMakeLists.txt`, `QML_FILES`): add a new entry next to related ones (same folder or area), not at the end, and match the format of the neighbouring entries. Don't re-sort existing lists; that conflicts with every open branch.
- **Keep it portable** (plan 4, D1): CI compiles on Linux and Windows. Put macOS-only code (Objective-C++, AVFoundation, display identity) behind the existing platform guards.
