# z63.menu v3（`z63.menu3`）：声明式原生菜单抽象原语

状态：已实现于 Z6III C2.01 Port（`src/platform/z63_c201/z63_menu3_abi.h` 与 `native_menus/menu3_*.c`）。
宿主机回归 `tests/test_z63_menu3.py`（夹具 `tests/z63_menu3_fixture.c`、`tests/z63_menu3_proj_fixture.c`）与
C2.01 镜像 Unicorn 回放（`tests/test_ms_video_tone_replay.py`、`tests/test_ms_video_rate_replay.py`）已通过；
真机已验证 `nraw_tier` 互斥项+右侧值徽章、视频色调页自定义 Log、扩展开关与原厂页返回等链路。
部分原语及条件谓词当前仅完成注册表或部分消费端接线，下文逐条如实标注。

本文件只描述公开服务契约、语义页/行 ID 与安全边界；固件地址、镜像文件名与本机路径一律不进本仓。

---

## 1. 定位与安全边界

`z63.menu` v3（代码标识 `FX_Z63_MENU3_*`，习惯简称 `z63.menu3`）是构建在 `z63.menu` v2 之上的声明式原生菜单抽象层，
复用既有服务名 `z63.menu`（`FX_Z63_MENU_BINDING`），通过命令编码区分协议版本，与 v1、v2 100% 向前兼容：

| 协议版本 | 命令字 `arg[2]` 编码范围 | 主要用途 |
| --- | --- | --- |
| v1 | `0..3` | 历史兼容桩（按数字 `id_code` 登记） |
| v2 | `FX_Z63_MENU2_VERSION * 256 + sub`（`512..518`） | 「扩展功能」分类总开关（`CAT_*`）、只读状态与存量行 |
| v3 | `FX_Z63_MENU3_VERSION * 256 + op`（`768..787`） | 原厂菜单和 `i` 菜单的声明式操作、条件和目标能力查询 |

核心安全不变量：

1. **零固件地址、零函数指针、零脚本**：所有请求均为按值拷贝的定长结构体（均 `<= 480 B`，低于 `768 B` 交换区上限）。
2. **硬拒绝扩展功能分类页**：`fxi_m3_valid_native(group, page_id)` 要求 `1 <= group <= 15`、`1 <= page_id <= 0xffff`，并直接拒绝 `group == 2 && 0x7000 <= page_id < 0x7080`（即「扩展功能」分类页）。扩展页只允许通过 v2 `FX_Z63_MENU_PLACE_CAT_*` 放置功能总开关与只读状态。
3. **零动态堆分配**：注册表（`M3Table`）、事件队列、事务快照、渲染文本槽与事件包装槽均使用静态 `.bss` 池。
4. **生命周期自动回滚**：每个绑定归属 `(owner, generation, token)`；在插件调用 `UNREGISTER`、卸载/崩溃触发 `FX_RESOURCE_DETACH` / `FX_RESOURCE_PANIC`、或关机 `STOP` 时，Port 调用 `fx_z63_menu3_detach_token(token)` 自动清除该插件全部 v3 绑定并回滚未提交事务。

---

## 2. 全局容量限额与能力探测

静态容量由 `src/platform/z63_c201/native_menus/menu3_internal.h`、`z63_features.h`、`menu3_projection.c` 与 `menu3_stock_ui.c` 定义：

| 常量 | 值 | 说明 |
| --- | --- | --- |
| `M3_MAX_BINDINGS` | `48` | 全局 v3 绑定槽上限（所有原语共用） |
| `M3_MAX_LISTS` | `8` | `LIST_EXTEND` 并发列表容器槽上限 |
| `M3_LIST_CAP` | `16` | 每个 `LIST_EXTEND` 容器最多保存的条目数 |
| `FX_Z63_MENU3_LIST_CHUNK` | `8` | 单次 `LIST_EXTEND` 请求最多携带的条目数 |
| `M3_MAX_EXTRAS` | `16` | `INSERT_ROW` 选项表扩展槽上限（每行最多 `4` 个选项） |
| `M3_MAX_EVENTS` | `64` | 全局环形事件队列容量（满时丢弃最旧一条） |
| `M3_MAX_BATCH` | `16` | 单次原子事务（`BATCH_BEGIN`..`COMMIT`）最多注册操作数 |
| `Z63_M3_RENDER_SLOTS` | `30` | 投影渲染槽（行号 `0x7f20..0x7f3d`，文本槽步长 `2`：标题+值 / 帮助） |
| `M3_STOCK_EV_SLOTS` | `16` | 原厂行事件包装槽上限（`menu3_projection.c`） |
| `M3_RADIO_EV_SLOTS` | `8` | 单选互斥行事件包装槽上限（`menu3_stock_ui.c`） |

### 能力探测：`FX_Z63_MENU3_QUERY_CAPS`（op = 0，cmd = 768）

无请求体，回复 `FxZ63Menu3Caps`（48 B）：

```c
typedef struct {
    uint32_t version;           /* FX_Z63_MENU3_VERSION = 3 */
    uint32_t size;              /* sizeof(FxZ63Menu3Caps) = 48 */
    uint32_t ops_mask;          /* FX_Z63_M3_CAP_* 位图（bit 0..13） */
    uint32_t cond_mask;         /* 已支持的条件谓词位图 */
    uint32_t list_targets_mask; /* 已有消费端的 LIST_EXTEND 目标，当前仅 GENERIC */
    uint32_t max_bindings;      /* 48 */
    uint32_t max_list_items;    /* 16 */
    uint32_t max_events;        /* 64 */
    uint32_t max_batch;         /* 16 */
    union {
        uint32_t reserved[3];
        struct { uint32_t context_mask, key_mask, imenu_page_mask; };
    };
} FxZ63Menu3Caps;
```

最后三个字保留原布局，旧版 Port 返回三个零。新插件按 `1u << 枚举值` 检查各位，零表示该入口未报告支持。C2.01 报告 `context_mask` 的 ANY、PHOTO、VIDEO，`key_mask` 的 RIGHT、FN3 和 `imenu_page_mask` 的 VIDEO。按键各自的触发范围见 4.8。`cond_mask` 表示已接入的谓词，未置回放位。单次读数是否有效由 Port 独立检查。

能力位定义：

| 宏 | 值 |
| --- | --- |
| `FX_Z63_M3_CAP_INSERT_ROW` | `1u << 0` |
| `FX_Z63_M3_CAP_ATTACH_SUBPAGE` | `1u << 1` |
| `FX_Z63_M3_CAP_MUTEX_OPTION` | `1u << 2` |
| `FX_Z63_M3_CAP_LIST_EXTEND` | `1u << 3` |
| `FX_Z63_M3_CAP_BADGE_BIND` | `1u << 4` |
| `FX_Z63_M3_CAP_OVERRIDE_TEXT` | `1u << 5` |
| `FX_Z63_M3_CAP_ROW_STATE` | `1u << 6` |
| `FX_Z63_M3_CAP_KEY_SHORTCUT` | `1u << 7` |
| `FX_Z63_M3_CAP_VALUE_SLIDER` | `1u << 8` |
| `FX_Z63_M3_CAP_PAGE_HOOK` | `1u << 9` |
| `FX_Z63_M3_CAP_IMENU_BIND` | `1u << 10` |
| `FX_Z63_M3_CAP_ATOMIC_BATCH` | `1u << 11` |
| `FX_Z63_M3_CAP_QUERY_CONDITION` | `1u << 12` |
| `FX_Z63_M3_CAP_QUERY_TARGET` | `1u << 13` |
| `FX_Z63_M3_CAP_ALL` | `(1u << 14) - 1u` (`0x3fff`) |

`QUERY_CAPS` 的回复直接复制自 Port 中的只读符号 `fx_z63_menu3_caps`，共 12 个小端 `uint32_t`，顺序同上。它只说明 Port 实现了哪些接口。判断某个目标时要同时检查 `QUERY_TARGET` 的结果。

旧版 Port 对 `QUERY_CAPS` 返回 `FX_CAPABILITY` 或 `FX_ARGUMENT` 时沿用 v2。已有 v3 但未报告 bit 12 或 13 时，跳过缺失的查询，保留原有操作。插件按所需位检测，避免将 `ops_mask` 与常量做全等比较。

---

## 3. 子操作码与 ABI 结构体总览

所有带头部的注册结构体前两个 `uint32_t` 字段必须为 `size = sizeof(T)` 与 `version = FX_Z63_MENU3_VERSION (3u)`，否则返回 `FX_ARGUMENT`。字符串容量常量：

- `FX_Z63_MENU3_ID_BYTES = 32`（ASCII 标识）
- `FX_Z63_MENU3_BADGE_BYTES = 16`（ASCII 徽章文本）
- `FX_Z63_MENU3_TITLE_UTF16 = 24`（UTF-16LE，含 NUL）
- `FX_Z63_MENU3_HELP_UTF16 = 32`（UTF-16LE，含 NUL）
- `FX_Z63_MENU3_OPT_UTF16 = 16`（UTF-16LE，含 NUL）
- `FX_Z63_MENU3_LIST_LABEL_UTF16 = 20`（UTF-16LE，含 NUL）
- `FX_Z63_MENU3_UNIT_UTF16 = 8`（UTF-16LE，含 NUL）
- `FX_Z63_MENU3_COND_MAX = 4`、`FX_Z63_MENU3_OPTIONS = 4`

| op | `cmd` | 枚举名 | 请求结构体（字节） | 回复 | 运行时接线现状 |
| ---: | ---: | --- | --- | --- | --- |
| 0 | 768 | `FX_Z63_MENU3_QUERY_CAPS` | 空（0 B） | `FxZ63Menu3Caps`（48 B） | 已全链路接线 |
| 1 | 769 | `FX_Z63_MENU3_INSERT_ROW` | `FxZ63Menu3Insert`（480 B） | `value[0]` = handle | 已接入 `menu2_projection.c` 与 `OWN_PAGE` |
| 2 | 770 | `FX_Z63_MENU3_ATTACH_SUBPAGE` | `FxZ63Menu3Subpage`（80 B） | `value[0]` = handle | 已接入 `menu3_projection.c` / `menu3_stock_ui.c` |
| 3 | 771 | `FX_Z63_MENU3_MUTEX_OPTION` | `FxZ63Menu3Mutex`（360 B） | `value[0]` = handle | 已接入通用拼接页与 `video_native_pages.c` 覆盖页 |
| 4 | 772 | `FX_Z63_MENU3_LIST_EXTEND` | `FxZ63Menu3ListExtend`（448 B） | `value[0]` = handle | `LIST_GENERIC`（0）已接入列表页；具名容器（1..6）注册表就绪，按需接线 |
| 5 | 773 | `FX_Z63_MENU3_BADGE_BIND` | `FxZ63Menu3Badge`（120 B） | `value[0]` = handle | 已接入 `menu3_stock_ui.c` / `menu3_projection.c` |
| 6 | 774 | `FX_Z63_MENU3_OVERRIDE_TEXT` | `FxZ63Menu3TextOverride`（304 B） | `value[0]` = handle | 已接入 `menu3_projection.c` |
| 7 | 775 | `FX_Z63_MENU3_ROW_STATE` | `FxZ63Menu3RowState`（80 B） | `value[0]` = handle | 已接入 `menu3_stock_ui.c`、`menu3_projection.c` 与 `video_native_pages.c` |
| 8 | 776 | `FX_Z63_MENU3_KEY_SHORTCUT` | `FxZ63Menu3Shortcut`（80 B） | `value[0]` = handle | Fn3 组合键与已挂子页的右键，范围见 4.8 |
| 9 | 777 | `FX_Z63_MENU3_VALUE_SLIDER` | `FxZ63Menu3Slider`（240 B） | `value[0]` = handle | 已接入 `menu3_projection.c` |
| 10 | 778 | `FX_Z63_MENU3_PAGE_HOOK` | `FxZ63Menu3PageHook`（32 B） | `value[0]` = handle | 已接入 `menu2_projection.c` 与 `video_native_pages.c` |
| 11 | 779 | `FX_Z63_MENU3_IMENU_BIND` | `FxZ63Menu3ImenuBind`（80 B） | `value[0]` = handle | 当前已接线视频 `i` 菜单（`FX_Z63_M3_IMENU_VIDEO`）；照片与回放按需接线 |
| 12 | 780 | `FX_Z63_MENU3_BATCH_BEGIN` | 空（0 B） | 无 | 已全链路接线 |
| 13 | 781 | `FX_Z63_MENU3_BATCH_COMMIT` | 空（0 B） | 无 | 已全链路接线 |
| 14 | 782 | `FX_Z63_MENU3_BATCH_ABORT` | 空（0 B） | 无 | 已全链路接线 |
| 15 | 783 | `FX_Z63_MENU3_UNREGISTER` | `uint32_t handle`（**4 B**） | 无 | 已全链路接线 |
| 16 | 784 | `FX_Z63_MENU3_POLL_EVENT` | 空（0 B） | `FxZ63Menu3Event`（32 B） | 已全链路接线（无事件返 `FX_EMPTY`） |
| 17 | 785 | `FX_Z63_MENU3_SET_VALUE` | `FxZ63Menu3SetValue`（8 B） | 无 | 已全链路接线 |
| 18 | 786 | `FX_Z63_MENU3_QUERY_CONDITION` | `FxZ63Menu3Cond`（12 B） | `FxZ63Menu3ConditionInfo`（16 B） | 单项读数有效性及匹配结果 |
| 19 | 787 | `FX_Z63_MENU3_QUERY_TARGET` | `FxZ63Menu3TargetQuery`（24 B） | `FxZ63Menu3TargetInfo`（16 B） | 按页面、行或槽位查询已确认的操作 |

全部 ABI 结构体 `_Static_assert` 尺寸：
`FxZ63Menu3Cond = 12 B`、`FxZ63Menu3Caps = 48 B`、`FxZ63Menu3Subpage = 80 B`、
`FxZ63Menu3Mutex = 360 B`、`FxZ63Menu3Insert = 480 B`、`FxZ63Menu3ListExtend = 448 B`、
`FxZ63Menu3Badge = 120 B`、`FxZ63Menu3TextOverride = 304 B`、`FxZ63Menu3RowState = 80 B`、
`FxZ63Menu3Shortcut = 80 B`、`FxZ63Menu3Slider = 240 B`、`FxZ63Menu3PageHook = 32 B`、
`FxZ63Menu3ImenuBind = 80 B`、`FxZ63Menu3Event = 32 B`、`FxZ63Menu3SetValue = 8 B`、
`FxZ63Menu3ConditionInfo = 16 B`、`FxZ63Menu3TargetQuery = 24 B`、`FxZ63Menu3TargetInfo = 16 B`。

---

## 4. 各原语详细语义

### 4.1 `INSERT_ROW`（op = 1，`FxZ63Menu3Insert`，480 B）

在原生页（或以 `FX_Z63_M3_COND_PARENT_ROW_EQ` 限定的子页）按 `anchor_row_id` 与 `position` 插入一行：

- `position`：`FX_Z63_M3_POS_APPEND (0)`、`POS_BEFORE (1)`、`POS_AFTER (2)`。
- `control`：合法范围 `0..7`；运行时渲染行为对应：
  - `1` = 开关（显示 `: 开启/关闭`，点击翻转并推送 `EV_TOGGLE`）
  - `2` = 单选轮换（`option_count <= 4`，点击取模轮换并推送 `EV_CHOICE`）
  - `4` = 只读状态（`is_row_active` 将 `enabled` 置 `0`，点击不发事件）
  - `5` = 进入 `OWN_PAGE` 子页（带右箭头，点击推送 `EV_SUBPAGE_ENTER`）
  - `6` = 单选显示变体（与 `2` 同样校验 `value < option_count`）
  - 其他取值 = 普通动作行（点击推送 `EV_ROW_CLICK`）
- 幂等性：按 `(token, INSERT_ROW, id)` 查找；同一 owner 传入相同 `id` 会原位覆盖更新，不重复占槽。
- 限制：必须符合 `m3_valid_native(group, page_id)`；选项扩展池最多 `16` 行（`M3_MAX_EXTRAS`）。

### 4.2 `ATTACH_SUBPAGE`（op = 2，`FxZ63Menu3Subpage`，80 B）

按 `(group, page_id, stock_row_id)` 独占挂接原厂行的右键二级子页：

- `stock_row_id` 必须非 0；已被其他 owner 占用则返回 `FX_BUSY`。
- `target_kind` 枚举：`OWN_PAGE (1)`、`M2_SUBPAGE (2)`、`M2_LIST (3)`、`MUTEX_CYCLE (4)`、`TOGGLE_ROW (5)`、`EVENT_ONLY (6)`。
- 运行时 `menu3_projection.c` 自动包装原厂行的右方向键事件（`Z63_VN_EV_RIGHT_0/1`），并在原厂行上显示右箭头。

### 4.3 `MUTEX_OPTION`（op = 3，`FxZ63Menu3Mutex`，360 B）

按 `(group, page_id, group_key, option_id)` 独占注册原厂单选列表中的互斥选项（`option_id` 必须非 0；跨 owner 冲突返 `FX_BUSY`）。

两条渲染路径：

1. **通用单选拼接页**（`preserve_base = 0`，例如 `2:0x0119` 视频品质（N-RAW））：
   - 配合 `anchor_row_id` 与标志位 `FX_Z63_M3_FLAG_POS_BEFORE (1<<3)` / `FX_Z63_M3_FLAG_POS_AFTER (1<<4)` 插入到指定原厂选项前后；多个项挂在同一 `anchor_row_id` 之后时会按 `order` 连续紧随其后。
   - 自动复用原厂单选行事件表：默认点击即选中并返回上一级（同原厂行为）；若指定 `FX_Z63_M3_FLAG_NO_BACK (1<<5)` 则停留在当前页并触发脏刷新。
   - `menu3_stock_ui.c` 的 `fx_z63_m3_proj_apply_mutex_marks()` 自动同步原厂黄色勾选框并移动光标。
2. **原厂覆盖页**（`preserve_base = 1`，即 `video_native_pages.c` 接管的 `2:0x0116` 视频文件类型与 `2:0x0117` 色调模式）：
   - 预留行已在页内构建好，注册时 `option_id` 对应预留行 ID，由 `video_native_pages.c` 通过 `group_key` + `option_id` 拉取标签、帮助与激活态。
   - **禁止**在这两页对基础事件表做包装（保持 `vn_owns()` 的 `memcmp` 契约）。

关键标志位 `FX_Z63_M3_FLAG_KEEP_GATE (1<<1)`：
- 当用户改选任意**原厂**选项时，Port 会清除同组插件互斥项的 `active`，并推送 `FX_Z63_M3_EV_STOCK_SELECT`；
- 若该插件选项设置了 `FLAG_KEEP_GATE`，事件中的 `value` 为 `1`，插件据此**仅恢复原厂业务策略，不关闭「扩展功能」总开关**。

`right_subpage_handle` 字段仅用于右键子页关联；选中状态 `active` 只能由用户点击或 `SET_VALUE` 更新。

### 4.4 `LIST_EXTEND`（op = 4，`FxZ63Menu3ListExtend`，448 B）

按 `(group, page_id, target_kind, stock_row_id)` 独占上传可扩展列表（上限 `M3_LIST_CAP = 16` 项，每次分块最多 `8` 项）：

- `target_kind`：`GENERIC (0)`、`GRID_STILL (1)`、`GRID_VIDEO (2)`、`LANGUAGE (3)`、`SHUTTER_SOUND (4)`、`PICTURE_CTRL (5)`、`CUSTOM_WB (6)`。
- 仅 `target_kind == FX_Z63_M3_LIST_GENERIC` 强制校验 `fxi_m3_valid_native(group, page_id)`。
- 校验 `total <= 16`、`count <= 8`、`offset + count <= total`；带 `FX_Z63_M3_FLAG_CLEAR (1<<2)` 时先清空旧标签再写入。
- **当前接线现状**：`LIST_GENERIC (0)` 挂入原生页时已接入 `menu3_projection.c` 与 `z63_menu_ui.c` 通用列表页（点击条目推送 `EV_LIST_PICK` 并携带 `values[idx]`）；具名目标 `1..6` 已在注册表与 `fx_z63_menu3_list_items()` 就绪，具体原厂容器页面消费按需接线。

### 4.5 `BADGE_BIND`（op = 5，`FxZ63Menu3Badge`，120 B）

按 `(group, page_id, row_id)` 独占为原厂父行绑定右侧动态值徽章：

- **联动互斥组模式**：`handle` 填写同组任一 `MUTEX_OPTION` 句柄，Port 自动查找该组内当前 `active && visible` 且条件满足的选项，取其 ASCII `badge` 字符串显示。
- **静态文本模式**：`handle == 0` 或联动无匹配激活项时，回退显示 `label`（UTF-16LE）。
- **原厂值槽约束**（`menu3_stock_ui.c`）：若目标原厂行值对象 `src == 3 && slot <= 0x12b`，走原厂动态文本槽，**仅接受 ASCII（`< 0x80`）**；若 `src == 2`，走文本 ID 槽（支持 UTF-16LE）。

### 4.6 `OVERRIDE_TEXT`（op = 6，`FxZ63Menu3TextOverride`，304 B）

按 `(group, page_id, stock_row_id)` 独占覆盖原厂行中英文标题与 `?` 帮助（`stock_row_id` 非 0）。已接入 `menu3_projection.c`。

### 4.7 `ROW_STATE`（op = 7，`FxZ63Menu3RowState`，80 B）

按 `(group, page_id, stock_row_id)` 独占覆盖原厂行 `visible` / `enabled`（取值仅允许 `0` 或 `1`，`stock_row_id` 非 0）。已接入 `menu3_stock_ui.c`、`menu3_projection.c` 与 `video_native_pages.c`。

### 4.8 `KEY_SHORTCUT`（op = 8，`FxZ63Menu3Shortcut`，80 B）

按 `(context, key_role)` 独占绑定物理快捷键（`key_role` 非 0；不检查原生页 ID）：

- `context`：`CTX_ANY (0)`、`CTX_PHOTO (1)`、`CTX_VIDEO (2)`、`CTX_PLAYBACK (3)`。
- `key_role`：`KEY_RIGHT (1)`、`KEY_IMENU (2)`、`KEY_FN1 (3)`、`KEY_FN2 (4)`、`KEY_FN3 (5)`、`KEY_DISP (6)`。
- Fn3 由已启用的 Fn1 + Fn2 合成。只在组合键按下的上升沿派发一次。只启用开关、持续按住或先松开一键均不派发。取景画面、显示管线与照片/视频选择信号都有效时使用 PHOTO 或 VIDEO，其余状态只匹配 ANY。两次轮询之间按下又释放的短按可能漏报。
- RIGHT 仅观察通用投影页上通过原厂条件、行状态和 `ATTACH_SUBPAGE` 检查的右键回调。按已知照片或视频页归类，其他页面用 ANY。保留原有跳转，不包装覆盖页或未挂子页的行。
- 优先投递给当前上下文中条件满足的绑定，然后尝试 ANY，同一次输入最多发一个事件。IMENU、FN1、FN2、DISP 没有独立按键输入，注册这些键或 PLAYBACK 上下文返回 `FX_CAPABILITY`。枚举越界返回 `FX_ARGUMENT`。

### 4.9 `VALUE_SLIDER`（op = 9，`FxZ63Menu3Slider`，240 B）

按 `(token, VALUE_SLIDER, id)` 幂等注册带单位步进数值行：

- 参数校验：`step > 0`、`min_val < max_val`、`min_val <= value <= max_val`。
- 显示格式：`标题: <value><unit>`；点击按 `step` 递增，超过 `max_val` 后回绕至 `min_val` 并推送 `EV_SLIDER_CHANGE`。已接入 `menu3_projection.c`。

### 4.10 `PAGE_HOOK`（op = 10，`FxZ63Menu3PageHook`，32 B）

订阅原生页进入/退出通知（允许多个订阅者，不独占）：

- `event_mask` 为 `FX_Z63_M3_HOOK_ENTER (1<<0)` 与 `FX_Z63_M3_HOOK_EXIT (1<<1)` 的组合，至少置 1 位。
- 已接入 `menu2_projection.c` 与 `video_native_pages.c`；切换新页时自动先向旧页发送 `EV_PAGE_EXIT`。

### 4.11 `IMENU_BIND`（op = 11，`FxZ63Menu3ImenuBind`，80 B）

按 `(imenu_page, slot_index)` 独占绑定 `i` 菜单槽位：

- `imenu_page` 必须为 `FX_Z63_M3_IMENU_PHOTO (1)`、`VIDEO (2)` 或 `PLAYBACK (3)`。
- `native_menus/imenu_strip.c` 在视频 `i` 菜单扩展项应用时分发槽位事件。它无法证明用户按下了物理 `i` 键。照片与回放页注册返回 `FX_CAPABILITY`。

### 4.12 原子事务：`BATCH_BEGIN (12)` / `BATCH_COMMIT (13)` / `BATCH_ABORT (14)`

全局同一时刻仅允许一个 `token` 开启事务，单事务最多执行 `M3_MAX_BATCH = 16` 次注册操作：

- 已有事务且再次 `BATCH_BEGIN`，或事务期间非持有者/超限发起注册，均返回 `FX_BUSY`。
- 非持有者或未开启事务时调用 `COMMIT` / `ABORT` 返回 `FX_STATE`。
- `BATCH_ABORT` 或持有者在事务中 `detach/panic`，注册表自动整体恢复到 `s_snap` 快照。

### 4.13 `UNREGISTER`（op = 15）

**特别注意与 v2 的差异**：请求体为 **4 字节** `uint32_t handle`（`q->bytes == 4u`），而非 v2 的 8 字节 `{handle, 0}`。

- 句柄不存在返回 `FX_EMPTY`；非当前 `token` 持有返回 `FX_CAPABILITY`。
- 释放 `LIST_EXTEND` 或 `INSERT_ROW` 时会同步清空对应的 `M3List` / `M3InsertExtra` 槽并置 `dirty = 1`。

### 4.14 `POLL_EVENT`（op = 16）

无请求体。从全局队列（上限 `64` 条）中按 FIFO 弹出属于当前调用者 `token` 的最早一条 `FxZ63Menu3Event`（32 B）；无事件返回 `FX_EMPTY`。

### 4.15 `SET_VALUE`（op = 17，`FxZ63Menu3SetValue`，8 B）

请求体为 `{uint32_t handle; int32_t value;}`，仅允许句柄持有者调用（否则 `FX_CAPABILITY`；不存在返 `FX_EMPTY`）：

- **`MUTEX_OPTION`**：`value` 仅允许 `0` 或 `1`，更新确认后的选中状态 `active`（**不会**修改 `right_subpage_handle`）。置 `1` 时先校验 `cond[]`，不满足返回 `FX_STATE`，满足则自动清除同组其他互斥项的 `active`。
- **`VALUE_SLIDER`**：自动裁剪到 `[min_val, max_val]`，值变化时推送 `EV_SLIDER_CHANGE` 并置 `dirty`。
- **其他类型**：直接更新 `value` 并在变化时置 `dirty`。

### 4.16 `QUERY_CONDITION`（op = 18）

传入一条 `FxZ63Menu3Cond`，`flags` 只允许 0 或 `NOT`。单项查询没有前一条条件，传 `OR` 返回 `FX_ARGUMENT`。回复的四个 `uint32_t` 依次是 `size, version, valid, matched`。`valid=1` 表示本次有可靠读数，`matched` 表示比较并应用 `NOT` 后的结果。未知时二者都为 0。画幅读到 0 时仍可得到 `valid=1`。查询 `ROW_VALUE_EQ` 只承认调用者自己的句柄。此操作不返回原始设置值，不改变注册、事件或事务状态。

### 4.17 `QUERY_TARGET`（op = 19）

请求的六个 `uint32_t` 依次是 `size=24, version=3, scope, group, page_id, row_or_slot`。以下范围枚举共用前缀 `FX_Z63_M3_`。

| scope | group | page_id | row_or_slot |
| --- | --- | --- | --- |
| `NATIVE_PAGE`（1） | 原生组号 | 主菜单或子页 ID | 0 |
| `NATIVE_ROW`（2） | 原生组号 | 所属页面 ID | 非零行 ID |
| `IMENU_PAGE`（3） | 0 | `IMENU_PHOTO / VIDEO / PLAYBACK` | 0 |
| `IMENU_SLOT`（4） | 0 | 同上 | 从 0 开始的实际槽位索引 |

回复的四个 `uint32_t` 依次是 `size, version, evidence, ops_mask`。`evidence` 的 bit 0 表示已有固定接线，bit 1 表示核对过 Port 内已投影的页面。`ops_mask` 复用 `FX_Z63_M3_CAP_*`。只把返回的置位操作视为有依据，未置位表示未知。合法但无法确认的目标返回 `FX_OK` 和两个零。结构、范围或组号错误以及扩展分类页返回 `FX_ARGUMENT`。

- 视频文件类型和色调覆盖页有进入通知、预留单选项的固定接线。按行只报告对应的预留项，文件类型页的三个扩展等级另支持 `ROW_STATE`。页面级能力不保证任意行可用，也不保证退出事件。
- 视频 `i` 菜单仅扩展槽位 17 至 24 有应用事件入口。原厂槽位、照片和回放页保持未知。这个结果不表示相应扩展已启用或当前可选。
- 主菜单和普通原生页查询只尝试一次投影锁。核对页面标识、回调、描述符以及 Port 管理的行表和事件表范围后，页面报告进入入口和实际已投影的操作，原厂行报告 `ROW_STATE`。未投影、锁忙、溢出缓冲或无法验证的指针不提供投影依据。查询不会打开页面或调用 UI，也不承诺剩余槽位、当前可见性或真机验收结果。

---

## 5. 声明式条件谓词（`FxZ63Menu3Cond[4]`）

每条条件占 12 B：`{uint16_t kind, flags; uint32_t target, value;}`。

- **求值规则**：跳过 `kind == FX_Z63_M3_COND_ALWAYS && flags == 0` 的空槽；其余项从左到右组合：默认 `AND`，若置 `FX_Z63_M3_COND_OR (1<<1)` 则与累积结果做 `OR`；若置 `FX_Z63_M3_COND_NOT (1<<0)` 则先对单项结果取反。无有效条件时返回真。
- 每次只读取条件用到的设置。未接入、读取失败、门控或目标句柄不存在、没有当前父行、掩码索引越界时，该单项直接为假，`NOT` 也不能把它反转成真。其余项仍按上述规则组合。成功读取的零值可正常比较。
- 读数由 `module_services/video_log_display_svc.c` 的 `m3_read_facts()` 和 `m3_read_gate()` 提供。

| 谓词枚举 | `target` / `value` 含义 | 实时供给现状 |
| --- | --- | --- |
| `FX_Z63_M3_COND_ALWAYS` | 恒真 | 已供给 |
| `FX_Z63_M3_COND_MASTER_ON` | 扩展总开关开启 | 已供给 |
| `FX_Z63_M3_COND_FEATURE_GATE_ON` | `target` = 门控码 | 已供给（`video_feature_on`） |
| `FX_Z63_M3_COND_RECORDING_IDLE` | 非录制态 | 已供给 |
| `FX_Z63_M3_COND_RECORDING_ACTIVE` | 录制中 | 已供给 |
| `FX_Z63_M3_COND_PARENT_ROW_EQ` | `value` = 父行 ID | 已供给（注册表 `parent_row_id`） |
| `FX_Z63_M3_COND_VIDEO_FILE_TYPE_EQ` | `value` = 当前视频文件类型 | 已供给 |
| `FX_Z63_M3_COND_VIDEO_FILE_TYPE_MASK` | `value` = 位掩码（type < 32） | 已供给 |
| `FX_Z63_M3_COND_VIDEO_TONE_EQ` | `value` = 当前视频色调模式 | 已供给 |
| `FX_Z63_M3_COND_VIDEO_TONE_MASK` | `value` = 位掩码（tone < 32） | 已供给 |
| `FX_Z63_M3_COND_PHOTO_AREA_EQ` | `value` = 照片画幅设置值 | `Z63_PT_KEY_IMAGE_AREA` |
| `FX_Z63_M3_COND_PHOTO_AREA_MASK` | `value` = 照片画幅掩码 | 与画幅相等条件共用一次读取 |
| `FX_Z63_M3_COND_PHOTO_QUALITY_EQ` | `value` = 照片画质设置值 | `Z63_PT_KEY_QUALITY` |
| `FX_Z63_M3_COND_AF_MODE_EQ` | `value` = 照片对焦模式设置值 | `Z63_AF_OVL_FOCUS_KEY` |
| `FX_Z63_M3_COND_AF_SUBJECT_EQ` | `value` = AF 主体 | `fx_z63_ai_model_peek` 报告有效时可用 |
| `FX_Z63_M3_COND_PLAYBACK_MODE` | 回放模式 | 未接入。非取景状态还可能是菜单，无法据此确认回放 |
| `FX_Z63_M3_COND_LOCALE_EQ` | `value` = 机身语言码 | 已供给 |
| `FX_Z63_M3_COND_ROW_VALUE_EQ` | `target` = v3 句柄，`value` = 期望值 | 已供给（查注册表槽位 `value`） |

---

## 6. 事件类型（`FxZ63Menu3Event`）

```c
typedef struct {
    uint32_t handle, kind, group, page_id;
    uint32_t row_or_option, value, flags, reserved;
} FxZ63Menu3Event;
```

| 枚举 | 触发时机与关键字段 |
| --- | --- |
| `FX_Z63_M3_EV_NONE (0)` | 保留空值 |
| `FX_Z63_M3_EV_ROW_CLICK` | `INSERT_ROW` 普通动作行或 `IMENU_BIND` 点击 |
| `FX_Z63_M3_EV_TOGGLE` | `INSERT_ROW` 开关翻转（`value = 0/1`） |
| `FX_Z63_M3_EV_CHOICE` | `INSERT_ROW` 单选轮换（`value` = 新选项索引） |
| `FX_Z63_M3_EV_MUTEX_SELECT` | 用户选中 `MUTEX_OPTION`（`row_or_option = option_id`, `value = 1`） |
| `FX_Z63_M3_EV_STOCK_SELECT` | 用户改选原厂选项（`row_or_option` = 原厂行 ID，`value = 1` 表示带 `KEEP_GATE`） |
| `FX_Z63_M3_EV_LIST_PICK` | 用户在 `LIST_EXTEND` 列表确认选择（`row_or_option = target_kind`, `value = values[idx]`） |
| `FX_Z63_M3_EV_SUBPAGE_ENTER` | 点击 `INSERT_ROW`（`control = 5`）进入子页 |
| `FX_Z63_M3_EV_SUBPAGE_EXIT` | 子页退出事件（预留枚举） |
| `FX_Z63_M3_EV_SLIDER_CHANGE` | `VALUE_SLIDER` 点击步进或 `SET_VALUE` 修改（`value` = 新数值） |
| `FX_Z63_M3_EV_KEY_SHORTCUT` | 快捷键触发（`group = context`, `page_id = key_role`, `row_or_option = target_kind`, `value = target_handle`） |
| `FX_Z63_M3_EV_PAGE_ENTER` | 订阅的原生页进入 |
| `FX_Z63_M3_EV_PAGE_EXIT` | 订阅的原生页退出 |
| `FX_Z63_M3_EV_CONFLICT_REVOKED` | 冲突撤销事件（预留枚举） |

---

## 7. Z6III C2.01 已验证的语义页/行 ID 与 `group_key` 约定

仅列出逻辑语义编号（`group` 均为 `2`）：

| 页面语义 ID | 页面含义 | 相关行 ID / `group_key` |
| --- | --- | --- |
| `2:0x010a` | 视频拍摄菜单根页 | `0x31b5`（视频品质 / N-RAW 入口行） |
| `2:0x0116` | 视频文件类型（覆盖页） | `group_key = 1`：三档扩展画质（`11821..11823`）；`group_key = 2`：单项扩展（`0x31e1`）；原厂参考行 `0x31b9`（ProRes HQ）、`0x31ba`（H.265 10-bit） |
| `2:0x0117` | 视频色调模式（覆盖页） | `group_key = 1`：ProRes S-Log3（`11824`）、ProRes Log3G10（`11825`）、H.265 S-Log3（`11826`）、H.265 Log3G10（`11828`）；原厂参考行 `0x30fc` / `0x30ff` / `0x3187` / `0x3189` |
| `2:0x0118` | 视频画面尺寸/帧率 | 原厂帧率选择页 |
| `2:0x0119` | 视频品质（N-RAW） | `group_key = 1`：原厂 `0x31b6`（高品质）、`0x31b7`（标准）；扩展 `0x31e2`（精细）、`0x31e3`（基本） |
| `2:0x002b` | 照片图像区域入口 | 行 `0x2a27` |
| `2:0x002c` | 照片图像区域选择 | 原厂 `0x2ccf`（16:9）；扩展预留 `0x7f70`（2.39:1）、`0x7f71`（65:24） |
| `2:0x002d` | 照片色调模式 | 照片 SDR/HLG 等 |
| `2:0x0056` | 照片优化校准 | 照片 Picture Control |

---

## 8. 典型插件接入范式（以 `nraw_tier` 为例）

插件在自身 `include/fenestra_z63_menu3.h` 中复制与 `z63_menu3_abi.h` 字节一致的 ABI 定义（保留 `_Static_assert`），然后按两段式 `fx_sdk_platform` 交互：

```c
#define FX_Z63_M3_CMD(op) (FX_Z63_MENU3_VERSION * 256u + (op))

/* 1. 注册互斥项：把“精细”插到原厂“高品质”(0x31b6)之后 */
FxZ63Menu3Mutex mx = {0};
mx.size = (uint32_t)sizeof(mx);
mx.version = FX_Z63_MENU3_VERSION;
mx.group = 2u;
mx.page_id = FX_Z63_M3_PAGE_VIDEO_NRAW_QUALITY;   /* 0x0119 */
mx.group_key = 1u;
mx.option_id = FX_Z63_M3_ROW_NRAW_FINE;           /* 0x31e2 */
mx.anchor_row_id = FX_Z63_M3_ROW_NRAW_HIGH;       /* 0x31b6 */
mx.flags = FX_Z63_M3_FLAG_KEEP_GATE | FX_Z63_M3_FLAG_POS_AFTER;
mx.order = 15;
/* 填充 id / badge("Fine") / title_zh / title_en / help_zh / help_en */
fx_sdk_platform(&client, api, FX_BIND_CALL, menu_binding,
                FX_Z63_M3_CMD(FX_Z63_MENU3_MUTEX_OPTION), 0u, &mx, (uint32_t)sizeof(mx));

/* 2. 在父页 2:0x010a 的 0x31b5 行绑定动态徽章 */
FxZ63Menu3Badge bg = {0};
bg.size = (uint32_t)sizeof(bg);
bg.version = FX_Z63_MENU3_VERSION;
bg.group = 2u;
bg.page_id = FX_Z63_M3_PAGE_VIDEO_ROOT;           /* 0x010a */
bg.row_id = FX_Z63_M3_ROW_NRAW_QUALITY;           /* 0x31b5 */
bg.handle = fine_handle;
fx_sdk_platform(&client, api, FX_BIND_CALL, menu_binding,
                FX_Z63_M3_CMD(FX_Z63_MENU3_BADGE_BIND), 0u, &bg, (uint32_t)sizeof(bg));

/* 3. 业务状态回读确认后，用 SET_VALUE 同步勾选态（0 或 1） */
FxZ63Menu3SetValue sv = {fine_handle, (observed_tier == NRAW_TIER_FINE) ? 1 : 0};
fx_sdk_platform(&client, api, FX_BIND_CALL, menu_binding,
                FX_Z63_M3_CMD(FX_Z63_MENU3_SET_VALUE), 0u, &sv, (uint32_t)sizeof(sv));

/* 4. 轮询事件 */
fx_sdk_platform(&client, api, FX_BIND_CALL, menu_binding,
                FX_Z63_M3_CMD(FX_Z63_MENU3_POLL_EVENT), 0u, 0, 0u);

/* 5. 关闭开关或 STOP 时反注册（注意请求体是 4 字节 uint32_t） */
uint32_t h = fine_handle;
fx_sdk_platform(&client, api, FX_BIND_CALL, menu_binding,
                FX_Z63_M3_CMD(FX_Z63_MENU3_UNREGISTER), 0u, &h, (uint32_t)sizeof(h));
```

### 错误码与常见避坑

| 错误码 | 常见原因 |
| --- | --- |
| `FX_ARGUMENT` | `size`/`version` 不匹配、指向 `cat_*`（`2:0x7000..0x707f`）、`LIST_EXTEND` 越界、`VALUE_SLIDER` 范围非法、`UNREGISTER` 不是 4 B、`MUTEX_OPTION` 的 `SET_VALUE` 不是 `0/1` |
| `FX_BUSY` | 独占键被另一插件占用、锁自旋超时、或事务被其他插件持有 / 单事务超过 `16` 次操作 |
| `FX_BUDGET` | `M3_MAX_BINDINGS (48)`、`M3_MAX_LISTS (8)` 或 `M3_MAX_EXTRAS (16)` 已满 |
| `FX_STATE` | `SET_VALUE` 将条件不满足的 `MUTEX_OPTION` 置 `1`，或未开启事务时 `COMMIT`/`ABORT` |
| `FX_CAPABILITY` | 旧 Port 不支持 v3，或试图操作/注销非自身 `token` 的句柄 |
| `FX_EMPTY` | `POLL_EVENT` 队列无事件，或 `UNREGISTER`/`SET_VALUE` 句柄不存在 |

常见避坑：
1. `UNREGISTER` 为 **4 字节** `uint32_t handle`，切勿误传 v2 的 8 字节结构。
2. 所有字符串必须 NUL 结尾且结构体先清零。
3. 使用 `MUTEX_OPTION` 时务必处理 `FX_Z63_M3_EV_STOCK_SELECT`：用户选回原厂项后应恢复原厂策略；带有 `KEEP_GATE` 时 `value == 1`，不要关闭扩展总开关。
4. 在 `2:0x0116` 与 `2:0x0117` 覆盖页中，应直接使用对应 `group_key` 和预留 `option_id`，不要向这两页随意 `INSERT_ROW` 破坏原厂列表语义。

---

## 9. 测试与验证入口

- **宿主机回归**：`tests/test_z63_menu3.py`（使用 `tests/z63_menu3_fixture.c` 与 `tests/z63_menu3_proj_fixture.c` 验证全部原语、条件组合、事务回滚、互斥与投影逻辑）。
- **C2.01 镜像 Unicorn 回放**：`tests/test_ms_video_tone_replay.py` 与 `tests/test_ms_video_rate_replay.py`（需在本地通过环境变量 `FENESTRA_Z63_ORIGINAL` 与 `FENESTRA_VIDRATE_WLM` 指定测试输入）。
