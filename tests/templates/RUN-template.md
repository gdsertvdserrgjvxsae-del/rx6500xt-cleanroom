# RUN-XXXX — 填写标题

> 复制本模板创建每次真机运行记录；**所有原始日志放 `evidence/RUN-XXXX/` 并记录 SHA256**，不要只贴总结。
> 状态枚举（严格只用以下值）：`未运行` / `运行中` / `通过` / `失败` / `阻塞` / `部分通过`

1. **运行 ID 与编号**
   - Run ID：`RUN-XXXX`
   - 父 Run / 对比基线：（例如 `RUN-000-MACOS`）
2. **时间与执行人**
   - 开始时间（本地，带时区）：
   - 结束时间：
   - 执行人（真机前操作的人）：
   - 分析负责人：
3. **测试环境标识**
   - macOS 版本与 `kern.osversion` build：`sw_vers` / `sysctl -n kern.osversion`
   - 内核版本：`uname -a`（含 `xnu-xxxx` 与 `RELEASE_X86_64`）
   - 硬件平台：七彩虹 H610M-D / i5-12400F / 16GB / XFX RX 6500 XT（PCI `1002:743F:6401:1EAE`，rev `0xC1`，VBIOS `113-24X46SHB1-D02`）
   - OpenCore 版本 + `config.plist` SHA256：
   - 关键 kext 及版本/二进制 SHA256（Lilu、WhateverGreen、VirtualSMC 等；仅记录版本与哈希）：
   - 引导参数 `boot-args`：
   - 显示器与物理接口（是否插在 RX 6500 XT 上、具体 DP/HDMI 编号、分辨率@刷新率）：
4. **变更与代码/构建版本**
   - 本次相对基线改动的**唯一变量**：（一次只改一项；若为基线建立，写“无”）
   - 未改动的保持不变项：
   - 源码 commit 或本地源码树 SHA256 清单（`build/build-macos.sh` 生成的 `manifest.json`）：
   - 构建机与工具链：macOS build / Xcode 版本 / clang 版本 / MacKernelSDK commit SHA：
   - 产物文件名与 SHA256、架构（`lipo -archs`，必须 `x86_64`）：
   - 编译状态（`通过` 或 `待编译`——未编译产物严禁标“通过”）：
5. **测试项与验收标准（GWT 三段式）**
   - Given（前置条件）：
   - When（执行步骤与完整命令）：
   - Then（预期可验证结果）：
   - 实际观测结果（命令输出关键值、退出码、截图/照片文件路径）：
   - 通过判据逐条勾选（含阴性对照、目标 GPU 身份核验）：
6. **执行结果与状态**
   - 状态：`未运行`（从枚举值中改选一个）
   - 达成级别（任务书分级，禁止跳级标称）：
     - 未达 A（仅离线研究/Windows 侧基线/工具待编译）
     - A（明确失败边界：最后一个成功步骤 = ？；第一个失败步骤 = ？）
     - B（硬件/驱动初步初始化，无 Metal 加速——需定义具体证据）
     - C（离屏 Metal 渲染回读正确，未验证物理显示输出）
     - D（显示器直接物理输出可见且稳定，未达 E）
     - E（正常睡眠唤醒、冷启动与 72h 稳定性全部满足）
7. **日志、证据与文件完整性**
   - `evidence/RUN-XXXX/` 目录清单与每个关键文件的 SHA256（引用 `SHA256SUMS.txt`）：
   - `system_profiler SPDisplaysDataType`、`ioreg` 目标节点段、`kmutil showloaded`/`kextstat`、内核/GPU 日志、panic 报告（`/Library/Logs/DiagnosticReports/`）、`metal_devices.json`、`at02_result.json`、PPM 回读图：
   - 外部相机照片（验证物理显示而非屏幕截图）：
   - 脱敏确认（序列号/UUID/MAC 地址检查）：`是 / 否`
8. **恢复过程、复盘与下一步**
   - 是否黑屏/无信号/卡死/panic：
   - 恢复所用路径（SSH 远程恢复 / OpenCore Picker 回退 / 恢复 U 盘 / 其他）与实际耗时：
   - 本次结论与证据强度（区分事实、推测、未知）：
   - 下一张 RUN 草稿的唯一变量：
