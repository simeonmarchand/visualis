# Spec: the project-manager bot

**Status:** Draft, 2026-12-09. Issue #278.

Today one Claude session takes each issue from start to finish. It picks the issue, writes the code, runs the gates, watches CI and tells Simeon when the PR is ready. This spec splits that work. A **project-manager bot**, the PM, tracks the issues and PRs and hands the coding to **worker bots**. The PM contacts Simeon only when a PR is ready to merge or a decision is Simeon's to make.

The workflow in [CLAUDE.md](../../CLAUDE.md) stays as it is: branches, test-first work, thermo, unslop, review rounds, CI, and Simeon merging every PR.

## Goals

- **The PM interrupts Simeon for only two things:** a PR is ready to merge, or a decision is needed.
- **Nothing waits on a person who isn't needed.** The PM picks up unblocked issues, sends review findings back to the worker, and closes and cleans up merged issues.
- **Two issues in progress when it's safe.** They run in parallel only if both are unblocked and won't conflict at merge.

## Non-goals

- The PM doesn't write, fix or review code.
- The PM doesn't merge, and never pushes to `main`.
- No cloud or GitHub Actions runtime. The PM and its workers run on Simeon's Mac.
- No change to labels, branch names, gates or the meaning of "ready".

## 1. Role and limits

The PM reads GitHub issues, PRs, checks and comments, the workers' output, and the gate reports.

It writes only:
- issue and PR comments, and labels;
- worker task files, and the PM ledger (section 6);
- worktrees, which it creates as `../visualis-<n>` and removes after the merge;
- notifications to Simeon.

It never edits code or docs in a worktree, commits, pushes, opens a PR, edits a PR body, or merges. Workers commit, push and open the PR. Simeon merges.

GitHub is the only source of work, as in today's workflow. The PM never takes an issue or a follow-up from memory.

## 2. The loop

The PM is a local Claude Code session paced with `/loop`. A tick runs about every 10 minutes while a worker or a gate is running, and about every 30 minutes when nothing is. When a gate the PM started in a herdr tab ends, the PM runs a tick right away. Each tick:

1. **Sync.** Read `gh issue list --state open`, `gh pr list`, `gh pr checks` for each open PR, and each worker's status from the ledger.
2. **Handle merges.** For each PR merged since the last tick:
   - close its issue if `Closes #n` didn't;
   - remove the worktree and the branch;
   - free the worker slot;
   - comment on each issue the merge unblocks.
3. **Find unblocked issues.** An issue is unblocked when it has no `needs-church`, `needs-hardware` or `needs-decision` label and every issue in its "Depends on #x" line is closed.
4. **Assign work.** Fill free slots, at most 2, with the next unblocked issue in milestone and number order, after the conflict check (section 4).
5. **Bring PRs to ready** (section 5).
6. **Notify** Simeon if a PR is ready or a decision is needed (section 7). Then schedule the next tick.

## 3. Delegation

### Starting a worker

1. The PM runs the conflict check (section 4).
2. It creates the worktree with `git worktree add -b <n>-<slug> ../visualis-<n> refs/remotes/origin/main`.
3. It writes a task file (below) and starts the worker in a herdr tab, so Simeon can watch it:
   - `spawn.sh impl <tab> <worktree> <task-file>` for a new issue, on Opus at high effort;
   - `spawn.sh pr <tab> <worktree> <task-file>` for a review-fix round, on Sonnet at high effort.

The scripts named here live in `~/.config/visualis/orchestrator/`, outside the repo.

### The task file

Each task file gives the worker:
- the issue number and link, and the branch it owns;
- CLAUDE.md's Workflow steps 1 to 7: plan, test-first, local checks, Conventional Commits, unslop, push, and a PR that says `Closes #<n>`. The local checks are the debug tests repeated three times, asan for import code, and qmllint;
- for a fix round, the review or thermo report to work from;
- any conflict notes from the PM (section 4);
- the context-limit rule from `handoff-orchestrator.md`. Near 150,000 tokens, the worker stops at a point where the build and tests pass, pushes, writes the handoff file the PM names, and stops;
- the decision rule. When a choice is Simeon's, the worker stops and says `DECISION NEEDED: <question>` in a message to the PM and in its final reply. It doesn't guess. Simeon's choices include architecture, anything irreversible, and an issue that turns out bigger or different than written.

### Gates

The PM runs the gates, not the worker, so each reviewer has no context from the implementation. It runs the existing scripts through `herdr-run.sh`:
- `thermo.sh`, once per PR, when the worker reports the code is done;
- `unslop.sh` on the PR body and on any docs the worker wrote;
- `review.sh` after the PR opens, and again after any non-trivial fix.

The PM sends the findings to the worker as a new task file. If that worker has finished, the PM starts a new `spawn.sh pr` worker with them. The worker decides which findings are valid and says why it skipped any.

### Worker health

- **Context near the limit.** `watch.sh` and `ctx.sh` report it. The worker writes its handoff, and the PM starts a new worker from that handoff.
- **Stuck.** If a worker fails at the same step twice, such as the build, a test, or a gate it can't pass, the PM stops it and asks Simeon (section 7).

## 4. Conflicts

### Before starting a second issue

Two issues **conflict** if any of these hold:
- one depends on the other;
- both add a schema migration, so their version numbers would collide (CLAUDE.md, Schema migrations);
- both are likely to change the same files or modules, judging from the issue bodies, their `area:` labels and the diff of the branch in progress;
- one reshapes UI the other builds on, such as a sidebar or settings layout.

If they conflict, the second issue waits. The PM comments on it with the reason, for example "waits for #N: both change `SourceList.qml`". It isn't a decision for Simeon unless the queue has nothing else to run.

Overlap only in shared lists (`QML_FILES`, `tests/CMakeLists.txt`, CMake sources) isn't a conflict when the new entries go in different places in the list. CLAUDE.md's rule of adding entries beside related ones keeps those merges free of conflicts.

### While work is in progress

Each tick, the PM compares the open PRs' files with `gh pr diff --name-only` and checks `gh pr view --json mergeable` on each. When two branches touch the same file, or `main` has moved and a PR no longer merges cleanly, the PM tells the affected worker:
- which PR it overlaps and which files;
- what to do, such as "rebase on main after #N merges" or "renumber your migration to vN".

The PM sends this to the worker's session with `SendMessage`, or puts it in the worker's next task file if the session has ended. It also comments on the PR so Simeon can see it.

## 5. Ready to merge

The definition is the same as today's. A PR is ready when:
- its base is `main`, since stacked PRs don't retarget on their own;
- the latest review round is clean on the pushed head;
- all three CI jobs are green: macOS on the self-hosted runner, Linux and Windows;
- the PR body is current and unslopped;
- the worker reported the local checks passing on that head.

A macOS check queued for over 24 hours means the Mac's runner was asleep or busy, not that the code is at fault. The PM re-runs it. For a known flaky failure that also happens on `main` and has its own issue, the PM re-runs the check once before treating the failure as real.

## 6. State

**GitHub is authoritative:** issues, labels, PRs, checks and comments.

**The PM ledger** is `~/.config/visualis/orchestrator/pm-state.json`, outside the repo. For each worker slot it holds:
- the issue, branch, worktree, herdr tab and session file;
- the last gate run and its round number;
- the notifications already sent, so none repeat.

If the ledger is lost, the PM rebuilds it from GitHub and `git worktree list`, and sends no notifications again for PRs already merged.

**The PM's own context.** When the PM's context grows long, it writes a short resume note into the ledger and tells Simeon to run `/clear`, as sessions do today.

## 7. Notifications

The PM sends one push notification per event and never sends the same one twice.

**Ready to merge: #PR (closes #n), <title>**, with a one-line summary of the change.

**Decision needed: #n, <question>** when:
- the next issue in line has `needs-decision`;
- a worker says `DECISION NEEDED`;
- an issue turns out bigger or different than written, which the worker also says on the issue, per CLAUDE.md;
- the worker disputes a review finding, and the call changes behavior or architecture;
- a worker is stuck (section 3);
- every remaining issue is blocked on `needs-church`, `needs-hardware` or `needs-decision`.

The PM sends nothing else, so no progress updates and no "started #n" messages. Simeon can read the ledger or the herdr tabs at any time.

## 8. Open questions

- **Token cost.** On 2026-12-07 implementation moved inline to save tokens. Two workers and a PM session ticking every 10 to 30 minutes will cost more than one inline session. Track usage over the first week, and drop to one worker if it's too high.
- **A daily digest.** One short message a day listing what's in progress and what's blocked. Off unless Simeon wants it.

## 9. Follow-up issues

1. The PM prompt, which holds the instructions the `/loop` session runs each tick and how to start it.
2. The worker task-file template and the ledger's format.
3. A conflict-check helper that finds file overlap between branches and detects migrations.
4. End the inline workflow by updating the session notes that say to implement inline and not to start implementer agents.
