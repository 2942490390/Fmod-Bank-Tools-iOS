#ifndef FBANK_APP_PATHS_H
#define FBANK_APP_PATHS_H

#include <QString>

/**
 * 应用沙盒内的目录布局。
 *
 * iOS 上 .app bundle 是只读的，且进程工作目录不可依赖，因此所有读写目录统一位于
 * 注入的 root（iOS 上为 Documents 目录）之下。core 层不感知具体平台路径。
 *
 * 目录布局：
 *   <root>/bank      导入的 .bank 与密码文件（password.txt / <Bank>.txt）
 *   <root>/wav       提取出的 wav 目录（<Bank>[n]/xxx.wav + <Bank>[n].txt）
 *   <root>/build     重建生成的 .bank
 *   <root>/fsb       中间产物 FSB（内部临时目录，可清理）
 *   <root>/fsbcache  FSBank 编码缓存（内部临时目录）
 */
class AppPaths
{
public:
    AppPaths() = default;
    explicit AppPaths(const QString &rootDir);

    QString root() const { return m_root; }
    QString bankDir() const;
    QString wavDir() const;
    QString buildDir() const;
    QString fsbDir() const;
    QString cacheDir() const;
    QString configFile() const;

    /** 创建全部目录；任何一级创建失败返回 false 并写入 error。 */
    bool ensureLayout(QString *error = nullptr) const;

    /** 越界防护：path 必须位于 root 之内（用于拦截 ".." 逃逸与绝对路径注入）。 */
    bool isInsideRoot(const QString &path) const;

private:
    QString m_root;
};

#endif // FBANK_APP_PATHS_H
