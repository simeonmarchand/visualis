# Fade frame timing on the development Mac

Date: 2026-11-24. Issue #96. This checks that the text and background fades drop no frames, per plan 5.5.

## Setup

- MacBook with Apple M1, macOS 15.7.9, built-in display only, 1440x900 at 60 Hz
- Qt 6.12.0 from Homebrew, Release build, `QT_QPA_PLATFORM=cocoa`
- One audience output window at 1920x1080, not fullscreen. The window is larger than the laptop's screen, so this isn't the church Mac's setup.
- The built-in Lyrics template's look, with the shadow on and a 500 ms text fade. The background fade is the output's 600 ms clear and show, which #98 will replace with the template's background transition.
- Video runs use a 1080p30 H.264 `testsrc` loop from `spikes/output/scripts/make-test-media.sh`, playing through `VideoEngine`.
- Each run is 20 text fades, alternating Next and Previous, and then 10 background fades, alternating clear and show, 250 ms apart.

```sh
cmake --preset release-tests && cmake --build --preset release-tests --target tst_outputs
VISUALIS_FRAME_BENCH=1 QT_QPA_PLATFORM=cocoa build/release-tests/tests/tst_outputs fadesDropNoFrames
# over video:
VISUALIS_BENCH_VIDEO=spikes/output/media/1080p30-h264.mp4 VISUALIS_FRAME_BENCH=1 QT_QPA_PLATFORM=cocoa \
    build/release-tests/tests/tst_outputs fadesDropNoFrames
```

The method is the one the P1 benchmarks use in `spikes/output/src/framestats.cpp`. It records `frameSwapped` timestamps and counts an interval over 1.5 refresh periods as late. Only intervals inside a fade count. The first interval of each fade is skipped because it includes the command's latency after an idle window.

## Results

| Run | Text fade intervals | Late | Longest | Background fade intervals | Late | Longest |
|---|---|---|---|---|---|---|
| No video, 1 | 576 | 0 | 21.2 ms | 347 | 0 | 23.2 ms |
| No video, 2 | 575 | 1 | 27.1 ms | 350 | 0 | 18.9 ms |
| No video, 3 | 575 | 0 | 19.1 ms | 349 | 0 | 21.1 ms |
| Video, 1 | 578 | 0 | 24.4 ms | 350 | 1 | 42.1 ms |
| Video, 2 | 579 | 0 | 19.6 ms | 349 | 0 | 19.6 ms |
| Video, 3 | 580 | 0 | 19.9 ms | 349 | 0 | 19.8 ms |

A seventh run, after the idle layer was hidden so it no longer costs a second shadow pass, had 0 late in 576 and 349.

The first six runs had 2 late intervals in about 5,560, each in a different run. The P1 windowed runs saw the same rate with no video at all, 2 in 25 s. The fades don't add dropped frames. A 500 ms fade had at least 28 counted intervals out of a possible 29 at 60 Hz.

## Findings

1. **`QTest::qWait` makes animations look like they drop frames.** The first runs waited with `QTest::qWait` and had about 11% late intervals. Each was 25 to 31 ms, so one missed refresh. The rate held at every window size from 640x360 up to 1920x1080, in both Debug and Release builds. `qWait` sleeps between batches of events, so the GUI thread misses animation ticks. Waiting with a `QEventLoop`, as the app does, removed the late intervals. Any frame-timing test in Qt Test has to wait this way.
2. **The shadow isn't a cost.** The text fades re-render the shadow effect every frame, and they timed the same as the background fades, where the text didn't change.
3. **Not tested yet.** Fullscreen on the church Mac's displays and projector, and a 4K or ProRes background under a fade. The stage output drawing the slide as pictures is measured below.

## A stage with picture boxes (#392)

Date: 2026-12-13. These runs used the same Mac, macOS version, Qt version and video as before, with `VISUALIS_BENCH_STAGE_IMAGES=1` set. The stage window is 960x540 on the same display as the audience window. It has a current slide image, a next slide image and an audience mirror. Each of the three boxes draws the playing video, so the stage window adds three video layers. The runs alternated between no stage and the picture stage, and all of them played video.

```sh
VISUALIS_BENCH_STAGE_IMAGES=1 VISUALIS_BENCH_VIDEO=spikes/output/media/1080p30-h264.mp4 VISUALIS_FRAME_BENCH=1 \
    QT_QPA_PLATFORM=cocoa build/release-tests/tests/tst_outputs fadesDropNoFrames
```

| Run | Text fade intervals | Late | Longest | Background fade intervals | Late | Longest |
|---|---|---|---|---|---|---|
| No stage, 1 | 577 | 1 | 31.7 ms | 350 | 0 | 20.2 ms |
| No stage, 2 | 577 | 0 | 19.0 ms | 350 | 0 | 18.8 ms |
| No stage, 3 | 579 | 0 | 18.8 ms | 348 | 0 | 17.8 ms |
| No stage, 4 | 578 | 0 | 18.2 ms | 350 | 0 | 18.4 ms |
| Picture stage, 1 | 577 | 1 | 33.6 ms | 347 | 2 | 33.3 ms |
| Picture stage, 2 | 575 | 0 | 18.8 ms | 351 | 0 | 18.6 ms |
| Picture stage, 3 | 576 | 0 | 19.8 ms | 345 | 2 | 34.3 ms |
| Picture stage, 4 | 575 | 2 | 53.3 ms | 345 | 4 | 33.7 ms |

With the picture stage, the audience window had 3 late text-fade intervals in 2,303. Without a stage, it had 1 in 2,311. During background fades, the audience window had 8 late intervals in 1,388 with the picture stage and 0 in 1,398 without. Most late intervals were one missed refresh. An earlier set of three pairs ran while other test runs loaded the Mac. That set showed the same pattern with larger counts: 27 late background-fade intervals in 1,022 with the stage, against 4 in 1,044 without.

On this Mac, with both windows on its one built-in display, a stage with three picture boxes over video added 8 late audience frames in 1,388 during background fades. It added 2 late frames in about 2,300 during text fades. The setup that matters is the church Mac, which puts the audience and stage windows on separate displays. The church visit checklist includes this check.
