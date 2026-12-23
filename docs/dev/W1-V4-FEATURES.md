# Z63 C2.01 第一波与 V4 对照

> 2026-12-23：下列功能已从本仓拿掉，本文提到它们的地方只作历史记录：3:2（Open Gate）录制、ProRes 422/LT/Proxy 档位、H.265 码率档、变形还原、黑电平修正、RAW 预拍、N-Log 高 ISO 降噪、S-Log3/Log3G10 监看还原表、自定义 Log 图标。见 [z63-removed-features.md](../z63-removed-features.md)。

基线 57d9553，分支 J-X-C-Z/w1-v4-features。以 git merge-base --is-ancestor、git cherry 和当前代码核对。已在主线仅表示代码已入树，不代表真机验收。原始清单由 0b6c4a9 的 REPORT.md 指向 <WorkSpace>/...

| 线或清单条目 | 对 57d9553 的结论 | 处理及证据 |
|---|---|---|
| 第一波整合、主人整合 | 已在 | 7be52fe → a693d4a → 700662b 均为祖先。owner-decisions 更新至 d40f120，新增测试 3c96bfd 已移入 28b79c5，d40f120 仅报告，保留原分支 |
| 1 宽幅 2.39、65:24 | 已在，硬件未验 | 58132ba、9e3895c。host/build_z63_card_port.py:791 默认编入路线 B，photo_menu.c:157 编入两行，photo_tools.c:204 前像检查。沿用 V4，不能说本包隐藏 3/6 或已验证实际成片 |
| 2 四选一、色调右键、LUT | 已在 | 5220fd2、2016308、a693d4a、adaf493。后续 3751a53、0d2dbd6 按 Log 分目录，不回退旧 RED 目录。item51_runtime.c:571 非监看路线保留原厂监看设置，旧夹具期望 OFF，有差异 |
| 3 ProRes 位深、色调、时长 | 已移植 | 8165896 非祖先，6a29cae 移植，prores.c 相同，四项宿主测试通过 |
| 4–5 去返回行、短名与帮助 | 已在 | 0b6c4a9、507e347、30e76d6，V4 文案已继续变化 |
| 6 MiSans | 指定资产已打包，覆盖有缺口 | 28b79c5 验证 ASCII 95/95 advance 1024 和烧。指定字库缺 menu.c 字符串中 16 字「夾料溫為熱爍裝謝讀谢資過鍵键閃鳴」，含 menu.c:2857、2860。out/w1-v3e-font/ZH_CN.HIF 同一静态扫描零缺字，未代替指定版本。实际显示待验 |
| 7 RAW 色调限制 | 已在 | 6a29cae、video_native_menu.h，N-RAW / ProRes RAW 限 SDR 和 N-Log |
| 8 六项显示与六项隐藏 | 后续主线改变 | gyro_gcsv、battery_guard、cfgmenu、compose、false_color、af_subject_overlay 可见默认关。9e3895c 又将 paired_hdr、photo_presets、r3d_ne、raw_quality、video_color_lut、pixel_shift_merge 改为可见默认关，另有 wav_shutter。保留 V4，未回滚目录或开机注册。见 core/extension_gate/z63_feature_catalog.c:61–169 |
| 9 保存 | 已在 | 18b4791、cd26055、8c8dc23。配置覆盖与 journal 分离测试通过，未测重启回读 |
| 10 热保护、Open Gate | 热保护已在，Open Gate 有提交未合，已补 | a1d0f42、3f80ea9。z63_feature_catalog.h:40–43 为 LUT 27、黑电平 28、热保护 29、Open Gate 30，旧清单 28 冲突。保留编号，遵循本次硬关闭要求 |
| 11 验机 | 不执行 | 本次禁止操作设备和实体卡 |
| 第一波照片 | 已在 | 2be6589 含 38a5e7e 等价补丁，38f98f0 修预拍画质。698e70b 照片工具、7f731eb 增强、9fd06ac/8aebdf9/9e3895c SDR HEIF。NEFX 已有 nefx_merge_core.c，空分支 dedff14 不能证明新增整链完成 |
| 第一波视频、对焦 | 已在 | 7800088 反挤压、900a6d0 互锁、e20941b 监看、523fde9 降噪、44f7a96 黑电平、227173d 对焦叠加、5e1d107 Log 显示和 ProRes 确认 |
| V3 扩展 | 已在 | ccf061e 调试桥、396ba43 Fn3、3b3303f 陀螺仪、e283b92 照片 Log。保留 71da31b、62a0e18 启动保护 |
| 开机相关，未追加 | V4 已有对应实现 | f876e44 → 1d04978，7226e0b → b8fde00。876383e 非祖先，22d6622 已在 port.c:117 APP_READY 启用诊断，旧版 flush 逻辑不同。不叠加，变更需协调确认 |
| 去雾 | 未合、未完 | e28031d、cdc2e32 只登记拒绝入口，旧目录槽不兼容，docs/z63-dehaze.md 明示 DSP ABI 未闭合。未接入启动前像或目录 |
| w1-verify | 已合 | 3201bb1 → 63ad9e9，验收脚本及说明，非 Open Gate 修复 |

## Open Gate 证据

3eec8ff 选取 0a6d125 的守卫及回归，排除旧菜单改动。原先隐藏目录仍允许帧尺寸选择及状态查询绕过资格检查。item51.c:220、267、280、294、300 统一拒绝，imenu.c:92 阻止写入，opengate.c:235、276、296 使 plan 与 header 保留原厂行为。还将 spec 读取置于短路之后，用无效 spec、残留 6K 状态、header 字节不变和录制预留值回归。并行 w1-opengate-v4-guard 与本提交重叠，不应重复应用。没有真机 LV trace，不能唯一归因或保证其他路径不会死机。

## 构建与验证

在工作树运行以下命令，输出 <WorkSpace>/...

~~~powershell
$root = '<WorkSpace>/...'
$env:FENESTRA_W1_HIF = "$root/out/w1-owner-decisions-20261219/ZH_CN.HIF"
powershell -NoProfile -ExecutionPolicy Bypass -File <WorkSpace>/... -Worktree $PWD.Path -Out "$root/out/w1-v4-features-card" -Luts "$root/out/w1-v3-lutload-LUTS3"
~~~

15 WLM，32 cube，SHA256SUMS 69/69。BOOT.BIN 与 V4 字节一致。PORT SHA256 为 a78169871c96697d6c75d91db626e199e1e2966c4bff2db56603ef9a96ce263d，HIF 为 1b037a16a7428772832ea8d70202258d4af8b26d03d44b0087bddf27685a655c。

定向 12/12 通过，含 Item51 几何与头部、反挤压、原厂前像、录制会话、ProRes 四项、配置标志、RAW 预拍三项。扩展检查未全过。test_z63_fenestra_gate 的集成链接缺计时、照片 Log、增强等依赖，旧断言仍要求 WAV 隐藏及 back、main_help[8u] 文本。test_z63_item51 的 runtime 夹具缺时钟和照片 Log，临时补桩后另有旧目录与监看预期差异，未提交临时桩。未运行全量验收、QEMU 或真机。
