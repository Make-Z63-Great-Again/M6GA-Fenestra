# Services with one user (module_services)

## C2.01 新增 Port 服务

只在 `src/platform/z63_c201/services/<name>/` 增加文件。目录名用小写字母开头，可带数字和下划线。Port 只做必须贴近固件的原语，策略、开关和界面留在默认关闭的 WLM。

1. 在 `service.json` 声明唯一绑定。名字最多 63 个 ASCII 字符，不能覆盖基础绑定、旧服务或别名。

    ```json
    {"schema":"m6ga.z63.service/v1","binding":"camera.example.status","version":1,"routes":[]}
    ```

2. 在 `service.c` 引入 `"services.h"`，实现回调并注册一次。同目录的 C 文件一起编译。构建器按目录名排序，从清单传入绑定名和版本，在只读链接段中保留描述符。WLM 只按名字和版本打开服务，内部 ID 会随构建变化。

    ```c
    static const FxZ63ModuleService impl = { .call = status_call, .stop = status_stop };
    FX_Z63_REGISTER_SERVICE(impl, 0);
    ```

3. 有固件路由时，在本目录提供 `addrs.h` 与 `gates.S`。每条路由沿用 `targets/z63-c201-module-services.json` 的 `site`、`before`（十六进制指令字）、`link`、`symbol` 字段。入口必须由本目录汇编导出。构建会核对 C2.01 前像，拒绝站点重叠、跨功能复用入口和侵入已有跳板指令窗口。未启用时入口必须直接执行原厂路径，APP_READY 前禁止卡 I/O，禁止写机身存储。

独占服务由派发器管理令牌，关闭、故障、总开关关闭和关机都会触发回收。共享服务用 `.shared` 代替 `.call`，自行校验 owner、generation 和 token，处理 attach、call、detach、panic。两种模式都须提供幂等的 `.stop`。注册第二参可填周期函数，独占服务持有租约才会收到 tick，共享服务自行检查活跃租约。

用 `python -B -m unittest tests.test_z63_port_services` 跑负面测试。配置 `FENESTRA_Z63_ORIGINAL` 和 `FENESTRA_CORE_DIR`（已有 card-core 输出），安装 LLVM、Capstone 和 Unicorn 后，同一命令还会在临时目录构建并执行两个示例。示例不进入常规构建。

## Existing services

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

The optional `PORT_THEME_PART_MOTION` bit enables `PORT_THEME_MOTION` (13). Send one 144-byte
`PortThemeMotion` after COLOURS and before COMMIT. Each of up to eight entries names a distinct
ordinary palette slot already set in this transaction. The Port interpolates from the specified
RGBA value to that slot's target over 16–3000 ms. Bit 0 selects smoothstep, bit 1 repeats a round
trip. Existing service ticks update the active RAM palette. Visibility depends on native redraws.
Revert, stop and replacement disarm the previous timeline. No new drawing route is installed.
Menu text remains under `z63.menu` v3. Dedicated projected pages retain native event pointers
while accepting title and help overrides on copied rows.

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
| `camera.video.quality` | 2 | the copy of one row of the H.265 rate table, `0x402fbfcc` | `module_services/port_abi/port_video_rates.h` |
| `camera.video.prores` | 1 | the ProRes 422 encoder's start `0x40d22ae4` and the file's format description `0x40d1b770` | `module_services/port_abi/port_video_rates.h` |

| `camera.af.subjects` | 1 | none; reads the detection's table `*0xa03d927e0` and the ring of tracking images `0xa03d927e8` | `include/port_subjects.h` |
| `camera.af.prefer` | 1 | the call at `0x410f4010`, with which the autofocus takes over the request for a frame | `include/port_subject_prefer.h` |

The common parts are in `src/services/`, the Z6III parts in `module_services/`.

The two rate services in `module_services/video_rates.c` share the recorder's session ID. An idle caller can select
a preset or clear it. Preparation, recording and final drain reject edits. A lost capability revokes the pending
selection, even if the route later recovers. H.265 advances its revision on revocation and permits an idle CLEAR
with SET locked. Detaching cannot carry a setting into another take.

* H.265 changes only the encoder caller's copy during preparation or recording. On C2.01 the frame
  accounting path chooses a divisor based on the submitted channel rate (target / 1200). The separate
  240 Mbit/s comparison uses the buffer caller's original rate (stock / 1000). Leave both stock
  calculations in place. Verified C2.01 high-rate profiles can cross the boundaries down to 20%,
  while unknown profiles and builds without class verification keep the previous conservative limits.
  Both paths check the consumer instructions. Queries, buffer sizing, playback and the original
  table stay unchanged. STATUS reports the requested percentage and the resulting target separately.
  This verifies the submitted parameters only. Sustained recording and output quality need a camera.
  On beta.9 a successful, available STATUS keeps the 84-byte v2 payload and announces
  `RWHQ_COPIES_VERSION` (1) and the newest ordinal in `value[0]` and `value[1]`. A zero
  version means the optional operation is unavailable. COPIES (3) takes a four-byte
  last-consumed ordinal, initially zero. It returns the 400-byte `RwhqCopies` record.
  Read at most eight observations, oldest first. A batch holds the original take,
  phase, percentage, table index, result, geometry, bit depth, frame rate and both
  rates. Advance only after validating the entire reply. A stale cursor or busy
  snapshot never changes the setting. `skipped` counts overwritten observations.
  COPIES `value[2]` separately counts publication contention since attachment.
  These are parameter copies. Multiple copies can occur during the same take,
  including a preparation that never results in a file. Current STATUS still
  clears at drain. Reattaching resets history. Stop-all revokes the old lease,
  and a master-on or successful warm resume permits a fresh attachment after drain.

  In addition, the remaining-recording-time byte-rate call at `0x40d07664` is wrapped to scale
  the displayed estimate by the active H.265 percentage for the matching format row. Only
  this display estimate call site is wrapped: reverse time-to-capacity math (`0x40d076f8`),
  timed estimates (`0x40d077fc`), buffer sizing and the hard-stop path (`0x40d245e0` ->
  `0x40d25034`) are unchanged, so displayed remaining time and the actual hard-stop limit
  can differ while a reduced rate is selected.
* ProRes standby and REC admission share the duration computed by `0x40d20bc4`.
  A zero value at `0x407597d4` sets reason bit `0x10`. The Port leaves the original rate
  queries at `0x40d20c20` and `0x40d20cd0` intact. At `0x40d20c48`, the stock calculation
  returns zero below the reserved space plus two seconds of combined HQ video and audio.
  `rwpr_standby_time_gate` preserves that threshold and passes both RAW families through.
  With sufficient space, `rwpr_display_rate` scales only the video component for 422,
  LT and Proxy. The selected grade applies at idle and the confirmed grade while recording
  or finishing, unless the encoder verdict was lost. Required bytes for a fixed duration,
  hard-stop duration and `rwpr_current_rate` stay at stock capacity. The displayed estimate
  can therefore exceed the hard-stop duration for a single clip.
* ProRes 422 checks both the encoder's start copy and the grade used for frame dispatch before changing a MOV
  description. The first verdict belongs to that encoder start. A confirmed grade survives the same take's drain.
  Only a complete stock description can be relabelled. The Port cleans the modified cache lines and restores
  only its own start value at idle. RAW grades and the HQ capacity and duration limits stay with the firmware.

To replay these paths, point `FENESTRA_Z63_ORIGINAL` at a verified C2.01 member and install Unicorn and AArch64 LLVM.
For the plugin test, set `FENESTRA_VIDRATE_WLM` to a local portable build of `vidrate.wlm`.
Run `python -B -m unittest discover -s tests -p 'test_ms_recording_state.py' -v` and
`python -B -m unittest discover -s tests -p 'test_ms_video_rate*.py' -v`. Check for skipped tests. The isolated
replay supplies readiness, memory attributes, RTOS replies and recording events. It checks the stock H.265
preflight (bit/s divided by 1000), encoder setup (divided by 1200) and submitted channel copy for 48 rows per
setting. The 60%, 45%, 30% and 20% settings each lower 42 rows. The stock setting, six unused 8K rows, 12 H.264
rows and invalid selectors keep their original bytes. For ProRes it follows four grades to both frame dispatchers
and checks the resulting MOV identifiers through drain and stop.

The WLM test runs the packaged entry, both service callbacks and the v3 registry. It checks the H.265
parent filter, ProRes labels and help, LT preference restore and direct HQ reselection. A mutex SET_VALUE
of 1 reflects a confirmed selection without another click. A value of 0 clears that selection. The right-arrow
target is preserved. Tests simulate the scheduler, v2 events, input and a read-only file service. They cover
changes during recording, subsequent encoder parameters and loss of master permission between polls.
A separate replay takes the file and tone descriptors and event handlers from the C2.01 image. It follows
OK and right-arrow through Port projections, exercises the HQ and reduced-grade routes with the WLM, and
checks failed selection, rollback after a partial settings update, busy recording and the H.265 child link.
Only the GUI, settings and scheduler boundaries are simulated for those actions. The replay does not test
physical controls or the Core loader. Execution stops before device commands. Only tests simulate the missing capabilities. Alpha 5 keeps stock rates
until camera timing, encoded output, dropped frames and playback have been verified on hardware.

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

## Z6III C2.01 RAW 预拍摄高速 DX 帧（R8）

插件负责读出选择、提交有效计划并检查状态。Port 仍使用 `z63.raw.precapture` v1 的原有四个拍摄调用点。C120 从画质选择器的排除列表移除。准入时需同时匹配计划、当前释放档及帧内保存的释放档，并核对图幅、格式、序号与载荷地址。已接收的帧按自己的记录完成，切档或关闭开关不能丢失在途缓冲区。

| 原厂高速帧 | RAW 宽 × 高 | 有效区域 | 编码字节数 |
| --- | --- | --- | --- |
| DX，含 C120 | 4000 × 2664 | 3984 × 2656 | 3,995,648 |
| FX，限非 C120 | 6064 × 4040 | 6048 × 4032 | 9,186,816 |

HE 与 HE★ 在这条高速路径下使用同一档编码长度，按宽 × 高 × 30 / 80 向下对齐至 512 字节。DX 需额外核对原厂分配记录，扣掉基址到 512 字节边界的偏移后仍须容纳编码数据。池容量和可能为零的长度字段均不能直接用作 TIFF 的 StripByteCounts。普通 DX 的 4000 × 2672 不适用于高速帧。原厂从 RAW 描述读取 TIFF 尺寸，光圈分子、分母必须保留。仅在原裁切矩形为空时补齐，DX 遇到冲突矩形则拒绝接收。

验证覆盖两套原厂 i 菜单、取景控件重绘、原有 EL0 插件与打包 Port 的快照、配置及状态交互，以及原厂文件类型选择、标识生成、缓冲区保留与归还和输出描述。QEMU 使用模拟帧和存储服务，连续 120 帧测试只检查资源归还。实机还需核对 NEF 内容与解码、RAW+JPEG 配对、预拍时间、连拍速度和关机。

## Z6III C2.01 RAW 预拍摄取景显示（R7）

`z63.raw.precapture` v1 的照片 i 菜单和取景控件使用独立的数据源。控件 0x36 比较前后两帧的画质和星标，再决定是否重绘。只处理 i 菜单时，退出菜单后原厂仍会用高速 JPEG 值绘制 FINE。取景数据在专属批读成功后、原厂比较前同步。441 个键中第 4、5 项（索引从 0 开始）是有效画质与星标，第 313、314、285 项是同帧选择的类型、JPEG 档位与星标。保留尺寸键，原厂按类型选择 RAW 或 JPEG 尺寸。i 菜单也读取所选星标。

只允许经过前像匹配的界面调用点。原厂批读包装成功返回 1，读取失败、键表不符、无效组合、开关关闭和插件卸载均保留原值。不要替换公共批读、全局 HSFC、设置写入或原厂载入检查。回归同时检查原厂菜单光标、右上角主图标与轮廓、加号与后缀、尺寸和星标单独切换，确认没有变化时不重绘。
