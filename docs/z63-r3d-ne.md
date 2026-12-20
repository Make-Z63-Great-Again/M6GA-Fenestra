# Z6III C2.01 R3D NE writer 与安装器

## 结论

本项已经把 ZR 2.00 的 NR3D/BMFF writer 语义移植到 Z6III C2.01 的 RAM-only 运行时链。卡包默认关闭 R3D NE。只有 APP_READY 之后、总开关和 R3D NE 分项均开启、录像空闲且全部 stock preimage 仍匹配时，安装器才把 26 个站点和 0x416F0000..+0x400 cave 写入 RAM。关闭分项时先恢复保存的 MovieFileType，再恢复 26 个 stock 字并清零 cave。任何未知站点字、未知 cave、不可写页或中途写失败都会保持 fail-closed，并尽量回滚到 stock。

当前实现文件是 src/platform/z63_c201/r3d_ne.c、r3d_ne.h、fenestra_gate.c、startup.c、port.c、menu.c 和 sdk.c。R3D NE 在 Setup > Fenestra Z63-Ultra > 视频功能 分类页可见且默认关闭；`camera.video.r3d_ne` SDK 绑定只在总开关、R3D NE 分项、APP_READY 和空闲门控都满足时可 ATTACH/CALL，不再走只读绑定。FENESTRA\\DIAG.TXT 在 APP_READY 后通过统一的 fx_z63_diag_dump_now() 追加 r3d_state、r3d_written、r3d_pending、r3d_last_result。

## ZR → C2.01 → 本移植

| ZR 2.00 已核实语义 | C2.01 对应地址与差异 | 本树的移植方式 |
|---|---|---|
| 格式名称表 8 项，R3D NE 为索引 7 | 0x4408A060 只有 7 项，0x441C30BC 为 {5,7,5,5,5,5,6} | cave 复制 7×16 B 名称表并追加 {7,0,"R3D NE"}，26 个站点把名称表、计数和格式边界接到 cave |
| ZR 的格式 7 直接映射 DCF 7/R3D | C2.01 的 DCF 7 已是 MP4，0x408BC518 只接受 0..12 | C2.01 格式 7 映射为 DCF 类型 13，cave DCF stub 返回 R3D，类型 0..12 继续走原厂路径 |
| 文件名入口上界是 cmp w20,#0xd | 0x408BC474+0x3c = 0x408BC4B0 原字是 cmp w20,#0xc | 新增第 26 个站点，把 0x408BC4B0 改为 cmp w20,#0xd，避免类型 13 在扩展名查表前被拒 |
| ZR writer 使用 NR3D 0x56 B sample-entry | C2.01 只有 NRAW 模板 0x42B71590 | 运行时复制 NRAW 0x56 B 模板，只把 +0x06/+0x07 的 AW 改成 3D，得到 NR3D 模板 |
| 一帧一个 sample，长度进 stsz，偏移进 stco/co64，原始码流进入 mdat | C2.01 的收尾 writer 复用 N-RAW 的 sample、容器和服务分支 | cave 只改变格式选择、sample-entry FourCC、服务类型和文件名。sample 数组、stsz、stsc、stco/co64 与 mdat 的原厂调用链保持原样 |
| ZR NR3D FourCC 选择 {5,2} | C2.01 0x40CEB32C 只识别 NRAW | FourCC stub 继续把 NRAW 交回原厂，识别 NR3D 后写入 cave 中的 {5,2} 描述符并回到原厂容器选择 |
| ZR TENC 对格式 7 返回因子 2 | C2.01 0x40E99350 只对格式 6 走 N-RAW 因子分支 | TENC stub 对格式 7 返回 2，格式 6 回到 0x40E99374，其余回原厂默认分支 |

上述 ZR 语义来自 Z-Firmware-Analysis/docs/R3D_PAYLOAD.md、docs/Z6_3/R3D_NE_PORTING.md、R3D_SAMPLE_ANALYSIS.md、FORMAT_WRITER.md、FORMAT_RECORD_FILL.md、FORMAT_UI_PATH.md、MOVIE_CONTAINERS.md 和 CODEC_MATRIX.md。C2.01 的 C201_RECORD.md 与 C201_DEEP_PATH_COVERAGE.md 同时确认，原厂 C2.01 自身没有闭合的 R3D 正向链，因此 cave writer 是 RAM-only 自建移植链。原厂 H.265 阶调只有 SDR、HLG、N-Log，DSP 任务 36–63 为空，C60/C120 静止图 RAW 谓词为假。这些路径没有被冒充为 R3D 证据。

## 26 个 stock 站点与 cave

tests/verify_z63_r3d_ne.py 对 C2.01 stock EG <stock-image-sha256> 做逐项检查，当前输出为 PASS R3D NE 26/26 sites, cave zero, N-RAW hooks disjoint。站点分组如下。

| 分组 | 地址 | 作用 |
|---|---|---|
| 名称表 | 0x40519A20..0x40519A38、0x40519A44 | 指向 cave 名称表，数量 7→8 |
| 菜单和设置 | 0x403B3D0C、0x406DDC14、0x406DDC38 | 放宽菜单条件和 MovieFileType setter 上界 |
| TENC、应用和服务 | 0x40E99364、0x40761CD0、0x40761D14、0x407618EC、0x40761944、0x40762658、0x40762674、0x40D1B764 | 格式 7 因子、DCF 类型 13、应用描述符和服务类型 |
| writer 和容器 | 0x40CF003C、0x40CF007C..0x40CF0088、0x4035268C、0x403526A8、0x408BC518、0x40CEB32C | NR3D 模板、容器 selector、DCF 扩展名和 FourCC |
| 文件名入口补点 | 0x408BC4B0 | cmp w20,#0xc → cmp w20,#0xd，允许 DCF 类型 13 到达扩展名查表 |

写入前要求全部 26 个站点仍是记录的 stock word，cave 全零。安装时先写整个 0x400 B cave，再写 26 个目标字，最后重新读回每个站点和 cave。关闭时拒绝清除未知 cave，只接受全零或本实现生成的 cave。写失败会恢复 stock 字和 zero cave。

## writer payload 语义

R3D NE 文件复用 QuickTime/ISO BMFF 容器。

    ftyp
    moov
      mvhd
      trak(video)
        stsd -> NR3D 0x56 B sample entry
        stts / stsz / stsc / stco|co64
      trak(timecode)
      trak(audio)
      udta/meta
    mdat -> 编码器交出的 sample 字节，按 sample 顺序写入

固件已核实的 writer 语义是一帧一个 sample。每个 sample 的长度写入 stsz，sample-to-chunk 写入 stsc，文件偏移写入 stco 或 co64，编码器字节原样搬运到 mdat。NR3D sample-entry 只提供容器描述字段，包含宽高、分辨率、NIKON RAW compressor name、depth 和可选 colr/gama。没有证据表明 C2.01 或 ZR 容器层会解析 REDCODE 私有 payload，也没有证据证明代理轨、双轨、真实 RED 解码兼容性或 NCDT 到 udta 的最终投递已闭合。

## 安装器时序与回滚

1. Port attach 只读检查 26 个站点和 cave，把状态写入 r3d_state。
2. APP_READY 前如果配置要求启用，只设置 r3d_pending，不写任何 firmware code 字。
3. APP_READY 后，只有 gate 已开启且 fx_z63_item51_record_busy() 为假时才尝试安装。安装前 RAM 中保存当前 MovieFileType。
4. R3D WLM 的 STATUS 在 writer 已为 ARMED 时返回 mode_id=7；SET 只在录像空闲时把 MovieFileType 写为 7 并读回确认。CLEAR 在空闲时恢复启用前保存的 MovieFileType，保留已安装的 writer 供再次启用。
5. 在分类页或 WLM 中关闭 R3D 分项时，先保持录像空闲，恢复保存的 MovieFileType 并读回确认，然后恢复 stock 字并清零 cave。恢复失败保留诊断状态，不伪造成功。
6. `0x116` 文件类型自定义页在 R3D writer 已安装时追加 R3D NE 行；选择后在空闲状态写入 MovieFileType=7 并读回确认，未安装 writer 时默认隐藏，不把不可用格式暴露给用户。
6. maintenance tick 只重试 pending 安装，不在录像中抢占停止流程。

所有 code patch 使用 fx_card_boot_code_write() 的 RAM/DDR alias 路径。没有 Flash、NVM 或实体卡写入。

## 运行时诊断字段

APP_READY 后统一 fx_z63_diag_dump_now() 追加一行，字段含义如下。

| 字段 | 含义 |
|---|---|
| r3d_state | -1 foreign、0 stock、1 未知 cave、2 本实现已安装 |
| r3d_written | 26 站点和 cave 已写入且读回通过 |
| r3d_pending | 等待 APP_READY、录像结束或下一次 maintenance tick 重试 |
| r3d_last_result | 最近一次安装、恢复或 selector 操作的 FxResult |

## 验证和证据等级

已验证的 A 级证据包括 stock EG SHA-256、26 个站点前像、0x400 B cave 全零、NRAW 模板、名称表和 N-RAW hook 不重叠。C fixture 已覆盖 stock、未知 cave、安装、ARMED 检测、关闭恢复和中途写失败回滚；Port 宿主 fixture 覆盖分类页 R3D NE 行可见/默认关、分类行开关、SDK 绑定只读变可写、STATUS/SET/CLEAR、关闭分项后的 selector 与 stock 恢复；交错 fixture 覆盖 `0x116` 的 R3D NE 行及 R3D 父项仅允许 SDR 行并编码文件类型 7。

QEMU phase=4 冷启动已通过，R3D-only gate 配置使用 `master=1` 和 `enabled_mask=0x1000`。当前 V4 Port ELF 没有旧注入器要求的 gyro snapshot 符号，因此追踪脚本直接调用带 APP_READY 分支的 `fx_z63_card_port_dispatch`，调用返回且 guest 保持 `phase=4, result=0, worker_count=3`。这证明了 Port APP_READY 分支和启动链可达。

当前 QEMU 夹具的原生文件打开入口 `0x402E3674` 在诊断调用中不返回，所以这次 QEMU 追踪没有把 `DIAG.TXT` 的卡上字节写入结果冒充成已验证。统一 `fx_z63_diag_dump_now()` 的调用点和四个 R3D 字段由源代码、宿主 fixture 与严格编译覆盖，`DIAG.TXT` 的真实写入仍需真机或补齐该夹具的原生文件服务后复验。QEMU 不能单独证明真实相机编码出的 .R3D 能被 RED 工具完整解码。真实硬件的实际编码字节、写卡成片、代理轨和双轨能力仍是 C 级未验证项。

## 真机验证步骤

真机验证必须使用独立的可复核卡副本和 stock preimage 报告。步骤如下。

1. 只读确认 stock EG SHA-256 和 tests/verify_z63_r3d_ne.py 的 26/26 结果。
2. 确认 FENESTRA\\DIAG.TXT 可读，确认功能默认关闭，且没有 Flash/NVM 写入条件。
3. 冷启动到 APP_READY，先检查诊断中的 r3d_state=0、r3d_written=0。
4. 在 Setup > Fenestra Z63-Ultra > 视频功能 分类页确认 R3D NE 录制行可见；空闲状态打开总开关和 R3D NE 分项。检查 r3d_written=1、r3d_state=2，并确认 r3d_pending=0。
5. 在视频文件类型页选择 R3D NE，按一次录制，录制至少一帧后停止。记录生成文件名是否为 .R3D，保存诊断和只读文件目录信息。
6. 检查首个文件的 BMFF 结构，确认 stsd 含 NR3D，每帧 sample 长度在 stsz，偏移在 stco/co64，mdat 与 sample 长度一致。
7. 在空闲状态关闭 R3D NE。确认 selector 恢复到启用前值，26 个站点恢复 stock，cave 全零，诊断记录恢复结果。
8. 再次冷启动，确认没有残留 code patch，并重复一次 stock 状态检查。

测试期间禁止刷卡、写实体卡、写 Flash、写 NVM 或把未脱敏固件推送到公开仓。上述步骤完成前，不把 QEMU phase=4 通过写成真实硬件录制通过。
