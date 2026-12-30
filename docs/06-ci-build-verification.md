# 06. GitHub CI 编译验证记录（第一轮绿编通过）

- **仓库**：`gdsertvdserrgjvxsae-del/rx6500xt-cleanroom`（公开）
- **编译成功 commit**：`6b47fa96e4`（完整哈希以 `git log -1` 为准，提交说明 `Use explicit IOService:: base calls instead of undefined super alias`）
- **GitHub Actions Run #5**：https://github.com/gdsertvdserrgjvxsae-del/rx6500xt-cleanroom/actions/runs/52751610940
- **Runner 环境**：`macos-15-intel`（Intel x86_64），macOS `15.8.3`（build `24H241`），Xcode `16.4`，Apple clang `17.0.0`（clang-1700.0.13.5）。
- **依赖锁定**：`acidanthera/MacKernelSDK` commit `3f750085caa17ec3a7880f11c11bf4f48cd6a164`（`Headers/` + `Library/x86_64/libkmod.a`）。

## 验证通过的内容（仅限编译与无目标卡环境自测，**不等于 AT01 通过**）

1. **`metal_probe` 编译通过**：目标架构 `x86_64`，Mach-O 二进制大小 `60,880` 字节，SHA256 `172C6256F18A8397388A39AADA117BA47C722510780C0A461A5CF131F6DA6FB5`。
2. **`metal_probe` 在 CI 真 macOS 上运行自测通过**（`--self-test --expect-absent-target`）：
   - CI 虚拟机里仅有 `Apple Paravirtual device`（PCI vendor/device `0x4203:0x61166`）这一张非目标显卡；
   - 工具经 Metal `registryID` 追溯到 IORegistry PCI 父节点，如实输出 `match=no`，判定目标卡数量 `0` 并退出码 `2`，**没有用默认显卡顶替目标卡**。
   - 这验证了 Metal 枚举、`registryID -> IORegistry -> PCI vendor/device` 链条在真实 macOS 下可执行且拒绝回退；在装有 RX 6500 XT 的真机上 `1002:743F` 匹配和 AT02 离屏渲染**尚未测试**。
3. **`CleanRoomDiag.kext` 编译、链接与签名通过**：`x86_64`，可执行文件大小 `52,720` 字节，SHA256 `7DA108652CF80F0AD08BE8C1F7542FD3E330A01CC360803FEFA9E7DBD0457BD9`，含 `_CodeSignature/CodeResources`。
4. **SHA256 产物清单与源码清单**：CI 自动执行 `build/verify-manifest.py` 校验 `manifest.json` 通过。

## 产物包信息

- GitHub Actions 原始 artifact：`id=18241670500`，名称 `rx6500xt-intel-x86_64`，zip 大小 `29,838` 字节，SHA256 `25c2b9e4ba2948cb30046f46a0338e2c2618ec98cc3d29e9712ecc365e4a236c`。
- 包内文件：`metal_probe`、`collect-baseline.sh`、`manifest.json`、`selftest.log`、`CleanRoomDiag.kext.zip`。

## 重要门禁说明（`TargetMacOSBuild`）

- CI 默认用 `TARGET_MACOS_BUILD=24H350` 写入 kext 的 `Info.plist` 作为示例门禁；而 CI runner 本身实测 build 是 `24H241`（15.8.3），这恰好验证了 kext 的“系统 build 不匹配就拒绝加载”保护逻辑设计有必要存在。
- 在目标机安装 macOS Sequoia 15.8.5 后，必须先在目标机运行 `sysctl -n kern.osversion` 读取真实 build 字符串，再用 GitHub Actions 的 `Run workflow`（或 API `workflow_dispatch`）输入该真实 `target_macos_build` 重跑一次构建，下载与真机 build 精确一致的 `CleanRoomDiag.kext`。`metal_probe` 不受 build 门禁影响，可直接使用。

## 当前级别结论

- 工具源码编译状态：由“待编译”更新为 **已在 `macos-15-intel` CI 编译通过（commit `6b47fa96e4`）**。
- 真机目标卡级别：**未达 A**（尚未在装有 RX 6500 XT 且安装 macOS 的目标机上运行 AT01/AT02/AT03）。

## 排错过程记录（供回溯）

- Run #1：修 `metal_probe.m` 中 `NSDataGetTypeID/NSNumberGetTypeID` -> `CFDataGetTypeID/CFNumberGetTypeID`；`IOObjectCopyClass` 改 `IOObjectGetClass`；block 内 `i` 加 `__block`；修正 `printf` 中误用的 `%@` 格式符。
- Run #2：确认 `metal_probe` 编译与退出码 2 自测通过；修 kext libkern 头文件路径为 `<libkern/c++/OSData.h|OSNumber.h|OSString.h>` 与 `<libkern/sysctl.h>`。
- Run #3 / #4：Run #3 排队 5 分钟以上未分配 runner，取消后手动触发 Run #4；Run #4 编译发现 `super` 别名未定义，改为显式 `IOService::` 基类调用。
- Run #5：全部编译、链接、签名、manifest 校验与自测通过。
