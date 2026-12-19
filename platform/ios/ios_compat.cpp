// Linux 交叉编译 iOS 时的运行时兼容层。
//
// 背景：Xcode 的 clang_rt.ios 运行库提供以下可用性检查辅助符号，Qt 6 静态库
// （uikit / QtGui）会引用它；Linux 上的 clang 没有 Apple 运行时库，因此在链接阶段
// 会报 undefined symbol: ___isPlatformVersionAtLeast。
//
// 这里以与 Apple ABI 一致的 C 符号名提供一个实现：读取
// 读取 sysctl kern.osproductversion 返回的系统号（如 "16.5"），再与请求阈值比较。
// 该文件仅在 Linux 交叉编译 iOS 时加入目标（macOS 上直接使用 Xcode 运行时库）。
#include <sys/sysctl.h>
#include <stdio.h>

extern "C" int __isPlatformVersionAtLeast(unsigned int platform, int major, int minor, int patch)
{
    // platform 取值沿用 Apple 约定：1 macOS, 2 iOS, 3 tvOS, 4 watchOS, 7 iOS Simulator...
    if (platform != 2 && platform != 7)
        return 1;

    static int curMajor = -1;
    static int curMinor = 0;
    static int curPatch = 0;
    if (curMajor < 0) {
        char buf[64] = {0};
        size_t len = sizeof(buf) - 1;
        curMajor = 15;
        curMinor = 0;
        curPatch = 0;
        if (sysctlbyname("kern.osproductversion", buf, &len, nullptr, 0) == 0 && buf[0])
            sscanf(buf, "%d.%d.%d", &curMajor, &curMinor, &curPatch);
    }
    if (curMajor != major)
        return curMajor > major;
    if (curMinor != minor)
        return curMinor > minor;
    return curPatch >= patch;
}
