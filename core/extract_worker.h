#ifndef EXTRACT_WORKER_H
#define EXTRACT_WORKER_H

#include <QObject>
#include <QThread>
#include <QFile>
#include <QDir>
#include <QFileInfo>

#include "app_paths.h"
#include "global_errors.h"
#include "fmod_text.h"

/**
 * 提取任务执行器：扫描 AppPaths::bankDir() 下的全部 .bank，
 * 拆出 FSB → 用 FMOD 解码出 wav 与 wav 列表 txt。
 * 运行在独立 QThread 中（由 BankController 管理生命周期），自身不触碰 UI。
 */
class ExtractWorker : public QObject
{
    Q_OBJECT
public:
    explicit ExtractWorker(const AppPaths &paths, bool validateFsb5 = true, QObject *parent = nullptr);

private:
    ErrorChecks handleExtractionError(ErrorChecks errorChecks,
                                      const QString &bankFile,
                                      const QString &bankPath,
                                      FMOD_CREATESOUNDEXINFO &exinfo,
                                      QByteArray &keyStorage);
    ErrorChecks handlePasswordProtectedBank(const QString &bankPath,
                                            FMOD_CREATESOUNDEXINFO &exinfo,
                                            QByteArray &keyStorage);
    ErrorChecks processSubSounds(FMOD_SOUND *sound,
                                 const QFileInfo &bankFileInfo,
                                 const QString &wavDir,
                                 quint32 fsbIndex);
    void writeFilenamesToFile(const QStringList &filenames, const QString &outputFilePath);

public slots:
    void extract_fsb();

signals:
    void progressUpdated(int value);
    void updateConsole(QString result);
    void taskFinished(QString result);

private:
    AppPaths m_paths;
    bool m_validateFsb5 = true;
};

// ================================================
// 标准 44 字节 RIFF/WAVE PCM16 头
// ================================================
// 采用标准 RIFF/WAVE PCM 布局：fmt 块长度 16，blockAlign = channels * bytesPerSample。
#pragma pack(push, 1)
struct WAVHeader {
    char riff[4] = {'R', 'I', 'F', 'F'};
    quint32 headerLength = 0; // RIFF 块大小 = 文件总字节 - 8 = 36 + dataSize
    char wave[4] = {'W', 'A', 'V', 'E'};
    char fmt[4] = {'f', 'm', 't', ' '};
    quint32 fmtChunkLen = 16; // PCM 标准 fmt 块长度固定 16
    quint16 formatType = 1;   // 1 = Uncompressed Integer PCM
    quint16 numChannels = 0;
    quint32 sampleRate = 0;
    quint32 bytesPerSecond = 0;
    quint16 bytesPerSample = 0; // blockAlign = numChannels * (bitsPerChannel / 8)
    quint16 bitsPerChannel = 16;
    char data[4] = {'d', 'a', 't', 'a'};
    quint32 dataSize = 0;
};
#pragma pack(pop)
static_assert(sizeof(WAVHeader) == 44, "WAVHeader must be the standard 44-byte PCM header");

// RIFF/WAVE 的块大小字段为 32 位，单条 WAV 的数据部分上限为 0xFFFFFFFF - 36 字节。
namespace extract_limits {
constexpr quint64 kMaxWavDataBytes = 0xFFFFFFFFull - 36ull;
constexpr quint64 kPreloadDecodedBytesLimit = 384ull * 1024ull * 1024ull;
}

#endif // EXTRACT_WORKER_H
