# Z6III C2.01 Item 51：C15/C30/C60/C120 RAW 预拍（HE/HE★）

状态：C15/C30 已由主人真机确认可用；C60/C120 为同钩子扩展，默认关闭，真机待验
（见 `z63-c60-c120-precapture.md`）。HE/HE★ 实际写卡码流未做兼容性验收。

## 行为与原生落点

不新增任何 Fenestra 菜单行。功能只读原生设置与帧对象：

- `释放模式`：准入 C15（`0x0600020b = 6`）、C30（`3`）、C60（`5`）与 C120（`4`）。
  四档在原厂里共用同一 HSFC 谓词、强制组合门与释放动作形状；C60/C120 的
  strip 几何逐帧从编码器产出读取并校验，越界即回落原厂 JPEG 路径。
- `图像品质`：当 Fenestra 总开关与 `raw_precapture` extension gate 同时允许、
  当前为 C15/C30 且 RAW 记录选择为 HE★（`0x06000507 = 3`）或 HE（`4`）时，
  原生 HSFC 谓词返回 0，使原厂 `0x06000502` 的 RAW / RAW+JPEG / JPEG 选项
  可在 C15/C30 下选择；关闭总开关或选择无损时恢复原厂 HSFC 行为。
- `图像品质 / RAW 记录`：跟随普通画质类型 `0x06000502`，`0` 写 RAW+JPEG，
  `1` 写 RAW；JPEG（`3`）和 RAW 记录无损档保持原厂 JPEG 路径。

捕获采用 z63patch A2 的无表设计，不分配内存、不写卡、不加锁等待：

1. 原厂 member tables 调用前把 `M+0x294`（`Q+0x28`）从 3 暂时改为 0 或 1，
   让原厂保留 RAW 文件成员和编号；调用后立即恢复 3。
2. TDEC 释放 HE strip E 时跳过释放，把 E 交到该 TDEC 动作的栈字；随后在
   原厂清空 `R+0x6c0` 之后放回，由原厂作业收尾负责最终释放。
3. 原厂 RAW 入口构造后，把该帧 HE strip 的格式、尺寸、负载地址和长度填入
   `Y+0x58`，并把该帧自身的主图/FHD/VGA JPEG 描述符复制为 RAW 预览。
4. 已标记帧的完成路径不依赖总开关保持开启：总开关中途关闭也只停止新帧准入，
   已标记帧仍完成 keep/restore/fill，避免遗留占用或双重释放。

### 环形帧槽保活账本（深度攻坚）

原厂释放链 `0x41045c14 → 0x4103eb20 → 0x40cdc564` **没有引用计数**：
`0x40cdc564` 直接读 `[x0+8]` 缓冲与 `[x0+0x10]` 池索引，经 `0x40cc7efc`
或 `0x40c78404` 立即归还。因此“跳过释放”是保活 HE strip 的唯一手段，
而保活必须有一张有界账本来保证 exactly-once。

`FxZ63PcRing`（`precapture_ring.h`，8 槽）嵌入 `FxZ63PortState`：

- **MARK/KEEP**：`fx_z63_pc_keep` 先 `pin`。`OK`/`DUPLICATE` 才跳过原厂释放；
  `FULL`（账本满）或 Port 状态不可用时**回落到原厂释放**，strip 被回收而不是泄漏。
  这就是预算耗尽安全降级。
- **RESTORE**：`fx_z63_pc_restore` 只把 strip 放回 `R+0x6c0`，**不注销 pin**——
  随后的 fill 仍需从 `R+0x6c0` 读取它。
- **REDIRECT/RELEASE**：`fx_z63_pc_fill` 仅对账本**仍持有**的 strip 回填 RAW
  描述符；回填成功后注销 pin，所有权交还原厂作业收尾 `0x40e84c14`
  （该处对 `R+0x6c0` 释放一次后立即 `str xzr`，天然 exactly-once）。
  未被持有的 strip（已回落释放）一律拒绝回填，不会对已释放内存解引用。

### 退出高速连拍后的画质状态机

原厂有效画质回调 `0x40ec1dbc` 在 HSFC 谓词为真时把组合候选强制为 **3**
（纯 JPEG/HEIF）。Port 只在 C15/C30 + HE/HE★ 时让谓词返回 0，使 RAW 组合
（0/1）得以通过。两个纯函数镜像这一行为：

- `fx_z63_pc_combo(hsfc, candidate)`：`hsfc != 0 → 3`，否则原样返回候选。
- `fx_z63_pc_exit_restore_needed(release, effective)`：释放档离开 `3..6`
  且当前组合仍非 3 时返回 1，即需要恢复原厂 JPEG-only 组合。

档位回到 3..6 之外时原厂谓词自动恢复为真，组合随之回到 3；状态机只判定
“是否需要恢复”，不自行改写设置键。

### RAW+JPEG 档位与星标

C15/C30 + HE/HE★ 放开 HSFC 后，原厂 `0x40ec13ac`（JPEG 档位）与
`0x40ec2ed4`（星标）两段质量回调会丢掉栈上的原厂输入，把 RAW+Normal /
RAW+Basic 回落成 RAW+Fine，并把星标清零。Port 只在总开关与 `raw_precapture`
同时开启、释放档为 C15/C30、压缩为 HE/HE★、画质类型为 RAW+JPEG 且
`0x06000503 <= 2`、`0x06000504 <= 1` 时，把这两段回调的范围判断临时值
改为 4，让后续 CSEL 保留原厂栈输入；不直接写设置键。其余组合继续走原厂路径。

当前 strip 是原厂池 63 的 HE strip（格式 3/5）。C15/C30 为 6064×4040、
长度 `9186816 = 6064*4040*3/8 - 144`；C60/C120 的窗口可能为 DX 4000×2664，
因此 Port 不再写死几何，而是读 `E+0x38`（dims）与 `E+0x48`（编码长度，
原厂 `0x40E5D998` 写入、TDEC 提交 `0x40E89784` 原样使用），并要求
`0 < 长度 ≤ w*h*3/8`、payload 512 对齐且在窗口内。HE 与 HE★ 共用原厂选取的
E strip 与描述符回填路径；HE★ 的实际码流是否由原厂在该高速缓冲中生成，
必须在真机验收，宿主测试不能证明。

## 前像与 fail-closed

固定原版 C2.01 EG：`<stock-image-sha256>`
（88,830,365 字节）。下列窗口在构建时逐一核对 SHA-256；卡上安装前由
`fx_card_port_preimage_check()` 再次核对映射窗口。`flags=3` 的窗口位于 stage-6
初始映射区之外，只在宿主构建时核对哈希并记录 host-verified，不在卡上盲解引用。

| Window | VA | Bytes | Flags | SHA-256 |
| --- | ---: | ---: | ---: | --- |
| `pc.star` | `0x40ec2928` | 1516 | **3** | `46fc03ae2bdfebb331823d9b080f2bbca54663eede1a812ad7caaa80129caf2d` |
| `pc.tier` | `0x40ec0df4` | 1528 | **3** | `de5c2f84304be8375fbc2bdf81037c9f6ec4371c62565dfb1077995858ffc8cf` |
| `pc.setting_get` | `0x403ffcd0` | 64 | 0 | `56d728f66fe71ee4ea36f8c7e869e087190bcdd483eea377780c2b0370b08a8e` |
| `pc.hsfc_predicate` | `0x403bdd94` | 80 | 0 | `babd0f356b2eac9caf6f93094615c658b846c178c1d30b35abdba7bde7783397` |
| `pc.quality_view` | `0x40500e7c` | 176 | 0 | `a859e304b9756b5dea926f1577bf9dee25859a0d64b4687f51deeebb2b6b0911` |
| `pc.quality_set` | `0x405057f0` | 56 | 0 | `5c49fee87b4c6ce5b23f9cd4e6d797683d01c113dc3bfce2cca3981c1fcd25da` |
| `pc.compression_menu` | `0x40608058` | 60 | 0 | `19b39f3231045296d6ced110de0feaa6d253765ce156588fe1cf824fd32f42a3` |
| `pc.mark_call` | `0x40f7f300` | 256 | 0 | `4833047595f442ecd0b7c98c7dcc9237e3854fa4d1a4cc981fac668a11e80c0d` |
| `pc.mark_impl` | `0x40f703d4` | 384 | 0 | `f685acb5557a0641f12eed1b904dc5c49c9eb6bae005df22d69129b0eb3310b5` |
| `pc.tdec` | `0x40e89700` | 416 | 0 | `cd3c77526dfcbc91b14a6006f2c5d8c3fbe89b65a565cdfddca751df3c0c3199` |
| `pc.free_entry` | `0x41045c14` | 4 | 0 | `87d090c7fb9d6ffb51691694c485b64072926b7d6b0415ba071649f49e04ed02` |
| `pc.pool_free` | `0x4103eb20` | 180 | 0 | `165bd1f015f773275da567e67d6c18f15b73823ec63f82840c2bdece686041ac` |
| `pc.now` | `0x40c7a5f0` | 44 | 0 | `9105d60ad854af06ae0375bf943fab7b33e90346acf7140759289158fd2aa557` |
| `pc.fill_call` | `0x40e91da0` | 72 | 0 | `f2cdfe3330b32eebde036742ce5666baf1cd354aba818e19e02eaf330f933895` |
| `pc.fill_impl` | `0x40e91e44` | 256 | 0 | `85a814f989771dcc8bb614822d3d0daaa2ee01807c511d3e8b7f634f352234cd` |
| `release.c15_c30_actions` | `0x4061d000` | 224 | 0 | `9e6b153e7dcd6074d65675d72409c1901873001fd94964e6dc2e0411705badfd` |
| `release.callback_020b` | `0x40ec8ae4` | 256 | 0 | `ea3ee09e26022b8c4319eb336420a449bbff86c9f55ea3cc70d82d55150c8b20` |
| `release.c15_c30_keys` | `0x42bd9a48` | 12 | 0 | `0a0cfd9024fb50b4a9eaa45d5b765237e1aeafda5023d537c7d5e1c0f3fc6554` |
| `release.c15_c30_values` | `0x42bd9a24` | 24 | 0 | `d10b64c36bc70e06a9df0776bec4755ec50455a5881a9c76ace15edf06d3cafd` |
| `release.c60_c120_actions` | `0x4061d0e0` | 224 | **3** | `c97b579276b086ec7d4af6c052953cfcfc3cc3e2a796c3482919643788cd9a95` |
| `release.c60_c120_values` | `0x42bd9a3c` | 48 | 0 | `38dd2bb965cfaec63472515340dd10f80969ab0bc423daf05f1bc0f617160846` |
| `release.mode_table` | `0x42bdb528` | 28 | 0 | `b6288270c3487aee58d9df63e76f19a0d0a3fc7b73722666c860c6966031d861` |
| `release.menu_rows` | `0x43ec8c20` | 176 | 0 | `6ef5cd03cfca12887077148b777d45db7eb66cbbe815465d67482a841a2bf354` |
| `raw.compression_rows` | `0x43ead788` | 132 | 0 | `6a50cd6a83343a92f01e203a547897b012d0458f5626cbae8ee6d1b1e0e58508` |
| `raw.setting_0507` | `0x4554e430` | 48 | **3** | `d3f2be6f7ed9331533c744831f37e16483ad26e0e360b053248a2cf2b2dd5ef1` |
| `release.setting_020b` | `0x4554e9a0` | 48 | **3** | `e42906e21f689cf2f2885a2a937ed0f4c16722df4c427fa5c3d7888dd39d172c` |
| `ring.pool_free_impl` | `0x40cdc564` | 240 | 0 | `0e5acbd2800c5e1f6632ed12be78534bd9feac70f4ae885ae5cb6191ba1f66f7` |
| `ring.job_teardown_free` | `0x40e84c04` | 36 | 0 | `e05b600684b5f7f4e219aeb1c4d56df9cea212e4ac5107f1323f40b1ee103d64` |
| `ring.forced_combo_gate` | `0x40ec1dbc` | 80 | 0 | `fc3ca5656b456f5f657487919eab9fff4745f5f69ace72bf7f6fb47aae962bae` |
| `ring.raw_job_gate` | `0x40e8a580` | 176 | 0 | `fd8146b81f919b16b939136c25ead94d2da78649f5264717e5e514f9f3bed1b8` |
| `ring.raw_predicate` | `0x41051880` | 40 | 0 | `5c7389516976d6d5f579c374a32120166968490e98c0ec2636f5a444a78d26b4` |

| Site | VA | Original word | Branch target | Link |
| --- | ---: | ---: | ---: | --- |
| `pc.mark` | `0x40f7f3e4` | `0x97ffc3fc` | `0x40f703d4` | BL |
| `pc.keep` | `0x40e89878` | `0x9406f0e7` | `0x41045c14` | BL |
| `pc.restore` | `0x40e89884` | `0x97f7c35b` | `0x40c7a5f0` | BL |
| `pc.fill` | `0x40e91de0` | `0x94000019` | `0x40e91e44` | BL |

| Entry | VA | Original word | Resume |
| --- | ---: | ---: | ---: |
| `pc.star` | `0x40ec2ed4` | `0x51000f89` | `0x40ec2ed8` |
| `pc.tier` | `0x40ec13ac` | `0x51000faa` | `0x40ec13b0` |
| `pc.hsfc_entry` | `0x403bdd94` | `0xf81e0ffe` | `0x403bdd98` |

复核命令：

```powershell
$py = '<python>'
& $py -B tests\verify_z63_raw_precapture_preimages.py `
  --original '<local-root>\out\fenestra-c201-followup\known-control-c201\<stock-image.bin>'
$env:FENESTRA_Z63_ORIGINAL = '<local-root>\out\fenestra-c201-followup\known-control-c201\<stock-image.bin>'
$env:PATH = "<toolchain-bin>;<toolchain-bin>;$env:PATH"
& $py -B -m unittest tests.test_z63_raw_precapture tests.test_z63_fenestra_gate `
    tests.test_z63_item51 -v
```

## 仍未验证

- 账本 8 槽是 Port 侧上限，不是原厂像素池容量；C15/C30 真实可同时保活的
  strip 数、以及账本满时回落到原厂释放是否恰好对应“丢最早帧”，需真机确认。
- HE★ 是否能在 C15/C30 原厂缓冲中产生真正 HE★ 码流，以及写卡后 NX Studio /
  Adobe 兼容性。
- 真实 C15/C30 的 RAW 帧数、HE 写卡速度、RAW+JPEG 配对、副卡回退、机内回放、
  热与电池。
- C60/C120 真机：`E+0x48` 实际长度、DX/FX 窗口归属、HE★ 码流、写卡与热；
  用 DIAG.TXT 的 `raw_pc` 行判断（`pc_refuse_why` 4/5 表示几何假设不符）。
