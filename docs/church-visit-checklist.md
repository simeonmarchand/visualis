# Church visit checklist

These are the live checks that need the church's presentation Mac, projector, stage screen and Planning Center account: #1 and #49 (output on real displays) and #57 (a real plan). Bring the raw logs and your notes home, and write the results up in `docs/benchmarks/`. Never commit church content (plan dumps, song files) to the repo.

## Before you go

- [ ] **Check the Mac.** Apple menu > About This Mac must show an Apple chip (M1 or later) and macOS 14.4 or later. This build doesn't run on an Intel Mac or on older macOS. If that's what's there, stop and say so on #136.
- [ ] **Dump the real plan (#57).** The church-organization token is already in `~/.config/visualis/pco.env`. Once a planner has built a real plan, run `spikes/planning-center/dump_plan.py` at home (it doesn't need the church Mac) and update the P3 README from what it shows. Section B measures how well the plan's songs match the library, in the app itself.
- [ ] **Build the kit:** `./scripts/package-mac.sh --with-spike`. It runs the tests first, then writes `build/package/Visualis-<version>-<commit>-macos-arm64.zip`, which holds the app, the P1 spike with `run.sh` and generated test clips, and this checklist. Copy it to a USB stick or AirDrop it.
- [ ] Bring a phone that films slow motion (240 fps), the church's clicker, and a stage cable you can unplug. Allow about 4 hours if you want both 2-hour runs.
- [ ] Ask a planner to make a **copy** of next Sunday's plan in Planning Center for testing, and to be around to reorder that copy while you watch (section B). Never reorder the real plan.

## Install (about 5 minutes)

1. Unzip the kit onto the Desktop. Delete any older kit there first, so you can't test the wrong build.
2. In Terminal, `cd` into the unzipped folder (`cd ~/Desktop/Visualis-` and press Tab), then run:
   `xattr -dr com.apple.quarantine . && V="$PWD/Visualis.app/Contents/MacOS/Visualis"`
   The build is signed ad hoc, not notarized, and that clears the flag macOS blocks it with. `$V` is this kit's app for the rest of the visit; keep this Terminal window open.
3. Quit ProPresenter so the two apps don't fight over the displays. Visualis only ever reads ProPresenter's files.
4. Everything on this visit uses a separate test library on the Desktop, so nothing you try lands in a library the church might use later. In Terminal, start Visualis like this, and start it the same way every time it's quit or killed below:
   `"$V" --library ~/Desktop/visualis-test &`
   Delete `~/Desktop/visualis-test` when the visit is over.
5. In Settings → Displays (⌘,), assign the audience output to the projector and the stage output to the stage screen.

## A. Visualis on the real displays (#49, about 45 minutes)

- [ ] **Paste a song.** Copy a song's lyrics from MultiTracks with its section labels, and paste them into a new song. It splits into slides. Click the first slide to take the song live: it shows on both the projector and the stage screen.
- [ ] **Keyboard and clicker.** Step through the song with the arrow keys, then with the clicker. Film the key and the projector together in slow motion, and count frames from the press to the change. Under 50 ms passes, which is 12 frames at 240 fps. The dev Mac measured 6–16 ms (#24).
- [ ] **Black and logo (#360).** Press the blank-screen button on the clicker. The projector should go black, and a second press should bring the slide back. If nothing happens, note which key the button sends. Visualis uses the period key for black. Next, set a logo in Settings under General. Press F12 on the church's keyboard, and hold Fn if the keyboard needs it. The projector should show the logo, and the stage screen should keep its slide. Press L and check for the same result.
- [ ] **Crash recovery.** Mid-song, run `kill -9 $(pgrep -x Visualis)` in Terminal, then start it again with the command from Install step 4. Within 10 s it must be back on the same slide, with each output on the right display. Time it with the phone.
- [ ] **Stage cable.** Mid-song, unplug the stage screen's cable, wait 10 s, and plug it back in. The projector must not blank or freeze in the meantime. Note how long the stage screen takes to come back (#19).
- [ ] **Verse search (#239).** With a song live, type "the", then "and the", into the toolbar search, pausing after each. The Verses group fills in, and the projector doesn't stall while it does. Note whether typing feels slow. The dev Mac's debug build takes about 55 ms per search (docs/benchmarks/2026-12-08-bible-full-text.md).
- [ ] **Stage pictures over video (#392).** In Theme mode, make a stage layout with a Current slide image, a Next slide image and an Audience output box. Choose that layout for the stage output in the Displays section of Settings. Give the song a 1080p video background and set the template's background transition to a fade. Film the projector in slow motion while you change the background a few times. Then switch the stage back to a text-only layout and repeat the test. Note any stutter on the projector that the text-only stage doesn't show. On the dev Mac, background fades dropped a few frames when a picture stage was on the same display (docs/benchmarks/2026-11-24-fade-frame-timing.md).
- [ ] **Video sound (#506).** Use the loop button in the background transport to set an announcement video to play once, and take it live. Its sound plays through the church's sound system, and the volume slider changes its level. If the sound comes from the projector instead, set the Mac's output to the sound desk's interface in System Settings, and note which output that is. A looping motion background stays silent until you click the speaker button. Press B to clear the background, then click Show beside the background picker. Press period for black, then press period again. Each time the picture goes away, the sound fades out with no audible click. The sound comes back when the picture returns. While the video plays, change the Mac's sound output in System Settings, or unplug the audio cable. The projector must not stall or freeze, and the sound must move to the new output.
- [ ] **First-run setup (#353).** Quit Visualis. Start it the way a new install starts, with a separate settings folder so this run leaves the visit's display settings unchanged: `"$V" --settings-dir ~/Desktop/visualis-first-run &`. Visualis asks where to put the library. Click **Choose Another Folder…** and pick `~/Desktop/visualis-test`, which opens the visit's library. Visualis then shows the display chosen for each output. Check that each display is correct, then click **Start**. Write down anything that was unclear. Quit Visualis and start it again with the command from Install step 4. Delete `~/Desktop/visualis-first-run` when the visit is over.
- [ ] **Synced folder (#630).** Open Settings (⌘,) and find Library on the General tab. The test library is on the Desktop. Check whether iCloud syncs this Mac's Desktop & Documents folders. If it does, you should see a message under the library's folder and a banner above the panes. Both say that iCloud syncs the folder. If it doesn't, you should see neither. Write down what you saw and whether it matches this Mac's iCloud setting.
- [ ] Write down anything else that looks wrong: fonts, line breaks, the 2-line slide default, the stage layout.

## B. Planning Center with a real plan (#57, about 45 minutes)

This needs the church token from "Before you go", and the church's ProPresenter library on this Mac.

- [ ] **Seed the library.** In Songs, choose Import… > "ProPresenter songs (folder of .pro files)…" and pick ProPresenter's library folder. Note how many songs imported and what was skipped.
- [ ] **Sign in.** Open Settings (⌘,), and on the Planning Center tab enter the token's Application ID and Secret, then choose Sign in. Then import the planner's copy of next Sunday's plan: under Services, open any service's "…" menu (make one with + if there are none) and choose "Import from Planning Center…".
- [ ] **Order and matches.** The items come in the plan's order, and at least 90% of the songs matched a library song. Count them.
- [ ] **Placeholders.** For each unmatched song, time how long it takes to resolve (pick a suggestion, or paste the lyrics). Under 30 s each passes.
- [ ] **Re-import keeps edits.** Make two local edits: split a slide, and set a background on an item. Have the planner reorder two items in the copy, then run "Update from Planning Center…". The order updates, and both edits are still there. The planner can delete the copy afterwards.
- [ ] **Pasted scripture in notes (#207).** Find a plan item whose notes hold a pasted Bible passage, or ask a planner how they usually paste one. Copy the notes as they are into a text file kept outside the repo (it may be a copyrighted translation), and note its shape: verse numbers, headings, footnote marks, a reference or link. The paste parser has only synthetic Planning Center samples so far.
- [ ] **Offline.** Turn Wi-Fi off, quit Visualis, and start it again with the command from Install step 4. The service still opens and runs.
- [ ] **Token not in the library.** Quit Visualis first, so its last writes are folded into the library file. In Terminal, run `read -rs "s?Secret: "`, paste the token's Secret (it isn't shown or kept in the shell history), then run `grep -a -c -F -- "$s" ~/Desktop/visualis-test/*; unset s`. Every count must be 0. Keychain Access shows the token as "Visualis: Planning Center". This checks the library folder only, which is where a leak would land.

## C. Display hardware with the P1 spike (#1, about 30 minutes)

Quit Visualis first. In Terminal, `cd` into the kit's `p1-spike` folder. `run.sh` puts the spike's outputs on the real projector and stage screen, and writes its logs to `spike-logs/`.

- [ ] **Pick the displays.** Run `./run.sh setup`. In the spike's operator window, under Displays, choose the projector for audience and the stage screen for stage, then quit it (Cmd-Q). Setup fails, and says so, unless they were saved on two different displays. Each timed run then waits until both outputs are really on those displays before it starts measuring, and fails if they aren't. It prints the `display present:` lines, which are what Qt reports as each real display's identity. Copy them into your notes.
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
- [ ] **Livestream key (#386).** If the church streams through a capture card or an encoder fed from this Mac, choose that display for the Livestream output in the Displays section of Settings. Set the background to Key Color and take a song live. In the encoder, sample the key color's pixel values. macOS may color-manage the window for that display, so #00FF00 may not arrive as exactly 0, 255, 0. Note what arrives. Key out the color and look for fringing around the text and its shadow. Then press period for black, press L for the logo, and turn the output off with ⇧⌘L. Each time, the stream must show only the camera. Note the encoder's make and model, and whether it keys on color or on black.
- [ ] **MIDI (#5).** If a rehearsal is on, log what Ableton or Playback sends (see `spikes/midi/README.md`). For Playback's ProPresenter cues, note whether the note is the playlist item and the velocity is the slide. Also note whether the first item is note 0 or note 1. A row on the Mappings page in Settings that uses "The note is the item, the velocity the slide" needs that starting number. Visualis takes velocity 1 as the first slide, since velocity 0 is a Note Off; check that Playback does too (#381). Note whether Ableton or Playback sends Bank Select (Control Change 0 or 32) before a Program Change. Learn mode on the Mappings page skips Bank Select and waits for the Program Change, so check that Learn picks up the Program Change (#382).
- [ ] **Pre-service check (#354).** Open a service that has a reading and a presentation. Choose **Pre-service check…** from that service's menu in the service list. Every line in the check should be green, except for anything you know is off. Unplug the stage display's cable. Within a few seconds, the check should say the stage display isn't connected, and the service list should say the check found a problem. Plug the cable back in and check that the line clears. If the church uses MIDI, repeat this with the MIDI interface. Note any line that was wrong or unclear.

## Bring home

- [ ] The kit's `p1-spike/spike-logs/` folder.
- [ ] The phone videos, noting which check each one shows.
- [ ] Your notes from A and B: the counts, the times, what was skipped, anything odd.

Then write them up as `docs/benchmarks/<date>-church-mac.md`, tick off #1, #49 and #57, and open an issue for anything that failed.
