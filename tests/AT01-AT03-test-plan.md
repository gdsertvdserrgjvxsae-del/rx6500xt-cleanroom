# AT01 / AT02 / AT03 测试执行规范

本文件把任务书中的验收标准转成可直接执行的命令与判据。工具源码在 `tools/macos/metal_probe.m`，**当前在 Windows 侧编写并通过静态括号/接口一致性检查，尚未在 macOS Xcode 下编译（状态：待编译）**。

## 通用规则

- 每次测试必须新建唯一 RUN 编号（如 `RUN-010`），并把 `metal_probe` 可执行文件的 SHA256 写进 RUN 记录。
- 不得把“其他显卡（核显/第二张卡/远程桌面虚拟显示卡）跑通 Metal”算作目标 RX 6500 XT 通过。`metal_probe` 在找不到目标 PCI ID 时返回退出码 **2** 并拒绝执行渲染（没有 fallback 到 `MTLCreateSystemDefaultDevice()`）。
- 所有产物写入 `--out` 指定目录；测试结束后计算 `shasum -a 256` 写入 `SHA256SUMS.txt`。

## AT01：设备身份唯一对应（预期在无补丁基线上失败，在正确适配后通过）

### 命令

```bash
# 目标 PCI 身份来自 Windows 基线实测：vendor 1002, device 743F, subsys 1eae:6401, rev c1
./metal_probe --list-only --pci 1002:743f --subsys 1eae:6401 --out ./evidence/RUN-XXX
# 如需核对 revision 严格匹配再加：--rev 0xc1
```

### 判据

1. `metal_devices.json` 中 `matchedTargetCount == 1`、`pass == true`，退出码为 `0`。
2. 目标设备记录满足：
   - `pciVendorId == 4098`（`0x1002`）
   - `pciDeviceId == 29759`（`0x743F`）
   - `subsystemVendorId == 7854`（`0x1EAE`）、`subsystemDeviceId == 25601`（`0x6401`）
   - `revision == 193`（`0xC1`）
3. 在 IORegistry 中通过 `registryID` 反查到对应 PCI 节点（`ioChain` 包含 `IOPCIDevice`），并用以下命令交叉核对同一设备的驱动挂载链：
   ```bash
   ioreg -lw0 | grep -n -A 40 -B 5 '"device-id" = <3f74'
   # 或用十六进制偏移核查：ioreg -rc IOPCIDevice -lw0
   ```
   把该节点下的 `IOClass` 链（例如 `IOAccelerator` / `IOGraphicsDevice` / `AMDRadeon...` 子类）记录进 RUN 单第 4 节。
4. 若 `matchedTargetCount == 0` 或 `>1`（如误接了同名 PCI ID 的 RX 6400），AT01 记为失败（退出码 2），**不得**改用 `MTLCopyAllDevices()[0]` 强行继续。
5. 若显卡虽被识别但 `MTLCopyAllDevices` 完全看不到它（驱动未创建 IOAccelerator/MTLDevice），AT01 直接失败——这正是“设备在 IORegistry 中存在但 Metal 驱动栈未就绪”的明确证据。

## AT02：离屏 Metal 渲染 + 回读比对 + 阴性对照（对应 C 级门控）

### 前置

- AT01 已通过（确认运行的是目标 RX 6500 XT，而不是别的 GPU）。
- 真机通过 SSH 远程运行，本地显示器是否亮屏**不影响** AT02 判据（C 级就是离屏渲染，不要求物理显示输出）。

### 命令

```bash
./metal_probe --run-at02 --pci 1002:743f --subsys 1eae:6401 --out ./evidence/RUN-XXX/at02
echo "exit_code=$?"
shasum -a 256 ./evidence/RUN-XXX/at02/*.ppm ./evidence/RUN-XXX/at02/*.json
```

### 工具内部执行流程（源码已固定）

- 创建 256×256、`BGRA8Unorm`、`MTLStorageModeManaged` 的离屏纹理（usage 为 `RenderTarget | ShaderRead`）。
- 编译内置 vertex/fragment shader：全屏三角形 + 基于像素坐标与固定种子的整数哈希生成确定颜色（蓝/绿/红 8bit 值来自 `hash32(x*1973 ^ y*9277 ^ seed)`，alpha=255）。
- 使用 `MTLStorageModeManaged` + `blitCommandEncoder.synchronizeResource` 确保 GPU 写入对 CPU `getBytes` 可见；命令缓冲带 **15 秒超时**（超时或 `MTLCommandBufferStatusError` 立即返回退出码 `3`，绝不无限等死）。
- 运行 **2 组不同种子**（`0x13579BDF` 与 `0x2468ACE0`），每组 **5 次**，共 **10 次**。
- **默认容差**：每通道误差 ≤ `0`（整数哈希经 `float(k)/255.0` 转 `BGRA8Unorm` 是精确往返的；如真机实测确有 LSB 舍入差异，可显式传 `--tolerance 1` 并在 RUN 单记录理由，不允许为掩盖乱码把容差调大）。
- **阴性对照（强制内建）**：工具先用 `seeds[0] ^ 0xDEADBEEF` 构造“故意错误的参考图”，拿第 1 次真实渲染输出与之比对——检测器**必须报告像素不匹配（`mismatchPixels > 0`）**。若阴性对照没报错，说明比对器失效，工具直接以退出码 **5** 判定整个 AT02 失败。
- 输出：
  - `expected_group0.ppm` / `expected_group1.ppm`（标准参考图）
  - 每次 `actual_group{g}_run{r}.ppm`（10 张实际回读图）
  - `at02_result.json`（每次的 mismatchPixels、maxChannelDiff、首个错位像素 XY、阴性对照统计、总判定）

### 判据（全部满足才算 AT02 通过）

1. 退出码为 `0`；
2. `at02_result.json` 中 `negativeControlDetectedError == true`（阴性对照确实能识别错误图）；
3. `totalRuns == 10`、`allRenderRunsPassed == true`（10 次全部与标准参考图一致）；
4. 无 `GPU TIMEOUT`、无 `MTLCommandBufferStatusError`；
5. 跨卡/跨会话复核：工具打印的设备 `registryID` 与 AT01 确认的 `registryID` 一致。

## AT03：显示输出（目标 D/E，前两项通过前严禁启动）

### 前置硬门控

1. AT01 与 AT02 在目标 RX 6500 XT 上连续两次不同 RUN 通过；
2. T02 恢复演练已通过（特别是“本地黑屏时通过 SSH/网络日志恢复”的路径已实测）；
3. 确认显示器视频线**物理插在 RX 6500 XT 背板接口上**（不是任何虚拟显示/远程桌面），并在 RUN 单记录具体物理口（例如 DP-1 或 HDMI-1）与线材类型；
4. 第一轮显示实验固定分辨率刷新率：**`1920×1080 @ 60Hz`**（避免 2K 120Hz 链路训练/时钟因子干扰初始链路判断）。当前显示器小米 2K 120Hz 可在其 OSD 中确认支持 1080p 60Hz 输入。

### 验证项与观察窗口

- **信号检测**：显示器从“无信号”变为稳定锁定分辨率，无持续闪烁或反复掉链。
- **画面质量**：纯黑背景、纯白背景、纯红/绿/蓝三原色、灰阶（5% 步进）、1px 棋盘格与文字清晰度检查。记录花屏、色块、撕裂、偏色现象并拍外部相机照片存证（不要只截图——截图走内存不一定反映物理输出）。
- **时间稳定性**：画面保持 ≥ 30 分钟连续观察无中断，且 `log show --last 30m` 中无反复 `display link training failed` / `DCN` 超时/挂死日志。
- **睡眠/唤醒循环**：正常合盖/菜单睡眠 ≥ 3 次，唤醒后画面与 Metal 状态恢复。
- **冷启动与热重启**：完整冷启动（彻底断电再开）≥ 2 次 + 热重启 ≥ 3 次。
- **外部观察窗口**：连续观察 **3 个自然日**（每天记录运行状态与是否出现无预兆黑屏）。
- **E 级额外要求**：正常睡眠/唤醒（≥ 5 次循环无黑屏无 panic）、连续 72 小时无异常断电、冷启动成功率记录。未满足这些，即使画面能亮，也最高只标 **D 级（显示器可见输出）**，不标 E 级。
