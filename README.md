# RX 6500 XT 黑苹果驱动研发工程（净室路线）


> **CI 状态更新（2026-12-30）**：`metal_probe` 与 `CleanRoomDiag.kext` 已在 GitHub `macos-15-intel`（macOS 15.8.3 / Xcode 16.4）编译通过（commit `6b47fa96e4`），`metal_probe` 在无目标卡机器上自测退出码 2（正确拒绝非目标显卡）。详见 `docs/06-ci-build-verification.md`。真机测试级别仍为“未达 A”。
对应任务书：《RX6500XT_黑苹果驱动研发总任务书》

## 当前状态一句话

**总达成级别：未达 A（原因：本机尚未安装 macOS，未在真机 macOS 下执行显卡驱动加载或 Metal 测试）。**
已完成：Windows 侧只读硬件基线（退出码 0）、固定 Linux commit 的 Navi 23 vs Navi 24 源码级差异表（14 个文件 SHA256 可核验）、上游非代码调查与许可证边界核查、Metal AT01/AT02 测试工具源码、被动观察型诊断 kext 源码与构建/恢复脚本。**这些自研代码均尚未在 macOS Xcode 下编译，标记为“待编译”。**

## 任务分项进度（截至 2026-12-30）

| 任务项 | 状态 | 已完成 | 未完成 / 阻塞原因 |
|---|---|---|---|
| T01 技术调查 | 部分完成（净室口径） | NootRX 归档/迁移/许可/#45 维护者表态；Dortania 支持矩阵；Linux `2687c848e578...` 精确差异表 | 迁移后 Forgejo 仓库最新源码状态未核实（网络受限）；按许可**不读取** NootRX/NootedRed 源码 |
| T02 可恢复环境 | **未开始 / 阻塞后续实验** | 本机差距分析与独立 SSD/U 盘恢复方案（`docs/04`） | 本机只有 Windows 11（无 macOS 分区），无核显/副卡，恢复演练未做 |
| T03 工具开发 | 源码就绪，**待编译** | `metal_probe.m`（AT01 身份映射 + AT02 离屏渲染回读 + 内建阴性对照）、macOS/Windows 基线采集脚本、被动诊断 kext `CleanRoomDiag`、macOS 构建与哈希 manifest 脚本 | 需 x86_64 macOS + Xcode 编译验证；目标真机验证需先有 macOS 系统 |
| T04 基线采集 | Windows 侧完成；macOS 未运行 | `RUN-000-WIN`（`evidence/WIN-000/baseline.json`，状态：部分通过） | macOS 基线 `RUN-000-MACOS` 待 macOS 安装后运行 |
| T05 驱动适配 | 仅完成被动诊断节点源码，未做初始化补丁 | 被动观察节点（不改任何显卡参数、硬门禁校验目标 PCI ID 与 macOS build） | 任何改变初始化参数的单变量补丁需等 A 级失败边界与恢复演练明确后另立 RUN |
| T06 显示输出 | 未开始 | AT03 详细测试规范（1920×1080@60 起步、外部相机照片、冷/热启动与 3 日观察） | 前置 AT01/AT02 未通过，严禁提前做 |
| T07 稳定性 / E 级 | 未开始 | 睡眠唤醒、冷启动、72h 等验收标准已写入测试规范 | 远未到验证阶段 |
| T08 文档交付 | 工程内文档已随进展同步 | README、docs/01–05、测试规范、RUN 模板与记录、构建 manifest 机制 | 随实验持续更新 |

## 本机实测关键发现（改变了原计划优先级）

1. **卡的真实身份是 `1002:743F`、子系统 `1eae:6401`（XFX 讯景）、Revision `C1`、VBIOS 部件号 `113-24X46SHB1-D02`**。`0x73EF` 属于 Navi 23（RX 6650 XT），不是这张卡。
2. **这台机器当前没有 macOS**，只有一块 512GB NVMe（EFI 仅 300MB 与 Windows 共用），且 **CPU 无核显、全机只有这一张显卡**，显示器直接挂在它上面（2K@120Hz）。这意味着 macOS 驱动实验一旦黑屏，本机没有任何备用显示输出，必须先搭独立测试盘 + 恢复 U 盘 + SSH/网络日志带外通道。
3. **上游自述状态**：NootRX 维护者在 #45 表示 2025-04 已让 Navi 24“图形加速可用、只是没有显示输出”，对应任务书的 C 级附近卡住 D 级；原仓库已归档并迁移，迁移后仓库当前抓取受限，最新状态未知。
4. **NootRX 许可证禁止 AI 使用**：本项目严格采用净室路线（Linux AMDGPU MIT 源码 + Apple 公开 API + 黑盒日志），不读、不改、不派生 NootRX/NootedRed 源码。若你本人想用编译好的 NootRX 二进制做对照，只记录其版本与二进制 SHA256。
5. **Linux 源码揭示的硬差异**：`0x743F` → `CHIP_BEIGE_GOBY`（非 Navi 23 的 `73FF`/`73EF` 分支）；专用 `beige_goby_*` 固件集；SMU IF 版本 `0xD`（Navi 23 `11.0.12` 反而是 `0xF`，数值非单调）；`external_rev_id` 偏移 `+0x46`（Navi 23 为 `+0x3c`）；VCN 编码环为 **0**（编码能力列表为空）；Infinity Cache **16MB**（Navi 23 为 32MB）；DCN 3.0.3（`dcn303`）只有 **2 个 TG / 2 个 PLL / 2 个 stream encoder**（Navi 23 `dcn302` 为 5 个），并使用独立的时钟与硬件时序寄存器宏（`CS_COMMON_REG_LIST_DCN3_03`、`HWSEQ_DCN303_REG_LIST`）——这与“有加速无显示”高度吻合。

## 目录结构

```
README.md
build/
  build-macos.sh                     # macOS x86_64 编译脚本（metal_probe + 可选 CleanRoomDiag.kext）并生成 SHA256 manifest
  verify-manifest.py                 # 跨平台 Python 哈希校验（已本地正反自测）
  source-manifest.json               # 固定 Linux commit 14 个源文件的 URL/SHA256/行数
  macos-build.workflow.yml.example   # macos-15-intel CI 编译示例（未激活、未上传）
docs/
  01-hardware-baseline-win.md        # 本机与显卡基线解读
  02-navi23-vs-navi24-diff.md        # 带精确文件:行号的差异表（含 H1–H5 关联分析）
  03-upstream-and-license.md         # 上游非代码状态、许可证与 macOS 原生支持边界
  04-recovery-and-install-plan.md    # T02 独立恢复与无核显黑屏应对计划
  05-decisions.md                    # 决策与 H1–H5 假设登记表
evidence/
  WIN-000/                           # 本次真实采集的 baseline.json、summary.md、SHA256SUMS.txt
release/                             # 预留给未来冻结发布包（当前为空）
src/
  cleanroom-diag/                    # 被动观察型 kext 源码（Info.plist 内置身份与 macOS build 门禁；待编译）
tests/
  AT01-AT03-test-plan.md             # AT01/AT02/AT03 可执行测试判据
  templates/RUN-template.md          # 8 段式 RUN 模板（含规定状态枚举与编译/级别硬判据）
  run-sheets/
    RUN-000-WIN.md                   # 已执行的 Windows 基线记录（状态：部分通过）
    RUN-001-draft.md                 # 下一张单变量 RUN 草稿（唯一变量：是否加载被动 CleanRoomDiag）
tools/
  macos/
    metal_probe.m                    # AT01/AT02 Metal 工具源码（待编译）
    collect-baseline.sh              # macOS 基线采集脚本
  windows/
    collect-windows-baseline.ps1     # Windows 只读基线采集脚本（已运行验证，退出码 0）
```

## 工具怎么用（编译后命令速查）

- Windows 重采基线（只读）：
  ```powershell
  powershell -ExecutionPolicy Bypass -File tools\windows\collect-windows-baseline.ps1 -OutDir .\evidence\WIN-001 -RunId WIN-001
  ```
- macOS 编译 Metal 工具与诊断 kext（需先把 `src/cleanroom-diag/Info.plist` 中 `TargetMacOSBuild` 改为目标 `sysctl -n kern.osversion`）：
  ```bash
  chmod +x build/build-macos.sh
  MACKERNELSDK_DIR=/path/to/MacKernelSDK ./build/build-macos.sh --with-kext
  python3 build/verify-manifest.py build/artifacts/manifest.json
  ```
- AT01 目标 Metal 身份核验（在目标卡适配后预期通过，在裸基线上预期失败并记录）：
  ```bash
  ./build/artifacts/metal_probe --list-only --pci 1002:743f --subsys 1eae:6401 --out ./evidence/RUN-XXX
  ```
- AT02 离屏渲染 + 10 次回读 + 阴性对照（需先过 AT01；显示器黑屏也可通过 SSH 跑）：
  ```bash
  ./build/artifacts/metal_probe --run-at02 --pci 1002:743f --subsys 1eae:6401 --out ./evidence/RUN-XXX/at02
  ```

## 当前已拍板的事项与剩余唯一阻塞项

用户已确认（2026-12-30）：
1. **目标 macOS 版本**：推荐并采用 **macOS Sequoia 15.8.5**（OpenCore 稳定版 **1.0.8**；基础 kext 固定 Lilu `1.7.2`、WhateverGreen `1.7.1`、VirtualSMC `1.3.8`、RealtekRTL8111 `3.0.2`，后者精确匹配本机 `10EC:8168` 有线网卡）。安装后必须以 `sysctl -n kern.osversion` 实测 build 号并填入 `TARGET_MACOS_BUILD`。
2. **存储与双机分工**：无独立 SSD，**全盘格式化本机唯一 NVMe** 作为纯 macOS 测试机；**另一台 Windows 电脑负责改代码、推送 CI、下载产物与远程观察**。抹盘前必须先推完 GitHub、把工程和引导包拷到另一台 Windows，并准备至少 2 个 U 盘（≥16GB 安装盘 + ≥8GB 干净恢复盘），详见 `os-install-kit/README.md` 与 `docs/04-recovery-and-install-plan.md`。
3. **GitHub 编译验证已授权**：workflow 在 `.github/workflows/macos-build.yml`（`macos-15-intel`）。由于本机下载 Git 安装包严重限速，源码推送使用纯 Python 官方 Git Data API 脚本 `tools/github-api-push.py`（dry-run 仅 26 个文本文件约 147KB，绝不含证据目录与二进制 zip），或用交互式脚本 `tools/push-interactive.ps1`（密码框输入 Token，不落盘、不进聊天日志）。
4. **现场信息已确认**：视频线接 RX 6500 XT 的 **DP1** 接口；进 BIOS 按 **Del**（启动菜单热键装机时实测并记录）。

**剩余唯一阻塞项**：还需要用户在 GitHub 创建一个**空白仓库**（不初始化 README）并提供 `owner/repo` 地址，以及一种推送授权方式（推荐用户在本机 PowerShell 窗口运行 `tools/push-interactive.ps1` 并粘贴 Token）。CI 首次通过且二进制与 kext 产出后，才进入制作 U 盘、真机安装 Sequoia 阶段。

