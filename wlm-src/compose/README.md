# compose - composition guide + center crosshair

Pure public-SDK Fenestra module (`compose.wlm`, feature id
`org.fenestra.composition_guide`, package id `compose`).

## What it does

- Draws a centered aspect-ratio frame-lines guide (four 2 px rectangles) and a
  +/-12 px center crosshair through the module-side `FxHudDocument` compiler
  (`include/fenestra_hud.h`, `src/hud.c`) onto the `camera.display.scene`
  service.
- Offers an ordinary native Setup page (`fx_sdk_ui`) with:
  - `Guide` choice: `Off`, `2.39:1`, `1.85:1`, `4:3`, `1:1`, `9:16`;
  - `Crosshair` switch: `On` / `Off`.
- Keeps the selection stable across control republishes: fixed control ids
  (`1` page, `2` choice, `3` switch), monotonic event-serial filtering and, when
  the core advertises `FX_UI_CAP_EVENT_REVISION`, a control-revision fence that
  drops delayed input captured against a replaced control.

## Geometry provenance

`geometry.c` / `geometry.h` port only the *static geometry concepts* of the
legacy `core/osd_overlay` tool:

- the five aspect ratios (`239/100`, `185/100`, `4/3`, `1/1`, `9/16`);
- the centered, even-rounded, minimum-16 px guide box calculation;
- the +/-12 px center crosshair.

No frame-pixel or IRE false-color code was carried over, and the module never
touches camera addresses, frame brokers or capture providers. All display
output goes through `fenestra_scene_sdk.h` / `fenestra_hud.h` and ordinary UI
APIs only.

The module submits a declared 3:2 logical frame space (`1536 x 1024`) so the
guide box is computed relative to the frame, exactly like the original overlay
was relative to the source luma plane. It prefers the native shooting
foreground surface (`FX_SCENE_GLOBAL_PAGE`) when `FX_SCENE_CAP_GLOBAL` is
advertised and falls back to its own page (`page=1`) otherwise. When
`FX_SCENE_CAP_ALPHA` is advertised the HUD uses a transparent clear so live
view stays visible. Without alpha it degrades to a valid opaque-black scene
with the same guide geometry and never emits a transparent clear.

## Requirements

- SDK: Fenestra v1.0 (`c588eff6` baseline), service ABI 1, entry ABI 1.
- Package: portable EL0 `.wlm` (no target pinning, no NOR overlays, no SIMD).
- Services: `camera.display.scene` v1, `FX_S_UI`.
- Memory: static `.bss` holds one `FxHudDocument` (about 13 KiB) and 24
  `FxSceneCommand` records; no heap use.
- License: CC-BY-NC-SA-4.0 with the additional permission in `EXCEPTIONS.md`.

## Build

```sh
python fenestra.py module modules/compose/module.c \
  --source modules/compose/geometry.c --source src/hud.c \
  --include-dir modules/compose --id compose --portable \
  --feature-id org.fenestra.composition_guide --version 1.0.0 \
  --provides fenestra.compose.guide.v1 --emit-manifest \
  --output-dir build/compose-guide-portable
```

## Tests

```sh
python -B -m unittest tests.test_composition_guide -v
```

`tests/composition_guide_fixture.c` compiles the real module entry on the host
against a minimal fake service exchange and checks geometry, HUD compile output
(validated with `fx_scene_validate`), global/page surface selection, selection
persistence and the serial/revision fences. The Python test also rebuilds the
portable `.wlm`, validates the package for `zr-c110` and `z9-c532`, and
validates the emitted `fenestra.module-manifest/v1` document.
