# 05. 技术决策与假设登记（持续更新）

格式：编号、决策/假设、理由、验证方式、当前状态。

## D01：净室实现，不读取或派生 NootRX / NootedRed 源码
- **理由**：上游许可证（ChefKiss Open Knowledge License v1）明确禁止将作品用于 AI 或与 AI 一起使用；直接读代码改写既违约也不可审计。
- **替代**：Linux AMDGPU（MIT）+ Apple 公开 Metal/IOKit API + 真机黑盒观测日志。
- **状态**：已生效（本项目强制约束）。

## D02：目标 macOS 固定版本 = macOS Sequoia 15.8.5（用户已选定方向）
- **结论**：推荐并锁定 **macOS Sequoia 15.8.5**（Apple 官方安全更新页确认 15.8.5 于 2026-12-21 发布；第三方汇总 build 号 `24H350`，安装后必须以 `sysctl -n kern.osversion` 实测并写入 `TargetMacOSBuild`，同时关闭自动大版本升级/小版本自动更新以免实验中途系统漂移）。
- **理由**：XNU 24.6.0（macOS 15 内核分支），含 Navi 23 `AMDRadeonX6000` 原生路径（起点 12.1）；与 GitHub `macos-15-intel` Intel 编译 runner 同大版本；比 Tahoe 26 / Golden Gate 27 的 kext/DriverKit 新限制更少、OpenCore 配置资料最成熟。
- **引导器固定**：OpenCore **1.0.8 RELEASE**（官方 zip SHA256 `2011e8b7...6d27b`）；基础 kext 固定 Lilu `1.7.2`、WhateverGreen `1.7.1`、VirtualSMC `1.3.8`、RealtekRTL8111 `3.0.2`（本机网卡为 `10EC:8168`）。
- **状态**：已确定方向，待安装后以实测 build 号最终锁定并填入 kext 门禁。

## D03：构建环境路线 = 上传源码到 GitHub `macos-15-intel` CI 编译验证 + 目标机下载产物跑真机测试
- **用户确认**：用户明确无实体 Mac，“上传到 GitHub 测试”。
- **实施细节**：
  - 因本机访问大型二进制下载慢，源码上传采用纯 Python 走 GitHub 官方 Git Data REST API 的 `tools/github-api-push.py`（已 `--dry-run` 验证仅 25 个文本文件、约 137KB，不含 `evidence/`、`os-install-kit/downloads/` 或任何压缩包）；
  - 工作流文件 `.github/workflows/macos-build.yml` 已就绪，runner 固定 `macos-15-intel`，`MacKernelSDK` 固定 commit `3f750085caa17ec3a7880f11c11bf4f48cd6a164`；
  - CI 机器没有 RX 6500 XT，`metal_probe --self-test` 预期退出码 `2`（验证程序能跑且不错误回退到别的显卡），**不视为 AT01 通过**。
- **仓库可见性**：公开仓库标准托管 runner 免费且方便直接读公开 CI 结果；若选私有仓库则消耗 Actions 分钟配额（macOS 倍率较高）。
- **状态**：工具与 workflow 就绪，等待用户提供目标仓库（`owner/repo`）与推送授权方式后执行推送。

## H 系列假设登记表（只用于实验排序，不作为已证实事实）

| 假设 | 已有离线证据（来自 Linux 固定 commit / Dortania / 上游 issue） | 需要什么实验证实或排除 | 当前状态 |
|---|---|---|---|
| H1：设备匹配导致驱动栈不绑定或绑定到错误分支 | `0x743F` 映射 `CHIP_BEIGE_GOBY`；macOS 原生仅支持 Navi 23（`0x73FF`）而不支持 Navi 24 | RUN-000-macOS 无补丁基线：记录 `ioreg` 中目标 PCI 节点下实际匹配的 IOService 类与驱动实例 | 开放（有强间接证据） |
| H2：初始化序列/固件/电源配置（PowerPlay/SMU）不匹配导致 GPU 未能正常进入可用状态 | GC 固件前缀 `beige_goby`、SMU IF `0xD`（11.0.13）vs `0xF`（11.0.12）、`external_rev_id +0x46` vs `+0x3c`、VCN `num_enc_rings=0`、MALL 16MB vs 32MB | 分阶段离线核对目标固件加载日志 + `IOAccelerator` 创建日志；不得一次性改多个变量 | 开放（子问题多，需拆解成单变量） |
| H3：内存总线（64-bit）与着色器布局差异触发错误显存/内存管理配置 | VRAM 位宽来自 ATOM VBIOS（`gmc_v10_0.c:787`）；SA 来自熔丝+VBIOS 掩码（`gfx_v10_0.c:10181-10192`）；MALL 16MB | 只读导出 VBIOS 或读取 `ioreg` 中 ATOM/VRAM 参数，确认实际位宽与显存大小后单变量验证 | 开放（当前仅确认位宽来源机制，未在本卡读取到 VBIOS 位宽字段） |
| H4：显示子系统（DCN 3.0.3）不兼容是“有加速、无显示”的主因 | `dcn303` 仅 2 TG/2 PLL/2 stream encoder，而 `dcn302` 为 5；时钟宏 `CS_COMMON_REG_LIST_DCN3_03` 与 HWSEQ 宏 `HWSEQ_DCN303_REG_LIST` 均独立；上游维护者自述“加速可用、显示未通” | AT02 离屏渲染回读通过（目标 C 级）后，再进入 AT03 单变量显示管线验证 | 开放（与公开现象高度吻合，待本机验证） |
| H5：OpenCore/引导参数与 Lilu/WhateverGreen 注入机制与 X6000 驱动交互影响结果 | Dortania 指出 Navi 21/23 普遍需要 `agdpmod=pikera` 与 WEG；伪 `device-id` 会改变匹配分支 | 在 RUN-000 基线中固定 OpenCore 版本、Lilu/WEG 版本与 boot-args，每次只改一个注入参数 | 开放（需与 H1 分开测） |

## 已纠正的直觉陷阱（写进团队备忘）

1. **`0x73EF` 不是 RX 6500 XT 的 ID**：它是 Navi 23 家族（RX 6650 XT，Dortania 标为需伪装到 `73FF`）；本卡实测为 **`0x743F`**。
2. **`0x73FF`（macOS 原生 Navi 23 目标）≠ Navi 24**：伪装 `73FF` 只是让系统把卡当 Navi 23 去初始化，天然埋下 H2/H4 冲突。
3. **SMU 接口版本数值非单调**：Navi 24（11.0.13）IF 版本是 `0xD`，Navi 23（11.0.12）IF 版本是 `0xF`。
4. **Navi 24 无硬件编码环（在 Linux 配置中）**：`num_enc_rings = 0`、`codec_count = 0`。如果 macOS 侧视频引擎初始化因编码队列超时报错，不要误判为 GFX/CP 挂死。
