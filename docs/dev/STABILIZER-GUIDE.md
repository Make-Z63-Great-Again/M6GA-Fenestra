# `camera.stabilizer.guide`

For the handheld guide module: motion and exposure events, a small overlay in
live view, the screen staying on, and the sensor held at the centre during
exposures. The contract is `include/port_stabilizer_guide.h`.

| File | Part |
|---|---|
| `src/services/stabilizer_guide.c`, `.h` | the same on every camera: requests, event queue, painting, the order and safety of chip writes, the keeper |
| `src/platform/z63_c201/module_services/stabilizer_guide.c` | Z6III C2.01: addresses, registers, layouts, the chip's values |
| `src/platform/z63_c201/module_services/stabilizer_guide_gates.S` | Z6III C2.01: entry code |

## What it never does

- It never writes the stabiliser chip's flash. The Port can send two requests
  only, "read running memory" and "write running memory", and only inside the
  parameter block. Switching the camera off brings the chip's own values back.
- A module never passes an address, a packet or a value for the chip.
- A value that is neither the chip's own nor the Port's is not overwritten.
- No write while an exposure runs, nor within 300 ms after it.

## Places in the firmware (C2.01)

| Place | Use |
|---|---|
| `0x40e9dc04` | a report from the chip: events, painting, keeper |
| `0x40e9eef0` | a command for the chip: exposure events; Sport and pixel-shift frames sent as Normal |
| `0x40e9f134`, `0x40e9f194` | exposure commands wait behind one of our requests and are not refused |
| `0x40ea1954`, `0x40ea3558` | a pixel-shift frame keeps its correction |
| `0x402b39c4` | layer switch: the overlay is in the new buffer before it is shown. The branch belongs to `camera.display.scene`, whose handler calls the guide first |
| `0x402dc1f4`, `0x402b0928`, `0x402b0814` | the screen in a long exposure |
| `0x402dd768`, `0x402de9d8`, `0x402da66c`, `0x402da020` | the screen in a pixel-shift burst; the switch-off is made up for afterwards |

The branches are there from the Port's start. While the service is off, every
one of them does what the firmware's instruction did.

## Together with `camera.display.scene`

Both draw into the same layer. The guide leaves pixels alone that have the alpha and a colour of the present scene,
and does not take them for a menu. The scene only paints what is clear, so the guide's boxes stay on top. Where a
moving box uncovers a line, the scene's next call paints it again.

## Life of a setting

`CONFIGURE` only starts a change. The Port's settings task moves it on every
33 ms, so it also finishes when the module is gone. For each piece of the
parameters: read, compare, write if needed, read back. If that fails, the
settings that need the piece are left out, what was written goes back, and
`STATUS` has the reason. If putting back fails the state is `SG_STUCK`; another
`CONFIGURE` with 0 tries again.

The chip loads its own values whenever it was switched off. The keeper looks at
one piece every 300 ms while reports come and writes all pieces again when they
are gone. After three failures in a row it gives up, and the settings disappear
from `active`.

The chip's own values are kept over a cancelled power-off (`FX_HOT_KEEP`).

## Another camera

Write the functions in the first section of `stabilizer_guide.h` and call the
ones in the second from that firmware's tasks. To find out there: the report's
layout and axes, the exposure command, the chip's parameter block and its
identity, the display layer's registers. A Port that cannot do a setting leaves
it out of `active` with a reason; the module copes with that. Do not take over
the Z6III's chip values: they were tried on this camera only.

## Tests

`tests/test_z63_stabilizer_guide.py` runs both C files on a PC against a
simulated chip, queue and display.
