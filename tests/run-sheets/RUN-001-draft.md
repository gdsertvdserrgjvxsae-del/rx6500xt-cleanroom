# RUN-001（草稿，当前状态：未运行 —— 受 T02 前置阻塞）

> 任务书要求每次只验证一个变量。这张单子把“诊断 kext 被动挂载”与“显卡驱动补丁”严格分开：第一张实验卡**不碰任何显示驱动初始化逻辑**，只验证被动观察节点能否在目标机安全加载、正确核对身份并输出日志。

1. **运行 ID 与编号**
   - Run ID：`RUN-001`
   - 父 Run / 对比基线：`RUN-000-MACOS`（必须先在目标机完成未加载 CleanRoomDiag 的 macOS 基线并归档）
2. **时间与执行人**
   - 待真机执行时填写（执行人需有人在机器旁以防黑屏无法本地恢复）
3. **测试环境标识**
   - 目标系统：与 `RUN-000-MACOS` **完全一致**的 macOS build（锁定 `kern.osversion`，填进 Info.plist 的 `TargetMacOSBuild`）
   - OpenCore `config.plist` 基线：与 `RUN-000-MACOS` 逐字节一致（除下面唯一变量指定的 kext 加载项外）
   - 显示器与物理接口：保持与 `RUN-000-MACOS` 一致（本单不验证物理显示）
4. **变更与代码/构建版本**
   - **唯一变量**：是否加载 `CleanRoomDiag.kext`（`RUN-000-MACOS` 不加载 → `RUN-001` 加载）。
   - **明确不变项**：OpenCore 其他配置、`device-id` 属性、任何 WhateverGreen 注入参数、`agdpmod` 参数、第三方 kext 版本、系统文件、固件/VBIOS——全部与 `RUN-000-MACOS` 相同。
   - 源码：`src/cleanroom-diag/`（CleanRoomDiag，被动模式）
   - 编译状态：`待编译`（在 macOS 上执行 `MACKERNELSDK_DIR=... build/build-macos.sh --with-kext` 编译后，将 `manifest.json` 的 SHA256 与 kext 二进制 SHA256 填回此处，状态改为 `通过`）
5. **测试项与验收标准（GWT）**
   - **Given**：
     - T02 独立恢复演练已完成并打勾（含独立恢复 U 盘与独立测试盘 EFI）；
     - `RUN-000-MACOS` 已归档，记录了无 `CleanRoomDiag` 时的 `ioreg`、已加载 kext 列表和 Metal 设备列表（预期无补丁基线下 RX 6500 XT **不会**正常出现 Metal 加速设备，或不被 X6000 正确绑定——如实记录）；
     - `CleanRoomDiag.kext` 的 `Info.plist` 中 `TargetMacOSBuild` 等于当前 `sysctl -n kern.osversion`；
     - Windows 侧网络日志接收端（或保持打开的 SSH `log stream` 会话）已启动。
   - **When**：
     - 在 OpenCore 配置副本中**仅添加** `CleanRoomDiag.kext` 加载项并选择该实验配置启动（不修改主配置 `config-known-good.plist`）；
     - 启动进入 macOS 后执行：
       ```bash
       # 1. 采集本次基线
       sudo bash tools/macos/collect-baseline.sh RUN-001 ./evidence /path/to/metal_probe
       # 2. 检查被动节点是否挂载及其观察到的 PCI ID
       ioreg -lw0 -c CleanRoomDiag
       # 3. 检查节点日志
       log show --last 10m --predicate 'eventMessage CONTAINS "CleanRoomDiag"'
       # 4. 核对 kext 是否加载
       kmutil showloaded | grep -i cleanroom
       # 5. 同时执行目标 Metal 枚举（预期在无任何显卡补丁的基线上 AT01 仍失败或目标未获加速）
       ./metal_probe --list-only --pci 1002:743f --subsys 1eae:6401 --out ./evidence/RUN-001/metal
       ```
   - **Then（通过判据）**：
     - 系统正常启动完成，无新增 panic；`CleanRoomDiag` 节点出现在 IORegistry；
     - 节点属性 `CleanRoomDiagMode = PassiveNoOpenNoMMIO`，`ObservedPciVendorId = 4098`，`ObservedPciDeviceId = 29759`（`0x743F`）；
     - 内核日志含 `CleanRoomDiag: START OK - passive observation only`；
     - 对比 `RUN-000-MACOS`：Apple 原生 kext 列表（除新增 CleanRoomDiag 外）无意外变化、无 `IOAccelerator` 初始化超时/崩溃日志、开机时间无显著劣化；
     - 如实记录 `metal_probe --list-only` 的退出码（**预计为 2 或 Metal 列表中无加速目标卡——这是基线证据，不算本 RUN 失败**，因为本 RUN 只测“被动诊断节点加载无副作用”，不测 AT01 通过）；
   - **门禁负向自测（可选同一轮关机前在恢复/二次启动中单独做，不与上面混在一次变量里）**：另建一次独立运行，把 `TargetMacOSBuild` 故意改错一个字符并重新编译，预期 `probe` 拒绝、`log` 中出现 `ABORT - macOS build mismatch`，且无 `START OK`。
6. **执行结果与状态**
   - 状态：`未运行`（当前阻塞条件：①本机尚未安装 macOS；②T02 恢复演练未完成；③kext 尚未编译）
7. **日志、证据与文件完整性**
   - 归档目录：`evidence/RUN-001/`（包含 `collect-baseline.sh` 生成的全部 `*.txt`、`metal_devices.json`、`SHA256SUMS.txt`，以及 `build/artifacts/manifest.json` 和 `CleanRoomDiag.kext` 的 SHA256）
8. **恢复过程、复盘与下一步**
   - 预设回退：若系统卡住或黑屏，先检查 SSH 是否可达 → 可达则远程删除 OpenCore 中的实验 config 副本（或改回默认项）并 `sudo reboot`；不可达则按物理 Reset 从独立恢复 U 盘启动并删除 EFI 中的 `CleanRoomDiag.kext` 条目。
   - 通过后下一步草稿（`RUN-002` 候选）：不直接跳 AT03，而是围绕 **H1/H2** 做单一变量黑盒观察——例如只在已有受控配置下测试一种目标设备匹配策略，用 `ioreg` 与 Metal 枚举定位“最后一个成功步骤 / 第一个失败步骤”，据此冲击 **A 级（明确失败边界）**。
