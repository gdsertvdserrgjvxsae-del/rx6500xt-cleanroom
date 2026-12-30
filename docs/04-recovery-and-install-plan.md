# 04. T02 独立恢复方案与本机 macOS 环境建立计划

> **铁律**：在 T02（独立恢复环境演练通过）之前，**不做任何显卡驱动补丁或伪装参数的真机持久注入**。当前机器不仅没有 macOS，而且**无核显、无第二显卡、唯一显示器直接接在 RX 6500 XT 上**——必须假设任何显示实验都可能导致本机显示器全黑。

## 1. 已确定方案（2026-12-30 用户拍板）：无独立 SSD，全盘格式化本机唯一 NVMe，另一台 Windows 做驱动调整

用户已明确：手边没有独立 SSD，但**当前这台机器的内置固态（Colorful CN600 512GB，含 C:/D: 分区与 300MB 共享 EFI）可以格式化**；**驱动的代码调整与编译在另一台 Windows 电脑上完成**，本机专职做 macOS 测试机。此决定替代了早期“保留 Windows 双系统 / 加装第二 SSD”的旧建议。

| T02 要求 | 在“单盘纯 macOS + 双机分工”方案下的实现方式 | 残余风险与缓解 |
|---|---|---|
| 独立恢复介质（不依赖被测系统） | **U 盘 B（干净恢复盘）**：固定 OpenCore 1.0.8 + 固定 `config-known-good.plist`（记录 SHA256）+ 基础 kext，**不放**任何实验显卡补丁。开机按启动菜单热键或 Del 进 BIOS 临时引导 U 盘 B 即可回退 | 需确保 U 盘 B 做好后保持 FAT32/可引导，不做日常实验盘 |
| 离线安装 / 系统损坏兜底 | **U 盘 A（macOS 安装盘）**：含官方 Sequoia 15.8.5 恢复镜像 + 基础 OpenCore，可离线重装或进恢复模式终端 | 抹盘后内置盘不再有 Windows/旧 EFI，一旦内盘 EFI 损坏必须靠 U 盘 B 或 U 盘 A 引导，因此两个 U 盘缺一不可 |
| 黑屏时远程判断主机存活 | 另一台 Windows 与测试机处于同一局域网：通过有线网（Realtek `10EC:8168`，注入 `RealtekRTL8111.kext`）执行 `ping`、SSH 登录、`log stream` 远程日志 | 若改动了影响网络或 SMBIOS 的 EFI 项导致连不上网，用 U 盘 B 回退；**不做需要重装驱动才能联网的双变量改动** |
| 版本回滚 / 快照 | 代码与配置版本用 GitHub commit 哈希固定；CI 产物按 commit SHA 归档；macOS 内保留一份干净已知良好的 `EFI-good` 压缩包放在数据目录 | 抹盘前必须先把源码推到 GitHub 并把引导包拷到另一台 Windows |

### 执行顺序铁律（先完成代码备份与 CI，再抹盘）
1. 本机工程文件还在运行中的 Windows 上，且包含已下载核验的引导组件与源码工具。请**先将源码推送 GitHub 并确认 CI 编译通过**，再把整个工程目录拷到另一台 Windows；
2. 检查本机 C: 和 D:（尤其桌面、下载、文档目录）是否有用户个人要保留的文件并备份；
3. 在另一台 Windows 上准备 U 盘 A（≥16GB，macOS 安装盘）和 U 盘 B（≥8GB，干净恢复盘）——具体步骤见 `os-install-kit/README.md`；
4. 最后才在本机从 U 盘 A 启动，用 macOS 安装器的“磁盘工具”抹掉**整块内置 NVMe**（不是只抹 C 盘分区，确保旧 300MB EFI 与 D 盘全部清干净）并安装 Sequoia 15.8.5。

## 2. 原有通用双 U 盘介质说明（已整合进上面方案）

3. **数据保护**：开启 macOS FileVault 与否先决定——研发期建议**先关闭 FileVault**，避免每次 panic 后还要手动在恢复界面输密码才能继续远程测试（若启用，需记录恢复密钥且预启动认证会阻断无人值守重启）。
4. **OpenCore 配置纪律**：
   - 开启 `ShowPicker=true`（或外接 U 盘选择引导项），避免配置写错后自动进入损坏项；
   - 记录 `config.plist` SHA256、OpenCore 版本、Lilu / WhateverGreen / VirtualSMC 的精确版本与二进制 SHA256（只记录版本和哈希，不涉及阅读 NootRX 代码）；
   - 在 OpenCore `NVRAM` 中固定测试期建议参数：`-v keepsyms=1 debug=0x100`（详细启动日志 + 保留符号 + panic 不立即自动重启，方便看清卡在哪一行），AT01/AT02 阶段使用有线网络并固定局域网 IP / DHCP 静态租约。

## 3. 无核显情况下的“初始 macOS 安装显示”策略

因为 CPU 是 i5-12400F（无核显），装 macOS 安装器时屏幕上只有 RX 6500 XT：
- macOS 安装器与恢复环境对不受支持的新显卡通常有 **UEFI GOP / 基本帧缓冲回退画面**（在尚未加载第三方显示驱动前，OpenCore 以 `ProvideConsoleGOP` 传递图形输出）。建议在安装阶段先用保守设置验证安装器画面能否显示到首次进入桌面；
- 若安装后首次进入桌面因 Navi 24 被错误匹配驱动而黑屏：进入恢复模式/单用户 `-x`（安全模式）或在 OpenCore 临时 `boot-args` 加 **`-x` / `-ncpi`** 或 `amfi` 策略临时配合，用安全模式删除问题 kext / 撤销 DeviceProperties 注入后重启，再从不含显示补丁的基线配置启动；
- **第一次进入 macOS 桌面或纯命令行环境后，立刻做 3 件事**（基线未稳固前不做显卡实验）：
  1. 开启“远程登录”（SSH）并确认从 Windows 机器 `ssh user@mac-ip` 能登录；
  2. 开启“屏幕共享 / 远程管理”（VNC，可选手动启用）；同时配好静态局域网 IP（DHCP 绑定 MAC）；
  3. 在 Windows 侧准备一个**持久化网络日志接收端**：macOS 每次启动后自动运行 `log stream --style compact | nc <Windows_IP> <端口>`（或测试时通过保持长连接的 SSH 会话持续执行 `log stream --predicate 'subsystem CONTAINS "com.apple.iokit" OR process == "kernel"'`），Windows 端实时落盘并打时间戳。这样即便显卡驱动把本地显示卡死、甚至触发 panic，Windows 磁盘上仍保留崩溃前的最后几秒日志。

## 4. 断电与重启恢复演练步骤（T02 验收清单）

必须**实际演练并记录耗时**，全部打勾后才能进入 `RUN-001` 及后续任何带补丁实验：

- [ ] **断电独立冷启动**：关闭主机电源开关（或拔电 10 秒）再开机 → 能从独立盘启动到 macOS 基线，SSH 可连。
- [ ] **显示器无信号恢复演练**：临时在测试配置中制造一次已知可控的黑屏（例如临时加入故意无效 `-x` 安全模式或测试用不存在的 fake display 配置项——只用可逆 config 变更，不改固件）→ 确认本地显示器无信号 → 执行以下任一恢复路径成功：
  - 路径 A（首选，黑屏未死机）：从 Windows 机器 `ping <mac-ip>` / `ssh` 仍可达 → 远程执行 `sudo shutdown -r now` 或远程卸载临时配置并重启；
  - 路径 B（死机/SSH 不通）：按物理 Reset → 在 OpenCore Picker 手动选 `RECOVERY-CLEAN` 所在盘或原无补丁引导项 → 进入 macOS 后从恢复 U 盘拷回原始 `config.plist` / 删除临时 kext → 正常重启成功；
  - 路径 C（OpenCore 配置破坏连菜单都不出）：插 `RECOVERY-OFFLINE` U 盘 → BIOS Boot Menu 选 UEFI U 盘启动 → 挂载测试盘 EFI（恢复环境终端 `diskutil list` / `mkdir /Volumes/EFI && mount -r ...` 只读挂载检查）恢复原始 `config.plist`。
- [ ] **NVRAM 残留清理演练**：若 `boot-args` 或 `csr-active-config` 卡住导致异常 → 通过 OpenCore 的 Reset NVRAM（或在 BIOS 加载默认值，注意加载 BIOS 默认会改动 SATA/RAID、CSM、Secure Boot、XMP 等设置，操作前先拍照记录当前 BIOS 关键设置页）恢复。
- [ ] **Windows 回退确认**：按物理键重启用 BIOS Boot Menu 切回 Windows NVMe → Windows 正常进入桌面且驱动状态未变（RX 6500 XT Windows 驱动正常）。
- [ ] 记录以上每一步实际用时、所用物理按键（七彩虹 H610 的 BIOS 快捷键通常为 `Del`，启动设备选择通常为 `F11`/`F12`——**首次开机请实测确认并记在此文档**）。

## 5. 安全红线（整个研发期有效）

- 任务书规定 **适配开发不刷写 VBIOS**；绝不使用 `atiflash` 等工具刷改 RX 6500 XT ROM，绝不伪造或改写 ATOM 固件表。
- 不使用未签名的来历不明闭源二进制注入包；所有自编译 kext 均在本工程内留有源码、构建参数、SDK 版本与 SHA256（见 `build/build-macos.sh`）。
- 在确认回退演练通过之前，OpenCore `config.plist` 的任何改动**先写在一个复制的 `config-experiment.plist` 或单独 SSD 分区的 EFI 上**，保留一份已知良好的 `config-known-good.plist`。
