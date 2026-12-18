# Z6III C2.01 RAW 画质设置服务

`camera.photo.raw_quality` v1 是 C2.01 Card Port 的具名设备。普通模块以 `FX_SDK_BINDING` 打开，调用 `FX_Z63_RAW_QUALITY_GET` 或 `FX_Z63_RAW_QUALITY_SET`。请求与回读结构见 [SDK 头文件](../include/fenestra_z63_raw_quality.h)。回读包括普通画质索引、普通画质类型、有效释放档和当前是否可写。设置请求带上 GET 返回的预期索引，设置改变时返回 `FX_STALE`。成功的 SET 以原厂回读确认目标索引。模块只能提交这个固定的结构和 0–12 的画质索引。

Port 向原厂 `0x404FC5B8` 提交画质条的普通索引。该入口通过 `0x403FFCE8` 和 `0x403FFCEC` 批量读取和提交三项画质设置。`0x40505AC0` 回读普通索引，`0x403FFCD0` 提供 `0x06000502` 与 `0x2026`。构建器核验原厂 EG 中的入口指令、写入跳表和批量设置跳板。每次请求在调用前核验运行时入口，写入另查原厂三键向量和写入跳板。普通模块之间用 Port 状态锁串行化。符合 `0x2026 <= 2`、`0x2100 == 1`、`0x208C == 0` 并且 Port 仍准许运行时才可写。四个高速档保持可读，写操作返回 `FX_CAPABILITY`。[Port 实现](../src/platform/z63_c201/sdk.c) · [构建核对](../host/build_z63_card_port.py)

宿主目录和 SDK 测试覆盖绑定授权、回读、拒绝过期值、禁写上下文、前像不符、请求边界、并发占用、写后读回失败和绑定关闭。给 `Z63_STOCK_EG_201` 设置本地原厂 EG 路径，运行 `python -B -m unittest discover -s tests -p test_z63_raw_stock.py`，在替身设置分发上回放原厂两个画质入口的 13 个索引。索引 `6` 的纯 RAW 分支保留既有 JPEG 大小及档次字段。[宿主联测](../tests/z63_catalog_fixture.c) · [原厂指令回放](../tests/test_z63_raw_stock.py)

基底 `3cd3a5e` 上的 RAW 宿主联测和 13 档回放已通过，`sdk.c` 通过 AArch64 freestanding 编译。整 Port 构建在基底的 `src/platform/z63_c201/data_service.c:11` 遇到 `FxNvmGuard` 初始化参数与 v1.0 声明不一致，待使用共享修订重新链接。独立的 C2.01 startup/shutdown 测试通过。共享 startup service 夹具另有超时，涉及的源文件在本分支无差异。

机身验收应核对普通模式下的 RAW、RAW+JPEG 和 JPEG 设置、原厂菜单回读及实际文件，并在高速和不相容上下文核对禁写。原厂任务可以在 WLM GET 与 SET 之间改变画质，预期索引复查负责拦截已发生的变化。跨原厂任务的同步、实拍行为和关机持久化仍由机身验收确认。

C15/C30 RAW 落盘需要 G11，fw-C 的取景与释放条另有运行补丁，电子高速 NEF r5 另有元数据安装路径。C2.01 HDR 仍缺逐帧曝光锁存和同帧回执。当前配置页和 HDR 页沿用 Z63-Ultra 的现有客户端。
