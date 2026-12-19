#ifndef BANK_EXTRACT_H
#define BANK_EXTRACT_H

#include <QFile>
#include <QString>
#include <QStringList>
#include <QDataStream>
#include "global_errors.h"

/**
 * 从 FMOD .bank（RIFF/FEV 容器）中拆出所有内嵌 FSB 文件。
 * 纯逻辑，不依赖 FMOD 运行时；输出目录由调用方注入（iOS 沙盒约束）。
 */
class bank_extract
{
public:
    /**
     * @param bankPath      源 .bank 路径
     * @param fsbDir        输出 FSB 的目录（不存在会自动创建）
     * @param fsbCount      [out] 拆出的 FSB 数量（失败时为 0 或已解析出的值）
     * @param writtenFsbPaths [out, 可选] 实际写出的 FSB 路径列表
     */
    static ErrorChecks extract(const QString &bankPath,
                               const QString &fsbDir,
                               quint32 &fsbCount,
                               QStringList *writtenFsbPaths = nullptr);

    /** 去掉扩展名后的 bank 基名，用于拼 FSB / WAV 子目录名。 */
    static QString bankBaseName(const QString &bankPath);

private:
    static QString readString(QDataStream &in, int length);

    bank_extract() = delete;
    bank_extract(const bank_extract &) = delete;
    bank_extract &operator=(const bank_extract &) = delete;
};

#endif // BANK_EXTRACT_H
