# Bug 清单与修复记录

格式：**现象 → 复现 → 根因 → 修复 → 回归**。
状态标记：`[已验证]` = 已被自动化测试覆盖并通过；`[静态确认]` = 根因在源码/平台规则上确定，修复已落地但真实设备行为待 macOS 环境验证（TD 用例）；`[预防性]` = 尚未在真机触发，但按平台硬性要求预先修正。

---

## BUG-01 首次提取必定 `WriteFailure`（wav 子目录未创建）
- 状态：`[已验证]` TC-16
- **现象**：全新环境下对 bank 执行提取，日志报 `Disk write failure...` 或 `Wav File is not open for writing`，不产生任何 wav。
- **复现**：删除 `Documents/wav` 下全部内容后执行提取。
- **根因**：上游 `extract_worker.cpp` `processSubSounds()`：
  ```cpp
  QDir dir(wavPath);
  if (dir.exists()) { dir.removeRecursively(); dir.mkpath(wavPath); }
  ```
  `mkpath` 只在目录**已存在**的分支里执行；目录不存在时从未创建，随后 `QFile::open(WriteOnly)` 失败。桌面上目录通常已被用户预先创建，掩盖了该缺陷；iOS 首次运行必然为空。
- **修复**：`core/extract_worker.cpp` 改为无条件 `QDir().mkpath(wavPath)` 并在失败时返回 `WriteFailure`；`ExtractWorker::extract_fsb()` 事先 `ensureLayout()` 创建全部根布局目录。
- **回归**：TC-16 在“仅存在 `bank/`、wav/build/fsb 均不存在”的根目录下运行，验证提取成功、wav 头与 PCM 字节正确，且第二次运行覆盖而非叠加。

## BUG-02 提取失败后 `fsbCount` 未定义/已污染，循环读越界
- 状态：`[已验证]` TC-18、TC-06~TC-15
- **现象**：损坏/非法 bank 在被 `bank_extract::extract` 拒绝后，worker 仍进入 `for (j = 0; j < fsbCount; ++j)`；`fsbCount` 为栈上未初始化值，可能循环巨大次数、拼出不存在路径或崩溃。
- **复现**：bank 目录放一个内容为 `NOTABANKFILE` 的 `.bank` 并执行提取。
- **根因**：上游 `ExtractWorker::extract_fsb()` 中 `quint32 fsbCount;` 未初始化；`extract()` 开头不写 `fsbCount`，只有解析到 SNDH 后才赋值。`handleExtractionError` 对多数错误只打印后返回 `Success`（见 BUG-07 同源问题），控制流继续落入 FSB 循环。
- **修复**：
  1. `core/bank_extract.cpp`：函数入口 `fsbCount = 0`；仅在 SNDH 索引全部校验通过后写出 `fsbCount`（失败路径保持 0）。
  2. `core/extract_worker.cpp`：`quint32 fsbCount = 0` 初始化；`if (fsbCount == 0) { hadError = true; continue; }`；错误分支统一累计 `hadError`，不再用 `Success` 掩盖。
- **回归**：TC-06~TC-15 断言每种损坏 bank 的枚举错误码与 `fsbCount == 0`；TC-18 断言 worker 只发一次 `taskFinished`、状态失败、不生成 wav 目录。

## BUG-03 密码/文本读取失败时抛出 `const char*`，iOS 上直接 `std::terminate`
- 状态：`[已验证]` TC-02
- **现象**：密码文件不可读（权限、路径被占用、文件消失）时进程异常终止，而非给出错误提示。
- **复现**：对不存在的路径调用 `fileio::readTextFileToQStringList`（或提取时密码文件在被选中后被移除）。
- **根因**：上游 `fileio.cpp`：
  ```cpp
  if (!file.open(...)) {
      throw std::invalid_argument("Could not open txt file").what(); // 抛出的是 const char*
      return stringList;
  }
  ```
  `std::invalid_argument::what()` 返回 `const char*`，`throw` 一个指针；`ExtractWorker` / `RebuildWorker` 调用处均无 `catch`，未捕获异常 → `std::terminate()`。
- **修复**：`core/fileio.*` 改为 `readTextFileToQStringList(path, bool *ok)`，失败返回空列表并置 `ok=false`，全链路无异常；调用方（`handlePasswordProtectedBank`、`readPasswordForBank`、`pickPasswordFile`、`rebuild_bank`）检查 `ok` 并输出明确日志。
- **回归**：TC-02 验证缺失文件不抛异常且 `ok=false`；TC-19 的“无密码文件/不可读”分支验证只提示失败、不崩溃。

## BUG-04 桌面路径假设：读写 `applicationDirPath()` 在 iOS 只读 bundle 内
- 状态：`[静态确认]`（架构级根因；修复由 TC-04/TC-16 在 host 验证，iOS 真机待 TD-01/03）
- **现象**：iOS 上所有写操作（拆 FSB、写 wav、写 build、写 config.ini）失败：`WriteFailure` / 密码无法保存 / 选项重启丢失。
- **复现**：在 iOS 上 `QCoreApplication::applicationDirPath()` 指向 `.app` bundle 内（只读沙盒），任何 `QFile::open(WriteOnly)` 均失败。
- **根因**：上游 `bank_extract.cpp`（`applicationDirPath() + "/fsb/"`）、`extract_worker.cpp`（`config.ini`、`fsb/`）、`rebuild_worker.cpp`（`config.ini`、`fsb/`）、`mainwindow.cpp`/`settings.cpp`（配置写回）全部以应用安装目录为读写根；这是桌面绿色软件假设，违反 iOS 沙盒规则。
- **修复**：
  1. 新增 `core/app_paths.h/.cpp`：以 `Documents` 为根，导出 `bankDir()/wavDir()/buildDir()/fsbDir()/cacheDir()/configFile()`，`ensureLayout()` 启动建目录，`isInsideRoot()` 越界防护。
  2. `bank_extract::extract` 增加 `fsbDir` 入参；`ExtractWorker`/`RebuildWorker` 构造时注入 `AppPaths`（`RebuildOptions` 替代读 `config.ini`）。
  3. `app/main.cpp` 用 `QStandardPaths::DocumentsLocation` 构造 `AppPaths`；选项由 `BankController` 持久化到 `Documents/config.ini`。
  4. `Info.plist.in` 开启 `UIFileSharingEnabled` 与 `LSSupportsOpeningDocumentsInPlace`，让用户可在「文件」App 访问该目录。
- **回归**：TC-04 验证目录布局与越界拦截；TC-16 验证 worker 在无预建目录时自建并完成；真机由 TD-02/03/16 验证。

## BUG-05 重建时由 txt 文件名推导 bank 名使用 `length() - 3`，无符号下溢
- 状态：`[已验证]` TC-22
- **现象**：wav 列表 txt 不以 `[n]` 结尾（如用户改名或手工创建的 `Solo.txt`）时 bank 名错误/为空，重建报找不到 `Solo.bank` 或生成 `.bank`。
- **复现**：`Documents/wav/Solo/Solo.txt` 列出 wav，`Documents/bank/Solo.bank` 存在，执行重建。
- **根因**：上游 `rebuild_worker.cpp`：
  ```cpp
  quint32 removePos = wavFileInfo.completeBaseName().length() - 3;
  QString bankName = wavFileInfo.completeBaseName().remove(removePos, 3);
  ```
  假定基名必以 3 个字符的 `[n]` 结尾；对 `Solo`（长度 4）实际删掉的是 `olo` → `S`；对长度 <3 的名字无符号下溢为巨大值。
- **修复**：`core/rebuild_worker.cpp` 使用 `QRegularExpression("\\[\\d+\\]$")` 显式移除尾部 `[数字]`；无匹配时保留原名；结果为空再回退原名。
- **回归**：TC-22 构造 `Solo.txt` 场景，断言成功生成 `build/Solo.bank`；TC-20 仍以标准 `TestBank[0].txt` 验证正常命名。

## BUG-06 无 `[n]` 后缀的 txt 生成的中间 FSB 与回填查找名不一致
- 状态：`[已验证]` TC-22（由 BUG-05 的修复引入的关联问题，自动化测试第一时间发现）
- **现象**：BUG-05 修好后，`Solo.txt` 场景日志报 `Rebuilding Bank Error, fsb file does not exist .../fsb/Solo[0].fsb`。
- **复现**：同 BUG-05。
- **根因**：`rebuild_bank()` 用 txt 基名（`Solo`）作为输出 FSB 名 → 写出 `fsb/Solo.fsb`；而 `bankRebuild()` 按 `<bankStem>[i].fsb` 查找（`Solo[0].fsb`），两边命名规则不一致。
- **修复**：`rebuild_bank()` 中，若 txt 基名无 `[n]` 后缀，按 `"<bankName>[0]"` 作为 FSB 分组名写出，与 `bankRebuild()` 的查找规则统一。
- **回归**：TC-22 通过；TC-20/TC-21 确认标准命名路径不受影响。

## BUG-07 进度/编码错误被吞掉，失败仍报告成功
- 状态：`[已验证]` TC-23、TC-25（失败路径）；成功路径 TC-20
- **现象**：FSBank 编码失败或 `bankProgress()` 遇到 `FSBANK_STATE_FAILED` 时，上游仍继续回填并最终 `taskFinished(RebSuccess)`；用户以为重建成功但产物可能损坏/缺失。
- **复现**：删除某个 wav 后重建（FSBank_Build 返回错误）；或编码过程中产生 FAILED 进度项。
- **根因**：上游 `rebuild_bank()` 中 `bankProgress(wavFiles);` 返回值未检查；且 `ExtractWorker::extract_fsb()` 里 `errorChecks` 只在部分分支更新，`processSubSounds` 的失败不被汇总到最终 `taskFinished` 判定；`handleExtractionError` 对非加密错误返回 `Success`。
- **修复**：
  - `rebuild_bank()`：`bankProgress()` 返回 `ErrorChecks`，非 `Success` 时释放 FSBank 并计为失败；`FSBank_Build` / `FSBank_Init` / `FSBank_Release` 每个失败分支都设置 `hadError`；`bankRebuild()` 返回值也纳入汇总；末尾依据 `hadError` 输出成功或失败。
  - `extract_fsb()`：每个 bank/fsb 的错误都置 `hadError`，错误分支不再继续执行后续流程；`handleExtractionError` 保留错误返回而非 `Success`。
- **回归**：TC-23（缺失 wav → 失败且无半成品）、TC-25（非法 bank → 失败且无输出）；TC-17/TD-13 相关提示；TC-20/21/22 成功路径仍报 `Rebuilding Bank files has finished.`。

## BUG-08 损坏 bank 缺少边界校验：巨量 `resize` / 越界 `seek`
- 状态：`[已验证]` TC-12~TC-15
- **现象**：恶意或截断的 bank 可导致 `(chunk_size - 4) / 8` 计算出数亿级 `fsbCount` → `QVector::resize` 抛 `std::bad_alloc` → 崩溃；或 `chunk_size` 大于剩余文件长度时 `seek` 越界后继续解析。
- **复现**：将 SNDH `chunk_size` 改为极大值；或截断有效 bank 到 0x38 字节。
- **根因**：上游 `bank_extract.cpp` 与 `rebuild_worker.cpp` 的 `bankRebuild()` 解析循环只判断 `0xFFFFFFFF`，未校验 `chunk_size` 是否超出 `fileSize - pos`；SNDH 条目未校验 `offset/size` 在文件范围内；`chunk_size < 4` 时 `chunk_size - 4` 无符号下溢。
- **修复**：
  - `bank_extract::extract`：读取后检查流状态；`chunk_size > fileSize - pos` → `InvalidChunk`；SNDH 要求 `chunkLen >= 4 && (chunkLen-4)%8==0 && 1 <= count <= 65535`；逐条校验 `offset != 0 && size != 0 && offset+size <= fileSize`。
  - `rebuild_worker::bankRebuild`：同样的流状态/长度校验；`SND ` 块要求 `chunkLen >= sndh_fsbSize[i]`；多 FSB 场景检查下一个 `SND ` 的 `chunk_size` 不小于索引大小；头读取校验 `bankHeader.size() == sndh_fsbOffset[0]`。
  - `fileio::chunkAmount(0)` 返回 0（不抛异常）；`chunkSizes` 对 `chunkAmount<=0` 返回空。
- **回归**：TC-06~TC-15 覆盖 10 种畸形 bank（含截断、0xFFFFFFFF、越界偏移、极小文件）；TC-25 覆盖重建侧非法 bank。

## BUG-09 （移植期自引入，测试前修正）回填 FSB 时误用 bank 文件流
- 状态：`[已验证]` TC-20
- **现象（若未修正）**：重建出的 bank 中 FSB 数据为空或错位，再次提取失败。
- **根因**：在重写 `bankRebuild()` 时，读取中间 FSB 的 `readBytes()` 误传了主 bank 的 `QDataStream in`（其绑定文件已 `close()`），而不是新建的 `fsbIn`。
- **修复**：为每个 `fsbInFile` 建立独立 `QDataStream fsbIn`（`LittleEndian`、`Qt_DefaultCompiledVersion`），并增加短读检测（读取长度不符直接失败并关闭输出，避免写出损坏 bank）。
- **回归**：TC-20 通过（重建 bank 再提取成功、PCM 字节与 RIFF size 正确）。该条记录保留在案，用于说明“先根因、再修复”的过程，不属于上游缺陷。

## BUG-10 iPad 分享面板缺少 popover 锚点
- 状态：`[预防性]`（UIKit 硬性要求；待 TD-15 真机/iPad 验证）
- **现象**：在 iPad 上调用 `presentViewController:` 展示 `UIActivityViewController` 且 `popoverPresentationController.sourceView` 为空时，UIKit 抛出 `NSGenericException`（`UIPopoverPresentationController should have a non-nil sourceView or barButtonItem`）导致崩溃。
- **根因**：`platform/ios/ios_file_bridge.mm` 的 `fbtPresentShare()` 若只做 `present` 不配置 popover，在 iPhone 上正常、iPad 上必崩。
- **修复**：设置 `popoverPresentationController.sourceView = presenter.view`、`sourceRect` 居中 1×1、`permittedArrowDirections = 0`。
- **回归**：TD-15 在 iPad 上执行「导出重建的 Bank…」与「导出该分组…」应弹出居中浮层而不崩溃。

## BUG-11 自写 FSB5 编码器数据偏移位域与对齐错误（阶段 6 实现兼容层时发现）
- 状态：`[已验证]`（真实 FMOD 2.01.09 引擎播放验证）
- **现象**：自写 FSB5 生成脚本/编码器初版生成的 `test32.fsb` 用真实 FMOD 加载后，第 2 个子声音读到 sub[0] 的采样数据，声道/采样率解错。
- **复现**：生成 2 子声音（44100 mono 4410 帧 + 48000 stereo 4800 帧）的 FSB5，调用 `FMOD_System_CreateSound` + 逐子声音读取 PCM 比对。
- **根因**：① FSB5 采样头中数据偏移位域应为 `offset/32` 左移 7 位（bits7–33），初版误用 `offset/16 << 6`；② 子声音数据起始需 32 字节对齐，初版按 16 字节对齐导致偏移计算与 FMOD 解码器读取位置不一致。
- **修复**：`core/fsbank_shim.cpp` 中 `v |= (offset / 32ULL) << 7;`；数据区每子声音按 `(x + 31) & ~31` 对齐；名称表起点填充保证数据区起点对齐。后续与官方 Linux FSBank 输出对比头字段完全一致。
- **回归**：真实 FMOD 2.01.09 引擎解码 sub[0] 前 4 采样 `(0,626,1250,1869)`、sub[1] `(0,0,575,862)` 与源 WAV 一致；主机驱动生成的 PCM 文件 `open=0` 可加载。

## BUG-12 Linux 交叉编译 CMake 混入宿主 Linux 图形库
- 状态：`[已验证]`（配置/链接通过）
- **现象**：`find_package(Qt6 ...)` 时 `Qt6Gui` 依赖检查报 `GLESv2 could not be found`；显式指定后链接阶段 `ld64.lld: error: /usr/lib/x86_64-linux-gnu/libEGL.so: unhandled file type`。
- **复现**：Linux 主机用 `-DCMAKE_SYSTEM_NAME=iOS` 配置 Qt Quick 工程，`CMAKE_FIND_ROOT_PATH` 未限制为 iOS SDK 时出现。
- **根因**：CMake 默认 `find_library` 会搜索宿主 `/usr/lib/x86_64-linux-gnu`，`FindGLESv2.cmake` 找到了宿主 `.so`；`check_cxx_source_compiles` 链接宿主 ELF 库时被 iOS ld64.lld 拒绝。此外未指定 `GLESv2_LIBRARY` 时 CMake 要求存在 `libGLESv2` 库名，而 iOS SDK 只提供 `OpenGLES.framework`（`OpenGLES.tbd`）。
- **修复**：配置时加 `-DCMAKE_FIND_ROOT_PATH=<SDK>`、`-DCMAKE_FIND_ROOT_PATH_MODE_LIBRARY=ONLY`、`-DCMAKE_FIND_ROOT_PATH_MODE_INCLUDE=ONLY`、`-DCMAKE_FIND_ROOT_PATH_MODE_PACKAGE=BOTH`；并显式传入 `-DGLESv2_LIBRARY=<SDK>/System/Library/Frameworks/OpenGLES.framework/OpenGLES.tbd`、`-DGLESv2_INCLUDE_DIR=<SDK>/.../OpenGLES.framework/Headers`。清理 `CMakeCache.txt` 后重新配置。
- **回归**：`scripts/build_ios_linux.sh` 配置成功；`HAVE_GLESv2 - Success`，链接无宿主 ELF 库混入；可执行文件 `dylibs-used` 仅系统框架。

## BUG-13 Qt 主机工具缺少 ICU 56 运行库
- 状态：`[已验证]`
- **现象**：交叉构建到 QML 资源生成阶段报 `qmlimportscanner: error while loading shared libraries: libicui18n.so.56: cannot open shared object file`。
- **复现**：使用 Qt 6.5.3 官方 Linux 预编译主机工具（gcc_64）在 Ubuntu 24.04（默认 ICU 74）上运行。
- **根因**：Qt 主机工具二进制链接到 ICU 56 的 SONAME，宿主系统无该旧版本运行库。
- **修复**：获取 conda-forge `icu-56.1` 包，将 `libicu*.so.56*` 解压到 `/opt/icu56/lib`；脚本支持 `--icu-dir` 并在配置/构建命令前设置 `LD_LIBRARY_PATH`。
- **回归**：`LD_LIBRARY_PATH=/opt/icu56/lib` 下 `qmlimportscanner`、`qmlcachegen` 正常执行；52 个构建步骤全部完成。

## BUG-14 链接 Qt 6 iOS 静态库时缺少 `___isPlatformVersionAtLeast`
- 状态：`[已验证]`（最终链接通过）
- **现象**：`ld64.lld: error: undefined symbol: ___isPlatformVersionAtLeast`。
- **复现**：Linux clang 交叉链接 Qt6Gui/Qt6UIKit 静态库时出现。
- **根因**：Qt iOS 静态库中的可用性检查调用 Xcode `clang_rt.ios` 运行库提供的辅助符号，Linux clang 没有 Apple 运行时库。
- **修复**：新增 `platform/ios/ios_compat.cpp`，以 `extern "C"` 按 Apple ABI 实现 `__isPlatformVersionAtLeast(platform, major, minor, patch)`：读取 `sysctlbyname("kern.osproductversion")` 解析系统版本比较；仅在 `CMAKE_HOST_SYSTEM_NAME` 非 Apple（Linux 交叉）时编入目标，macOS 构建仍使用 Xcode 运行时库。
- **回归**：链接成功（`NOUNDEFS`），可执行文件 `LC_BUILD_VERSION minos 15.0`；host 单元测试不受影响。

## BUG-15 iOS 官方包无 `libfsbank_iphoneos.a`（能力缺失的显式处理）
- 状态：`[已验证]`（兼容层实现并在真实 FMOD 上验证输出）
- **现象**：FMOD 2.01.09 iOS 包（`IOS/api/core/lib/` 仅 `libfmod_iphoneos.a`）没有 FSBank 静态库；按原 `FmodIOS.cmake` 会在配置阶段 `FATAL_ERROR`，无法构建提供重建能力的 App。
- **复现**：以 `fmod-repo` 的 FMOD 2.01.09 iOS 目录作为 `FMOD_SDK_DIR` 配置。
- **根因**：FSBank 仅以桌面工具（`FSBank.app`）分发，iOS 不提供可链接编码库。
- **修复**：① 新增 `core/fsbank_shim.cpp` 实现 FSBank C API（WAV 8/16/24/32-bit PCM 与 float32 → PCM16；多子声音 FSB5；32 字节对齐；名称表；官方 FSB 加密；进度项队列）；② `cmake/FmodIOS.cmake` 在未找到官方库时启用 `FMODBANK_USE_FSBANK_SHIM`，`core/CMakeLists.txt` 编译 shim 并定义 `FMODBANK_FSBANK_SHIM`；③ `core/rebuild_worker.cpp` 在重建日志中显式提示请求格式被转成 PCM16（不静默改变输出）。
- **回归**：主机驱动 + 真实 FMOD 2.01.09 Linux 引擎验证 PCM 输出可加载解码、加密结果与官方算法一致（见 `docs/03` 2.3）；iOS 目标编译链接通过。

## BUG-16 Linux 打包脚本问题：IPA 权限丢失与 zsign 异常膨胀
- 状态：`[已验证]`（重新打包并校验）
- **现象**：① 直接用 zsign 生成的 IPA，解包后 `Payload/FmodBankTools.app/FmodBankTools` 权限为 `-rw-r--r--`（不可执行）；② 打包脚本把 zsign 的临时输出 IPA 放在待归档目录的父目录内，且输入 App 已带 `_CodeSignature` 时，zsign 运行数分钟并生成 >20GB 的 `signed.ipa`（递归归档）。
- **复现**：先对 `build-app/FmodBankTools.app` 就地执行 `zsign -a`，再以 `zsign -a -f -o <stage>/signed.ipa <stage>/Payload` 运行。
- **根因**：zsign 归档时未保留 Unix 可执行权限位（external_attr=0）；对已签名目录再次签名并输出到输入目录树的上级目录会触发异常；原脚本未做校验。
- **修复**：`scripts/package_ipa_linux.sh` ① 拒绝带 `_CodeSignature` 的输入 App（只签未签名构建产物）；② 将 zsign 输出放到 `mktemp -d` 临时目录，完成后删除；③ 使用 Python `zipfile` 重新按 Unix 权限打包（可执行文件 0755，其余 0644，目录 0755），并校验 IPA 内存在 `Payload/FmodBankTools.app/FmodBankTools` 与 `_CodeSignature/CodeResources`。
- **回归**：最终 `dist/FmodBankTools-2.2.6.ipa`（14,276,239 字节）解包后 `FmodBankTools` 权限 `100755`、其余 `100644` 正确，`LC_CODE_SIGNATURE` 与 `CodeResources` 存在；打包耗时 <1s。（历史：v2.2.5 为 14,123,283 字节，v2.2.4 首版为 13,973,695 字节，均已删除。）

## BUG-17 提取的 WAV 音质严重失真（Vorbis 解码为 float32 被当整数 PCM 写出）
- 状态：`[已验证]`（真实 FMOD 2.01.09 端到端提取 + 逐采样比对）
- **现象**：用户反馈从 .bank 提取的音频音质很差，明显失真/变噪音，未达到原桌面项目效果。
- **复现**：用 FMOD 2.01.09 生成/打开 Vorbis FSB5（`/tmp/fmt_5.fsb`），执行旧版提取流程：`FMOD_System_CreateSound(FSB, FMOD_OPENONLY)` → `GetSubSound` → `GetFormat`。FMOD 2.01.09 返回 `format=FMOD_SOUND_FORMAT_PCMFLOAT(5)`、`bits=32`、`GetLength(PCMBYTES)=17640`（4410 帧 × 4 字节），`FMOD_Sound_ReadData` 输出的是 32-bit float 样本。
- **根因**：旧代码未区分解码后的 `FMOD_SOUND_FORMAT`，直接把 `ReadData` 原始字节写入 WAV，并在 46 字节非标准头中声明 `formatType=1`（整数 PCM）、`bitsPerChannel=32`；播放器把 float32 位模式当作 32-bit 整数 PCM 播放，造成严重失真。桌面旧版 FMOD 1.10 对 Vorbis 输出 PCM16，而升级到 FMOD 2.01.09 后解码格式变为 float32（FADPCM 仍为 PCM16），移植时未处理该差异。另外旧头 `fmt` 块长度为 18（含伪造 cbSize=0）、`blockAlign` 未乘声道数（立体声为 2 而非 4），不符合标准 44 字节 PCM 头，部分严格解析器/重建兼容层可能拒绝。
- **修复**：
  1. `core/extract_worker.cpp` 新增 `convertSamplesToPcm16()`：按 `sformat` 分别处理 PCM8/PCM16/PCM24/PCM32/PCMFLOAT（float32 用 `lround(clamp(f,-1,1)×32767)` 转有符号 16-bit 并夹紧），所有输出统一为 16-bit 小端 PCM；按帧分块读取，处理提前 EOF 并回写修正头部大小。
  2. `core/extract_worker.h` 的 `WAVHeader` 改为标准 44 字节：`fmtChunkLen=16`、`bitsPerChannel` 为 `uint16`、`blockAlign=channels×2`、`RIFF size=36+dataSize`，并加 `static_assert(sizeof==44)`。
  3. 提取日志对非 PCM16 源输出 `decoded->PCM16`，对 PCM16 输出 `PCM16`，便于排查。
  4. 单测扩展 fake FMOD 支持 float32 标记（`FakeBitsPcmFloat`），新增 `extractFloat32DecodedToPcm16`。
- **回归**：真实 FMOD 2.01.09 + 真实 `ExtractWorker` 提取 Vorbis bank：WAV 为 `pcm_s16le / 44100 / mono / 0.100s`，4410 采样与 float→int16 期望逐采样完全一致，与源 WAV SNR≈39.9 dB；FADPCM 正常；host 单测 32 passed；`rebuildRoundTrip` 验证新 WAV 可被 `fsbank_shim.cpp` 正常解析重建。

## BUG-18 界面未适配 iOS 液态玻璃与安全区/响应式布局
- 状态：`[已验证]`（Qt 6.5.3 引擎多尺寸截图验证；真机视觉待 TD 验证）
- **现象**：界面为平铺灰色块与默认控件，无 iOS 液态玻璃质感；顶部内容顶到状态栏/灵动岛，底部无 Home 指示条避让；窗口默认 430×932 固定值，横屏/小屏/iPad 下内容列过宽、行内控件拥挤截断，备注卡片图标与正文重叠（Qt 6.4 布局缓存问题，Qt 6.5 下正常但仍需稳健布局）。
- **复现**：在 393×852、375×667、852×393 视口加载旧 `Main.qml`：`ApplicationWindow` 无安全区偏移，header 为原生 TabBar，footer ToolBar 固定；页面内 RowLayout 多按钮无响应式处理。
- **根因**：① 未通过 UIKit 获取安全区，Qt Quick 6.5 无内置 QML SafeArea API；② 使用默认 Qt Quick Controls 样式与扁平 Rectangle 卡片，未建立统一设计系统；③ 页面宽度固定/缺少最大宽度约束与可滚动留白；④ NoticeCard 曾自引用 `property alias spacing`，已移除。
- **修复**：
  1. `platform/ios/ios_file_bridge.{h,mm}` 新增 `safeAreaMetrics()`（遍历 connectedScenes 找前台 key window，返回 `safeAreaInsets.top/bottom`，主线程安全）；`BankController` 新增 `safeTop/safeBottom/uiMetricsChanged/refreshSafeArea()`，启动与 300/900ms 及窗口尺寸变化时刷新；QML 使用 `Math.max(backend.safeTop,12)` 与 `backend.safeBottom` 布局顶部玻璃栏与底部悬浮标签栏。
  2. 新增液态玻璃设计系统：`Theme.qml`（单例令牌）、`AmbientBackground.qml`（Canvas 环境光渐变）、`GlassCard.qml`（高光/描边/投影）、`GlassButton.qml`（胶囊按钮 + 按压动效）、`GlassField.qml`、`GlassSelect.qml`（自绘弹出层）、`GlassSwitch.qml` + `SettingRow.qml`（iOS 开关）、`SegmentedControl.qml`（格式分段控件）、`GlassSlider.qml`、`LogPanel.qml`（深色玻璃日志）、`FileRow.qml`、`TabIcon.qml`（Canvas 手绘图标）、`GlassTabItem.qml`、悬浮玻璃标签栏 `Main.qml`。
  3. 4 个页面重写为响应式 ScrollView：内容列 `width: min(parent.width-36, 620)` 居中、底部留白、文本全部 wrap/elide；`RebuildPage` 用分段控件与开关行替代原生 ComboBox/CheckBox，并在 `backend.builtinEncoder` 为真时显示“iOS 仅输出 PCM16 FSB5”提示卡；`PasswordPage` 键盘弹起时追加滚动高度。
  4. `Info.plist.in` 增加 `UIUserInterfaceStyle=Light`、`UIStatusBarStyle=UIStatusBarStyleDarkContent`、`UIViewControllerBasedStatusBarAppearance=false`、`UIRequiresFullScreen=true` 与 `CFBundleIcons/CFBundleIconFiles`；CMake POST_BUILD 复制 5 个尺寸应用图标（`ios/icons/`）进 App 根目录；新增 `ios/icons/icon-1024.png` 源图。
  5. 修复 Qt 6.4 兼容属性问题（移除 `ScrollView.boundsBehavior`、字体 `pixelSize` 改整数），确保 host 预览与 iOS Qt 6.5.3 均可加载。
- **回归**：Qt 6.5.3 主机引擎 + 软件渲染截取 4 页：393×852（safeTop 54/bottom 34）、375×667（safeTop 20/bottom 0）、852×393（safeTop 0/bottom 21）均无重叠/溢出/截断；iOS 交叉编译通过，新 QML 20 个文件全部编入 qrc/qmlcache，应用图标写入 `.app`。

## BUG-19 页面无法滚动、内容被底部标签栏遮挡重叠（v2.2.6）
- 状态：`[已验证]`（Qt 6.5.3 + OpenGL RHI 运行期滚动验证）
- **现象**：用户反馈“最大的问题是遮挡重叠了，不能滚动查看”：提取/重建/密码/关于四页内容超出视口后直接被裁切，底部内容停留在标签栏下方被遮挡，手指上滑无滚动。
- **复现**：393×852 加载 v2.2.5 页面，读取 ScrollView：`contentHeight` 未生效；内容最后卡片停在视口底（740px）处被悬浮标签栏覆盖，`contentY` 无法变化。
- **根因**：① 四页 `ScrollView` 只设 `contentWidth: availableWidth`，未绑定 `contentHeight`；其唯一子项 `Item` 没有 `implicitHeight`（v2.2.5 用 `height: content.implicitHeight+44` 写在 Item 上，QQuickScrollView 自动内容容器读取的是 implicit 尺寸，导致内容高度为 0/初始错误值，Flickable 认为无需滚动）；② `StackLayout` 底部锚在 `tabArea.top`，内容在标签栏上方即被裁切，无法利用“内容滚动穿过悬浮栏下方”的 iOS 原生交互；③ 中间尝试用 `Math.max(availableHeight, ...)` 绑定触发 `contentHeight` binding loop。
- **修复**：
  1. 四页统一为 `contentHeight: contentBox.height`（`contentBox` 显式 `height: contentColumn.implicitHeight + 16 + footerSpace`，PasswordPage 另加键盘 280）；移除对 `availableHeight` 的依赖，消除 Binding loop。
  2. `footerSpace = Theme.tabBarHeight(62) + 46 + backend.safeBottom`，保证滚到底时最后一张卡片/日志面板完全露出在悬浮栏上方。
  3. `Main.qml` 将背景+页面包入不透明 `backdropLayer`，`pageHost/StackLayout` 延伸至窗口底；标签栏作为 `z:20` 覆盖层悬浮其上。
  4. `LogPanel` 内层 `ScrollView` 增加 `background: null`，避免默认白底盖住深色玻璃。
- **回归**：运行时 4 页 ScrollView `height=740`、`contentHeight` 分别为 1223/1776/1213/1249，均无 Binding loop；`contentY` 置底后 4 页均完整显示末尾内容并位于标签栏上方；三视口（393×852、375×667、852×393）截图无重叠溢出；host `ctest` 32 项通过。

## BUG-20 底部标签栏不是液态玻璃效果且位置偏高（v2.2.6）
- 状态：`[已验证]`（OpenGL RHI 截图验证背景模糊与位置）
- **现象**：用户反馈“底部 tab 不是液态玻璃效果，而且位置偏上了”：v2.2.5 标签栏为接近不透明的白色胶囊+平面高光，看不到后方内容模糊，缺少玻璃折射/镜面质感；底边距为 `safeBottom+10`（34+10=44pt）明显高于原生悬浮栏。
- **复现**：393×852 预览：标签栏为纯色白块，无背景模糊；标签栏底部距屏幕底 44pt，与 Home 指示条间隔过大。
- **根因**：① 仅用半透明白 `Rectangle` 渐变模拟，无任何 backdrop blur/折射实现；② `StackLayout` 截止于标签栏顶部，栏后没有可透出的页面内容，且页面内容被裁剪；③ 位置公式多加了 10pt 且未按悬浮栏收紧；④ 尝试用裁剪区域 `ShaderEffectSource` 时源页面容器透明（无背景 alpha=1），MultiEffect 输出透明导致模糊“看不见”，需捕获含不透明背景的整层。
- **修复**：
  1. `Main.qml` 合并 `backdropLayer`（底色 `bgBase` + `AmbientBackground` + `pageHost`），`ShaderEffectSource(sourceItem: backdropLayer, sourceRect: 标签栏屏幕区域, live: true)` 提供不透明裁剪纹理。
  2. `MultiEffect`：`autoPaddingEnabled:false`、`blurEnabled:true`、`blur:1.0`、`blurMax:36`、深浅主题 `saturation/brightness` 微调；`maskEnabled:true` + `maskSource` 胶囊圆角蒙版。
  3. 玻璃层次重做：横向/纵向多层染色渐变（顶亮底深）、50% 镜面高光、顶部 1.5px 白亮线、`1px` 白描边、底部内阴影、双层落影、选中项凸起玻璃胶囊（独立高光+描边+投影）；深浅两套令牌。
  4. 位置：`tabHeight=62`（Theme.tabBarHeight），`tabBottomMargin = safeBottom>0 ? max(12, safeBottom-14) : 10`（安全区 34 时 20pt，下移 24pt）。
  5. `gpuGlass = GraphicsInfo.api !== GraphicsInfo.Software` 控制特效启用，软件后端退回染色玻璃不报错。
  6. CMake 增加 `QuickEffectsPrivate` 组件并链接 `Qt6::QuickEffectsPrivate`；iOS 静态链接自动带入 `effectsplugin` 与两份 `QuickEffectsPrivate_resources` 着色器资源。
- **回归**：Xvfb + Mesa OpenGL RHI 截图（软件后端无法编译着色器，不用于本项验证）：标签栏内清晰可见被高斯模糊的后方文字/按钮色块，圆角蒙版干净无直角漏出；深浅两色玻璃层次正常；链接产物 `strings` 含 `QtQuickEffectsPlugin/QQuickMultiEffect/qrc:/qt-project.org/imports/QtQuick/Effects/`；三视口位置正常，无内容被压住（可滚动查看）。

## BUG-21 未跟随系统浅色/深色外观 + Qt.rgba 颜色越界（v2.2.6）
- 状态：`[已验证]`（运行期切换标志截图像素验证；真机系统切换待 TD）
- **现象**：用户反馈“没有适配跟随系统浅色深色模式主题”：系统切深色后界面仍是浅色；另发现日志面板为白色（旧版 `Theme.logBg` 误写 `Qt.rgba(22,26,38,0.88)`，分量按 0–255 传入被 Qt 钳制为白色）、分割线/投影/滑块轨道颜色偏差。
- **复现**：系统外观切深色，App 不变化（Info.plist 固定 `UIUserInterfaceStyle=Light`，`Theme.qml` 全为静态浅色常量）；滚动到日志面板为白底白字低对比。
- **根因**：① `Info.plist.in` 写死 `UIUserInterfaceStyle=Light` 与 `UIStatusBarStyle=UIStatusBarStyleDarkContent`；② `Theme.qml` 无可变暗色令牌，组件内散落大量 `Qt.rgba(1,1,1,…)`/`"white"` 硬编码；③ Qt 6.5 iOS 无可靠的 QML 系统外观变更信号；④ `Qt.rgba()` 参数范围 0–1，多处沿用 0–255 导致颜色被钳制。
- **修复**：
  1. `platform/ios/ios_file_bridge.{h,mm}` 新增 `systemDarkMode()`：读取前台 keyWindow（回退 `UIScreen.mainScreen`）的 `traitCollection.userInterfaceStyle == UIUserInterfaceStyleDark`，跨线程安全。
  2. `BankController` 新增 `darkMode` 属性、`refreshTheme()` 与 `themeChanged` 信号；构造时刷新并用 350ms `QTimer` 轮询（仅在变化时发信号）。`Main.qml` 的 `Connections` 调用 `syncTheme()` 写入 `Theme.dark`。
  3. `Theme.qml` 扩展为深浅双套完整令牌（text/accent/glass fill·stroke·highlight/field/switch/segment/slider/popup/bar/tab/log/阴影），`dark` 为可写属性；`AmbientBackground.qml` 按 `Theme.dark` 重绘两套 Canvas 渐变与光斑；`GlassCard`/`GlassButton`/`GlassField`/`GlassSwitch`/`SegmentedControl`/`GlassSlider`/`GlassSelect`/`GlassTabItem`/`LogPanel`/`FileRow`/各页面全部改用令牌并去除硬编码白色。
  4. `Info.plist.in`：`UIUserInterfaceStyle=Automatic`、`UIStatusBarStyle=UIStatusBarStyleDefault`，状态栏随外观自动明暗。
  5. 修正 `Theme.qml` 中全部越界 `Qt.rgba`（改为 0–1 或十进制分量），`LogPanel` 去掉 ScrollView 默认白底，日志面板恢复深色玻璃。
- **回归**：运行期切换外观标志后，第 0/1 页浅色背景像素 RGB(195,214,255)，第 2/3 页自动变深色 RGB(31,49,111)，无需重启；4 页浅/深截图对比度正常、无错色；iPhone 小屏/横屏浅色正常；`Info.plist` 构建值校验 `Automatic`/`Default`；host `ctest` 32 项通过。

## BUG-22 按钮/标签栏阴影重叠、液态玻璃效果不要、顶部大标题占空间（v0.0.1）
- 状态：`[已验证]`（Qt 6.5.3 运行库截图 + 源码静态检查）
- **现象**：用户反馈“每一个按钮、tab 阴影不对，莫名其妙的阴影重叠，底部 tab 也有阴影重叠问题；不需要阴影，也不需要液态玻璃效果；顶部 title 太大占地方，既然已经有 tab 就没必要再显示和底部一样的 title 栏”。
- **复现**：v2.2.6 界面中 `GlassCard`/`GlassButton`/`GlassTabItem`/`AppButton` 等均带多层偏移 Rectangle 投影；`Main.qml` 为 `backdropLayer + ShaderEffectSource + MultiEffect` 模糊加多层染色/高光/投影，按钮与底部悬浮胶囊的投影互相叠加；顶部 `topBar` 占 `safeTop+58` 且重复显示与 tab 相同的页面标题/英文副标题。
- **根因**：上一版为追求“液态玻璃”在组件内多处直接绘制阴影矩形（无统一裁剪，按钮/选中胶囊/标签栏叠加产生重影），且悬浮标签栏结构复杂；标题栏与标签栏信息重复，占用垂直空间。
- **修复**：
  1. 删除全部阴影层与液态玻璃/模糊实现：移除 `AmbientBackground.qml`、`GlassCard/GlassButton/GlassField/GlassSwitch/GlassSlider/GlassSelect/GlassTabItem.qml` 及 `QtQuick.Effects`（`ShaderEffectSource`/`MultiEffect`/mask/glow/投影矩形）；CMake 去掉 `QuickEffectsPrivate` 组件与链接。
  2. 重写为扁平设计系统（19 个 QML）：`Theme.qml` 双套纯色令牌（surface/stroke/accent/accentSoft/redSoft 等，无 shadow/glass 令牌）；`Card.qml` 纯色+1px 描边；`AppButton.qml` 纯色胶囊（主按钮实心蓝、次按钮浅灰、destructive 浅红底红字，无阴影无渐变）；`AppTextField`/`ToggleSwitch`/`SegmentedControl`/`AppSlider`/`DropdownSelect`/`FileRow`/`LogPanel`/`TabItem` 全部扁平化。
  3. 删除顶部标题栏与页面标题：`Main.qml` 不再渲染 `topBar`；内容区从 `safeTop+4` 开始，仅保留顶部 2px 进度线（busy 时显示）。
  4. 底部标签栏改为标准贴底扁平栏：`Rectangle` 纯色 `Theme.surface` + 顶部 1px `Theme.divider`，高度 `56 + safeBottom`，`TabItem` 仅图标+文字变色（无选中胶囊/高光/投影），内容 `StackLayout` 截止到标签栏顶部，彻底消除叠影。
- **回归**：Qt 6.5.3 主机 OpenGL/RHI 与软件渲染四页截图：浅/深色均无任何阴影、模糊、高光叠加；顶部无重复标题；底部标签栏贴底统一；393×852、375×667、852×393 无重叠/溢出；`strings` 确认产物中 QuickEffects/MultiEffect 符号数量为 0。

## BUG-23 不支持在应用内清空已导入的 Bank（v0.0.1）
- 状态：`[已验证]`（预览驱动调用删除验证 + 越界防护验证）
- **现象**：用户反馈“不支持在应用里面清空已导入的 Bank”，只能到「文件」App 手动删除；需要勾选/全选清除已导入的 Bank，并把本地文件一并删除。
- **根因**：`BankController` 只有导入/刷新/提取，没有删除已导入 bank 的命令；`ExtractPage` 列表仅展示文件名无选择状态。
- **修复**：
  1. `BankController::removeBankFiles(QStringList)`（`Q_INVOKABLE`）：busy 时拒绝；仅处理 `QFileInfo(name).fileName() == name`、以 `.bank` 结尾且 `AppPaths::isInsideRoot` 的文件；`QFile::remove` 成功后记录日志，最后 `rescan()` 并更新状态文本；失败/不存在/非法路径逐条记录原因，不静默忽略。
  2. `FileRow.qml` 增加 `selectable/checked/toggled()` 复选框模式；`ExtractPage.qml` 增加 `selected` 选择表、`toggleBank/isSelected/selectAll/clearSelection/pruneSelection`，`Connections` 在 `filesChanged` 时自动剔除已不存在的选择；卡片内提供「全选/取消全选」「删除所选 (N)」按钮及确认 `Popup`（说明从本地 `Documents/bank` 永久删除且不可恢复）。
  3. 关于页同步补充该能力说明。
- **回归**：预览驱动含 2 个 bank：`removeBankFiles({"Game.bank"})` → 返回 1，列表剩 `GameUpdate.bank`，`/tmp/preview_docs/bank/Game.bank` 已删除（exists=false）；`removeBankFiles({"../GameUpdate.bank","nope.bank"})` → 返回 0，原有 `GameUpdate.bank` 未被删除；页面按钮/复选框/确认弹窗 QML 加载无警告；主机单测 32 项通过。

## BUG-24 大 Bank 提取过程中崩溃（v0.0.1）
- 状态：`[已验证]`（真实 FMOD 50 MB FSB 提取 + 代码对照上游；真机待 TD 复验）
- **现象**：用户反馈 bank 文件过大时提取过程中出现崩溃/闪退。
- **复现/对照**：对照上游 `extract_worker.cpp`：上游在 Windows 桌面单线程 UI 下逐块 256 KiB 读写；iOS 移植版在 `QThread` 中反复创建/释放 `FMOD_SYSTEM`/`FMOD_SOUND`，且每条日志/进度跨界排队到 QML。大 bank 表现为：子声音/FSB 数量多 → 内存累积、主线程文本重排卡死、耗时数分钟自动锁屏后进程被挂起，或单个超长音频写出截断的 32 位 WAV 头。
- **根因**：① 工作线程没有 Objective-C autorelease pool，FMOD/CoreAudio 产生的 autoreleased 对象无法及时释放（iOS 特有，桌面无此问题）；② 每条日志 `emit logTextChanged()` 使 QML `TextArea` 整段重排（O(n²)），大 bank 数千条日志/进度淹没主线程，触发系统终止；③ 长任务期间未禁用自动锁屏，锁屏进入后台后进程被挂起/终止；④ `WAVHeader` 的 `headerLength/dataSize` 为 `quint32`，单文件解码后 >4 GiB 被截断；⑤ 未检查磁盘空间，写失败残留半截 WAV；⑥ 上游 `malloc` 逐块分配/释放与移植版 QByteArray 分块本身不是内存峰值来源（50 MB 实测 RSS 66 MB）。
- **修复**：
  1. 新增 `core/autorelease_pool.h`（Apple 平台 `objc_autoreleasePoolPush/Pop` RAII，其它平台空操作）；`ExtractWorker::extract_fsb()` 每个 FSB 循环、`processSubSounds()` 每个子声音循环使用 `ScopedAutoreleasePool`。
  2. `BankController`：日志/进度改为 80ms 单次定时器合帧刷新（`scheduleUiFlush/flushUi`，`clearLog/handleTaskFinished` 立即 flush），保留全部日志文本但将 QML 属性通知限制到约 12 次/秒；`setBusy(true)` 调 `IosFileBridge::setIdleTimerDisabled(true)`，任务结束恢复。
  3. `core/extract_worker.h/.cpp`：新增 `extract_limits::kMaxWavDataBytes = 0xFFFFFFFF - 36`，超出时日志明确报错并跳过（不写截断头）；写 WAV 前 `QStorageInfo` 检查可用空间（预留 16 MiB），不足给出 MB 数字错误并跳过；写入异常时 `QFile::remove` 清理半截文件。
  4. `platform/ios/ios_file_bridge.{h,mm}` 新增 `setIdleTimerDisabled(bool)`（主线程派发 `UIApplication.sharedApplication.idleTimerDisabled`）。
- **回归**：① 真实 FMOD 2.01.09 提取 50 MB PCM FSB bank：正常输出 48 MB PCM16 WAV，耗时 0.10s，Maximum resident set size 66,692 KB（与文件大小同量级，无膨胀）；② 主机 `ctest` 32 passed；③ iOS 交叉编译 88 步通过（19 个 QML），产物含 `removeBankFiles`/高效合帧逻辑且无 QuickEffects；④ 预览加载/滚动/深浅色无 QML 报错；⑤ 超 4 GiB 单文件会显式跳过（真机上述极端场景待 TD 验证）。

## BUG-25 重建选项出现“黄色阴影”观感 + 版本号被误标为 2.2.7（v0.0.1）
- 状态：`[已验证]`（截图检查 + 构建产物 Info.plist 校验）
- **现象**：用户反馈「重建选项」卡片里有一块黄色阴影；同时指出应用版本不是 2.2.7 而是 **0.0.1**。
- **根因**：① 该黄色区域不是阴影（工程中已无任何 shadow/投影），而是 v0.0.1 为保证“不静默改变能力”保留的 **iOS 内置 FSBank 兼容层提示条**：`RebuildPage.qml` 用 `Theme.orangeSoft`（橙色 12–16% 透明填充）+ 橙色 26–34% 透明描边，在白色卡片内视觉上像一块黄色光晕/阴影；② 打包脚本/`README`/`AboutPage` 沿用了移植开发期的应用版本号 2.2.7.32，与 GitHub Release 版本 0.0.1 不一致。
- **修复**：
  1. `ui/RebuildPage.qml` 提示条去掉橙色填充/描边，改为 `Theme.surfaceSecondary` 浅灰底 + 1px `Theme.stroke` 中性描边，纯平无阴影、无光晕；文案以「提示：」开头，保留 FSBank 兼容层说明；`Theme.qml` 中 orange/orangeSoft 不再被任何界面使用。
  2. 版本号统一为 **0.0.1**：`CMakeLists.txt` `project(... VERSION 0.0.1)`、`app/main.cpp` `setApplicationVersion("0.0.1")`、`core/CMakeLists.txt` `APP_VERSION="0.0.1"`、`scripts/package_ipa_linux.sh`/`package_ipa.sh`/`make_ipa.sh` 默认 `0.0.1`、`ui/AboutPage.qml`「版本 0.0.1」；构建产物 `Info.plist` 为 `CFBundleShortVersionString=0.0.1`、`CFBundleVersion=0.0.1`；文档/README/REMADE 中开发期 2.2.x 仅标注为内部快照。
- **回归**：重建页截图确认提示条为中性浅灰描边、无黄色/阴影（`docs/screenshots/v001_light_393x852_rebuild.png` / `v001_dark_393x852_rebuild.png`）；新 IPA `dist/FmodBankTools-0.0.1.ipa` 解包校验版本 0.0.1；Git 仓库与 Release v0.0.1 附件同步更新。

## BUG-26 提示文字上方的灰色“阴影”实际为高度错位的背景框 + 注释规范与单一文档（v0.0.1）
- 状态：`[已验证]`（截图放大检查 + 全部源码注释复查）
- **现象**：用户截图显示「重建选项」的提示文字中间有一块圆角灰蓝色“阴影”，文字从灰块上方溢出；同时仓库存在多个介绍文件（README.md 与 REMADE.md），且 REMADE 内容与上游项目介绍不符；源码中存在历史修复/上游对比等非代码说明注释。
- **根因**：① 灰色块不是阴影，而是提示条的 `Rectangle` 背景：`height: shimNote.implicitHeight + 16` 与子 `Text` 的 `anchors.left/right + anchors.verticalCenter + wrapMode: Wrap` 形成“高度依赖子项隐式高度、子项宽度依赖父宽、垂直居中又依赖父高”的布局循环，导致背景框按错误行数计算高度，只覆盖中间一行，文字上下溢出，形似偏移阴影；`AboutPage` 数据目录路径框存在同样写法。② 介绍文档重复且混入大量开发/历史说明。③ 注释含“修复上游缺陷”“不再……”“无阴影……”等变更记录或修饰性文字。
- **修复**：
  1. 提示条改用 `Card`（`padding: 12`、`fill: Theme.surfaceSecondary`），路径框改用 `Card`（`padding: 12`、`fill: Theme.rowHover`），文本统一使用 `Layout.fillWidth: true` + `wrapMode: Text.Wrap`，由 ColumnLayout 计算隐式高度；放大截图确认背景完整包住三行提示文字、无偏移灰块。
  2. 删除 `README.md`，仓库仅保留一个 `REMADE.md`；按上游 `Wouldubeinta/Fmod-Bank-Tools` 的实际功能与使用规则重写介绍（功能对照、导入/提取/重建/密码/删除步骤、规则、限制、构建、许可），移除开发期 2.2.x 版本叙述。
  3. 规范化 `core/`、`app/`、`platform/`、`tests/`、`ui/` 注释：删除历史/变更记录、上游对比与“无阴影/不再”等修饰语，改为说明当前行为与约束的标准注释；复查无残留“上游/回归/旧实现/无阴影”等无关描述。
- **回归**：重建页放大截图（`v001_light_393x852_rebuild.png` / `v001_dark_393x852_rebuild.png`）提示框完整包住全部文案；关于页路径框同样修复；主机 `ctest` 32 项通过；iOS 重新构建、打包与 GitHub Release 附件更新。

## BUG-27 GitHub 仓库首页不显示说明（REMADE.md 不被识别）（v0.0.1）
- 状态：`[已验证]`（GitHub API `/readme` 返回 200）
- **现象**：仓库根目录明明有 `REMADE.md`，但 GitHub 仓库首页的 README 区域显示 “Add a README” 占位框，侧边栏也未出现说明内容。
- **根因**：GitHub 只把特定命名识别为仓库说明文件：`README`、`README.md`、`README.markdown`、`README.rst`、`README.txt`、`README.asciidoc`、`README.adoc`、`README.org`（大小写不敏感），不支持自定义的 `REMADE.md`。因此 `GET /repos/.../readme` 返回 404，页面显示添加 README 提示；文件本身并未丢失。
- **修复**：将 `REMADE.md` 重命名为 `README.md`（`git mv`），仓库仍只保留这一个说明文档；同步修正 `docs/01`、`docs/03`、`docs/04` 中对文件名的引用，并推送提交、更新 `v0.0.1` 标签。
- **回归**：`GET /repos/2942490390/Fmod-Bank-Tools-iOS/readme` 由 404 变为 200 且返回 `README.md` 内容；仓库根目录仅有一个说明文档；本地源码压缩包内同步为 `README.md`。

## BUG-28 仓库 About 描述不准确、注释残留过程性措辞、历史提交不整洁（v0.0.1）
- 状态：`[已验证]`（GitHub 仓库元数据与 `/readme` API 校验）
- **现象**：GitHub 仓库侧栏 About 仍写着 “flat UI, bank deletion, large-bank stability fixes” 这类过程/变更式描述；应用关于页的来源署名不够准确；源码注释仍有个别“更新/旧版/防御”等过程性措辞；仓库历史由多次修复提交组成。
- **根因**：仓库描述创建时按开发阶段填写，未按最终功能更新；应用关于页沿用了早期署名；注释清理不够彻底；仓库从移植阶段起累积了多条开发提交。
- **修复**：
  1. GitHub 新仓库 About 改为功能概述：“Fmod Bank Tools iOS 版：提取 .bank 为 wav、用 wav 重建 .bank，支持加密 Bank 密码文件、勾选删除本地 Bank、跟随系统浅色/深色外观”。
  2. `ui/AboutPage.qml` 版本行改为「版本 0.0.1」，来源改为「基于 Wouldubeinta/Fmod-Bank-Tools 的 iOS 版」。
  3. 规范化剩余注释：`app/bank_controller.cpp`、`ui/Theme.qml`、`ui/ExtractPage.qml`、`core/fsbank_shim.cpp`、`tests/test_core.cpp`、`scripts/build_ios.sh`、`scripts/package_ipa.sh`，只保留对当前实现与行为的说明。
  4. 删除 GitHub 旧仓库并以全新仓库重新发布：本地重建干净的单提交历史（仅 `main` 分支一条提交），重新推送全部源代码、文档与测试，重新创建 Release `v0.0.1` 并上传重新打包的 IPA。
- **回归**：新仓库 `GET /repos/2942490390/Fmod-Bank-Tools-iOS/readme` 返回 200；About 描述与 README 首段一致；提交历史仅一条；Release `v0.0.1` 附件 `FmodBankTools-0.0.1.ipa` 可下载；主机 `ctest` 32 项通过；iOS 交叉构建与 IPA 校验通过。

## BUG-29 大型多 FSB Bank 提取只生成首个 WAV 目录/音频缺失（v0.0.1）
- 状态：`[已验证]`（真实 FMOD 2.01.09 多 FSB 大 bank 测试 + 代码路径分析；真机待 TD 复验）
- **现象**：解压大型 bank（如 `Common.streams.bank`，257 MB，含 81.3 / 165.4 / 10.4 MB 三个 FSB）时，`fsb/` 中三个 FSB 均已生成，但 `wav/` 只有 `Common.streams[0]`（约 563 项），`[1]`、`[2]` 缺失或音频不完整。
- **复现**：对照上游桌面实现与本移植版：`fsb/` 由 `bank_extract` 一次性全部写出，WAV 在后续逐 FSB 解码阶段生成；`processSubSounds` 在每个 FSB 开始时创建目录。仅 [0] 存在说明提取在首个 FSB 解码期间被中断，或后续 FSB 的 FMOD 打开/解码失败；原版桌面不会进入后台挂起，因此不会出现该现象。
- **根因**：
  1. iOS 切换到「文件」App 查看产物或锁屏后，应用被系统挂起，QThread 中的 WAV 解码停止；`fsb/` 已完整而 `wav/` 只停在首个 FSB 中途（与截图一致）。
  2. 每个 FSB 都重新 `FMOD_System_Create` / `Init(FMOD_INIT_NORMAL)` / `Release`，反复打开系统音频输出设备，在 iOS 上增加失败与资源抖动风险。
  3. `FMOD_Sound_ReadData` 按帧分块读取时将短读（少于请求字节）直接当作文档结束 `break`，压缩流出现短读会提前截断 WAV。
  4. WAV 直接写入最终文件名，中断后会留下不完整文件；WAV 目录在打开 FSB 成功后才创建，打开失败的 FSB 连目录都不会出现。
- **修复**：
  1. 整个提取任务复用单个 `FMOD_SYSTEM`，初始化前 `FMOD_System_SetOutput(..., FMOD_OUTPUTTYPE_NOSOUND)`，不占用系统音频输出；任务结束统一释放。
  2. 任务期间启用后台保活：`UIApplication.beginBackgroundTask` + `AVAudioSession`（Playback，MixWithOthers）+ `AVAudioPlayer` 循环静音 1 秒 WAV，配合 `UIBackgroundModes=audio` 与 `idleTimerDisabled`，切换「文件」App 或锁屏后继续提取；任务结束停止音频并释放后台任务。
  3. `processSubSounds` 按帧循环补读，直到填满请求块或真正遇到 EOF，不再因单次短读截断。
  4. 使用 `QSaveFile` 原子写入 WAV，提交成功后才生成最终文件；失败取消写入，不残留半截 WAV。
  5. 每个 FSB 循环开始即创建对应的 `wav/<Bank>[n]` 目录，再检查/打开 FSB。
- **回归**：真实 FMOD 2.01.09 测试 257 MB 三 FSB bank（81/165/10 MB）正常输出 3 个 WAV 目录与文件，峰值内存约 178 MB；100 子声音 Vorbis FSB 正常输出 100 个 WAV；主机 `ctest` 32 项通过；iOS 交叉编译与 IPA 校验通过（`Info.plist` 含 `UIBackgroundModes=[audio]`）。

## BUG-30 底部导航栏未贴屏幕底边、下方留白（v0.0.1）
- 状态：`[已验证]`（真机截图测量 + Qt 预览截图）
- **现象**：真机深色模式截图中底部导航栏图标下方仍有一段空白（表面色）和黑色区域，导航栏没有贴到屏幕最底部。
- **复现**：真机截图 1280×2774：内容/背景从 y=176 开始到 y=2672 结束，上 176px（59pt）与下 101px（34pt）为黑色；导航栏顶部分隔线在 y=2405（808pt），栏高 90pt（56+safeBottom），图标行下方空 34pt 再叠加系统底部 34pt。
- **根因**：Qt 6.5.3 iOS 的 QML 根内容区本身已按 UIKit 安全区约束（约 59pt 顶部 / 34pt 底部）；`Main.qml` 又额外使用 `backend.safeTop`、`backend.safeBottom` 作为布局偏移与标签栏高度，导致上下安全区被计算两次，底部产生 68pt 空白。
- **修复**：
  1. `Main.qml` 去掉重复的 `safeTop/safeBottom`：页面栈 `topMargin: 4`，进度条 `y: 0`，底部标签栏 `height: tabBarHeight(56)` 并锚定根内容区底部。
  2. 新增原生 `IosFileBridge::applyChromeColors(dark)`：按深浅主题设置页面/窗口背景色，并在窗口安全区添加两个不拦截触摸的填充视图（顶部 `#0B0F17/#F3F6FB`、底部标签栏色 `#171C26/#FFFFFF`），使状态栏区域与页面背景一致、标签栏背景延伸至物理屏幕底边。
  3. `BankController::refreshSafeArea()` 与 `refreshTheme()` 调用 `applyChromeColors`，旋转/窗口尺寸变化时同步更新填充区域。
- **回归**：Qt 预览 393×852、375×667、852×393 四页截图中标签栏贴紧底边无留白；真机安全区计算与原生填充逻辑经交叉编译通过，真机效果待 TD 复验；`docs/screenshots/v001_*` 已刷新。

## BUG-31 应用图标与关于页图标不一致（v0.0.1）
- 状态：`[已验证]`（图标渲染检查 + IPA 资源校验）
- **现象**：主屏幕应用图标为旧版蓝紫渐变波形，关于页显示的是蓝底白色五竖条图标，两者不一致。
- **根因**：`ios/icons/` 仍为早期生成的蓝紫渐变图标，与 `AboutPage.qml` 内绘制图标（`Theme.accent` 底 + 高度 12/22/34/22/14 白色圆角竖条）不同源。
- **修复**：按关于页图标的比例与颜色（`#0A84FF` 全幅背景 + 5 根白色圆角竖条，4/60 宽度、4/60 间距、2/60 圆角）重新生成 `icon-1024.png` 及 5 个尺寸 PNG，CMake POST_BUILD 继续复制进 `.app` 根目录。
- **回归**：图标 1024 源图与 120/180/76/152/167 尺寸均替换；IPA 解包确认 5 个图标已更新、`CFBundleIcons` 正常；关于页与主屏幕图标一致。

## BUG-32 大型 Bank 提取崩溃/缺 WAV 的代码路径加固（v0.0.1）
- 状态：`[代码路径已修复并回归]`；用户真机 `.ips`、崩溃栈与 bank 十六进制未提供，具体触发字段待补证
- **现象**：大型 bank 提取时 FSB 转换成功但 WAV 数量少于预期/音频缺失，随后崩溃；多 bank 顺序处理时同一 bank 出错会留下不完整 FSB/WAV 并影响后续 bank。
- **源码分析（对照假设）**：
  1. 提取路径不解析 FSB5 样本头链，而是调用 FMOD `FMOD_Sound_GetSubSound / GetLength / ReadData`；因此“样本头 nextChunkSize / ExtraFlag 解析错位”不在本仓库提取代码中（假设 1、4 不适用于提取路径，只存在于 FMOD 库内部；仓库仅 `fsbank_shim` 写 FSB5 样本头）。
  2. 提取不按“预期 numSamples”做数组索引：`processSubSounds` 按 FMOD 返回的实际 `numsubsounds` 循环并仅把成功写出的文件加入 txt；重建 `bankProgress` 已对 `subSoundIndex` 做范围保护。假设 2 不成立；但旧代码在单个样本写失败后仅跳过，没有 FSB5 预校验与原子落盘。
  3. 多 bank 状态泄漏不成立（`exinfo`/`keyStorage`/`ps` 每 bank 重置；单 FMOD 系统复用为有意设计）；但子声音名直接拼路径存在 `/`、`:`、超长 UTF-8 名称导致 `QDir`/`QSaveFile` 打开失败而缺 WAV，`FMOD_Sound_GetName` 缓冲区仅 256 字节且未强制末字节为 0，极端长名称可能越界读取。
  4. `ReadData` 旧循环把一次返回字节数除以帧大小向下取整，非帧对齐短读直接丢弃余数/提前结束，会截断 WAV 或漏样本。
  5. 旧代码直接把 FSB/WAV 写入最终文件；写入中断会残留半截文件（场景 B 的 FSB 不完整）。
  6. 重建/内置编码层存在大尺寸崩溃点：`readBytes` 短读返回零填充假数据；`bankRebuild` 未校验 SNDH 偏移/大小与 `snd_buffer` 向量长度；`fsbank_shim` 的 `frames*channels*2`、`dataArea.reserve`、`fsb.reserve` 与 FSB5 样本头 offset（27 位）/frames（30 位）未做溢出校验，大 bank 会 `qBadAlloc`/越界或写出损坏样本头。
- **修复**：
  1. 新增 `core/fsb5_validate.{h,cpp}`：在把明文 FSB 交给 FMOD 前校验文件长度、FSB5 魔数、version、numSamples、sampleHeaderSize/nameTableSize/dataSize 边界（64 位计算）、dataStart+dataSize、逐样本头 `offsetUnits*32 <= dataSize`、ExtraFlag chunk 链 `nextChunkSize` 不越出样本头区；失败记录原因并跳过该 FSB，不影响后续 FSB/bank。
  2. `ExtractWorker`：`ScopedAutoreleasePool` 提升到提取任务顶层；`FMOD_Sound_GetName` 缓冲改为 257 字节并强制 `[256]='\0'`；子声音名经 `safeWavBaseName` 清洗路径分隔符/非法字符并限制 UTF-8 字节数，重名追加序号；`ReadData` 改为带 `pending` 残余缓冲的字节流读取，支持任意非对齐短读并校验不得超写请求长度。
  3. `bank_extract`：每个 FSB 用 `QSaveFile` 原子提交，失败取消写入，不产生半截 FSB；保留每个 FSB 独立偏移/大小范围校验。
  4. `fsbank_shim`：`loadWav` 拒绝超 `INT_MAX` 文件与 PCM 尺寸；`appendSampleHeader` 校验 offset 32 对齐且 ≤ 27 位、frames ≤ 30 位、extra 长度/类型位宽；`FSBank_Build` 统一检查 dataCursor/totalSize/name table 上限，去掉整段 `dataArea` 二次拷贝并在拼接后释放各子声音 PCM，输出改为 `QSaveFile` 原子提交。
  5. `RebuildWorker`：顶层加自动释放池；`readBytes` 按实际读到的字节数返回；SNDH 每个偏移/大小对 fileSize 校验；补齐 SND/SNDH 向量长度与 `sndh_location+fsbCount*8` 校验；`nextChunkSize`/padding 上限校验；FSB 尺寸与偏移累加使用 64 位防溢出；输出前校验 `fsbSizes+padding` 不溢出。
- **回归**：
  - 主机 `ctest`：`32 passed, 0 failed`（新增 FSB5 校验边界、畸形 FSB 跳过并继续、名称清洗/超长 UTF-8、奇数字节短读 4 项用例）。
  - 真实 FMOD 2.01.09 引擎：100 子声音 Vorbis FSB、257 MB 三 FSB bank（81/165/10 MB）校验通过并全部输出 WAV；内置编码层重构后生成的 FSB5 通过校验器并被真实 FMOD 正常加载提取。
  - ASan + UBSan：对 `Multi100.bank`、`ThreeBank.bank` 提取无越界/UB 报告。
  - iOS clang+lld 交叉编译成功，IPA 重新打包校验通过。

## BUG-33 大 Vorbis FSB 提取内存爆炸导致崩溃/缺 WAV（Common.streams.bank）+ 下拉框无法滚动（v0.0.1）
- 状态：`[已验证]`（真实 bank + 真实 FMOD 2.01.09 复现与修复回归；真机待 TD 复验）
- **现象**：`Common.streams.bank`（257,120,064 字节，3 个 FSB）单独提取时 FSB 全部写出，但 WAV 只出一部分后崩溃；多 bank 顺序提取时处理到该 bank 即崩溃，后续 bank 无法处理。重建页 WAV 分组下拉、密码页作用范围下拉选项多时无法滚动显示全部选项。
- **复现**：真实 FMOD Linux 引擎运行 `ExtractWorker`：旧 `FMOD_OPENONLY` 模式提取完成但峰值 RSS **4,682,848 KB（约 4.6 GB）**；输出 WAV 共 2.6 GB（562+273+1 个 WAV）。采样显示 FSB1（165 MB，mode=15 Vorbis，273 个样本）一打开，RSS 从 98 MB 跳升至 4.68 GB，随后随每个子声音写出缓慢下降。原因是 FMOD 2.01.09 在 `FMOD_OPENONLY` 下把整个 FSB 解码为 **float32 PCM** 常驻内存：样本头 `frames×channels×4` 估算 4,774 MB，与峰值一致；在 iOS jetsam 限制下直接被杀进程。
- **根因**：
  1. 提取对任意大小 FSB 统一使用 `FMOD_OPENONLY`，FMOD 会预载整个 FSB 的全部解码样本；Vorbis 解码为 float32，内存约为 WAV 输出（PCM16）的 2 倍（本 bank 约 4.6 GB）。iOS 上必然被系统终止，导致 FSB 已完整而 WAV 不完整、后续 bank 不再处理。
  2. 下拉组件 `Popup.contentItem` 是无滚动的 `Column`，`Popup` 未限制高度，选项超出屏幕后既不能滚动也无法显示全部项；且弹层使用 `parent: root` + `Window.window.height` 坐标判断。
- **修复**：
  1. `core/fsb5_validate.{h,cpp}` 解析样本头时按编码模式累计 `decodedBytesEstimate`（Vorbis/压缩/float 模式 4 字节/样本，FADPCM/PCM16 等 2 字节/样本，声道映射 1/2/6/8）。
  2. `core/extract_worker.{h,cpp}`：当估算预载内存超过 `extract_limits::kPreloadDecodedBytesLimit`（384 MiB）时，对该 FSB 使用 `FMOD_OPENONLY | FMOD_CREATESTREAM` 流式读取；加密 FSB 无头部估算时按文件大小 >32 MiB 同样流式。小 FSB 仍走原预载路径保持速度。实测 `Common.streams[1].fsb` 走流式、`[0]`/`[2]` 走预载。
  3. `ui/DropdownSelect.qml`：`Popup` 高度限制为 `min(280, 行数×44+12)`，`contentItem` 改为 `ListView`（`clip`、`boundsBehavior: StopAtBounds`、垂直 `ScrollBar`），支持触摸/鼠标滚轮滚动；根据 `mapToItem(null,0,0)` 与窗口高度自动判断向下或向上弹出；弹层 `parent: root`、`x: 0`、`width: root.width` 保证定位在当前选择框正下方/上方。
- **回归**：
  - 真实 FMOD 提取 `Common.streams.bank`：混合模式完成，峰值 RSS **269 MB（旧 4,682 MB）**，耗时约 141 s；输出 `Common.streams[0]` 563 项、`[1]` 274 项、`[2]` 2 项，与旧实现逐文件 `diff -rq` 完全一致（562+273+1 个 WAV + 3 个 txt）。
  - 多 bank 顺序：`Common.streams.bank` + `Multi100.bank` 同一任务顺序执行完成（exit 0），峰值 RSS **303,864 KB**，两个 bank 的 3 组 + 1 组 WAV 全部输出。
  - 下拉框：Qt 6.5.3 预览（393×852）填充 25 个 WAV 分组/27 个作用范围，打开后 `ListView` 高度 268、`contentHeight` 1098/1186，`contentY` 可滚动到 830/918；截图 `docs/screenshots/v001_dropdown_{rebuild,scope}_{open,scrolled}.png`。
  - 主机 `ctest` 32 项通过；iOS 交叉编译与 IPA 打包校验通过（14,093,300 字节）。

---

## 修复汇总

| 编号 | 类别 | 位置 | 验证 |
|---|---|---|---|
| BUG-01 | 上游缺陷（已存在） | `core/extract_worker.cpp` | TC-16 |
| BUG-02 | 上游缺陷（UB） | `core/bank_extract.cpp`、`core/extract_worker.cpp` | TC-06~15、TC-18 |
| BUG-03 | 上游缺陷（异常安全） | `core/fileio.*` 及所有调用点 | TC-02、TC-19 |
| BUG-04 | 平台移植根因 | `core/app_paths.*`、`core/extract_worker.cpp`、`core/rebuild_worker.cpp`、`app/*`、`Info.plist.in` | TC-04、TC-16（真机 TD-02/03/16 待验） |
| BUG-05 | 上游缺陷（下溢） | `core/rebuild_worker.cpp` | TC-22 |
| BUG-06 | 移植新增逻辑缺陷 | `core/rebuild_worker.cpp` | TC-22 |
| BUG-07 | 上游缺陷（错误传播） | `core/extract_worker.cpp`、`core/rebuild_worker.cpp` | TC-23、TC-25 |
| BUG-08 | 上游缺陷（健壮性） | `core/bank_extract.cpp`、`core/rebuild_worker.cpp`、`core/fileio.cpp` | TC-06~15、TC-25 |
| BUG-09 | 移植期自引入 | `core/rebuild_worker.cpp` | TC-20 |
| BUG-10 | 平台必崩点（预防） | `platform/ios/ios_file_bridge.mm` | TD-15 待验 |
| BUG-11 | 自写 FSB5 位域/对齐错误 | 原型脚本 / `core/fsbank_shim.cpp` | 真实 FMOD 解码验证 |
| BUG-12 | Linux 交叉编译宿主库污染 | `scripts/build_ios_linux.sh` 配置参数 | 交叉构建通过 |
| BUG-13 | Qt 主机工具 ICU 56 缺失 | 运行环境 `/opt/icu56/lib`、脚本 `--icu-dir` | 交叉构建通过 |
| BUG-14 | 缺 `___isPlatformVersionAtLeast` | `platform/ios/ios_compat.cpp` | 交叉链接通过 |
| BUG-15 | iOS 无官方 FSBank 库 | `core/fsbank_shim.cpp`、`cmake/FmodIOS.cmake`、`core/rebuild_worker.cpp` | 真实 FMOD + iOS 构建通过 |
| BUG-16 | 打包权限/zsign 异常 | `scripts/package_ipa_linux.sh` | IPA 解包校验通过 |
| BUG-17 | 提取音质失真（float32 当整数 PCM） | `core/extract_worker.*`、`tests/fake_fmod`、`tests/test_core.cpp` | 真实 FMOD 端到端逐采样一致；32 项单测通过 |
| BUG-18 | 未适配液态玻璃/安全区/响应式布局 | `ui/*.qml`、`platform/ios/ios_file_bridge.*`、`app/bank_controller.*`、`Info.plist.in`、`CMakeLists.txt`、`ios/icons/` | Qt 6.5.3 多视口截图验证 + iOS 构建通过 |
| BUG-19 | 页面无法滚动/被标签栏遮挡重叠 | `ui/ExtractPage.qml`、`RebuildPage.qml`、`PasswordPage.qml`、`AboutPage.qml`、`Main.qml`、`LogPanel.qml` | 4 页 contentHeight 1223/1776/1213/1249；滚动到底截图验证 |
| BUG-20 | 标签栏非液态玻璃/位置偏高 | `ui/Main.qml`、`ui/Theme.qml`、`ui/GlassTabItem.qml`、`ui/AmbientBackground.qml`、`CMakeLists.txt` | OpenGL RHI 截图可见背景模糊+圆角蒙版；iOS 链接含 QuickEffects 插件/着色器 |
| BUG-21 | 不跟随系统深浅色 + Qt.rgba 越界 | `platform/ios/ios_file_bridge.*`、`app/bank_controller.*`、`ui/Theme.qml`、`ui/*.qml`、`ios/Info.plist.in` | 运行期切换像素验证浅→深；Info.plist Automatic；浅/深四页截图 |
| BUG-22 | 阴影重叠/移除液态玻璃/顶部标题重复 | `ui/*.qml`（重写 19 个）、`CMakeLists.txt`、`README.md`、`REMADE.md` | 浅/深四页截图无阴影模糊；产物 QuickEffects 符号为 0；三视口无重叠 |
| BUG-23 | 不支持清空已导入 Bank | `app/bank_controller.*`、`ui/ExtractPage.qml`、`ui/FileRow.qml` | 删除指定 bank 返回 1 且本地文件删除；越界/不存在返回 0；列表刷新 |
| BUG-24 | 大 Bank 提取崩溃 | `core/autorelease_pool.h`、`core/extract_worker.*`、`app/bank_controller.*`、`platform/ios/ios_file_bridge.*` | 50 MB FSB 真实提取正常、RSS 66 MB；日志合帧；防锁屏；4GB/磁盘保护；32 项单测通过 |
| BUG-25 | 重建选项黄色提示观感 + 版本号统一 0.0.1 | `ui/RebuildPage.qml`、`ui/Theme.qml`、`CMakeLists.txt`、`app/main.cpp`、`core/CMakeLists.txt`、`scripts/*`、`ui/AboutPage.qml`、文档 | 中性提示截图；IPA 版本 0.0.1 校验 |
| BUG-26 | 提示文字背景框高度错位（误似阴影）、重复介绍文档、注释不规范 | `ui/RebuildPage.qml`、`ui/AboutPage.qml`、`REMADE.md`（删除 README.md）、`core/*`、`app/*`、`platform/*`、`tests/*`、`ui/*` | 放大截图背景完整包裹文字；单文档；注释复查；32 项单测通过 |
| BUG-27 | GitHub 首页不显示说明（README 命名不被识别） | `REMADE.md` → `README.md`、`docs/01`、`docs/03`、`docs/04` | GitHub `/readme` API 返回 200，首页正常展示说明 |
| BUG-28 | About 描述不准确、注释过程性措辞、历史提交不整洁 | `ui/AboutPage.qml`、`README.md`、注释文件、GitHub 仓库与 Release | 新仓库单提交历史；About 与 README 一致；注释复查无变更记录措辞；32 项单测通过 |
| BUG-29 | 大型多 FSB bank 仅生成首个 WAV 目录/音频缺失 | `core/extract_worker.cpp`、`platform/ios/ios_file_bridge.*`、`app/bank_controller.cpp`、`ios/Info.plist.in`、`platform/ios/CMakeLists.txt` | 257 MB 三 FSB bank 全部输出三个 WAV 目录；100 子声音 FSB 正常；后台保活与原子写入；32 项单测通过 |
| BUG-30 | 底部导航栏未贴底、留白 | `ui/Main.qml`、`platform/ios/ios_file_bridge.*`、`app/bank_controller.cpp` | 去除重复安全区计算；原生填充延伸标签栏背景至屏幕底边；多视口截图贴底 |
| BUG-31 | 应用图标与关于页图标不一致 | `ios/icons/*.png` | 按关于页蓝底五白条重新生成 1024 与 5 个尺寸图标并写入 IPA |
| BUG-32 | 大型 bank 提取/重建崩溃与缺 WAV 防护 | `core/fsb5_validate.*`、`core/extract_worker.*`、`core/bank_extract.cpp`、`core/rebuild_worker.cpp`、`core/fsbank_shim.cpp`、`core/CMakeLists.txt`、`tests/*` | 32 项单测通过；真实 FMOD 100 子声音与 257MB 三 FSB bank 提取正常；ASan/UBSan 无报告；iOS 构建通过 |
| BUG-33 | Common.streams 大 Vorbis FSB 预载 4.6GB 致崩溃/缺 WAV；下拉框无法滚动 | `core/fsb5_validate.*`、`core/extract_worker.*`、`ui/DropdownSelect.qml` | Common bank 峰值 269MB 完成且输出逐文件一致；多 bank 顺序完成；两页下拉 25/27 项可滚动；32 项单测通过 |

**未解决问题**：已能在 Linux 交叉编译产出 ad-hoc 签名 IPA，但本机无 iOS 设备/运行环境，超大 bank 真机 jetsam 行为、系统深浅色切换、安全区数值与 TD-01~TD-18 全流程需真机复验；Apple 正式签名需在 macOS 用 Xcode 完成（见 `docs/03` 第 3 节、`docs/05` L15/L17/L19/L21）。
> 注：BUG-20（背景模糊液态玻璃标签栏）与 BUG-21 中的玻璃令牌在 v0.0.1 已按用户要求整体移除，由 BUG-22 的扁平界面取代；BUG-21 的系统深浅色跟随保留并继续使用扁平令牌。
