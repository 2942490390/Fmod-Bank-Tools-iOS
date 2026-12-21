#ifndef FMODBANK_FSB5_VALIDATE_H
#define FMODBANK_FSB5_VALIDATE_H

#include <QString>

namespace fsb5 {

struct HeaderInfo
{
    quint32 version = 0;
    quint32 numSamples = 0;
    quint32 sampleHeaderSize = 0;
    quint32 nameTableSize = 0;
    quint32 dataSize = 0;
    quint32 mode = 0;
    quint64 dataStart = 0;
    quint64 decodedBytesEstimate = 0;
};

/**
 * 读取并校验明文 FSB5 文件的头部、样本头 chunk 链与数据区边界。
 * 只做边界检查，不修改文件；失败时返回 false 并在 error 写入具体原因。
 */
bool validateFile(const QString &path, HeaderInfo *info = nullptr, QString *error = nullptr);

} // namespace fsb5

#endif // FMODBANK_FSB5_VALIDATE_H
