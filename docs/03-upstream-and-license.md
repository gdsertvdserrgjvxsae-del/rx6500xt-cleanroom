# 03. 上游现状、macOS 支持边界与许可证边界（T01 非代码调查）

核查日期：2026-12-30（只查询公开非代码元数据：README 许可证声明、issue 讨论、公开指南、仓库归档状态；**未下载、未阅读、未摘录 NootRX/NootedRed 源代码**）。

## 1. NootRX 仓库状态与维护者公开表态

- **原 GitHub 仓库已归档**（`https://github.com/ChefKissInc/NootRX`），README 写明项目已迁移到自托管 Forgejo：`https://git.chefkiss.dev/AppleHax/NootRX`。
- 自托管 Forgejo 地址在本次网络环境下无法直接抓取（代理安全拒绝 / 抓取失败），因此**未能核实迁移后仓库的最新 commit 与最新分支是否已完成 Navi 24 支持**。这一点保持“未知”，不做推测。
- 原仓库 Issue #45（Navi 24 支持请求，`https://github.com/ChefKissInc/NootRX/issues/45`）公开维护者回复：
  - 2024-11-23（ChefKissInc）：“In progress”；
  - 2025-04-02（ChefKissInc）：“gotten graphics acceleration working, just not the display”，并指向 NootedRed README 了解为何缺显示；
  - 2025-04-06 的公开追问中，维护者确认主题是 Navi 24（RX 6400 / RX 6500 XT）“graphics acceleration”阶段。
- **意义**：上游自身公开描述的状态大致对应任务书的“**C 级（离屏加速）曾接近实现、D 级（显示输出）卡住**”。但这只是 2025-04 的维护者自述，不等于本机实测，也不代表迁移后代码没有后续变化（最新状态待非 AI 途径人工核对）。

## 2. 许可证硬边界（决定本项目技术路线）

NootRX 与 NootedRed 的 README 均声明采用 **ChefKiss Open Knowledge License version 1**，原文关键句：

> “This work may not be used to train or develop artificial intelligence, and may not be used with artificial intelligence in any other way.”

**后果**：
1. 作为 AI，我不能复制、阅读其源码做改写、翻译或基于其 diff 做“净室化”伪改造。任务书中“对比 NootRX 与 macOS 驱动源码”的“读 NootRX 源码”部分，**对我不可执行**；只有“使用条件/非代码元数据核查”由我完成。
2. 如果用户本人在**不借助 AI 处理其代码内容**的前提下自行评估 NootRX 二进制是否能在自己的测试机上做对照实验：可以使用其**编译好的发行版二进制**（核对其版本与 SHA256，记录进 RUN 单），但同样不得把从 NootRX 代码中提取的逻辑喂给 AI 来做衍生开发。
3. 因此本项目的自研代码路线严格采用**净室实现**：
   - 依据 MIT 许可的 Linux AMDGPU 源码（`build/source-manifest.json` 固定 commit）了解硬件接口差异、IP 版本与资源规模；
   - 依据 Apple 公开的 Metal / IOKit API 编写测试工具与被动观察节点；
   - 依据黑盒日志、IORegistry 属性、panic 日志定位 macOS 侧失败点。

## 3. macOS 原生支持边界（来自 Dortania GPU Buyers Guide 与公开资料）

来源：`https://dortania.github.io/GPU-Buyers-Guide/modern-gpus/amd-gpu.html`

- **Navi 21**：macOS `11.4` 起原生支持（RX 6800/6900 系列 `73BF` 等），通常需引导参数 `agdpmod=pikera` 以及 Lilu/WhateverGreen。
- **Navi 23**：macOS **`12.1`（Monterey）** 起原生支持。原生支持 ID 为 **`0x73FF`**（RX 6600 / RX 6600 XT）；RX 6650 XT（`0x73EF`）属于已验证“伪装到 `73FF` 后工作”的型号。`agdpmod=pikera` 在多数 Navi 卡上仍被建议用于恢复显示输出。
  - 修正一个常见口误：`11.4` 原生支持的是 Navi 21；Navi 23 原生支持起点是 **`12.1`**。目标 macOS 必须 `>= 12.1` 才会存在 AMDRadeonX6000 的 Navi 23 匹配与固件路径。
- **Navi 24（含 RX 6400、RX 6500 XT、RX 6300、W6300、W6400）**：macOS **原生不支持**，指南原文指出 Apple 已不再推出 Intel Mac，未来新增官方支持的可能性很低。
- **AMD 驱动栈说明**：Dortania 矩阵显示 Navi 10/21/23 同属现代 X6000 驱动族（macOS 内置 `AMDRadeonX6000*.kext` 及配套 framebuffer/IOAccelerator），Navi 24 不在原生匹配表中——这与 H1（设备匹配失败）一致。

## 4. 推荐目标 macOS 构建版本（建议，待用户拍板）

由于本机**尚未安装任何 macOS**，不存在任务书所说的“优先沿用测试机现有环境”，需要选定首个固定构建：

- 建议固定为 **macOS Sequoia 15 的某个具体正式版 build（如 `15.7.x` 对应 build，安装后以 `sysctl -n kern.osversion` 记录为准）**：
  - 理由：包含 Navi 23 `AMDRadeonX6000` 原生路径；与现有 Intel CI 标签 `macos-15-intel` 同大版本，工具链接近；仍在现代 XNU/IOKit kext 架构内（未跨入 macOS 26+ 更多 DriverKit/内存管理变化）。
  - 备选：macOS Sonoma `14.7.x`（同样具备 Navi 23 支持，且内核与社区 OpenCore 配置资料极成熟）。**两者选其一后锁定 build，不频繁切换**，避免把系统差异混进驱动实验。

## 5. 信息来源

- NootRX 原仓库（归档说明与许可证）：`https://github.com/ChefKissInc/NootRX`
- NootRX Issue #45：`https://github.com/ChefKissInc/NootRX/issues/45`
- NootedRed README（许可证与上游说明指向）：`https://github.com/ChefKissInc/NootedRed`
- Dortania AMD GPU 支持矩阵：`https://dortania.github.io/GPU-Buyers-Guide/modern-gpus/amd-gpu.html`
