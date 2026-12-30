# CleanRoomDiag（被动观察型诊断 kext）

**状态：待编译**（当前工程在 Windows 侧编写；需在 Intel macOS + Xcode 命令行工具 + `MacKernelSDK` 下编译）。

## 设计原则

- **零代码借用**：仅使用标准 IOKit KPI（`IOService`、`libkern/OSData`、`OSNumber`、`sysctlbyname`），不读取、不派生 NootRX / NootedRed 源码。
- **完全被动**：
  - 不调用 `provider->open()`，不取得设备独占；
  - 不映射 BAR / MMIO，不读写 PCI 配置空间（`configWrite*`），不访问 SMU，不加载固件；
  - `IOProbeScore = 0`，不与任何 Apple 驱动竞争匹配；
  - 只读取 IORegistry 中已有的 `vendor-id` / `device-id` / `subsystem-*` / `revision-id` 属性并写 `IOLog`。
- **硬门禁（防止加载到错误硬件或错误系统）**：
  1. 硬件身份门禁：默认 Info.plist 限定 PCI `1002:743F` + 子系统 `1eae:6401`（十进制值已核对：4098 / 29759 / 7854 / 25601）。在 `probe()` 和 `start()` 中均检查，不匹配直接拒绝；
  2. macOS build 硬门禁：Info.plist 中 `TargetMacOSBuild` 必须改为目标机 `kern.osversion`（通过 `sysctl -n kern.osversion` 查询），否则 `probe` 直接拒绝（占位符 `SET_` 也会被拒绝启动）；
  3. `IOProbeScore = 0` 且不 `open()` provider，不会阻止或覆盖任何 Apple 原生驱动绑定同一张卡。

## 编译（macOS 侧）

使用项目根目录的 `build/build-macos.sh --with-kext`（调用 `MacKernelSDK` 的 `Headers/` 与 `Library/x86_64/libkmod.a`，与官方 README 构建说明一致）。编译前确认：

- `MacKernelSDK` 目录可用（通过环境变量 `MACKERNELSDK_DIR=/path/to/MacKernelSDK` 指定），其 git commit SHA 会记录在构建 manifest 中；
- Info.plist 的 `TargetMacOSBuild` 已设置为目标系统 build；
- 产物使用 `codesign -s -` 做 ad-hoc 签名并计算 SHA256。加载与安装必须走 T02 已验证的回退路径。

## 预期验证方式（写入 RUN 记录）

- `ioreg -lw0 -c CleanRoomDiag` 应能看到节点，并包含 `CleanRoomDiagMode = PassiveNoOpenNoMMIO` 与 `ObservedPciDeviceId = 29759`；
- `log show --last 5m --predicate 'eventMessage CONTAINS "CleanRoomDiag"'` 应能看到 `START OK` 日志；
- 故意改错 `TargetMacOSBuild` 后重载：应看到 `ABORT - macOS build mismatch`，且不产生 `START OK`（验证门禁有效）。
