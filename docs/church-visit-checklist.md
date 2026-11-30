# Church visit checklist

These are the live checks that need the church's presentation Mac, projector, stage screen and Planning Center account: #1 and #49 (output on real displays), #57 (a real plan) and #6 (a church token). Bring the raw logs and your notes home, and write the results up in `docs/benchmarks/`. Never commit church content (plan dumps, song files) to the repo.

## Before you go

- [ ] **Check the Mac.** Apple menu > About This Mac must show an Apple chip (M1 or later) and macOS 14.4 or later. This build doesn't run on an Intel Mac or on older macOS. If that's what's there, stop and say so on #136.
- [ ] **Get a church Planning Center token (#6).** Switch to the church's organization in Planning Center and create a Personal Access Token (it has an Application ID and a Secret). Put it in `~/.config/visualis/pco.env` on the dev Mac. Then run `spikes/planning-center/dump_plan.py` and `spikes/propresenter/match.py` at home, since neither needs the church Mac. Update the P3 README from what they show.
- [ ] **Build the kit:** `./scripts/package-mac.sh --with-spike`. It runs the tests first, then writes `build/package/Visualis-<version>-<commit>-macos-arm64.zip`, which holds the app, the P1 spike with `run.sh` and generated test clips, and this checklist. Copy it to a USB stick or AirDrop it.
- [ ] Bring a phone that films slow motion (240 fps), the church's clicker, and a stage cable you can unplug. Allow about 4 hours if you want both 2-hour runs.
- [ ] Find a time when a planner can reorder next Sunday's plan in Planning Center while you watch (section B).

## Install (about 5 minutes)

1. Unzip the kit, for example onto the Desktop.
2. The build is signed ad hoc, not notarized, so macOS blocks it at first. Clear the download flag:
   `xattr -dr com.apple.quarantine ~/Desktop/Visualis-*-macos-arm64`
   Or right-click `Visualis.app`, choose Open, and confirm.
3. Quit ProPresenter so the two apps don't fight over the displays. Visualis keeps its library in `~/Documents/Visualis`, and it only ever reads ProPresenter's files.
4. Open `Visualis.app`. In its output settings, assign the audience output to the projector and the stage output to the stage screen.

## A. Visualis on the real displays (#49, about 45 minutes)

- [ ] **Paste a song.** Copy a song's lyrics from MultiTracks with its section labels, and paste them into a new song. It splits into slides and shows on both the projector and the stage screen.
- [ ] **Keyboard and clicker.** Step through the song with the arrow keys, then with the clicker. Film the key and the projector together in slow motion, and count frames from the press to the change. Under 50 ms passes, which is 12 frames at 240 fps. The dev Mac measured 6–16 ms (#24).
- [ ] **Crash recovery.** Mid-song, run `kill -9 $(pgrep -x Visualis)` in Terminal, then reopen the app. Within 10 s it must be back on the same slide, with each output on the right display. Time it with the phone.
- [ ] **Stage cable.** Mid-song, unplug the stage screen's cable, wait 10 s, and plug it back in. The projector must not blank or freeze in the meantime. Note how long the stage screen takes to come back (#19).
- [ ] Write down anything else that looks wrong: fonts, line breaks, the 2-line slide default, the stage layout.

## B. Planning Center with a real plan (#57, about 45 minutes)

This needs the church token from "Before you go", and the church's ProPresenter library on this Mac.

- [ ] **Seed the library.** In Songs, choose Import… > "ProPresenter songs (folder of .pro files)…" and pick ProPresenter's library folder. Note how many songs imported and what was skipped.
- [ ] **Sign in.** In the settings under Planning Center, choose "Sign in…" and enter the token's Application ID and Secret. Then import next Sunday's plan with "Import plan…".
- [ ] **Order and matches.** The items come in the plan's order, and at least 90% of the songs matched a library song. Count them.
- [ ] **Placeholders.** For each unmatched song, time how long it takes to resolve (pick a suggestion, or paste the lyrics). Under 30 s each passes.
- [ ] **Re-import keeps edits.** Make two local edits: split a slide, and set a background on an item. Have the planner reorder two items in Planning Center, then run "Update from Planning Center…". The order updates, and both edits are still there.
- [ ] **Offline.** Turn Wi-Fi off, then quit and reopen Visualis. The service still opens and runs.
- [ ] **Token only in the Keychain.** Copy the token's Secret, then in Terminal run `grep -c "<the secret>" ~/Documents/Visualis/library.sqlite`. It must print 0. Keychain Access shows the token as "Visualis: Planning Center".

## C. Display hardware with the P1 spike (#1, about 30 minutes)

Quit Visualis first. In Terminal, `cd` into the kit's `p1-spike` folder. `run.sh` puts the spike's outputs on the real projector and stage screen, and writes its logs to `spike-logs/`.

- [ ] **Pick the displays.** Run `./run.sh setup`. In the spike's operator window, under Displays, choose the projector for audience and the stage screen for stage, then quit it (Cmd-Q). It prints the `display present:` lines, which are what Qt reports as each real display's identity. Copy them into your notes.
- [ ] **Stage cable.** Start a 10-minute run with `./run.sh 1080p30-h264.mp4 600`. While it runs, unplug the stage cable, wait 10 s, and plug it back in. Note what the projector shows meanwhile, and how long the stage takes to come back.
- [ ] **Sleep and wake.** In another 10-minute run, choose Apple menu > Sleep. Wake the Mac after about 15 s. The video and lyrics come back on both screens.
- [ ] **Phone checks**, during any run: visible dropped frames, whether the video holds at its loop point, and cue-to-photon time.

## D. Long runs (#1, 2 hours each)

Keep the machine quiet: quit every other app. Wi-Fi can stay on.

- [ ] `./run.sh 1080p30-h264.mp4 7200`
- [ ] `./run.sh 4k30-hevc.mp4 7200`

Each run ends with a summary of dropped frames and stalls. Without the developer tools there's no `python3`, and it tells you to summarize the logs at home instead. Any video freeze or visible drop fails the run.

## E. If there's time

- [ ] **Sermon decks (#7).** Get 2–5 recent decks, each with a PDF exported from PowerPoint, and list the fonts they use. Install any missing fonts on this Mac.
- [ ] **MIDI (#5).** If a rehearsal is on, log what Ableton or Playback sends (see `spikes/midi/README.md`).

## Bring home

- [ ] The kit's `p1-spike/spike-logs/` folder.
- [ ] The phone videos, noting which check each one shows.
- [ ] Your notes from A and B: the counts, the times, what was skipped, anything odd.

Then write them up as `docs/benchmarks/<date>-church-mac.md`, tick off #1, #49 and #57, and open an issue for anything that failed.
