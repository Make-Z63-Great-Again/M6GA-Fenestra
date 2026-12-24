# Rewritten video features

`h265_quality/`, `prores_grades/`, `log_view_assist/` and `common/` were written
from behaviour descriptions and stock-firmware facts alone, by people who had not
seen the earlier code for these features. They are taken over unchanged: change
them at their source, then copy. What joins them to this Port is outside:

| File | What it does |
| --- | --- |
| `facts.h` | which firmware facts count as checked, and why; read before every file here |
| `../rewrite_port.c` | the functions the features ask the Port for |
| `../module_services/video_rates.c` | the services for the plugin, and the periodic part |

| Feature | Sites | Service |
| --- | --- | --- |
| H.265 rate | `0x402FBFCC` | `camera.video.quality` v2 |
| ProRes 422 grades | `0x40D22AE4`, `0x40D1B770` | `camera.video.prores` v1 |
| View Assist for S-Log3 and Log3G10 | shares `0x402D9078` and `0x402D8EE4` with the user LUT, which comes first | none: follows the Log curve in use and the camera's own View Assist switch |

A branch at a stock instruction goes through a stub that uses x16 and x17 and
leaves x30 alone; the instruction it replaced is done by the feature's own entry.

The delivered build keeps the locks the features come with: what only a camera can
still show is closed, both services answer that they are unavailable and the camera
records and displays as stock. `FENESTRA_Z63_REWRITE_CAMERA_TEST=1` makes the build
that is needed to look at it on a camera; `facts.h` lists what it opens and why.
H.265 rows read outside a recording stay stock in both builds, so playback never
gets a lower rate.
