# z63.menu v2：插件自声明菜单

> 提示：向原厂菜单（及 `i` 菜单）融入互斥选项、子页挂接、动态徽章、文案/状态覆盖、步进滑块或列表扩展时，请使用 **`z63.menu` v3 原生菜单抽象原语**，见 [MENU-V3-NATIVE-PRIMITIVES.md](MENU-V3-NATIVE-PRIMITIVES.md)。v2 仍保留用于「扩展功能」分类开关（`FX_Z63_MENU_PLACE_CAT_*`）与存量插件兼容。

> 2026-12-23：下列功能已从本仓拿掉，本文提到它们的地方只作历史记录：3:2（Open Gate）录制、ProRes 422/LT/Proxy 档位、H.265 码率档、变形还原、黑电平修正、RAW 预拍、N-Log 高 ISO 降噪、S-Log3/Log3G10 监看还原表、自定义 Log 图标。见 [z63-removed-features.md](../z63-removed-features.md)。

状态：已实现（基线 `0e7d887`，p4-menu-shrink 之后）。宿主测试 15 项通过；QEMU 冷启
`phase=4 stage=8 result=0`，示例插件 `menuv2.wlm` 在内（`worker_count` 4，去掉它为 3）。
QEMU 不等于真机；真机看 `DIAG.TXT` 的 `worker_count` 与 Setup/扩展功能里的两行。
本文件只描述公开接口、位置名单与安全边界；固件地址、解析产物与镜像一律不进本仓。

相机内的 Fenestra 菜单显示名统一叫「扩展功能」（英文 Extensions）。本文、SDK 头注释和示例插件
都按这个称呼；目录名、文件名和代码标识不变。

## 1. 给插件作者的一页说明

**v2 做什么。** 你的 `.wlm` 用一个按值复制的描述符声明菜单行：标题、说明、控件类型、位置、排序、
选项和当前值。Port 内置目录里没有你的功能也行，不用改 Port。v1（`fx_sdk_z63_menu_register`
只传 `id_code`）继续可用，行为不变。

**先看位置名单（§2）。** 你只能填 `FX_Z63_MENU_PLACE_*` 名单里的常量之一。填别的返回 `FX_ARGUMENT`，
不会悄悄放到别处。已开放的原生页：Setup 菜单、照片菜单 › 视频录制的 N-RAW / H.265 槽位、
视频菜单 › 文件类型（`0x116`）。监视器/AF 原生页目前不开放。

**最小示例：在「扩展功能 › 系统与调试」下加一个动作行。**

```c
#include "fenestra_z63_sdk.h"

static FxSdkClient client;
static uint32_t row_handle;

static void declare(const FxServiceModule *api, uint64_t binding) {
    FxZ63Menu2Row row;
    memset(&row, 0, sizeof(row));            /* 所有字符串字段必须清零 */
    row.size = (uint32_t)sizeof(row);
    row.version = FX_Z63_MENU2_VERSION;
    strcpy(row.id, "myplugin.hello");        /* 稳定 id，[a-z0-9_.-]，1..31 字节 */
    row.place = FX_Z63_MENU_PLACE_CAT_SYSTEM;
    row.order = 100;                         /* 同位置内排序键 */
    row.control = FX_Z63_MENU2_CONTROL_TOGGLE;
    memcpy(row.title_zh, u"你好", sizeof(u"你好"));   /* UTF-16LE */
    memcpy(row.title_en, u"Hello", sizeof(u"Hello"));
    row.visible = 1u;
    row.enabled = 1u;
    fx_sdk_z63_menu2_register(&client, api, binding, &row);   /* 只提交 */
}

/* 下一次入口：取回句柄 */
static void take_register(const FxServiceModule *api) {
    FxServiceReply reply;
    if (fx_sdk_take(&client, api, &reply) != FX_OK) return;
    fx_sdk_z63_menu2_take_register(&reply, &row_handle);
}

/* 轮询点击（每次入口一次） */
static void poll(const FxServiceModule *api, uint64_t binding) {
    FxServiceReply reply;
    FxZ63Menu2Event event;
    if (!client.pending && fx_sdk_z63_menu2_event(&client, api, binding, row_handle) == FX_OK)
        return;                              /* 已提交，下次入口再取 */
    if (client.pending && fx_sdk_take(&client, api, &reply) == FX_OK)
        fx_sdk_z63_menu2_take_event(&reply, &event);   /* FX_EMPTY = 没有点击 */
}
```

**和 v1 一样的两段式。** 每个 `fx_sdk_z63_menu2_*` 只提交请求（返回 `FX_OK` 表示已入队），
你在下一次入口用 `fx_sdk_take` 取回复，再用对应的 `fx_sdk_z63_menu2_take_*` 解包。
一次只能挂一个请求（`FX_BUSY`）。

**控件类型。** 开关（值 0/1，行文字自动加「: 开启/关闭」）、单选（值 = 选项下标，行文字加
「: 选项文字」，点击轮换）、动作（每次点击一条事件）、只读状态（`option_count` 必须为 1，
行显示「: 选项文字」，用 `UPDATE` 刷新；不派发事件，录制中仍可看）、
进入子页（原厂菜单的 `SUBPAGE` 父行打开同一插件的 `OWN_PAGE` 行，页眉沿用父行标题，不带值后缀）。

**确定行为。** 标题 ≤ 16 个 UTF-16 单元、说明 ≤ 30、选项 ≤ 12，超出 `FX_ARGUMENT` 不截断；
缺字形照样注册，DIAG.TXT 的 `menu2_rej` 记一条 `glyph_XXXX`（字符码）；id 与别的 v2 行或 Port 目录重名 `FX_STATE`；槽满 `FX_BUDGET`；
APP_READY 前 `FX_INTERRUPTED`。总开关关闭或录制中：行不显示/不可点。你的插件卸载或崩溃，
Port 自动注销你的全部行，用户停在你的子页时安全回到「扩展功能」页。

**门控。** `z63.gate` 新增 `LOOKUP`：按字符串 id 查到数字码，再用原来的 `GET/SET`。
你的行值不进 `GATE.CFG`，设置自己保存。

## 2. 位置名单（Port 公布，插件只能填这些）

| 位置常量 | 落点 | 证据 | 开放 |
|---|---|---|---|
| `FX_Z63_MENU_PLACE_CAT_PHOTO` | 扩展功能 › 照片功能 | `menu.c build_category_menu()` 以 `desc.category` 建页，已有 `Z63_CATEGORY_PHOTO` | 是 |
| `FX_Z63_MENU_PLACE_CAT_VIDEO` | 扩展功能 › 视频功能 | 同上，`Z63_CATEGORY_VIDEO` | 是 |
| `FX_Z63_MENU_PLACE_CAT_FOCUS` | 扩展功能 › 对焦与模型 | 同上，`Z63_CATEGORY_FOCUS` | 是 |
| `FX_Z63_MENU_PLACE_CAT_SYSTEM` | 扩展功能 › 系统与调试 | 同上，`Z63_CATEGORY_SYSTEM` | 是 |
| `FX_Z63_MENU_PLACE_OWN_PAGE` | 插件自己的子页（Port 页 id `0x7014`） | `fx_native_menu_build()` 构建，按父项复用 | 是 |
| `FX_Z63_MENU_PLACE_NATIVE_SETUP` | 相机 Setup 菜单，Fenestra 行之后的扩展行区 | `menu.c sync_setup_rows()` 把 `ext_rows` 投影到 `SETUP_PAGE`，按 `native_order` 稳定排序 | 是 |
| `FX_Z63_MENU_PLACE_NATIVE_VIDEO_NRAW` | 相机照片菜单 › 视频录制，第 9 行（`0x31B5`）| `menu.c sync_layouts()` + `menu_layout.c fx_z63_video_layout_filtered()` | 是（单槽） |
| `FX_Z63_MENU_PLACE_NATIVE_VIDEO_H265` | 相机照片菜单 › 视频录制，N-RAW 行之后 | 同上 | 是（单槽） |
| `FX_Z63_MENU_PLACE_NATIVE_VIDEO_FILE` | 相机视频菜单 › 文件类型（`0x116`），ProRes 422 HQ 行之后 | `menu.c video_grades()` 用 `z63_menu2_place_rows()` 列出该位置的全部行；行文字取 Port 原厂文案库，`value` = 当前档位；Port 在原厂页回调里同步调用 `fx_z63_prores_menu_apply()`，按下即生效，不依赖事件轮询 | 是（CHOICE，多行按 `order`） |
| （未定义） | 监视器/显示页面 | `fx_z63_monitor_layout()` 只替换固定行的事件表 | 否 |
| （未定义） | 帧率/片门页 | `fx_z63_frame_layout_prepare()` 只改既有行文字 | 否 |
| （未定义） | AF 页 | `fx_z63_af_overlay_menu_page()` 固定行合并，无扩展行区 | 否 |

未开放的位置在 SDK 头里不定义常量；Port 端 `place` 不在 `1..FX_Z63_MENU_PLACE_COUNT-1` 一律 `FX_ARGUMENT`。
以后要开放监视器/AF 页，必须先在 Port 里给出"复制页 + 稳定行区"的证据再增加常量。
`fx_sdk_z63_menu2_place_info` 返回位图，bit n = 位置 n 是否支持（本 Port 为 `0x3fe`）。

「设定菜单」首行常驻「扩展功能」。旧版 cfgmenu 的注册和更新仍兼容，已存开关位不再影响入口，原厂设定页也不再显示第二个配置开关。各插件开关和扩展总开关保持独立。

「扩展功能」主页显示已加载插件数与本次尝试加载的数量。各分类只展示插件在对应 `FX_Z63_MENU_PLACE_CAT_*` 位置声明的开关和状态。注册为原厂菜单、动态页或插件子页的行只出现在声明的位置。参数、档位和列表由插件在原厂菜单提供，单选行显示插件回传的状态文字。

## 3. 描述符（按值复制，EL0 → Port 单次 `FX_BIND_CALL`）

```c
#define FX_Z63_MENU2_VERSION        2u
#define FX_Z63_MENU2_TEXT_UTF16     24u   /* 标题最多 16 个 UTF-16 单元 + NUL */
#define FX_Z63_MENU2_HELP_UTF16     48u   /* 说明最多 30 + NUL */
#define FX_Z63_MENU2_OPTION_UTF16   16u   /* 每个选项最多 12 + NUL */
#define FX_Z63_MENU2_OPTIONS        4u    /* 单选最多 4 个选项 */
#define FX_Z63_MENU2_ID_BYTES       32u   /* 稳定字符串 id，1..31 字节 */

typedef struct {
    uint32_t size,version;          /* 必须 = sizeof / FX_Z63_MENU2_VERSION */
    char id[FX_Z63_MENU2_ID_BYTES]; /* [a-z0-9_.-] */
    uint32_t place;                 /* FX_Z63_MENU_PLACE_* */
    uint32_t control;               /* FX_Z63_MENU2_CONTROL_* */
    int32_t order;                  /* 同位置内稳定排序键 */
    uint16_t title_zh[FX_Z63_MENU2_TEXT_UTF16],title_en[FX_Z63_MENU2_TEXT_UTF16];
    uint16_t help_zh[FX_Z63_MENU2_HELP_UTF16],help_en[FX_Z63_MENU2_HELP_UTF16];
    uint16_t options[FX_Z63_MENU2_OPTIONS][FX_Z63_MENU2_OPTION_UTF16];
    uint32_t option_count,value,visible,enabled,reserved;
} FxZ63Menu2Row;                   /* 488 字节 */
```

`visible`/`enabled`/`reserved` 只能是 0/1/0。所有字符串 UTF-16LE、NUL 结尾、NUL 之后全零、
无代理对和控制字符。标题必须非空；说明可空；开关/动作/子页行 `option_count` 必须为 0 且 `value ≤ 1`；
单选行 `1 ≤ option_count ≤ 4`、`value < option_count`、每个在用选项非空；
只读状态行 `option_count == 1`、`value == 0`、`options[0]` 非空。
字段顺序以 SDK 头为准。

`FX_Z63_MENU2_UPDATE` 用 `FxZ63Menu2Update`（148 字节）改 `value/visible/enabled`
和在用的选项文字；`id`、位置、控件类型、标题和说明注册后不可改，要改就注销再注册。

## 4. 操作与事件

| 子操作 | 请求 | 回复 |
|---|---|---|
| `REGISTER` (0) | `FxZ63Menu2Row` | `value[0]` = 句柄 1..16 |
| `UPDATE` (1) | `FxZ63Menu2Update` | 无 |
| `UNREGISTER` (2) | `{handle, 0}` 8 字节 | 无 |
| `PLACE_INFO` (3) | 无 | `value[0]` = 位置位图 |
| `EVENT` (4) | `{handle, 0}` 8 字节 | `FxZ63Menu2Event` 16 字节；空队列 `FX_EMPTY` |

Port 端 op = `FX_Z63_MENU2_VERSION * 256 + 子操作`（即 512..516），与 v1 的 0..3 不重叠。
句柄失效（已注销或插件被释放）返回 `FX_STALE`。每行最多排 8 条事件，满了再点击直接丢弃。
一个插件可以声明任意多行（上限 16），每行有自己的句柄和事件队列。

## 5. 确定行为

| 情形 | 行为 |
|---|---|
| 重复 `id`（与目录 id 或另一个 v2 行冲突） | `FX_STATE`，不注册 |
| 同位置 `order` 相同 | 稳定按注册顺序排在后面，不报错 |
| 行数超限 | v2 槽 16 个满或共用 ext 池 33 行满 → `FX_BUDGET` |
| 文字过长 | `FX_ARGUMENT`，不截断 |
| 缺字形 | 照样注册，只在 DIAG.TXT 的 `menu2_rej` 记 `glyph_XXXX`（自定义字体激活时查 ZH_CN.HIF cmap；原厂字体不查）。`UPDATE` 和列表文字不查 |
| APP_READY 前注册 | `FX_INTERRUPTED`（沿用 `fx_z63_port_admits_modules()`，与 v1 相同） |
| 录制中点击 | 除只读状态外不派发事件 |
| 总开关关闭 | 行不显示（`slot_visible` 要求 master 开） |
| 插件卸载/崩溃 | `FX_RESOURCE_DETACH/PANIC` 时 Port 自动注销该 owner 的全部 v2 行 |
| 用户停在子页时插件消失 | `fx_z63_menu_page()` 对 `0x701d` 在 owner 消失时返回 0 → 原厂路由回 Setup |
| 槽位复用串字 | 文字 ID 按槽位固定（3670 + 6×槽），空槽返回空串；注销即清零 |
| 保存设置 | 继续走 `z63.gate PERSIST`；v2 行值不进 `GATE.CFG` 位图，由插件自己保存 |

## 6. 门控按字符串 id 登记

现状：`z63.gate GET/SET` 只接受数字 `id_code`，`z63_feature_desc()` 只查内置目录，所以非目录插件
拿不到 gate 开关。功能编号在 Port 里写死为 `z63_feature_catalog.h` 的枚举 1..33。

本单落地（服务端）：

1. `z63.gate` 新增 `FX_Z63_GATE_LOOKUP = 16`：请求 32 字节 NUL 填充的字符串 id，回复 `value[0]`
   为 `GET/SET` 接受的数字码。目录内 id 直接返回目录码；v2 行在注册时由 Port 分配
   `34..63` 中的空闲码（先到先得），映射只在运行期有效。
2. `GET/SET` 对 34..63 码直接读写 v2 行的 `value`（`SET` 只对开关行，其它行 `FX_ARGUMENT`）。
3. `GATE.CFG`（`FXGT3` 64 位掩码）格式不变、原样可读；v2 行值不进位图，所以
   `restore_factory` 和旧的 `MODULES.CFG` 都不会把它们搞乱。`PERSIST` 不会因 v2 码而 `FULL`。
4. v1 数字调用不变；devtools `gate_get/gate_set` 仍按数字工作。

## 7. 示例插件

`M6GA-Plugins` 本地分支 `dev-menu-v2-demo`，`plugins/menuv2/`，插件 id `menuv2`
（8.3 短名，QEMU 只加载短名），`--required 0x330000`（QUERY|NATIVE|MENU|BINDING），
`--feature-id org.m6ga.menuv2`。两行，默认关闭、无任何相机动作：

| id | 位置 | 控件 | 标题 |
|---|---|---|---|
| `menuv2.hello` | `CAT_SYSTEM` | 开关 | 自声明演示 / Self-declare demo |
| `menuv2.status` | `NATIVE_SETUP` | 只读状态 | 演示状态：已点击 N / Demo status |

点击「自声明演示」递增计数并通过 `UPDATE` 刷新状态行 `options[0]`。
模块按仓库惯例两段式：每次入口最多一步，pending 时先 `fx_sdk_take`；OPEN 被 z63.menu
拒绝（`FX_CAPABILITY`）时退避 5 秒再试，不自旋。

## 8. v1 → v2 迁移对照（16 个插件，本单不迁移）

v1 的挂点是 `z63_feature_catalog.c` 写死的 `native_area/native_page/native_order`。

| 插件 | 目录 id (码) | v1 挂点 | v2 写法 |
|---|---|---|---|
| battery_guard | `battery_guard` (1) | SETUP 690 行 110 | `NATIVE_SETUP` order 110 |
| cfgmenu | `cfgmenu` (2) | SETUP 690 行 120 | 兼容旧注册，入口常驻，隐藏旧开关 |
| compose | `compose` (3) | DISPLAY，无原生行 | `CAT_VIDEO` 开关 |
| false_color | `false_color` (4) | DISPLAY，无原生行 | `CAT_VIDEO` 开关 |
| gyro_gcsv | `gyro_gcsv` (5) | SHOOTING，无原生行 | `CAT_SYSTEM` 开关 |
| h265_quality | `h265_quality` (6) | VIDEO 行 10 | 原厂视频菜单，缺少挂点时暂不提供选择 |
| ai_model_switch | `ai_model_switch` (7) | AF 行 10 | 原厂 AF 菜单，缺少挂点时暂不提供选择 |
| nraw_tier | `nraw_tier` (8) | VIDEO 行 20 | `NATIVE_VIDEO_NRAW` 父行和 `OWN_PAGE` 档位 |
| paired_hdr | `paired_hdr` (9) | 隐藏位，无菜单行 | 无：Port 没有逐帧曝光服务 |
| photo_presets | `photo_presets` (10) | PHOTO，无原生行 | 原厂照片菜单，缺少挂点时暂不提供选择 |
| prores_ctrl | `prores_ctrl` (11) | VIDEO 行 30 | 同 h265_quality |
| r3d_ne | `r3d_ne` (12) | VIDEO 行 50 | 同 h265_quality |
| raw_quality | `raw_quality` (13) | PHOTO，无原生行 | 同 photo_presets |
| video_color_lut | `video_color_lut` (14) | VIDEO 行 40 | 同 h265_quality |
| debug_bridge | `debug_bridge` (24) | 无 UI 行 | 仅 gate，不声明行 |
| zh_font | `zh_font` (15) | 无 UI 行 | 仅 gate，不声明行 |

其余目录项（`raw_precapture`、`wav_shutter`、`nlog_nr`、`log_type`、`view_assist`、
`photo_tools`、`af_subject_overlay`、`desqueeze`、`pixel_shift`、`photo_enhance`、`3d_lut`、
`blacklevel`、`thermal_stop`、`card_write`、`safe_format`、`dehaze`）
保持 Port 内置，不迁移。
