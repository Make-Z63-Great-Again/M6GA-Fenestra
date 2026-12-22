# Services with one user (module_services)

`src/platform/z63_c201/module_services/` holds services that need a few places in the firmware and have one user
at a time. The Port owns the firmware contact; every handler passes on to the original function while no module uses
the service, and the service's `stop` puts the camera's own behaviour back when its module stops, faults or closes
the binding.

| Part | File |
|---|---|
| contract for plugins | `include/port_ui_theme.h` |
| camera-independent part | `src/services/ui_theme.c`, `theme_png.h` |
| Z6III C2.01 addresses and entry code | `module_services/ui_theme.c`, `gates.S`, the rows of `MODULE_SERVICE_ROUTES` |

`camera.ui.theme` v1 uses: drawing an icon `0x402f9350`, two palette readers `0x406c89ac`, `0x406c89c4`; for the menu
picture a filled box `0x403310ec`, erasing `0x40336590`, tab tiles `0x4032c7a0`, `0x4032c7f0`.

Another camera needs its own platform file with the functions declared in `src/services/ui_theme.h` and its own
theme files: a theme names icons, palette entries and screens of one firmware, and the service refuses the others.

`camera.exposure.highlight` v1 (`include/port_highlight_metering.h`; common part `src/services/highlight_metering.c`,
Z6III part `module_services/highlight_metering.c`) uses one place, `0x40d82ddc`, where the metering rescales the
fine-tuning value of highlight-weighted metering. It changes the metering's own copy, made for every frame, and never
the saved setting. The firmware holds the sum of all shifts within 3 EV, and leaves the step out in exposure mode
`0x20`. A second copy of the value goes into the data of a shot; no metering code that reads it was found, so it stays
as the camera wrote it. That the photo follows the live metering has to be confirmed on a camera.
