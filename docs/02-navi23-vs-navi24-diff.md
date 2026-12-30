# 02. Navi 23 vs Navi 24 可追溯差异表（T01 核心产出）

## 固定版本与证据链

- Linux 源码精确 commit：`2687c848e57820651b9f69d30c4710f4219f7dbf`
- commit 首行摘要：`x86/vmware: Fix hypercall clobbers`（经 GitHub API `/commits/{sha}` 实测核对；committer date `2026-02-06T22:51:03Z`，与 codebrowser 快照描述串 `v6.19-rc8-185-g2687c848e578` 对应）
- 全部 14 个源码文件的下载 URL、行数、SHA256 记录在 `build/source-manifest.json`（已本地计算，非抄录网页摘要）。
- 行号均指上述固定 commit 的原始文件，可在 `https://github.com/torvalds/linux/tree/2687c848e57820651b9f69d30c4710f4219f7dbf/` 下复核。
- 本表只基于 MIT 许可的 Linux AMDGPU 源码和公开 PCI 数据库，**没有读取任何 NootRX/NootedRed 代码**。
- “Navi 23” 在本文对照的是桌面 RDNA2 Navi 23（`CHIP_DIMGREY_CAVEFISH`），“Navi 24” 对应 `CHIP_BEIGE_GOBY`（实测卡 PCI Device ID `0x743F`）。

## 1. PCI 设备与芯片归属（H1：设备匹配）

| 项 | Navi 23（对照） | Navi 24（目标卡） | 证据（固定 commit） | 对适配的含义 |
|---|---|---|---|---|
| 芯片代号枚举 | `CHIP_DIMGREY_CAVEFISH` | `CHIP_BEIGE_GOBY` | `drivers/gpu/drm/amd/amdgpu/amdgpu_drv.c:2162-2173` vs `:2196` | 驱动内部的芯片枚举分支不同，不是简单改型号字符串 |
| 典型桌面 ID | `0x73FF`（RX 6600 / 6600 XT 原生，`macOS >= 12.1` 支持） | **`0x743F`**（实测卡） | `amdgpu_drv.c:2173` vs `:2196` | 我们的卡与 macOS 原生 `73FF` 分属不同 chip enum |
| 易混淆 ID | **`0x73EF`（RX 6650 XT）也属于 Dimgrey Cavefish** | `0x743F`（同 ID 还覆盖 RX 6400 / 部分移动型号） | `amdgpu_drv.c:2172` vs `:2196`；Dortania GPU Buyers Guide | 若有人把 `73EF` 当 Navi 24 ID 注入，会匹配到 Navi 23 分支；单看 `0x743F` 也不能区分 6400 与 6500 XT，必须核对子系统/VBIOS |

## 2. GFX / 着色器与图形命令处理器（H1/H2/H3）

| 维度 | Navi 23 | Navi 24 | 精确代码位置 | 差异性质 |
|---|---|---|---|---|
| GC IP 版本 | `10.3.4` | `10.3.5` | `gfx_v10_0.c:3968` vs `:3973`（固件/初始化分支）；`nv.c:805` vs `:824` | 独立 IP 版本号 |
| 固件前缀与文件 | `dimgrey_cavefish`，固件形如 `amdgpu/dimgrey_cavefish_{pfp,me,ce,rlc,mec,mec2}.bin` | `beige_goby`，固件形如 `amdgpu/beige_goby_{pfp,me,ce,rlc,mec,mec2}.bin` | `amdgpu_ucode.c:1384-1387`（前缀映射）+ `gfx_v10_0.c:4220-4270`（请求格式 `%s_pfp` 等）+ `gfx_v10_0.c:237-249`（`MODULE_FIRMWARE`） | **完全不同固件集**，不可直接混用 Navi 23 固件到 Navi 24 上 |
| 黄金寄存器序列 | `golden_settings_gc_10_3_4[]` | `golden_settings_gc_10_3_5[]` | `gfx_v10_0.c:3507` vs `:3546`；在 switch 中分别挂载（`:3968-3975` 一带） | GC 初始化寄存器列表不同 |
| `external_rev_id` | `adev->rev_id + 0x3c` | `adev->rev_id + 0x46` | `nv.c:822` vs `nv.c:839` | **硬编码偏移不同**；若驱动复用 Navi 23 的 revision 计算，固件版本/芯片修订判断会偏离 |
| 电源门控 `pg_flags` | 含 `AMD_PG_SUPPORT_JPEG` | **不含 `AMD_PG_SUPPORT_JPEG`**（含 VCN/VCN_DPG/ATHUB/MMHUB） | `nv.c:817-821` vs `nv.c:835-838` | 电源管理分支对 JPEG 块的支持假设不同 |
| 时钟门控 `cg_flags` | 含 GFX/MC/HDP/IH/VCN 各项 CG | 大体相同（含 VCN_MGCG 等） | `nv.c:806-816` vs `nv.c:825-834` | CG 列表接近 |
| 清理着色器（cleaner shader） | 共用 `gfx_10_3_0_cleaner_shader_hex` | 共用 `gfx_10_3_0_cleaner_shader_hex` | `gfx_v10_0.c:4819-4822` | 与任务书所述“部分共享函数”一致 |
| 着色器阵列禁用（SA harvest） | 读熔丝 `mmCC_GC_SA_UNIT_DISABLE` 与 VBIOS `mmGC_USER_SA_UNIT_DISABLE` 做或运算 | 同一套读取逻辑，但寄存器配置与熔丝/BIOS 掩码值与具体板卡相关 | `gfx_v10_0.c:161-169`、`:10181-10192` | H3 的“着色器布局”必须看实际掩码与 `max_sh_per_se`/`max_shader_engines`，不能只靠 Navi 23 硬编码 |
| 显存 L3（Infinity Cache / MALL） | **32 MiB** | **16 MiB** | `gmc_v10_0.c:802-803`（`10,3,4` → 32MB） vs `:805-806`（`10,3,5` → 16MB） | 内存/缓存容量差一倍；硬编码 Navi 23 缓存参数会影响内存初始化/水位设置 |

## 3. SDMA（H2 初始化链）

| 维度 | Navi 23 | Navi 24 | 证据位置 | 差异性质 |
|---|---|---|---|---|
| SDMA IP 版本 | `5.2.4` | `5.2.5` | `sdma_v5_2.c:1349` vs `:1355` | 子版本不同，共用 `sdma_v5_2.c` |
| 固件文件 | `amdgpu/dimgrey_cavefish_sdma.bin` | `amdgpu/beige_goby_sdma.bin` | `sdma_v5_2.c:49-50`；`amdgpu_ucode.c:1301-1304` | 固件独立，不可互换 |
| 队列级重置（per-queue reset）固件版本门槛 | `fw_version >= 76` | `fw_version >= 34` | `sdma_v5_2.c:1349-1358` | 若拿 Navi 23 的 fw_version 数值去判断 Navi 24 能力，阈值错配 |

## 4. SMU 电源管理（H2 初始化链关键区）

| 维度 | Navi 23 | Navi 24 | 证据位置 | 差异性质 |
|---|---|---|---|---|
| MP1 IP 版本 | `11.0.12` | `11.0.13` | `smu_v11_0.c:233` vs `:236` | 版本不同但共用 `smu_v11_0` 函数族（印证任务书“共函数名”提示） |
| **驱动接口版本常量 `SMU11_DRIVER_IF_VERSION`** | `0xF`（`Dimgrey_Cavefish`） | `0xD`（`Beige_Goby`） | `smu_v11_0.h:36-37`；赋值于 `smu_v11_0.c:233-238` | **注意数值非单调：`11.0.13` 的接口版本号 `0xD` 反而小于 `11.0.12` 的 `0xF`！** 若用大小比较而非精确芯片分支，会把两者认错 |
| SMU 固件文件名 | `amdgpu/dimgrey_cavefish_smc.bin` | `amdgpu/beige_goby_smc.bin` | `smu_v11_0.c:233-238`（`smu_v11_0_init_microcode`）；`amdgpu_ucode.c:1259-1262` | 固件独立 |
| 共用功能例证 | GFXOFF 控制两者同一分支处理（`smu_v11_0_gfx_off_control`） | 同左 | `smu_v11_0.c:1107-1125` | 共享高层流程存在，但消息参数表/特性掩码依赖具体 IP 分支 |
| PowerPlay Table（PPT） | 默认读 VBIOS `powerplayinfo` 表；仅当 `smc_fw` major==2 且 boot 参数带 `pp_table_id` 时用驱动内 `set_pptable_v2_0` / `v2_1` 替换 | 同一代码路径 | `smu_v11_0.c:313-364` | **PPT 内容来自各卡自己的 ATOM VBIOS**，PowerPlay 表版本/偏移/时钟电压曲线是板卡与 SMU 固件强相关项；H2 中“PowerPlay 配置不匹配”优先查 VBIOS PPT 与 SMU 期望表结构，而不是只改时钟数值 |

## 5. VCN 视频编解码（H1/H2，常被忽略的结构差异）

| 维度 | Navi 23 | Navi 24 | 证据位置 | 差异性质 |
|---|---|---|---|---|
| UVD/VCN IP 版本 | `3.0.16` | `3.0.33` | `nv.c:246-247` vs `:260`；`amdgpu_ucode.c:1342-1345` | 版本不同 |
| 固件前缀与文件 | `dimgrey_cavefish_vcn` → `amdgpu/dimgrey_cavefish_vcn.bin` | `beige_goby_vcn` → `amdgpu/beige_goby_vcn.bin` | `amdgpu_ucode.c:1342-1345`；`amdgpu_vcn.c:99-123` | 固件独立 |
| **硬件编码环数量 `num_enc_rings`** | **2**（非 SR-IOV 默认分支） | **0**（非 SR-IOV 默认分支，`IP_VERSION(3,0,33)` 特判） | `vcn_v3_0.c:136-149` | **结构性差异：Navi 24 在 Linux 中无编码环** |
| 编码能力列表 | `sc_video_codecs_encode`（非空） | `bg_video_codecs_encode = { .codec_count = 0, .codec_array = NULL }` | `nv.c:191-194`、`:246-264` | 视频解码仍在（H.264 4K / HEVC 8K / VP9），硬件视频编码不支持 |

## 6. DCN 显示输出（H4 —— 与上游“有加速无显示”高度相关）

Linux 中 Navi 23 对应独立目录 **`dcn302`**（不是 Navi 21 的 `dcn30`），Navi 24 对应独立目录 **`dcn303`**。

| 维度 | Navi 23（`dcn302` / DCN 3.0.2） | Navi 24（`dcn303` / DCN 3.0.3） | 精确证据 | 对 H4 的意义 |
|---|---|---|---|---|
| 时序发生器 `num_timing_generator` | **5** | **2** | `dcn302_resource.c:125-126` vs `dcn303_resource.c:122-123` | 物理显示流水线（pipe）数量不同 |
| OPP 数量 `num_opp` | **5** | **2** | `dcn302_resource.c:127` vs `dcn303_resource.c:124` | 输出像素路径级数不同 |
| 流编码器 `num_stream_encoder` | **5** | **2** | `dcn302_resource.c:130` vs `dcn303_resource.c:127` | 视频流编码（显示协议封装）实例数不同 |
| 音频端点 `num_audio` | 5 | 2 | `dcn302_resource.c:129` vs `dcn303_resource.c:126` | 显示音频资源表按芯片区分 |
| 像素时钟 PLL 数 | **5**（`PLL0..PLL4`） | **2**（`PLL0..PLL1`；另建 DP 时钟源 `dp_clock_source`，两者代码均带 `todo: not reuse phy_pll registers` 注释） | `dcn302_resource.c:1310-1335` vs `dcn303_resource.c:1254-1267` | PLL 实例数不同，驱动硬编码 PLL 索引不能越界 |
| 管道拆分策略 `pipe_split_policy` | `MPC_SPLIT_DYNAMIC` | **`MPC_SPLIT_AVOID`** | `dcn302_resource.c:87` vs `dcn303_resource.c:87` | DCN 合成策略不同（双平面拼接/大分辨率策略） |
| 时钟源寄存器列表宏 | `CS_COMMON_REG_LIST_DCN3_02(index, pllid)` | **`CS_COMMON_REG_LIST_DCN3_03(index, pllid)`** | `dcn302_resource.c:427` vs `dcn303_resource.c:414` | **时钟源寄存器宏不是同一个**；直接复用 Navi 23 的时钟编程会写错寄存器地址/偏移 |
| 硬件时序序列寄存器列表 | `HWSEQ_DCN302_REG_LIST()` | **`HWSEQ_DCN303_REG_LIST()`** | `dcn302_resource.c:464` vs `dcn303_resource.c:448` | **显示管线硬件序列寄存器表不同**——这与“GPU 能渲染（有加速）但屏幕点不亮（无显示）”的现象在机制上高度吻合 |
| 链路编码器能力 `link_enc_feature` | 支持 HBR2/HBR3/FEC/TPS4，最大 HDMI 像素时钟 600MHz，YCbCr420 | **相同参数值**（HBR2/HBR3/FEC/TPS4，max HDMI pclk 600000，YCbCr420 true） | `dcn302_resource.c:833` vs `dcn303_resource.c:788-798` | 链路能力表本身不是主要差异，重点在 **pipe/PLL/时钟与 HWSEQ 寄存器列表** |

## 7. 结合任务书五个假设的判断优先级建议（待真机验证，非结论）

- **H2（初始化/固件/电源配置）与 H4（显示子系统不匹配）的证据最强、最具体**：
  - H2 侧有多组明确的芯片专用常量：GC `10.3.5` 专用固件前缀与 `golden_settings`、SMU IF 版本 `0xD`（非单调！）、`external_rev_id + 0x46`、VCN `num_enc_rings=0`、Infinity Cache 16MB。上游维护者 2025-04 已反馈“图形加速可用、仅缺显示”，说明 H2 的某个子集曾被跨过，但跨过的方式未经验证且不掌握其代码（许可禁止 AI 使用）。
  - H4 侧有 `dcn303` vs `dcn302` 在 **pipe 数（2 vs 5）、PLL 数（2 vs 5）、时钟寄存器宏（`DCN3_03` vs `DCN3_02`）、HWSEQ 宏、`pipe_split_policy`** 上的直接硬差异，完全符合“加速器可用、物理显示失败”的症状。
- **H1（设备匹配）是低成本前置验证项**：`0x743F` 从未在 macOS 原生驱动支持列表内；单纯伪装 `0x73FF`（RX 6600 XT）会使系统按 Navi 23 芯片族匹配，随后必然撞上上面 H2/H4 的硬编码差异——所以把“伪装后能否进桌面”和“是否真正加载了匹配 Navi 24 的驱动栈”混在一起测，结论会失真。
- **H3（内存总线与着色器布局）**：位宽来自 ATOM VBIOS（`gmc_v10_0.c:787`），SA 掩码来自熔丝+VBIOS（`gfx_v10_0.c:10181-10192`），加上 MALL 容量 16MB（而非 32MB）。建议在真机基线阶段先只读取证（ATOM BIOS 只读导出、`ioreg` 内存属性），再决定是否单变量测试。

## 参考资料 URL

- Linux 固定 commit 树：`https://github.com/torvalds/linux/tree/2687c848e57820651b9f69d30c4710f4219f7dbf`
- PCI ID 数据库（厂商/设备归属核对）：`https://pci-ids.ucw.cz/read/PC/1002/743f`、`https://pci-ids.ucw.cz/read/PC/1eae`
- Dortania AMD GPU 支持矩阵（macOS 原生支持版本与 ID、Navi 24 不支持说明）：`https://dortania.github.io/GPU-Buyers-Guide/modern-gpus/amd-gpu.html`
