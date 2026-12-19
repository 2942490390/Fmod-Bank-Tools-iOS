#ifndef FILEIO_H
#define FILEIO_H

#include <QFile>
#include <QString>
#include <QStringList>
#include <QDir>
#include <QFileInfo>
#include <vector>

class fileio
{
public:
    /** 按 chunkSize（默认 256 KiB）把 unCompressedSize 切成多少块。 */
    static quint32 chunkAmount(quint32 unCompressedSize, quint32 chunkSize = 262144);

    /** 每块实际字节数。调用方保证 chunkAmount 与 unCompressedSize 匹配。 */
    static std::vector<quint64> chunkSizes(quint32 unCompressedSize, qint32 chunkAmount, quint32 chunkSize = 262144);

    /** 将相对路径解析为基于当前工作目录的规范化绝对路径。 */
    static QString resolveFolderPath(const QString &inputPath);

    /**
     * 读取文本文件为行列表；空文件返回包含一个空字符串的列表。
     * 打开或读取失败时返回空列表并将 ok 置为 false，不抛出异常。
     */
    static QStringList readTextFileToQStringList(const QString &filePath, bool *ok = nullptr);

    /** 原子写文本文件（先写 .tmp 再 rename），用于密码/配置落盘。 */
    static bool writeTextFile(const QString &filePath, const QString &content, QString *error = nullptr);

    /** 清洗作为文件名使用的字符串，去掉路径分隔符与控制字符。 */
    static QString sanitizeFileName(const QString &name);

private:
    fileio() = delete;
    fileio(const fileio &) = delete;
    fileio &operator=(const fileio &) = delete;
};

#endif // FILEIO_H
