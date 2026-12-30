# RUN-000-WIN — Windows 侧硬件基线与只读环境采集

1. **运行 ID 与编号**
   - Run ID：`WIN-000`（文件命名 `RUN-000-WIN.md`）
   - 父 Run / 对比基线：无（首份基线）
2. **时间与执行人**
   - 开始时间：2026-12-30（UTC+8）
   - 结束时间：2026-12-30（UTC+8，只读采集耗时数分钟）
   - 执行人：AI 助手（Windows 本地只读命令，无需用户碰显卡）
   - 分析负责人：AI 助手
3. **测试环境标识**
   - macOS 版本与 `kern.osversion`：**不适用（本机未安装 macOS）**
   - 内核版本：Windows 11（详见 `baseline.json` 的 `os` 字段）
   - 硬件平台：七彩虹 H610M-D（BIOS 1008）/ i5-12400F（无核显）/ 16GB / XFX RX 6500 XT（PCI `1002:743F:6401:1EAE`，rev `0xC1`，VBIOS 部件号 `113-24X46SHB1-D02`）
   - OpenCore 版本 + `config.plist` SHA256：无（尚未安装 OpenCore）
   - 关键 kext 版本/SHA256：无
   - 引导参数 `boot-args`：无
   - 显示器与物理接口：小米 Mi monitor（`2560x1440@120Hz`）接在 RX 6500 XT 的 **DP1** 接口（用户 2026-12-30 确认）；BIOS 进入键报告为 **Del**；有线网卡为 Realtek `10EC:8168` 且链路 UP
4. **变更与代码/构建版本**
   - 本次相对基线改动的**唯一变量**：无（只读基线采集；未改注册表/驱动/EFI/显卡配置）
   - 保持不变项：全部系统设置与硬件状态
   - 工具源码与 SHA256：`tools/windows/collect-windows-baseline.ps1`
   - 构建机与工具链：Windows PowerShell 7.6.4（无需编译）
   - 产物：`evidence/WIN-000/baseline.json`，SHA256 见 `evidence/WIN-000/SHA256SUMS.txt`
   - 编译状态：`通过`（PowerShell 脚本已实际执行，退出码 `0`）
5. **测试项与验收标准（GWT）**
   - Given：主机在 Windows 11 下正常运行，RX 6500 XT 驱动状态 OK；
   - When：执行 `tools/windows/collect-windows-baseline.ps1`（默认输出到 `evidence/WIN-000`）；
   - Then：完整采集 CPU/主板/BIOS/PCI ID/子系统 ID/Revision/VBIOS 部件号/显示器/磁盘 GPT 分区类型，序列号脱敏，且不修改任何系统配置；
   - 实际观测结果：退出码 `0`；确认 `DEV_743F` + `SUBSYS_64011EAE` + `REV_C1`；显示器直连本卡；`macOsPartitionPresent = False`；`HypervisorPresent = True`、VBS 运行中；Secure Boot 因非提权终端返回未验证；
   - 通过判据：PCI 身份、子系统、VBIOS 字符串、分区表信息齐全且互相一致（已满足 Windows 侧范围）。
6. **执行结果与状态**
   - 状态：`部分通过`（**仅 Windows 侧基线范围通过**；任务书 macOS 基线与 T02 恢复演练未运行）
   - 达成级别：**未达 A**（原因：尚未在 macOS 下对 RX 6500 XT 执行任何加载或 Metal 测试，且本机尚无 macOS 系统）。
7. **日志、证据与文件完整性**
   - 原始文件：`evidence/WIN-000/baseline.json`（SHA256 记录于同目录 `SHA256SUMS.txt`）
   - `system_profiler` / `ioreg` / `kmutil` / `metal_probe`：**未产生**（当前非 macOS）
   - 外部照片：未拍摄（未做显示测试）
   - 脱敏确认：`是`（显示器序列号仅保留 SHA256 前 12 位哈希；主板序列号为通用字符串未采集入 summary；无身份证号/手机号/开放 ID）
8. **恢复过程、复盘与下一步**
   - 是否黑屏/无信号/卡死/panic：无（全程只读）
   - 恢复过程与耗时：无需恢复（0 分钟）
   - 本次结论与证据强度：
     - **事实**：卡为 XFX RX 6500 XT，`1002:743F`、`1eae:6401`、rev `C1`；本机无核显、无副卡、无 macOS 分区，唯一显示器挂在 RX 6500 XT 上。
     - **推论**：用户已确认全盘格式化本机唯一 NVMe 并改为纯 macOS 测试机、在另一台 Windows 上调整驱动，因此执行顺序必须先推 GitHub 并确保 CI 编译通过、拷好工程到另一台 Windows、备齐 macOS 安装 U 盘 + 干净 OpenCore 恢复 U 盘后再抹盘。
     - **未知**：ATOM VBIOS 中的显存位宽字段值、禁用 SA 熔丝掩码、OpenCore 下 macOS 首次安装器的 GOP 画面表现。
   - 下一张 RUN 草稿的唯一变量：见 `tests/run-sheets/RUN-001-draft.md`（前置先完成 macOS 无补丁基线 `RUN-000-MACOS` 与 T02 恢复演练）。
