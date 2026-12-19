#ifndef FBANK_IOS_FILE_BRIDGE_H
#define FBANK_IOS_FILE_BRIDGE_H

#include <QString>
#include <QStringList>
#include <QVariantMap>
#include <functional>

/**
 * iOS 平台文件桥（Objective-C++ 实现）：
 *  - importFiles: 弹出 UIDocumentPickerViewController（Files App），把用户选中的文件复制到应用沙盒 destDir；
 *  - sharePaths:  弹出 UIActivityViewController（系统分享面板），用于把结果导出到“文件”/AirDrop 等。
 *
 * 回调始终在主线程触发。非 iOS 平台不要链接本文件（host 单元测试不依赖它）。
 */
class IosFileBridge
{
public:
    /**
     * @param extensions 允许的文件扩展名（不含点），例如 {"bank"} / {"txt"} / {"wav"}
     * @param multiple   是否允许多选
     * @param destDir    沙盒内目标目录（必须位于 Documents 下）
     * @param onCompleted 完成回调，参数为已复制到 destDir 的目标路径列表（取消时为空）
     */
    static void importFiles(const QStringList &extensions,
                            bool multiple,
                            const QString &destDir,
                            const std::function<void(const QStringList &)> &onCompleted);

    /** 通过系统分享面板导出若干沙盒文件（或文件 URL）。 */
    static void sharePaths(const QStringList &paths);

    /**
     * 读取当前 key window 的安全区（刘海/Dynamic Island、底部 Home 指示条）。
     * 返回 {"top": <pt>, "bottom": <pt>}；主线程安全（非主线程会同步派发到主线程）。
     */
    static QVariantMap safeAreaMetrics();

    /**
     * 读取系统外观是否为深色（UIKit traitCollection.userInterfaceStyle == Dark）。
     * 主线程安全（非主线程会同步派发到主线程）。
     */
    static bool systemDarkMode();

    /** 提取/重建等长任务期间关闭自动锁屏（idleTimerDisabled），结束后恢复。 */
    static void setIdleTimerDisabled(bool disabled);

    /** 长任务运行期间启用后台保活（后台任务 + 静音音频会话），任务结束后关闭。 */
    static void setBackgroundExecutionEnabled(bool enabled);

    /** 设置状态栏与底部安全区填充色，使导航栏背景延伸至屏幕底边。 */
    static void applyChromeColors(bool dark);

private:
    IosFileBridge() = delete;
};

#endif // FBANK_IOS_FILE_BRIDGE_H
