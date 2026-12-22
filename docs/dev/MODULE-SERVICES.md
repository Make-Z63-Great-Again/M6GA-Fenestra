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
