# 01. 硬件与 Windows 基线（RUN-000-WIN）

采集方式：只读 PowerShell（`tools/windows/collect-windows-baseline.ps1`，退出码 0）。
原始证据：`evidence/WIN-000/baseline.json`（序列号已哈希脱敏）。
说明：本文件只覆盖 Windows 侧，**不等于 macOS 基线**（RUN-000-macOS 尚未运行）。

## 核心硬件事实

| 项目 | 实测值 | 对项目的意义 |
|---|---|---|
| 主板 | 七彩虹 Colorful H610M-D，BIOS `1008`（2026-06-10） | 消费级 H610 平台，无独立 BMC/IPMI；恢复需本地 BIOS/启动菜单或恢复 U 盘 |
| CPU | Intel Core i5-12400F（6 核 12 线程） | **`F` 后缀无核显**；Windows 仅检测到 1 张显示适配器 |
| 内存 | 16 GiB（16,899,252,224 B） | 常规黑苹果容量 |
| 系统盘 | Colorful CN600 512GB NVMe（476.9 GiB，GPT） | **仅 1 块物理硬盘** |
| 分区布局 | P1 EFI 系统分区 0.29 GiB（300MB，Windows 引导共用）；C: 100.68 GiB（空闲约 24.3 GiB）；D: 375.95 GiB（空闲约 98.5 GiB） | **当前没有 macOS 分区（`macOsPartitionPresent=False`）**；EFI 容量小且与 Windows 共用，不适合承载大量实验驱动与备份 |
| macOS 是否已安装 | **否** | T02 不能直接“沿用现有 macOS 测试环境”，需先建立独立可恢复 macOS 环境 |
| 安全/虚拟化状态 | `HypervisorPresent=True`；`VirtualizationBasedSecurityStatus=2`；运行中的安全服务含 HVCI；Secure Boot 当前非提权终端无法读取 | 若在本机跑 macOS 虚拟机编译，VBS/Hyper-V 会影响 VMware/VirtualBox 性能；更推荐 `macos-15-intel` CI 编译工具 |

## RX 6500 XT 精确身份（H1 原始基准，全部实测）

| 字段 | 值 | 来源 |
|---|---|---|
| PCI Vendor ID | `0x1002`（AMD） | `PNPDeviceID`：`PCI\VEN_1002&DEV_743F&SUBSYS_64011EAE&REV_C1\...` |
| PCI Device ID | **`0x743F`**（不是 `0x73EF`） | `DEV_743F`；`ChipType = "AMD Radeon Graphics Processor (0x743F)"` |
| Subsystem ID | **`SUBSYS_64011EAE`** → 子系统 ID `0x6401`，子系统厂商 `0x1EAE`（**XFX 讯景**） | `pci-ids` 数据库核对 `1eae = XFX Limited`，子项 `6401 = RX 6500 XT` |
| PCI Revision | **`0xC1`** | `REV_C1` |
| 物理位置 | PCI 总线 3、设备 0、功能 0 | `DEVPKEY_Device_LocationInfo` |
| 显卡 VBIOS 部件号 | **`113-24X46SHB1-D02`** | AMD 注册表 `HardwareInformation.BiosString`（UTF-16LE 解码） |
| 驱动 | Windows Adrenalin `32.0.21045.35002`（Release `25.10.45.35-261204a...`） | 驱动注册表 `ReleaseVersion` |
| 显存 | 约 4 GB（注册表报告 4,278,190,080 B） | RX 6500 XT 为 4GB 配置；`Win32_VideoController.AdapterRAM` 在 4GB 附近截断，精确字节数以 macOS/ATI 属性复核 |
| 链路枚举值 | `DEVPKEY_PciDevice_CurrentLinkSpeed = 4`、`CurrentLinkWidth = 16`（原始 Windows API 枚举） | Windows 对 PCIe 链路宽度枚举有时报告槽位宽度而非有效电气通道（Navi 24 物理接口为 PCIe x4），需用 GPU-Z 或 macOS `lspci`/IORegistry 复核电气宽度 |
| 显示器 | 小米 `Mi monitor`（实例 `DISPLAY\XMIB015...`，序列号已哈希脱敏） | 当前**直接接在 RX 6500 XT 的 DP1 号接口**（用户 2026-12-30 确认）；分辨率 `2560x1440@120Hz`；AT03 第一阶段降到 `1920x1080@60Hz` |
| 有线网卡 | Realtek PCIe GbE（PCI `VEN_10EC&DEV_8168`，RTL8111/8168 系列），网线已连接（链路 UP） | **macOS 无原生驱动，必须随基础 EFI 加载 `RealtekRTL8111.kext` 才能联网**，否则黑屏时也无法用 SSH 带外通道；MAC 地址已哈希脱敏 |
| BIOS 热键 | 用户反馈按 **Del** 进入 BIOS（开机实测复核启动菜单热键） | 写进黑屏恢复操作指引 |

## 本机对项目最重要的三个结构性约束

1. **无核显、无第二张显卡、唯一显示器挂在目标卡上**：
   - macOS 原生驱动不支持 Navi 24（见 `03-upstream-and-license.md`），在没有可用显示驱动时，macOS 很可能**黑屏但系统仍在后台运行**，或只有极早期 UEFI 画面。
   - 本机无备用本地显示路径，因此**必须建立网络带外通道（SSH + 局域网持续日志流）**；显示器黑屏本身不能作为死机判据。
2. **当前只有一块 512GB NVMe，Windows EFI 分区只有 300MB**：
   - 在同一块盘、同一个 EFI 分区上直接做大量 OpenCore 驱动实验，风险会直接传导到 Windows 启动。
   - 强烈建议加一块独立测试 SSD（SATA/NVMe 或高品质 USB3 移动固态），macOS 与其 OpenCore EFI 放在独立盘上；用主板 BIOS Boot Menu（或 `bootoverride`）选盘启动，**不动 Windows 系统盘的 EFI 和分区表**。
3. **硬件位宽与 SA 配置不是纯 PCI ID 常量**：
   - Linux 从 ATOM VBIOS 表读取显存位宽（`amdgpu_atomfirmware_get_vram_info`），从熔丝 `mmCC_GC_SA_UNIT_DISABLE` 与 VBIOS `mmGC_USER_SA_UNIT_DISABLE` 计算有效着色器阵列数（见差异表）。
   - 因此这张讯景卡的真实显存位宽、禁用 SA 位掩码应通过后续只读采集（如 macOS 下 ATOM VBIOS 转储只读备份或 `ioreg` ATOM 属性）确认，而非靠猜。
