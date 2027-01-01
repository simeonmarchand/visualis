# Spec: the project-manager bot

**Status:** Draft, 2026-12-09. Issue #278. Updated 2026-12-11 for #453, which has workers land issues on `main` instead of opening pull requests. Updated 2026-12-29 for #621, which moves the bots to Rex panes. Updated 2027-01-01 for #640. Simeon decided that day that CI runs once a night on `main` and no landing waits for it. The wait had held up each landing by 18 to 28 minutes, and the macOS job then slowed the workers' builds.

Today one Claude session handles every step of each issue. It picks the issue, writes the code, runs the gates, watches CI and tells Simeon when the PR is ready. This spec splits that work. A **project-manager bot**, the PM, tracks the issues and hands the coding to **worker bots**. The PM contacts Simeon only when an issue has landed on `main` or a decision is Simeon's to make.

The workflow in [CLAUDE.md](../../CLAUDE.md) stays as it is: branches, plans, test-first work, thermo, unslop, review rounds, landing on `main` one issue at a time, and a nightly CI run on `main`. This spec only says which bot does each step, with one change. Workers can't use plan mode, so a worker writes its plan to `plans/` instead, as section 3 describes.

## Goals

- **The PM interrupts Simeon for only two things:** an issue has landed, or a decision is needed.
- **Routine steps don't wait for Simeon.** The PM picks up unblocked issues, sends review findings back to a worker, and closes and cleans up landed issues.
- **At most two issues are in progress at once.** Two issues run in parallel only if both are unblocked and won't conflict when they land.

## Non-goals

- The PM doesn't write, fix or review code.
- The PM doesn't merge or land, and never pushes. Workers land their own issues.
- The PM and its workers run on Simeon's Mac, not in the cloud or in GitHub Actions.
- Labels, branch names and gates don't change. Section 5 defines when an issue is ready to land.

## 1. Role and limits

The PM reads GitHub issues, checks and comments, the branch diffs, the workers' output, and the gate reports.

It writes only:
- issue comments and labels;
- re-runs of failed or cancelled CI jobs, and manual starts of CI;
- worker task files, gate prompts and reports, and the PM ledger (section 6);
- worktrees it creates as `../visualis-<n>`, and their local branches, which it removes after the landing;
- push notifications to Simeon.

It also closes issues that a landing didn't close, and reopens an issue whose landing was reverted (section 5).

It never edits code or docs in a worktree, commits, pushes, deletes a remote branch, merges, or lands. Workers commit, push their branches, land on `main` and delete their remote branches.

GitHub is the only source of work, as in today's workflow. The PM never takes an issue or a follow-up from memory.

On this repo, plain `gh pr view` and `gh issue view` fail with the Projects (classic) error. The PM always passes `--json`.

## 2. The loop

The PM is a local Claude Code session paced with `/loop`. A tick runs about every 10 minutes while a worker or a gate is running, and about every 30 minutes when nothing is. When a gate ends, the PM runs a tick right away. Each tick:

1. **Sync.** Read `gh issue list --state open`, each worker's state from the ledger, and the newest CI runs on `main` (`gh run list --branch main`).
2. **Handle landed issues.** For each ledger issue whose worker wrote `LANDED <sha>`, except a `<n>-fix-main` landing (fix or revert), which skips this step and the "Landed" notice and keeps its worktree until `main` is green (section 5):
   - confirm `Closes #n` closed the issue, and close it if not;
   - remove its worktree with `git worktree remove`, never with `--force`, and delete its local branch. The worker deletes the remote branch after landing. If `git worktree remove` refuses, the PM leaves the worktree and its branch. It says so in its next decision question or in the ledger for Simeon to see;
   - drop the issue from the ledger;
   - comment on each issue the landing unblocks.
3. **Handle answered decisions.** For each issue waiting on Simeon (section 7), look for Simeon's answer. Simeon answers by commenting on the issue after the PM's question or by removing `needs-decision`. The PM, the workers and Simeon all post as the same GitHub user, so the PM's comments start with `PM:` and workers' with `Worker #<n>:`, and an answer is a later comment with neither prefix. Record the answer in the ledger, and remove `needs-decision` if the answer unblocks the issue. The answer then has one of three outcomes:
   - **No code needed.** The PM owns the issue's worktree, and the answer needs no code change, such as "agree, skip that finding", "the remaining findings are fine" or "try the gate again". The issue stays in the ledger. A skip Simeon accepted counts as skipped with a reason. If the question was about a gate, the PM re-runs that gate. If the issue is in review, step 5 then checks it against section 5 again. If not, the issue goes to step 6.1 once the gate has run, and a new worker applies the report and carries on from the next gate step.
   - **Go ahead.** The answer needs work and the issue is unblocked (step 4). The issue is ready for step 6, which gives it to a new worker with the answer in its task file.
   - **Stop.** Any other answer, such as "don't retry" or "I'll do this one", releases the issue. The PM drops the issue from the ledger, comments `PM: released #<n>`, and leaves any worktree for Simeon. The issue stays released until Simeon asks the PM to take it; the PM then posts a new `PM: took`.

   **Waiting on Simeon.** Whenever the PM asks Simeon about an issue, for any reason in section 7, it marks the issue as the PM's. It posts `PM: took` if it hasn't yet and records the issue in the ledger as waiting. If a worker is running on the issue, the PM closes that worker, which frees its slot. If that worker held the landing slot, the slot comes back too (section 3, step 6). Nothing starts on a waiting issue until Simeon answers.
4. **Find unblocked issues.** An issue is unblocked when it has no `needs-church`, `needs-hardware` or `needs-decision` label, every issue in its "Depends on #x" line is closed, and its body doesn't say the work waits for something that hasn't happened yet. When the PM can't tell whether that has happened, it asks Simeon.
5. **Check the PM's own issues in review** against section 5, and check the last CI run on `main` if the PM hasn't handled it yet. If an issue's worker is running, the PM sends it the fix round or the landing slot by `SendMessage` right away. If an issue has no running worker, the PM queues it for step 6.
6. **Assign work.** A fix or revert for a red `main` (section 5) starts right away, ahead of everything else, even when 2 workers are running. Otherwise, while fewer than 2 workers are running, start the next piece of work, in this order:
   1. continuing an issue the PM owns that already has a worktree: a queued fix round from step 5, a handoff at the context limit, or a decision answered with a go-ahead;
   2. an issue the PM owns that has no worktree yet and whose decision was answered with a go-ahead, such as an answered `needs-decision` issue or an answered architecture pass. It goes through all of "Starting a worker", including the conflict check. If the question it was waiting on was the architecture pass, it skips running the pass again. It still waits on any other unanswered pass in its milestone ("Starting a worker", step 2);
   3. the next unblocked issue, in milestone and number order, that isn't already taken and passes the conflict check (section 4). For now, the PM skips an issue that fails the check and tries the next one.

   Only case 1 skips the conflict check, because its branch already exists. Section 4's rules for work in progress handle its overlaps with other branches.
7. **Notify** Simeon if an issue landed or a decision is needed (section 7). Then schedule the next tick.

**Already taken.** An issue is taken if it's in the ledger, a branch `<n>-*` or a worktree `../visualis-<n>` exists for it, or it has a `PM: released` comment with no later `PM: took`.

**The PM records ownership on GitHub.** When the PM takes an issue, it comments `PM: took #<n> on <branch>` on the issue. Work without that comment belongs to someone else, such as Simeon's own sessions or agy. The PM doesn't run gates, fix rounds or notifications for that work, but the conflict check counts it as work in progress. Simeon hands such work to the PM by asking for it. The PM then posts the same comment.

**A slot is a running worker.** At most 2 workers run at once, plus a red-`main` fix or revert worker, which never waits for a slot. A worker holds its slot from the moment it starts until it's done (section 3), including while it waits on gates, review rounds and the landing slot. An issue in review with no running worker holds no slot, but it still counts in the conflict check until it lands.

**In review.** An issue is in review once its worker has written `BRANCH PUSHED <sha>` in its done-file (section 3). A pushed remote branch alone doesn't mean the issue is in review. A worker near its context limit pushes before it hands off, long before review.

## 3. Delegation

### Panes

The PM runs in the PM tab of Simeon's `visualis` Rex session. The same tab has three other fixed panes. Worker 1 and Worker 2 are for workers, and Reviews is for gates. Each worker or gate has a name, such as `w621` or `review621-r1`, and runs in a free pane of its kind, so Simeon can watch it. When no pane of that kind is free, the worker or gate opens in a background Rex tab. That tab closes when the worker or gate ends.

### Starting a worker

For a new issue:

1. The PM runs the conflict check (section 4).
2. The PM checks whether the issue starts a new milestone:
   - If the issue's milestone has no closed issues and none of its issues has a `PM: architecture pass for <milestone>` comment, the PM runs `/improve-codebase-architecture` on the code that milestone will touch, as CLAUDE.md asks, and posts that comment on the issue. Simeon decides which suggestions to take (section 7). The issue is then waiting on Simeon (section 2, step 3) and holds no slot.
   - If that comment exists on another issue in the milestone and Simeon hasn't answered it yet, this issue doesn't start. Step 6 skips it and tries the next issue, as it does for a conflict.
   - Otherwise the PM goes on to step 3.
3. The PM runs `git fetch origin`, then creates the worktree with `git worktree add -b <n>-<slug> ../visualis-<n> refs/remotes/origin/main`.
4. If the issue is large or unclear, the PM gets a plan from `/improve` first, written to `plans/`, as CLAUDE.md step 2 asks.
5. The PM writes a task file and starts the worker:
   - `spawn.sh impl <name> <worktree> <task-file>` for a new issue, on Opus at high effort.

To continue an issue whose worktree already exists, the PM skips steps 1 to 4 and writes a task file with the handoff, the answer or the findings. It starts the worker with `spawn.sh impl` if the issue isn't in review yet. If it is, it uses `spawn.sh pr`, on Sonnet at high effort.

A fix round goes to the issue's running worker by `SendMessage` when there is one. Two workers never share a worktree.

The PM keeps each issue's task files, done-file and draft landing message in `~/.config/visualis/orchestrator/pm/<n>/`, outside the worktree. There the worker can't commit them, and they don't block `git worktree remove`.

The scripts named here are in `~/.config/visualis/orchestrator/`, outside the repo. The ones whose names start with `pm-` are in its `pm/` folder. The PM runs `spawn.sh` only through `pm-spawn.sh`. It runs `pane-run.sh` and the gate scripts only through `pm-gate.sh`.

### The task file

Each task file gives the worker:
- the issue number and link, and the branch it owns;
- the `/improve` plan, if there is one;
- what to do, from CLAUDE.md's Workflow: read the issue, write a plan to the git-ignored `plans/<n>-<slug>.md` before any code, build test-first under the testing rule in CLAUDE.md step 4, commit in Conventional Commits style, and run the local checks. The local checks are the `debug-tests` preset's tests repeated three times, asan for import code, and qmllint. The worker doesn't run thermo, unslop or review. The PM runs those, as the next section describes;
- the done-file the worker writes when it reaches a stopping point, and what goes in it: `CODE DONE`, `THERMO APPLIED <sha>`, `BRANCH PUSHED <sha>`, `FIXES PUSHED <sha>`, `CONFLICT RESOLVED <sha>`, `SLOT RELEASED <reason> <sha>`, `LANDED <sha>`, `HANDOFF <file>` or `DECISION NEEDED: <question>`, with the local check results;
- the landing steps (CLAUDE.md step 9), which the worker starts only when the PM gives it the landing slot;
- for a fix round, the review report or thermo report to work from, or for a red `main`, the CI log and the suspects;
- any conflict notes from the PM (section 4);
- the context-limit rule from `handoff-orchestrator.md`. When the PM says the worker is near 150,000 tokens, the worker finishes at a point where the build and tests pass, runs `git checkout <branch>` if it's on a detached HEAD, pushes, writes the handoff file the PM names, and stops;
- the rule for problems found along the way, as today. The worker files one GitHub issue per problem right away, or comments on the issue it belongs to;
- the rule for an issue bigger or different than written, as today. The worker says so on the issue (CLAUDE.md step 10), splits it into smaller issues with a comment on the parent, and carries on with the first one. Only a split that needs Simeon's choice is a decision;
- the decision rule. When a choice is Simeon's, such as architecture or anything irreversible, the worker writes `DECISION NEEDED: <question>` in its done-file and stops. It doesn't guess.

### Gates and the order of steps

The PM runs the gates, so each reviewer has no context from the implementation. It runs the existing scripts through `pane-run.sh`, which starts each one, waits for it to end, and stops it if it runs past its time limit. The gates run on the branch diff, `origin/main...<branch>`. For each issue:

1. The worker finishes the code and the local checks, writes a draft landing message to `pm/<n>/`, and writes `CODE DONE`. The landing message is the message of the merge commit that lands the issue: the subject line `Merge #<n>: <issue title>`, a blank line, then a summary, how it was tested, what's left for later, and `Closes #<n>`.
2. The PM runs `thermo.sh`. The worker applies the valid findings, says why it skipped any, and writes `THERMO APPLIED <sha>`. If the report says `THERMO FAILED`, the PM notes it in the ledger and carries on, as `handoff-orchestrator.md` says.
3. The PM runs `unslop.sh` on the draft landing message, on any docs the worker wrote, and on the code comments the branch adds. For the comments, it collects the added comment lines from the diff into one file in `pm/<n>/`, never a whole source file. The worker applies the result.
4. The worker pushes its branch as a backup, opens no PR, and writes `BRANCH PUSHED <sha>`. The issue is now in review.
5. The PM runs `review.sh`. If there are findings, the worker fixes the valid ones, pushes them together, says why it skipped any, and writes `FIXES PUSHED <sha>`. The PM runs another round after any non-trivial fix.
6. **Landing, one issue at a time.** When the issue is ready to land (section 5) and `main` isn't red (section 5, "A red `main`"), the PM gives its worker the landing slot. Only one issue holds it at a time. The PM writes a `landing-slot` file in the issue's folder when it gives the slot, and deletes it when the slot comes back. The slot comes back when the PM handles `LANDED`, `CONFLICT RESOLVED` or `SLOT RELEASED`, and whenever the PM closes the slot holder for any other reason (a handoff, `DECISION NEEDED`, stuck, or a question to Simeon). A worker that takes over from a handoff queues for the slot again; it never inherits it. The worker brings its branch up to date with `main` and lands it, as CLAUDE.md step 9 says.
7. Any code change the worker makes while landing gets one more review round. After a non-trivial conflict resolution, the worker writes `CONFLICT RESOLVED <sha>`. If it gives up the slot for any other reason, it writes `SLOT RELEASED <reason> <sha>`. The other reasons are a fix for local checks that failed after the merge, and a message from the PM that `main` went red. In every case the worker gives up the landing slot. If it changed code, the PM runs the extra review round. Once the issue is clean, it queues for the slot again.
8. When the landing push succeeds, the worker deletes its remote branch and writes `LANDED <merge sha>`. The PM frees the landing slot and handles the landing in its next tick (section 2, step 2).

If `review.sh` or `unslop.sh` reports `FAILED`, or `pane-run.sh` reports `timeout` or `stopped`, the PM runs the gate again on the next tick. `stopped` means the gate ended without an exit code, for example because someone closed its pane. After two failures in a row, the PM asks Simeon (section 7).

### When a worker is done

A worker is done when it has no work left on its issue. That happens when the worker has landed the issue, has handed off to a new worker, or has stopped on a decision. It also happens when the PM has asked Simeon about the worker's issue. The PM then closes the worker with `pm-pane.sh close <name>` and removes it from the ledger, which frees its pane and its slot. A worker never moves on to another issue. Each new piece of work gets a new worker from `spawn.sh`. That includes the next issue, the work that follows a decision, and a fix for a red `main` after a landing.

### How the PM and workers talk

- **Worker to PM:** the done-file. The PM reads it each tick.
- **PM to worker:** `SendMessage` to the worker's session while the worker is running. The PM finds the session with `ListAgents` by the worker's name, which is the same name `pm-pane.sh` takes. When the worker has stopped, the PM writes a new task file and starts a new worker.
- **Context size:** each tick, the PM runs `ctx.sh` on the worker's session file and messages the worker when it's near the limit. The session file is the newest `.jsonl` under the worktree's folder in `~/.claude/projects/`.

### Worker health

- **Context near the limit:** the worker writes its handoff, and the PM starts a new worker from it.
- **Stuck:** if a worker fails at the same step twice, such as the build, a test, or a gate it can't pass, the PM stops it and asks Simeon (section 7).

## 4. Conflicts

### Before starting a second issue

Two issues **conflict** if any of these hold:
- one depends on the other;
- both add a schema migration, so their version numbers would collide (CLAUDE.md, Schema migrations);
- both are likely to change the same files or modules, judging from the issue bodies, their `area:` labels and the diff of the branch in progress;
- one reshapes UI the other builds on, such as a sidebar or settings layout.

The PM checks the new issue against every other issue in progress, including branches not yet landed and work the PM doesn't own. If the new issue conflicts, it waits, and the PM comments on it once with the reason, for example "waits for #N: both change `SourceList.qml`".

The shared lists are `QML_FILES`, `tests/CMakeLists.txt` and the CMake sources. Overlap only in these lists isn't a conflict when the new entries go in different places. CLAUDE.md's rule of adding entries beside related ones keeps those merges free of conflicts.

### While work is in progress

Each tick, the PM compares the files of the branches in progress with `git diff --name-only origin/main...<branch>`, leaving out the shared lists. It checks that each branch still merges cleanly with `git merge-tree --write-tree origin/main <branch>`. When two branches change the same file, or `main` has moved and a branch no longer merges cleanly, the PM tells the affected worker, once per new overlap:
- which branch it overlaps and which files;
- what to do, such as "whoever lands second merges main and resolves it" or "renumber your migration to vN".

The PM also comments on the issue, so Simeon can see it.

## 5. Ready to land

An issue is ready to land when:
- the review is clean on the pushed head. Every finding of the latest round is fixed in a later commit or skipped with a reason, and any non-trivial fix had another round after it;
- the landing message is current;
- the worker reported the local checks passing on that head.

No landing waits for CI, except the fix for a Linux or Windows failure (below). If `main` moved, the worker merges it while landing and runs the full suite once on the result (CLAUDE.md step 9). When an issue is ready, the PM gives its worker the landing slot (section 3, step 6) as soon as no other issue holds it.

When an issue isn't ready, the PM acts:

| State | What the PM does |
|---|---|
| The latest round has findings not yet fixed or skipped | Fix round (section 3). |
| The branch no longer merges cleanly with `main` | Nothing yet. The worker merges `main` and resolves the conflict when it gets the landing slot. |
| Landing message out of date | Fix round that updates it in `pm/<n>/`. |
| Four review rounds and the review still isn't clean | Ask Simeon (section 7) right away, with round 4's findings. No fix round until Simeon answers. |

### A red `main`

CI runs on `main` once a night at 03:30 US Central (04:30 in summer), and whenever someone starts it by hand (`gh workflow run ci.yml`). It builds, tests and lints on macOS, on the self-hosted runner, and compiles on Linux and Windows. On a night with no new commit, CI runs no jobs. That run passes if the commit already passed, and fails if it already failed. In its first tick after a run ends, the PM looks at the result:

| State | What the PM does |
|---|---|
| Every job passed | Nothing. |
| CI still running or queued | Wait. |
| A job was cancelled at its time limit or by a sleeping Mac | Run it again. `main` isn't red. |
| The macOS check failed after waiting 24 hours, or its runner was lost mid-job | Re-run it. The Mac was asleep, off or busy, so the code didn't cause the failure. |
| Only `check` failed | Nothing was tested. Go by the earlier run on that commit, by the rows of this table, and re-run that one if its failure wasn't the code's. If `check` failed on an error of its own, re-run it. |
| A known flaky failure that also happens on earlier `main` commits and has its own issue | Re-run the job once. |
| Any other failed job | `main` is red. Follow the steps below. |

**Red and green.** `main` is red from a run with a real failure until a later run on `main` passes every job. A run that is still queued or running doesn't make it green, so the PM gives no landing slot while the fix's own run is pending. Commits that no run has checked yet don't stop landings.

**A red `main` is top priority.** The suspects are the first-parent commits of `origin/main` after the newest commit whose run passed, up to and including the one that failed, whoever pushed them. `<n>` is the issue of the commit that the failed run checked. Using that issue gives the fix branch a name before the cause is known. If that commit has no issue, the PM asks Simeon (section 7).
1. **Landings stop.** Until `main` is green, the PM gives the landing slot only to the fix or the revert. If a worker holds the slot, the PM messages it right away. It stops before its landing push, runs `git checkout <branch>` if it's on a detached HEAD, writes `SLOT RELEASED main-red <sha>`, and queues again.
2. **Fix forward.** The PM starts a fix-forward worker right away, even when 2 workers are running (section 2, step 6). It gives the worker the failing log and the list of suspects. The worker uses a new branch `<n>-fix-main` from `origin/main`, in the worktree `../visualis-<n>-fix-main`. The PM follows "Starting a worker", step 3, with that worktree path, and skips the conflict check and the architecture pass. If there are several suspects, the worker first tests them to find the one that broke `main`, as CLAUDE.md says. It doesn't assume the oldest is the cause. The fix skips thermo and unslop. The worker runs the local checks and the PM runs one review round. For a Linux or Windows failure, which the local checks can't cover, the worker also starts CI by hand on the pushed fix branch (`gh workflow run ci.yml --ref <n>-fix-main`, which leaves out the macOS job) and waits for that job to pass. The worker then lands the fix with the landing slot. The landing message has the subject `Merge #<n>-fix-main: fix main after <sha>`, where `<sha>` is the commit that broke `main`, so `git log --first-parent` has no two identical subjects. The message says `Refs` with that commit's issue instead of `Closes`. After the landing, the PM starts CI on `main` by hand to check the fix.
3. **Revert if one fix attempt fails.** A fix attempt fails when its local checks or review don't pass, or when the run after it lands fails. A run that is still pending isn't a failure. The ledger records that the fix attempt was used. If the ledger was lost, count only a `Merge #<n>-fix-main:` subject on `main` after the first commit whose run failed since the last passing run, because an earlier break of `<n>` may have its own.

   If the fix hasn't landed, the same worker reverts. If it has landed, its worker is already done (section 3), so the PM starts a revert worker in the same worktree. The revert worker needs no free slot. The revert follows CLAUDE.md and needs only the local checks before it lands.

   The worker first commits or discards any half-finished fix, then starts from a clean detached `origin/main`. If the fix (F) landed on top of the original merge (A), the worker reverts F's merge, then A's, and pushes both together. It deletes the remote `<n>-fix-main` branch if the branch still exists. The PM then starts CI on `main` by hand and reopens the reverted commit's issue. Its comment on the issue links the failed run and says the redo starts with `git revert <revert sha>`.
4. **Ask Simeon if the revert doesn't help.** If the revert can't be made cleanly, fails its local checks, or its own run fails, the PM asks Simeon (section 7) with the failing runs. The cause may not be the reverted commit, for example an Xcode or toolchain update on the runner. Landings stay stopped until Simeon answers.
5. When `main` is green, the PM closes the fix or revert worker if one is still running, removes the `<n>-fix-main` worktree and branch as in section 2, step 2, and landing resumes.

## 6. State

**GitHub is authoritative:** issues, labels, checks and comments.

**The PM ledger** is `~/.config/visualis/orchestrator/pm/pm-state.json`, outside the repo, beside the PM's other files. For each issue the PM owns, the ledger holds the branch, the worktree, the worker's name and pane, the done-file, the session file, and the last gate run with its round number. It also holds the PM's own pane, who has the landing slot, whether `main` is red, and the last CI run on `main` the PM handled.

**The PM records notifications on GitHub**, so none repeat even if the ledger is lost. With each push notification, the PM comments `PM: landed notified at <sha>` or `PM: decision asked: <question>` on the issue. Before notifying, it looks for its own comment.

**If the ledger is lost,** the PM rebuilds it from its `PM: took` and `PM: released` comments, `git worktree list` and the issue folders. An issue with a `PM: decision asked:` comment and no later reply from Simeon is waiting on Simeon. If one of the PM's issues in review has no running worker and isn't ready, it gets a fix round in step 6. The PM works out whether `main` is red, as section 5 defines it, from `gh run list --branch main --json headSha,status,conclusion`. The slot holder is the issue whose folder has a `landing-slot` file and whose worker is still running. A `landing-slot` file with no running worker is stale, so the PM deletes it. If the slot holder is unclear, the PM asks the running workers by `SendMessage` before giving the slot to anyone.

**The PM's own context.** When its context grows long and no gate is running, the PM writes a resume note into the ledger and runs `pm-start.sh --replace <its pane>`. The script starts a new PM session with the PM prompt and `/loop`, then closes the old PM's pane, so the new session takes its place. The workers' panes keep running. The new session continues from the ledger. The PM doesn't notify Simeon of the restart.

## 7. Notifications

The PM sends notifications with Claude Code's push notification tool, one per event, never the same one twice (section 6).

**Landed #n at <sha>: <one line>**, a one-line summary of the change, after the worker writes `LANDED` and the PM confirms the issue closed.

**Decision needed: #n, <question>** when:
- the next issue in milestone and number order has `needs-decision`, once per issue;
- a worker writes `DECISION NEEDED`;
- Simeon needs to pick which `/improve-codebase-architecture` suggestions to take at the start of a milestone;
- a worker disputes a review finding, and the outcome changes behavior or architecture;
- an issue has had four review rounds and the review still isn't clean;
- a worker is stuck, or a review or unslop gate failed twice in a row (section 3);
- a red `main` can't be fixed: the revert conflicts, fails its local checks, or its own run fails (section 5);
- the commit that a red run checked has no issue to name the fix branch after (section 5);
- every remaining issue is blocked on `needs-church`, `needs-hardware` or `needs-decision`, or waits on a conflict. This one isn't about a single issue, so it's only a push notification. The PM posts no issue comment and marks no issue as waiting. It records the notice in the ledger and sends it again only after the set of blocked issues changes.

The PM posts every other question as a comment on the issue, and Simeon answers there.

The PM sends nothing else: no progress updates and no "started #n" messages. Simeon can read the ledger or watch the panes at any time.

## 8. Open questions

- **Token cost.** On 2026-12-07 implementation moved inline to save tokens. Two workers and a PM session ticking every 10 to 30 minutes will cost more than one inline session. Track usage over the first week, and drop to one worker if the cost is too high.
- **A daily digest.** The PM could send one short message a day listing what's in progress and what's blocked. It stays off unless Simeon wants it.

## 9. Follow-up issues

1. The PM prompt: the instructions the `/loop` session runs each tick, how to start the session, and how it restarts itself from the ledger.
2. The worker task-file template, the done-file format and the ledger's format.
3. A conflict-check helper that finds file overlap between branches and detects migrations.
4. Check that `SendMessage` and `ListAgents` reach a worker started by `spawn.sh`, and that `/improve` and `/improve-codebase-architecture` can run for the PM. Fix `spawn.sh` if they can't.
5. End the inline workflow by updating the session notes that say to implement inline and not to start implementer agents.
