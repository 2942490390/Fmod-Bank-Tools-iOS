# iOS 构建与打包指南（Linux 交叉 / macOS Xcode）

本仓库支持两条构建路径：

1. **Linux 交叉编译 + ad-hoc 签名（本次实际产出路径）**：clang + ld64.lld + Qt 6.5.3 for iOS + iPhoneOS16.5 SDK + FMOD 2.01.09 iOS 静态库，由 `scripts/build_ios_linux.sh` 与 `scripts/package_ipa_linux.sh` 产出 `dist/FmodBankTools-0.0.1.ipa`（ad-hoc 签名，见第 0 节）；
2. **macOS + Xcode 正式签名（推荐用于正式安装/发布）**：`scripts/build_ios.sh` + `scripts/package_ipa.sh`（第 1~5 节）。

当前交付已生成 IPA：`dist/FmodBankTools-0.0.1.ipa`。Linux 环境没有 Apple 证书，IPA 为 ad-hoc 签名，普通设备需用 AltStore/Sideloadly 等以个人 Apple ID 重签名后安装（第 9 节）。

## 0. Linux 交叉编译与打包（本次已实际产出 IPA）

### 0.1 需要准备的组件

| 组件 | 用途 | 来源 / 说明 |
|---|---|---|
| clang + lld（含 `ld64.lld`） | 交叉编译 arm64 iOS Mach-O | Ubuntu 24.04 `clang-18`、`lld-18` |
| CMake 3.21+ / Ninja | 构建系统 | `cmake`、`ninja-build` |
| iPhoneOS SDK | 系统头文件、框架 `.tbd` | theos/sdks 的 `iPhoneOS16.5.sdk`（或任何 iOS 15+ SDK） |
| Qt 6.5.3 for iOS | 目标平台 Qt 静态库 | Qt 官方预编译包 `qt.qt6.653.ios`（解压得到 `6.5.3/ios`） |
| Qt 6.5.3 主机工具 | moc/rcc/qmlcachegen 等 | Qt 同版本 `gcc_64`（`6.5.3/gcc_64`） |
| ICU 56 运行库 | Qt 主机工具依赖 `libicu*.so.56` | conda-forge `icu-56.1`，解压 `libicu*.so.56*` 到如 `/opt/icu56/lib` |
| FMOD 2.01.09 iOS 库 | `libfmod_iphoneos.a` | `fmod-repo` 仓库 `IOS/api/core/lib/libfmod_iphoneos.a`（或 FMOD 官方 iOS 包） |
| zsign（可选） | ad-hoc 签名 IPA | `https://github.com/zhlynn/zsign`，Linux 下 `cd build/linux && make` |

### 0.2 构建与打包命令

```bash
# 交叉编译（生成 build-ios-linux/FmodBankTools.app）
./scripts/build_ios_linux.sh \
  --sdk      /path/iPhoneOS16.5.sdk \
  --qt-ios   /path/Qt/6.5.3/ios \
  --qt-host  /path/Qt/6.5.3/gcc_64 \
  --fmod-lib /path/libfmod_iphoneos.a \
  --icu-dir  /opt/icu56/lib

# ad-hoc 签名并打包（生成 dist/FmodBankTools-0.0.1.ipa）
./scripts/package_ipa_linux.sh \
  --app build-ios-linux/FmodBankTools.app \
  --zsign /path/to/zsign \
  --out-dir dist
```

脚本自动完成的关键配置（`scripts/build_ios_linux.sh` 内）：

- 生成 clang 包装器：`-target arm64-apple-ios15.0 -fuse-ld=lld`；
- `-DCMAKE_SYSTEM_NAME=iOS -DCMAKE_OSX_SYSROOT=<SDK> -DCMAKE_OSX_ARCHITECTURES=arm64 -DCMAKE_OSX_DEPLOYMENT_TARGET=15.0`；
- `-DCMAKE_FIND_ROOT_PATH=<SDK>` + `MODE_LIBRARY=ONLY` + `MODE_INCLUDE=ONLY` + `MODE_PACKAGE=BOTH`，避免误用宿主 Linux 库；
- 显式指定 `GLESv2_LIBRARY=<SDK>/System/Library/Frameworks/OpenGLES.framework/OpenGLES.tbd` 与头文件目录；
- `-DCMAKE_PREFIX_PATH=<Qt iOS>`、`-DQT_HOST_PATH=<Qt gcc_64>`、`-DFMOD_CORE_LIB=<libfmod_iphoneos.a>`；
- Linux 主机自动编入 `platform/ios/ios_compat.cpp`（提供 `___isPlatformVersionAtLeast`）。

### 0.3 本次产物

- `dist/FmodBankTools-0.0.1.ipa`（14,092,872 字节；内含签名后 43,497,824 字节 / 签名前 42,916,184 字节 arm64 Mach-O，`platform ios / minos 15.0`；含 5 个与关于页一致的尺寸应用图标、19 个扁平 QML、无 QuickEffects 依赖、安全区与系统深浅色适配、Bank 勾选删除、后台保活与多 FSB 大 bank 提取修复）
- 文件权限：可执行 755，资源 644；含 `_CodeSignature/CodeResources`；
- Info.plist：`CFBundleIdentifier=com.wouldymods.fmodbanktools`、`MinimumOSVersion=15.0`、`UIDeviceFamily=[1,2]`、`UIFileSharingEnabled=true` 等。

安装方式与限制见第 9 节。

## 1. 前置条件清单

| # | 项目 | 要求 | 校验命令 / 获取方式 |
|---|---|---|---|
| 1 | macOS | 14 或更高 | `sw_vers` |
| 2 | Xcode | 15 或更高（含 Command Line Tools，已登录 Apple ID） | `xcodebuild -version`；`sudo xcode-select -switch /Applications/Xcode.app/Contents/Developer` |
| 3 | CMake | 3.21+ | `cmake --version`（`brew install cmake`） |
| 4 | Qt for iOS | 6.5+；在线安装器勾选 **iOS** 与 **macOS** 组件 | 目录形如 `~/Qt/6.5.3/ios/bin/qt-cmake`、`~/Qt/6.5.3/macos` |
| 5 | FMOD Engine iOS SDK | 与 `include/`（2.01.09）匹配的 iOS 版本；需包含 `libfmod_iphoneos.a`（模拟器为 `libfmod_iphonesimulator.a`） | https://www.fmod.com/download → FMOD Engine → iOS；解压后形如 `<SDK>/api/core/lib/libfmod_iphoneos.a` |
| 6 | FSBank 静态库（可选） | 官方 iOS 包无 `libfsbank_iphoneos.a`；缺失时自动启用内置 `core/fsbank_shim.cpp`（PCM16 输出，见第 5 节与 `docs/05` L16） | `find <SDK> -name 'libfsbank*'`；若自备 arm64 官方库可用 `-DFMOD_FSBANK_LIB=` 指定 |
| 7 | 签名 | Apple ID（免费或付费）+ Team ID（10 位）；真机安装需设备已加入自动签名 | `security find-identity -v -p codesigning`；Xcode → Settings → Accounts |
| 8 | 设备 | 至少一台 arm64 iOS 15+ 真机（推荐），或 iOS 模拟器 | `xcrun devicectl list devices` / `xcrun simctl list devices available` |

确认 FMOD 库架构：

```bash
lipo -archs "<SDK>/api/core/lib/libfmod_iphoneos.a"        # 期望：arm64（或 arm64 arm64e）
file "<SDK>/api/core/lib/libfmod_iphoneos.a"               # 期望：ar archive（非 Windows .lib/COFF），导出 _FMOD5_* 与 _FMOD_*
```

## 2. 先跑 host 单元测试（可选，验证 core 逻辑）

可在任意已装 Qt 6 Core/Test 的 Linux/macOS 上执行：

```bash
cmake -S . -B build-host -G Ninja -DCMAKE_BUILD_TYPE=Debug
cmake --build build-host
ctest --test-dir build-host --output-on-failure
# 或直接：./build-host/tests/fmodbank_tests
```

期望输出：`Totals: 32 passed, 0 failed, 0 skipped`。

## 3. 构建 iOS App（生成 Xcode 工程并编译）

```bash
cd <本仓库根目录>

export QT_ROOT="$HOME/Qt/6.5.3"                 # 实际 Qt 版本目录
export FMOD_SDK_DIR="$HOME/Downloads/fmodstudioapi11020ios"   # 含 api/core/lib 的目录
export DEVELOPMENT_TEAM="ABCDE12345"            # 你的 Apple Team ID
export BUNDLE_ID="com.yourcompany.fmodbanktools"  # 可改，需与描述文件匹配

./scripts/build_ios.sh --team "$DEVELOPMENT_TEAM" --fmod-sdk "$FMOD_SDK_DIR"
```

脚本行为：
1. 调用 `"$QT_ROOT/ios/bin/qt-cmake" -G Xcode` 生成 `build-ios/FmodBankTools.xcodeproj`（自动附带 `-DQT_HOST_PATH=$QT_ROOT/macos`、`-DCMAKE_OSX_SYSROOT=iphoneos`、`-DCMAKE_OSX_ARCHITECTURES=arm64`、`-DCMAKE_OSX_DEPLOYMENT_TARGET=15.0`）；
2. 用 `xcodebuild -allowProvisioningUpdates` 编译 Release。

产物：

```
build-ios/FmodBankTools.xcodeproj
build-ios/DerivedData/Build/Products/Release-iphoneos/FmodBankTools.app
```

常用变体：

```bash
# 仅生成 Xcode 工程，自行用 Xcode 打开
./scripts/build_ios.sh --configure-only --fmod-sdk "$FMOD_SDK_DIR"

# 不签名编译检查（无需 Team，不可安装）
./scripts/build_ios.sh --no-sign --fmod-sdk "$FMOD_SDK_DIR"

# iOS 模拟器（需 FMOD 的 libfmod_iphonesimulator.a / libfsbank_iphonesimulator.a）
./scripts/build_ios.sh --simulator --team "$DEVELOPMENT_TEAM" --fmod-sdk "$FMOD_SDK_DIR"

# 直接指定库文件（SDK 目录结构不标准时）
FMOD_CORE_LIB=/path/libfmod_iphoneos.a FMOD_FSBANK_LIB=/path/libfsbank_iphoneos.a \
  ./scripts/build_ios.sh --team "$DEVELOPMENT_TEAM"
```

## 4. 打包 IPA

```bash
./scripts/package_ipa.sh --team "$DEVELOPMENT_TEAM" --method development
# 可选：--method ad-hoc | app-store-connect（Xcode <15.3 自动换为 app-store）
```

脚本行为：
1. `xcodebuild archive` → `build-ios/FmodBankTools.xcarchive`；
2. 动态生成 `build-ios/ExportOptions.plist`（`method`、`teamID`、`signingStyle=automatic`）；
3. `xcodebuild -exportArchive` → `build-ios/export/`；
4. 拷贝并重命名为 `dist/FmodBankTools-0.0.1.ipa`，并用 `unzip -l` 校验 `Payload/FmodBankTools.app/FmodBankTools` 存在。

产物：

```
dist/FmodBankTools-0.0.1.ipa
```

### Xcode GUI 备选步骤

1. `open build-ios/FmodBankTools.xcodeproj`；
2. 选中 `FmodBankTools` target → Signing & Capabilities → 勾选 *Automatically manage signing*，选择 Team，确认 Bundle Identifier；
3. 顶部设备选择真机 → Run（⌘R）；
4. 菜单 Product → Archive → Organizer → Distribute App → **Development**（或 Ad Hoc / App Store Connect）→ Export 得到 `.ipa`。

## 5. 安装到真机并启动

```bash
# 方式 A：devicectl（Xcode 15+）
xcrun devicectl list devices
xcrun devicectl device install app --device <UDID> \
  "build-ios/FmodBankTools.xcarchive/Products/Applications/FmodBankTools.app"
xcrun devicectl device process launch --device <UDID> com.yourcompany.fmodbanktools

# 方式 B：ios-deploy（brew install ios-deploy）
ios-deploy --bundle "build-ios/FmodBankTools.xcarchive/Products/Applications/FmodBankTools.app"

# 方式 C：Xcode → Window → Devices and Simulators → 选设备 → 把 .ipa 拖入 Installed Apps
```

首次安装若提示“未受信任的开发者”：设置 → 通用 → VPN与设备管理 → 信任你的开发者证书。

安装后按 `docs/03-测试用例与执行记录.md` 第 3 节执行 TD-01 ~ TD-18。

## 6. 排障表

| 现象 | 根因 | 处理 |
|---|---|---|
| CMake 报 `找不到 FMOD iOS 核心库` | 未传 `--fmod-sdk` / 目录结构不符 | 确认目录含 `api/core/lib/libfmod_iphoneos.a`；或显式传 `--fmod-sdk`、`FMOD_CORE_LIB` |
| 重建日志出现 `iOS has no official FSBank library ... PCM16` | iOS 官方包无 `libfsbank_iphoneos.a`，已自动使用内置兼容层 | 正常行为：输出未压缩 PCM16 FSB5（可被 FMOD 加载，体积更大）。如需 Vorbis/FADPCM 需在桌面构建，或用 `-DFMOD_FSBANK_LIB=` 指定自备的 arm64 官方库 |
| 链接错误 `Undefined symbols: _FMOD_System_Create` 等 | 架构不匹配或库未链接 | `lipo -archs` 确认 arm64；检查 SDK 版本与 `include/` 头文件一致（2.01.09） |
| 运行报 `FMOD_ERR_HEADER_MISMATCH` / 版本错误 | 头文件与库版本不一致 | 使用 FMOD 2.01.09 库匹配本仓库 `include/`（2.01.09） |
| `xcodebuild` 报签名/描述文件错误（`No profiles for ... were found`） | Team / Bundle ID / 设备未登记 | 填正确 `--team`；在 Xcode 打开工程让 Automatic Signing 生成 profile；确认设备已信任此电脑并联网 |
| `xcodebuild` 报 `requires a development team` | 未传 Team | `--team <TEAM_ID>` 或环境变量 `DEVELOPMENT_TEAM` |
| 模拟器运行崩溃 / 找不到 arm64 符号 | 链了真机库或 Intel Mac 架构不匹配 | 用 `--simulator` 走 `*_iphonesimulator.a`；Apple Silicon 上默认 arm64 |
| `qt-cmake: command not found` | Qt 未安装 iOS 组件 | Qt 在线安装器补装 **iOS** 与 **macOS** 组件；用 `--qt-root` 指定 `~/Qt/6.5.3` |
| QML 启动白屏 / `module "FmodBankTools" is not installed` | QML 模块名/资源路径异常 | 确认脚本未改动 `qt_add_qml_module` 段；重新 `--clean` 配置；查看 Xcode 控制台 Qt 输出 |
| 设备上点击导入无反应 | 顶层 `UIViewController` 获取失败 | 查看设备日志 `[FmodBankTools]`；确认在 App 前台调用（文件选择器需从 top VC 弹出） |
| 构建报 bitcode 相关错误 | Xcode 16 已移除 bitcode | 工程已设置 `ENABLE_BITCODE=NO`；FMOD 静态库不含 bitcode 属正常 |

## 7. 本次 Linux 交叉构建说明与已知限制

本次交付在 Linux x86_64 沙箱中完成了完整的交叉编译与打包：

- 工具链：clang 18.1.3（`-target arm64-apple-ios15.0 -fuse-ld=lld`，ld64.lld）、CMake 3.28.3、Ninja；
- 目标 SDK：`iPhoneOS16.5.sdk`（theos/sdks 公开镜像，`LC_BUILD_VERSION` 报告 sdk 16.4、minos 15.0）；
- Qt：6.5.3 for iOS 静态库（QtCore/Gui/Qml/Quick/QuickControls2 等）+ 6.5.3 Linux 主机工具（需 `/opt/icu56/lib` 的 ICU 56 运行库）；
- FMOD：2.01.09 iOS `libfmod_iphoneos.a`（`fmod-repo` 分发），头文件已升级到 2.01.09；
- FSBank：iOS 官方包无静态库 → 使用内置 `core/fsbank_shim.cpp`（PCM16 FSB5 输出、官方加密算法、进度队列），并在重建日志显式提示；
- 签名：zsign 1.1.3 ad-hoc 签名（`LC_CODE_SIGNATURE` + `_CodeSignature/CodeResources`）。

产出 IPA 的验证记录见 `docs/03` 2.3 节。仍需真实设备验证的项目（TD-01~TD-18、真实 QML 渲染、真机 FSBank 闭环）尚未执行；Apple 正式签名需在 macOS 上按第 1~5 节执行。

## 8. 文件权限与沙盒映射（供排查用）

| 路径 | 用途 | 是否可被「文件」App 看到 |
|---|---|---|
| `Documents/bank/` | 导入的 `.bank`；`password.txt`、`<Bank>.txt` | 是 |
| `Documents/wav/<Bank>[n]/` | 提取出的 wav 与 `<Bank>[n].txt` | 是 |
| `Documents/build/` | 重建输出的 `.bank` | 是 |
| `Documents/fsb/` | 中间 FSB（可清理） | 是 |
| `Documents/fsbcache/` | FSBank 编码缓存（可清理） | 是 |
| `Documents/config.ini` | 重建选项持久化（仅 `[Options]`） | 是（可删，自动回默认值） |

## 9. 安装本次 Linux 产出的 IPA（ad-hoc 签名）

Linux 环境没有 Apple 开发者证书与描述文件，`dist/FmodBankTools-0.0.1.ipa` 为 **ad-hoc 签名**（无 Team ID）。它不能像正式签名包那样在未越狱设备上直接点击安装：

| 设备/环境 | 安装方式 |
|---|---|
| 越狱设备（已装 AppSync/AFC2 等）或 TrollStore | 直接安装该 IPA（TrollStore → 打开 IPA；或 Filza 打开后安装） |
| 普通设备（iOS 15+） | 使用 AltStore / Sideloadly / 爱思助手等“自签”工具，登录自己的 Apple ID 对该 IPA 重签名后安装；免费账号有效期 7 天，需每 7 天续签（AltStore 可自动续签） |
| 有 Mac 与 Xcode | 用 `scripts/build_ios.sh --team <TEAM_ID> --fmod-sdk <SDK>` + `scripts/package_ipa.sh --team <TEAM_ID>` 走 Apple 正式签名后导出 IPA，可直接用 Xcode Devices 或 Apple Configurator 安装 |
| 模拟器 | 需用模拟器版 FMOD 库（`libfmod_iphonesimulator.a`）重新构建；当前 IPA 仅 arm64 真机 |

重签名后首次启动若提示“未受信任的企业级开发者/开发者”，前往 设置 → 通用 → VPN与设备管理 信任对应证书。安装后按 `docs/03` 第 3 节执行 TD-01~TD-18。

