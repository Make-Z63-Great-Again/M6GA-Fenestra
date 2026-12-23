# C40 burst on the C60 release mode (Z6III C2.01)

Feature `burst_c40`, default off. While it is on, the C60 high-speed frame
capture mode keeps about 40 frames per second. C15, C30 and C120 are untouched.
Not tested on a real camera.

## What changes

- The two callers of the stock frame divider `0x40f6d8bc` (`0x40f6ab60`,
  `0x40f6b244`) go through `fx_z63_burst_c40_skip`. It only decides for C60 and
  passes everything else on to stock with all arguments.
  - base-rate index 2 (120 fps): keep 1 frame of 3, even 25 ms spacing;
  - base-rate index 4 (60 fps): keep 2 frames of 3, spacing alternates
    16.7 / 33.3 ms;
  - any other index: the stock decision.
- Pre- and post-release bursts are frame counts, so eleven words change
  together to two thirds of the C60 value: three tables of three (18/30/60 to
  12/20/40) and the two constants of the post-release count.

Which base rate the camera really uses for C60 in FX and DX is unknown. The
status (`burst_c40=` in DIAG.TXT: requested, state, kept, skipped, stock, base
index, last gap) shows it.

## When it switches

`fx_z63_burst_c40_tick` runs in the settings worker and follows the feature
switch. A change is made only after the camera has been idle for six ticks
(about 0.2 s). Idle means all of these are zero:

| Word | Meaning |
|---|---|
| `0xa03d8e97c`, `0xa03d8e980` | half and full shutter contact |
| `0xa03d8ea40` | release state machine, all release sources |
| `0xa03d80fe0` | high-speed burst state machine (pre-release, shooting, post-release, waiting for the stream) |
| `0xa03d810a8`, `0xa03d81261`..`264` | requests the burst loop has not taken yet |

`0xa03d84f7c` is not a burst flag: it is a copy of the release-mode group.
A press between the check and the last write affects the counts of that one
burst only.

If any word is not the stock value nothing is written. If a write fails all
words go back to stock; a word that cannot be restored is retried on later
ticks and C40 stays off. Power-off restores everything before the Port leaves,
even during a burst.

The table at `0xa02b0e8e8` lies in a page stock keeps writing, so it is stored
in place. The other words are in code or constant pages and go through the
Port's code writer.

The camera computes the post-release count at every release, but the
pre-release count only when the release mode or the pre-release setting
changes. Select C60 or the pre-release time again after switching C40.

## Checks

- `host/z63_burst_c40_preimages.py <stock image>`: stock words and callers.
- `tests/test_z63_burst_c40.py`: switch, failure paths, pattern, idle rule,
  worker tick and power-off.
