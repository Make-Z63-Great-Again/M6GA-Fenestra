# Z6III C2.01 `camera.video.record_session`

This binding used to carry a policy for 3:2 (full sensor height) recording.
That feature was removed from the Port on 2026-12-23, with its geometry, menu,
live-view, H.265 and ProRes parts. Stock 16:9 recording is not touched: the
buffer reservation, the picture size and the encoder tables are the camera's
own.

What is left:

| Op | Result |
| --- | --- |
| `STATUS` | `FxZ63RecordStatus`; the phase is always idle |
| `BEGIN` | `FX_CAPABILITY` |
| `STOP` | answers with the status, changes nothing |
| `POLICY` | accepted when size and revision match, then ignored |

The binding stays so that a plugin built against it still attaches. The only
stock call site the Port keeps here is the release at `0x40E709F0`
(`record_hook.c`): it runs the stock release first and then tells the ProRes
writer and the movie trace that the recording is over.

The feature number 30 (`nraw_opengate`) and its catalog position are retired,
not reused. `GATE.CFG` stores one bit per position, so a file written by an
older package still reads correctly; the old bit enables nothing.

## Paired exposure (`paired_hdr`) is not provided

`paired_hdr` keeps its catalog bit but is hidden, and the Port no longer
publishes `camera.video.paired_exposure`. That name used to point at this
recording session, whose operations are `STATUS`, `BEGIN`, `STOP` and `POLICY`;
the module expected "enable" plus a short and a long shutter time. Nothing in
the Port could change an exposure, so the switch could not work.

A module that looks up the switch of a hidden feature gets `FX_CAPABILITY`, so
an old `paired_hdr.wlm` left on a card shows no row.

Read from the C2.01 code (no camera measurement):

- the sensor task keeps one pending exposure record at `0xA03D79C7C` and hands
  it to the sensor driver from several places, among them `0x40F3F694`. The
  driver entry `0x4116A108` compares it with its context at `0xA02B03F90` and
  publishes changes through `0x41169AC0`;
- `0x4116D0B8` builds the sensor packets. Type 6 (register 5) appears to carry
  the integration time and type 7 (register `0x40`) the gain; both names are
  inferred from the data flow. `0x4116D570` sends them;
- all of this is one shared "current exposure". No stock movie path with two
  exposures per frame pair was found. The flag block at `0xA02B04130` looks
  like a pair selector but is a range check: the gain table at low ISO and the
  shutter time decide it, not the frame number.

The emulator cannot settle the rest: in photo live view it reaches
`0x4116A108` for each frame, in movie mode it does not reach it at all, and its
sensor and recording pipeline carry no real picture.

Missing before this can be built:

1. on a camera, in each movie mode: whether `0x4116A108` runs once per frame,
   and how many frames later the type 6 and type 7 packets take effect. If the
   two delays differ, one of them has to be sent early;
2. a way to keep auto exposure, focus, flicker reduction and live view from
   reading the alternating frames as a brightness change;
3. a mark in the file that says which frame is short and which is long, and
   proof that the encoder or the raw writer keeps both without smoothing;
4. a merge. No evidence was found that a stock block can combine two movie
   frames at frame rate, so the first usable step would be alternating frames
   merged on a computer, at half the frame rate.
