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
Z6III part `module_services/highlight_metering.c`) uses three places, where the camera rescales the fine-tuning value of
highlight-weighted metering: `0x40d82ddc` for the live metering, `0x40d88578` for the same table when a shot is released,
and `0x40d80364` in the exposure program of a shot. The last two read the shot's own copy of the setting (`+0x1e84`); before
they were included, a photo kept the camera's own value although the live metering had changed. The saved setting is never
changed. The firmware holds the sum of all shifts within 3 EV, and leaves the step out in exposure mode `0x20`.

## Services of the sound, video and photo plugins

| Name | Version | Firmware place | Contract |
|---|---|---|---|
| `camera.video.orientation` | 1 | the copy of the video track's display matrix, `0x40cf15fc` | `include/port_orientation.h` |
| `camera.audio.record` | 1 | the recorder's two copies into the sound processor's input, `0x402bb9d4` (AAC) and `0x40ca083c` (PCM) | `include/port_record_sound.h` |
| `camera.photo.wav_shutter` | 2 | entry of the sound request `0x40e4043c` and of the sample submission `0x40d28024` | `include/port_wav_shutter.h` |
| `camera.photo.finish` | 1 | the function that describes a finished picture, `0x41057aec` | `include/port_photo_finish.h` |
| `camera.photo.log` | 1 | the tone mode at the start of a still's development, `0x4104bc5c` | `include/port_photo_finish.h` |
| `camera.stabilizer.guide` | 1 | 14 places in the stabiliser and display tasks, see [STABILIZER-GUIDE.md](STABILIZER-GUIDE.md) | `include/port_stabilizer_guide.h` |
| `camera.video.quality` | 2 | the copy of one row of the H.265 rate table, `0x402fbfcc` | `include/port_video_rates.h` |
| `camera.video.prores` | 1 | the ProRes 422 encoder's start `0x40d22ae4` and the file's format description `0x40d1b770` | `include/port_video_rates.h` |

| `camera.af.subjects` | 1 | none; reads the detection's table `*0xa03d927e0` and the ring of tracking images `0xa03d927e8` | `include/port_subjects.h` |
| `camera.af.prefer` | 1 | the call at `0x410f4010`, with which the autofocus takes over the request for a frame | `include/port_subject_prefer.h` |

The common parts are in `src/services/`, the Z6III parts in `module_services/`.

The two rate services are `module_services/video_rates.c`; the features behind them are in `rewrite/` (see its
README). Neither changes anything while a recording runs, and a binding that closes during one takes effect after it.

A name may be offered in several versions: a module gets the one it asks for. Version 1 of `camera.photo.wav_shutter`
is unchanged.

`camera.photo.finish` has up to eight users at once. The camera's photo task waits in the Port while a module holds
the picture; it takes no lock that a module's call needs, and ends the lease itself when the time is over. Photos of a
series are never held. `camera.photo.log`, which the contract also describes, is not offered here.

`camera.af.prefer` changes two words, the mode and the subject number, in the autofocus' private copy of a request,
and only for requests in which the camera itself chooses a subject (modes 0, 1 and 10, and 4 without a place). The copy then
says what the firmware's own mode 6 says; its code at `0x410f4488` looks the number up again and goes on as without a
wish when it is not there. A wish names the subject by number and time of birth, because the camera gives a number to
somebody else later, and ends after at most 3 s. It has no effect after a choice of the user until that subject is
gone, in 3D-tracking, while the camera focuses on somebody, and when the detection looks for animals or vehicles.
Which subjects a camera marks as blocked, and how the box moves at a change, has to be seen on a camera.

`src/services/record_sound_dsp.c` is built with floating point. It runs on the firmware's sound task, and only when
that task may use the floating point registers. Sound that is not two channels at 48 kHz is left alone and reported in
`refused`.

## Working memory for a job: `module.memory` v1

A module's own memory is part of its image: one contiguous block, taken as long as the module is switched on. A job
that needs megabytes for minutes borrows them instead (`include/port_module_memory.h`; common part
`src/services/module_memory.c`, Z6III part `module_services/module_memory.c`).

- The pieces come from the camera's General pool. 2 MiB of it always stay free and its largest free piece stays at
  least 1 MiB; this is looked at before a piece is taken and again after. A refusal is `FX_BUDGET`, never a fault.
- Two functions of the firmware report the free bytes and the largest free piece under the pool's own lock
  (`0x40d32d9c`, `0x40d32df0`). When the pool's table entry is not the expected one, nothing is lent.
- A piece is shown to the module by adding its pages to the module's sealed view (`fx_z63_space_lend`): identity
  mapped, read and write, never executable. This happens only between two runs of the module, on the original tables.
  Where the view uses a leaf table shared with other modules it gets a copy, and the shared entry comes back with the
  last piece.
- `FX_FILE_READ_MODULE` and `FX_FILE_WRITE_MODULE` accept borrowed addresses (`FxPlatformOwner.lent_range`), so files
  go straight into and out of borrowed memory. Core and Port have to be of the same build for this.
- When the module stops, faults, closes the binding or the camera is switched off, the Port takes everything back.
  A piece whose pages cannot be taken out of the module's view is not given back to the camera.
- At most 48 pieces per module and 64 in all.
