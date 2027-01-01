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
cmake --preset debug-tests          # Qt from Homebrew (/opt/homebrew/opt/qt)
cmake --build --preset debug-tests
ctest --preset debug-tests          # runs offscreen; no display needed
cmake --build --preset debug-tests --target all_qmllint   # CI fails on QML lint warnings
```

The tests build only when `VISUALIS_BUILD_TESTS` is on. The `debug-tests`, `release-tests`, `asan` and `ci` presets turn it on. The `debug` and `release` presets build only the app and tools.

Run the tests before calling any work done, and say plainly if any fail. Before pushing your work, run `ctest --preset debug-tests -j8 --repeat until-fail:3`: the CI Mac may be loaded with local builds and agents' test runs, so wait for something to happen with `QTRY_*`, and use a fixed `qWait` only to show that something doesn't happen. Timing checks must survive a cold or loaded runner: drop a warm-up sample, or take the median or best of several (#108, #173). Code that reads files from outside (imports) should also pass under the `asan` preset (`cmake --preset asan && cmake --build --preset asan && ctest --preset asan`).

## Workflow

Work is tracked as GitHub issues on `simeonmarchand/visualis`, grouped by phase milestone.

1. Read the issue and the plan sections and spike findings it links to.
2. Plan before writing code, in plan mode. For a large or unclear issue, get a plan from `/improve` first. It runs as a senior advisor in its own session: it only reads code and writes plans to `plans/`, which is git-ignored, and it never implements. The implementer follows that plan.
3. Branch from `main`: `<issue number>-<short-slug>`, e.g. `12-song-data-model`.
4. Build it test-first with `/tdd`: name the seams you'll test in the plan, then work red to green one behavior at a time.
   - Test each behavior and its edge cases at the C++ level, on `core/` or `app/` classes with no window.
   - Write one UI smoke test per entry point. An entry point is a button, menu item, keyboard shortcut or drop target. The test shows that the entry point reaches its C++ action. For an operator action, that C++ action is its named command in `core/live/commands.h`, such as `next_slide`, if it has one. If the entry point only changes QML (opens a popup, switches a pane), the smoke test shows that change. Don't drive every case through clicks.
   - Write fuller UI tests only for behavior that exists in QML alone: layout, focus and key navigation, rendering and contrast.
5. Commit in Conventional Commits style (`feat:`, `fix:`, `test:`, `docs:`, `chore:`, `refactor:`), explaining why.
6. Before landing, run `/thermo-nuclear-code-quality-review` on the branch diff, `origin/main...<branch>`, and make the fixes it finds. Then run `/pstack:unslop` on the landing message and on any docs or comments you wrote.
7. Write the landing message, which becomes the message of the merge commit that lands the issue. It starts with the subject line `Merge #<n>: <issue title>` and a blank line. The body says `Closes #<n>`, summarizes what changed and how you tested it, and lists anything left for later. Push the branch as a backup, and don't open a pull request.
8. A second reviewer with no context from the implementation reviews the branch diff read-only, against the issue and this file. Fix the valid findings. After big fixes, request another review, because follow-up rounds have caught regressions in fix commits before.
9. An issue is ready to land when its review is clean and the local checks pass on the head that lands. Nothing waits for CI, except the fix for a Linux or Windows failure (below). Land on `main`, one issue at a time:
   - Run `git fetch origin`, merge `origin/main` into the branch, and resolve any conflicts. If needed, renumber a schema migration to main's highest number plus one.
   - If that merge brought anything in, build and run the full suite once on the result (`ctest --preset debug-tests -j8`), and run `all_qmllint`. Push the branch.
   - Any code change made while landing gets one more review round before landing. Give up the landing slot during that round. This rule covers a non-trivial conflict resolution, and a fix for local checks that fail after the merge.
   - From the issue's worktree, run `git fetch origin && git merge-base --is-ancestor origin/main <branch>`. If that fails, `main` moved: start again from the first step. Check that `git rev-parse <branch>` equals `git rev-parse origin/<branch>`, so the pushed backup is what you land; if not, push first. Then run `git checkout --detach origin/main && git merge --no-ff --no-edit <branch> -F <landing-message-file>` and check `git diff --quiet <branch> HEAD`, so the landed tree is exactly the tree you tested. If the merge stops or the trees differ, run `git merge --abort` if a merge is still in progress, then `git checkout <branch>`, and start again from the first step. Don't use `git checkout main` there. It fails because the main checkout already has `main`. If you give up the landing slot after the detached merge (for example because the PM says `main` went red), run `git checkout <branch>` first, so the next merge of `origin/main` goes into the branch.
   - Run `git push origin HEAD:main`. If GitHub rejects the push because `main` moved, run `git checkout <branch>` and start again from the first step. Each issue lands as one `--no-ff` merge, so `git revert -m 1 <sha>` undoes it.
   - Delete the remote branch. Simeon gets a notice after each landing instead of approving a merge.

   CI runs `.github/workflows/ci.yml` once a night on `main`, at 03:30 US Central (04:30 in summer). It doesn't run on pushes or pull requests. Simeon decided this on 2027-01-01, because waiting for CI held up each landing by 18 to 28 minutes and the macOS job then slowed the workers' builds. CI builds, tests, and lints on macOS. It only compiles on Linux and Windows. A portability break therefore shows up the next morning. If `main` has no new commit, CI runs nothing that night. To start a run by hand, use `gh workflow run ci.yml`, and add `--ref <branch>` for a branch. On a branch the macOS job runs only if you also add `-f macos=true`, so testing for Linux or Windows doesn't use the Mac.

   The macOS job runs on Simeon's Mac, which is a self-hosted runner. The Linux and Windows jobs run on GitHub. If a macOS check is stuck in the queue, the Mac is asleep or logged out, its runner is stopped, or the runner is busy with another run. A check that waits over 24 hours, or whose runner drops out mid-job, fails with no cause in the code. Re-run it.

   **A red `main` is top priority.** `main` is red from a run on `main` with a real failure until a later run on `main` passes every job. A job cancelled at its time limit or by a sleeping Mac doesn't make `main` red. Run it again. If only the `check` job failed, that run tested nothing: go by the earlier run on that commit, and re-run `check` if it failed on an error of its own. While `main` is red, land only the fix or the revert.
   - **Find the commit.** The suspects are the first-parent commits of `origin/main` after the newest commit whose run passed, up to and including the one that failed. If there are several, don't assume the oldest one broke it. Run the failed check on them to find out, for example with `git bisect --first-parent`. For a Linux or Windows failure, push a branch at the suspect and start CI on it by hand.
   - **Fix it forward.** Work on a `<n>-fix-main` branch from `origin/main`, in the worktree `../visualis-<n>-fix-main`. `<n>` is the issue of the commit the failed run checked, so the branch has a name before you know the cause. If that commit has no issue, ask Simeon. Run the local checks, and get one review round. For a Linux or Windows failure, which the local checks can't cover, also start CI by hand on the pushed fix branch and wait for that job to pass. Then land the fix with the steps above. The subject of its landing message is `Merge #<n>-fix-main: fix main after <sha>`, where `<sha>` is the commit that broke `main`. The message says `Refs` with that commit's issue instead of `Closes`. Then start CI by hand on `main`. `main` is green when that run passes.
   - **If the fix attempt fails, revert.** The attempt fails when its local checks or review fail, or when the run after it lands fails. A pending run isn't a failure.

     1. Commit or discard the half-finished fix.
     2. Run `git fetch origin`.
     3. From a clean detached `origin/main`, run `git revert -m 1 --no-edit <merge sha>`. If the fix F already landed on top of the original merge A, revert F's merge, then A's, and push both together in step 5.
     4. Run the local checks.
     5. Run `git push origin HEAD:main`.
     6. Delete the remote `<n>-fix-main` branch, unless it is already gone.
     7. Start CI by hand on `main`.

     If the revert conflicts, fails the local checks, or its own run fails, stop and ask Simeon. Whoever redoes the reverted issue starts with `git revert <revert sha>`, because `main` already has the original commits.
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
