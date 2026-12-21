# Fmod Bank Tools — iOS 版

> 版本：**v0.0.1**（应用版本 `0.0.1`）
> 基于桌面开源项目 [Wouldubeinta/Fmod-Bank-Tools](https://github.com/Wouldubeinta/Fmod-Bank-Tools)（`master` @ `2.2.4.32`）移植。

Fmod Bank Tools 是一个处理 FMOD Sound Bank（`.bank`）的工具：把 `.bank` 中内嵌的音频提取为 `.wav`，并在替换 wav 后重新打包为 `.bank`。原版是 Windows 上的 Qt Widgets 桌面程序；本仓库是它在 iOS 上的原生 Qt Quick 版本。

iOS 版保留了原版「提取 .bank」与「重建 .bank」两项核心功能，以及加密 bank 的密码文件解密/再加密规则；移除了依赖 `fsbext` 与 Cheat Engine 的桌面「密码查找」流程（iOS 无法实现，界面中有明确说明），并增加了勾选删除本地 Bank、跟随系统浅色/深色外观、iOS 安全区与多视口适配等移动端功能。

## 与桌面原版的功能对照

| 原版功能 | iOS 版 | 说明 |
|---|---|---|
| 从 `.bank` 中提取音频为 `.wav` | ✅ 支持 | 输出标准 44 字节头 **PCM16 WAV**；FMOD 2.01.09 解码出的 Vorbis 32-bit float、PCM8/24/32 会自动转换为 16-bit PCM，避免失真 |
| 用替换后的 `.wav` 重建 `.bank` | ✅ 支持 | 支持 Vorbis / PCM / FADPCM 选项、质量/线程滑块及 FSBank 选项；iOS 无官方 FSBank 库时由内置兼容层输出 **PCM16 FSB5**，界面与日志会明确提示 |
| 加密 bank 的密码文件（`<Bank>.txt` / `password.txt`）解密 | ✅ 支持 | 规则与原版一致（读取第一行；同名 `<Bank>.txt` 优先于全局 `password.txt`） |
| 重建时按同一密码重新加密 | ✅ 支持 | 存在对应密码文件时，重建产物使用相同密码加密 |
| 密码查找（`fsbext` + Cheat Engine） | ❌ 不支持 | Cheat Engine 无 iOS 版，且 iOS 沙盒禁止 App 读取其它进程内存；密码页顶部有提示，并提供手动输入或导入 `.txt` 密码 |
| 自定义输入/输出/缓存目录 | ❌ 不支持 | iOS 固定使用应用沙盒 `Documents`（在「文件」App 中可见） |
| 桌面命令行/批处理 | ❌ 不提供 | 所有操作在 App 界面内完成 |
| 勾选 / 全选删除已导入 Bank | ✅ iOS 新增 | 同步永久删除本地 `Documents/bank/` 下对应 `.bank` 文件 |
| 跟随系统浅色/深色外观 | ✅ iOS 新增 | 自动切换配色与状态栏明暗 |

## 使用方法

### 1. 导入 `.bank`

- 在「提取」页点击「从文件导入 .bank」，从系统「文件」App 选择 `.bank` 文件，复制到应用沙盒 `Documents/bank/`。
- 也可以在「文件」App → 我的 iPhone → **Fmod Bank Tools** → `bank` 中直接放入文件。
- `Master.bank`、`Master.strings.bank` 通常不含音频，可忽略或删除。

### 2. 提取 `.bank` 为 `.wav`

1. 在「提取」页确认「已导入的 Bank」列表。
2. 点击「开始提取」。
3. 产物位于 `Documents/wav/<Bank>[n]/`：
   - 每个子声音导出一个 `<名称>.wav`；
   - 同目录生成 `<Bank>[n].txt`，列出该 FSB 内的 wav 文件名。
4. 提取过程中可在页面下方「运行日志」查看进度与每个文件的解码方式。

> 提取可选中的 `.bank` 仅限 `Documents/bank/` 目录下的文件；如需清理，可在「已导入的 Bank」中勾选文件后点击「删除所选」。

### 3. 替换 wav 并重建 `.bank`

1. 先完成一次提取。
2. 用新的 wav 替换原 wav：
   - 在「文件」App 中直接替换 `Documents/wav/<Bank>[n]/` 内的同名 wav；或
   - 在「重建」页选择 WAV 分组（`<Bank>[n]`）后点击「导入 .wav」，覆盖到指定分组。
3. 替换的 wav 需满足与原文件一致的格式/采样率/声道，且**时长不能超过原音频**（本应用不会自动重采样或裁剪）。
4. 在「重建选项」中选择编码格式、质量、编码线程及其他选项，点击「开始重建」。
5. 重建产物输出到 `Documents/build/<Bank>.bank`，可点击「导出重建的 Bank…」通过系统分享面板导出。

> **关于编码格式**：iOS 版 FMOD SDK 不包含官方 FSBank 库，应用内置的兼容层目前统一输出未压缩 **PCM16 FSB5**（无论界面选择 Vorbis、PCM 还是 FADPCM）。产物可被 FMOD 正常加载，但体积会更大；「重建选项」中有提示说明，重建日志也会记录实际输出格式。

### 4. 加密 Bank 与密码文件

- 加密判定与原版一致：检查 bank 中第一个 FSB 的魔数是否为明文 `FSB5`。
- 密码文件放置于 `Documents/bank/`：
  - `<Bank>.txt`（如 `Weapons.bank` 对应 `Weapons.txt`）：仅对该 bank 生效；
  - `password.txt`：对所有未单独提供密码文件的 bank 生效；
  - 只读取文件**第一行**作为密码；空密码文件会报错。
- 在「密码」页可以：
  - 选择作用范围（全局或某个 Bank）；
  - 手动输入密码并保存，或从 `.txt` 导入密码；
  - 查看并清除已有密码文件。
- 重建时若存在对应密码文件，产物会使用相同密码重新加密。

> 桌面原版通过 `fsbext` 命令行配合 Cheat Engine 扫描游戏进程内存来查找密码；iOS 没有 Cheat Engine，且系统沙盒不允许读取其它进程内存，因此该流程在 iOS 版中不提供。

### 5. 删除已导入的 Bank

「提取」页的「已导入的 Bank」列表支持多选管理：

- 点击每行左侧复选框逐项勾选；
- 点击「全选 / 取消全选」批量选择；
- 点击「删除所选 (N)」并在确认弹窗中确认；
- 所选 `.bank` 文件会从本地 `Documents/bank/` **永久删除**，同时从已导入列表移除。

### 6. 界面与显示

- 扁平化 iOS 风格：纯色卡片、1px 描边，无阴影；
- 顶部不显示重复标题栏，底部为贴底的标准标签栏（安全区自适应）；
- 自动跟随系统浅色 / 深色外观；
- 页面可滚动，支持竖屏与横屏。

| 浅色（四页） | 深色（四页） |
|---|---|
| ![浅色界面](docs/screenshots/v001_ui_montage_light.png) | ![深色界面](docs/screenshots/v001_ui_montage_dark.png) |

## 与原版一致的规则

- **目录结构**：`bank/` 为输入 bank，`wav/` 为提取输出，`build/` 为重建输出；另保留 `fsb/` 作为拆出的中间 FSB 目录。
- **wav 列表**：每个 FSB 对应一个 `<Bank>[n].txt`，重建时按该列表的顺序与文件名打包。
- **wav 约束**：同一 FSB 的 wav 采样率、声道、格式需一致；单个 wav 时长不能超过原音频。
- **加密规则**：同名 `<Bank>.txt` 优先于全局 `password.txt`；只读取第一行；重建时若存在对应密码文件则重新加密。

## 已知限制

- 不支持桌面版的密码查找（`fsbext` + Cheat Engine）。
- 不使用原版 `config.ini` 中的自定义目录段，固定使用应用沙盒 `Documents`；仅保留编码选项配置。
- iOS 重建输出为未压缩 PCM16 FSB5（内置 FSBank 兼容层），体积大于原版 Vorbis 输出。
- 提取/重建为 CPU 密集任务；任务期间会禁用自动锁屏并启用后台保活（后台任务 + 静音音频会话），切换「文件」App 或锁屏后可继续执行，任务结束后自动停止保活。
- 对解码后内存超过 384 MiB 的压缩 FSB（如大型 Vorbis bank）自动改用流式解码，内存占用大幅降低，但耗时相应延长（257 MB `Common.streams.bank` 约 2–3 分钟）。
- 单个 WAV 解码后超过 4 GiB（RIFF 32 位限制）或设备存储空间不足时，对应文件会报错跳过，不会写出损坏文件。
- 真机行为与性能（真机 Metal 渲染、超大 bank 长时间提取等）仍需在真实设备上进一步验证。
- 当前 IPA 为 Linux 环境构建的 ad-hoc 签名包：越狱设备 / TrollStore 可直接安装；普通设备需用 AltStore、Sideloadly 等以个人 Apple ID 重签名，或在 macOS 上使用 Xcode 正式签名。

## 构建与测试

### Linux 交叉编译（当前发布方式）

需要：iPhoneOS SDK（如 `iPhoneOS16.5.sdk`）、Qt 6.5.3 for iOS 静态库、Qt 6.5.3 主机工具、FMOD 2.01.09 iOS `libfmod_iphoneos.a`、clang + lld、ICU 56；可选 zsign（ad-hoc 签名）。

```bash
./scripts/build_ios_linux.sh \
  --sdk /path/iPhoneOS16.5.sdk \
  --qt-ios /path/qt/6.5.3/ios \
  --qt-host /path/qt-host/6.5.3/gcc_64 \
  --fmod-lib /path/libfmod_iphoneos.a \
  --icu-dir /opt/icu56/lib

./scripts/package_ipa_linux.sh --app build-ios-linux/FmodBankTools.app \
  --zsign /path/to/zsign --out-dir dist
```

产物：`dist/FmodBankTools-0.0.1.ipa`。

### macOS + Xcode（正式签名）

```bash
export QT_ROOT="$HOME/Qt/6.5.3"
export FMOD_SDK_DIR="/path/to/fmod-ios-sdk"
export DEVELOPMENT_TEAM="XXXXXXXXXX"
./scripts/make_ipa.sh "$DEVELOPMENT_TEAM" "$FMOD_SDK_DIR" --method development
```

### 主机单元测试（Qt 6 Core + Test）

```bash
cmake -S . -B build-host -G Ninja && cmake --build build-host && ./build-host/tests/fmodbank_tests
```

## 目录结构

```
Fmod-Bank-Tools-iOS/
├── CMakeLists.txt          # iOS App 与 QML 模块
├── cmake/FmodIOS.cmake     # FMOD iOS 库定位与 FSBank 兼容层回退
├── core/                   # bank 拆分、FSB 提取、重建、FSBank 兼容层、文件与路径工具
├── platform/ios/           # 文件选择/分享、安全区、系统深浅色、防锁屏桥接
├── app/                    # 应用入口与 BankController
├── ui/                     # Qt Quick 界面（19 个 QML）
├── ios/                    # Info.plist 模板与应用图标
├── include/                # FMOD 2.01.09 头文件
├── tests/                  # fake FMOD/FSBank 与 QtTest 单元测试
├── scripts/                # 构建与打包脚本
└── docs/                   # 详细文档与截图
```

## 详细文档

| 文档 | 内容 |
|---|---|
| [`docs/01-移植评估与依赖清单.md`](docs/01-移植评估与依赖清单.md) | 原版源码梳理、依赖与移植映射 |
| [`docs/02-功能矩阵与裁剪说明.md`](docs/02-功能矩阵与裁剪说明.md) | 功能矩阵与裁剪说明 |
| [`docs/03-测试用例与执行记录.md`](docs/03-测试用例与执行记录.md) | 单元测试、构建与验证记录、真机测试清单 |
| [`docs/04-bug清单与修复记录.md`](docs/04-bug清单与修复记录.md) | 缺陷分析与修复记录 |
| [`docs/05-已知限制.md`](docs/05-已知限制.md) | 已知限制清单 |
| [`docs/06-iOS构建与打包指南.md`](docs/06-iOS构建与打包指南.md) | 构建、打包、安装与排障 |

## 许可与致谢

- 原项目：[Wouldubeinta/Fmod-Bank-Tools](https://github.com/Wouldubeinta/Fmod-Bank-Tools)，MIT License（见 `LICENSE`）。
- FMOD Engine / FSBank 归 Firelight Technologies 所有，使用需遵守其许可协议（见 `FMOD_LICENSE.TXT`）。本仓库不包含 FMOD 二进制文件，构建时需自行提供官方 FMOD iOS SDK。
- 本 iOS 版仅链接 FMOD 官方 iOS SDK 静态库，不包含绕过许可的修改。
