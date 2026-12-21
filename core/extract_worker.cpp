#include "extract_worker.h"
#include "bank_extract.h"
#include "fileio.h"
#include "autorelease_pool.h"
#include "fsb5_validate.h"

#include <QDir>
#include <QFileInfo>
#include <QStorageInfo>
#include <QSaveFile>

#include <cmath>
#include <cstring>

namespace {

// 将 FMOD 解码输出的样本统一转换为小端 16-bit PCM。
// 支持 PCM8/PCM16/PCM24/PCM32/PCMFLOAT；float 样本钳制到 [-1, 1] 后映射到 16-bit 有符号整数。
void convertSamplesToPcm16(FMOD_SOUND_FORMAT format, int bits, const char *src,
                           quint32 sampleCount, char *dst)
{
    if (sampleCount == 0)
        return;

    if (format == FMOD_SOUND_FORMAT_PCM16) {
        std::memcpy(dst, src, static_cast<size_t>(sampleCount) * 2);
        return;
    }

    const uchar *in = reinterpret_cast<const uchar *>(src);
    for (quint32 i = 0; i < sampleCount; ++i) {
        int v = 0;
        switch (format) {
        case FMOD_SOUND_FORMAT_PCM8:
            // WAV/FMOD 的 8-bit PCM 为无符号，转成有符号并扩展到 16-bit
            v = (static_cast<int>(in[i]) - 128) * 256;
            break;
        case FMOD_SOUND_FORMAT_PCM24: {
            const uchar *p = in + i * 3;
            qint32 s = static_cast<qint32>(p[0]) | (static_cast<qint32>(p[1]) << 8)
                       | (static_cast<qint32>(p[2]) << 16);
            if (s & 0x800000)
                s |= ~0xFFFFFF;
            v = s >> 8;
            break;
        }
        case FMOD_SOUND_FORMAT_PCM32: {
            const uchar *p = in + i * 4;
            const qint32 s = static_cast<qint32>(static_cast<quint32>(p[0])
                                                 | (static_cast<quint32>(p[1]) << 8)
                                                 | (static_cast<quint32>(p[2]) << 16)
                                                 | (static_cast<quint32>(p[3]) << 24));
            v = s >> 16;
            break;
        }
        case FMOD_SOUND_FORMAT_PCMFLOAT: {
            float f = 0.0f;
            std::memcpy(&f, in + i * 4, sizeof(f));
            if (!std::isfinite(f))
                f = 0.0f;
            v = static_cast<int>(std::lround(static_cast<double>(f) * 32767.0));
            break;
        }
        default: {
            // 其它格式按位宽从原始字节还原样本
            if (bits == 8)
                v = (static_cast<int>(in[i]) - 128) * 256;
            else if (bits == 32)
                v = static_cast<int>(in[i * 4 + 2] | (in[i * 4 + 3] << 8));
            else
                v = in[i * 2] | (in[i * 2 + 1] << 8);
            break;
        }
        }
        if (v > 32767)
            v = 32767;
        else if (v < -32768)
            v = -32768;
        const quint16 u = static_cast<quint16>(static_cast<qint16>(v));
        dst[i * 2] = static_cast<char>(u & 0xFF);
        dst[i * 2 + 1] = static_cast<char>((u >> 8) & 0xFF);
    }
}


// 将子声音名称规范为 iOS 可用的单个文件名（不含扩展名）。
QString safeWavBaseName(const QString &rawName, int index)
{
    QString name = fileio::sanitizeFileName(rawName);
    for (QChar &c : name) {
        const ushort u = c.unicode();
        if (u == '"' || u == '*' || u == '?' || c == '<' || c == '>' || c == '|')
            c = QLatin1Char('_');
    }
    name = name.trimmed();
    while (name.endsWith(QLatin1Char('.')) || name.endsWith(QLatin1Char(' ')))
        name.chop(1);
    if (name.isEmpty() || name == QStringLiteral(".") || name == QStringLiteral(".."))
        name = QStringLiteral("sound_%1").arg(index);

    const int kMaxBaseBytes = 160;
    while (!name.isEmpty() && name.toUtf8().size() > kMaxBaseBytes)
        name.chop(1);
    name = name.trimmed();
    while (name.endsWith(QLatin1Char('.')) || name.endsWith(QLatin1Char(' ')))
        name.chop(1);
    if (name.isEmpty())
        name = QStringLiteral("sound_%1").arg(index);
    return name;
}

} // namespace

ExtractWorker::ExtractWorker(const AppPaths &paths, bool validateFsb5, QObject *parent)
    : QObject(parent)
    , m_paths(paths)
    , m_validateFsb5(validateFsb5)
{
}

void ExtractWorker::extract_fsb()
{
    ScopedAutoreleasePool taskPool;
    bool hadError = false;

    QString layoutError;
    if (!m_paths.ensureLayout(&layoutError)) {
        emit updateConsole(QStringLiteral("Error: %1").arg(layoutError));
        emit taskFinished(GlobalErrors::errorToString(ErrorChecks::WriteFailure));
        emit progressUpdated(0);
        return;
    }

    const QDir bankDirectory(m_paths.bankDir());
    const QStringList bankFileList = bankDirectory.entryList(QStringList() << QStringLiteral("*.bank"),
                                                              QDir::Files, QDir::Name);
    if (bankFileList.isEmpty()) {
        emit taskFinished(GlobalErrors::errorToString(ErrorChecks::BankFileNotFound));
        emit progressUpdated(0);
        return;
    }

    // 整个提取任务复用一个 FMOD 系统，并禁用音频输出设备，仅做解码。
    FMOD_SYSTEM *system = nullptr;
    FMOD_RESULT result = FMOD_System_Create(&system);
    if (result != FMOD_OK) {
        emit updateConsole(fmodErrorText(result));
        emit taskFinished(QStringLiteral("Bank Extraction was unsuccessful !!!! See the log for details."));
        emit progressUpdated(0);
        return;
    }
    result = FMOD_System_SetOutput(system, FMOD_OUTPUTTYPE_NOSOUND);
    if (result == FMOD_OK)
        result = FMOD_System_Init(system, 1, FMOD_INIT_NORMAL, nullptr);
    if (result != FMOD_OK) {
        emit updateConsole(fmodErrorText(result));
        FMOD_System_Release(system);
        emit taskFinished(QStringLiteral("Bank Extraction was unsuccessful !!!! See the log for details."));
        emit progressUpdated(0);
        return;
    }

    int i = 0;
    for (const QString &bankFile : bankFileList) {
        const QString bankPath = bankDirectory.filePath(bankFile);
        const QFileInfo bankFileInfo(bankPath);
        const QString newLine = (i == 0) ? QString() : QStringLiteral("\n");
        emit updateConsole(QStringLiteral("%1***** Initializing Fmod Bank file - %2 *****").arg(newLine, bankFile));

        quint32 fsbCount = 0;
        ErrorChecks bankResult = bank_extract::extract(bankPath, m_paths.fsbDir(), fsbCount);

        // 每个 bank 使用独立的 FMOD 参数块；加密密钥由 keyStorage 持有，
        // 生命周期覆盖整个 FSB 解码循环。
        FMOD_CREATESOUNDEXINFO exinfo = {};
        exinfo.cbsize = sizeof(FMOD_CREATESOUNDEXINFO);
        QByteArray keyStorage;

        if (bankResult != ErrorChecks::Success) {
            bankResult = handleExtractionError(bankResult, bankFile, bankPath, exinfo, keyStorage);
            if (bankResult != ErrorChecks::Success) {
                hadError = true;
                continue;
            }
        }

        if (fsbCount == 0) {
            hadError = true;
            continue;
        }

        const QString bankBase = bankFileInfo.completeBaseName();

        for (quint32 j = 0; j < fsbCount; ++j) {
            ScopedAutoreleasePool fsbPool;
            const QString fsbPath = QDir(m_paths.fsbDir()).filePath(QStringLiteral("%1[%2].fsb").arg(bankBase).arg(j));
            const QString wavGroup = QStringLiteral("%1[%2]").arg(bankBase).arg(j);
            QDir().mkpath(QDir(m_paths.wavDir()).filePath(wavGroup));

            if (!QFileInfo::exists(fsbPath)) {
                emit updateConsole(QStringLiteral("Error, %1[%2].fsb file is missing !!!").arg(bankBase).arg(j));
                hadError = true;
                continue;
            }

            emit updateConsole(QStringLiteral("\nExtracting fsb file - %1\n").arg(QFileInfo(fsbPath).fileName()));

            fsb5::HeaderInfo fsbInfo;
            bool haveFsbInfo = false;
            if (m_validateFsb5 && keyStorage.isEmpty()) {
                QString fsbError;
                if (!fsb5::validateFile(fsbPath, &fsbInfo, &fsbError)) {
                    emit updateConsole(QStringLiteral("Error: %1 failed FSB5 validation: %2; skipped.")
                                           .arg(QFileInfo(fsbPath).fileName(), fsbError));
                    hadError = true;
                    continue;
                }
                haveFsbInfo = true;
            }

            // 预载模式会把整个 FSB 的解码 PCM 一次性放入内存；超过阈值时改用流式读取。
            bool useStream = false;
            if (haveFsbInfo)
                useStream = fsbInfo.decodedBytesEstimate > extract_limits::kPreloadDecodedBytesLimit;
            else if (!keyStorage.isEmpty())
                useStream = QFileInfo(fsbPath).size() > 32LL * 1024LL * 1024LL;
            const FMOD_MODE openMode = FMOD_OPENONLY | (useStream ? FMOD_CREATESTREAM : 0);
            if (useStream) {
                emit updateConsole(QStringLiteral("%1: decoded PCM exceeds %2 MB, using streaming decode.")
                                       .arg(QFileInfo(fsbPath).fileName())
                                       .arg(extract_limits::kPreloadDecodedBytesLimit / (1024ull * 1024ull)));
            }

            FMOD_SOUND *sound = nullptr;
            result = FMOD_System_CreateSound(system, fsbPath.toUtf8().constData(), openMode, &exinfo, &sound);
            if (result != FMOD_OK) {
                emit updateConsole(QStringLiteral("%1: %2").arg(QFileInfo(fsbPath).fileName(), fmodErrorText(result)));
                hadError = true;
                continue;
            }

            bankResult = processSubSounds(sound, bankFileInfo, m_paths.wavDir(), j);
            if (bankResult != ErrorChecks::Success)
                hadError = true;

            if (sound)
                FMOD_Sound_Release(sound);
        }

        i++;
        emit progressUpdated(0);
    }

    FMOD_System_Release(system);

    if (!hadError)
        emit taskFinished(GlobalErrors::errorToString(ErrorChecks::ExtSuccess));
    else
        emit taskFinished(QStringLiteral("Bank Extraction was unsuccessful !!!! See the log for details."));

    emit progressUpdated(0);
}
ErrorChecks ExtractWorker::handleExtractionError(ErrorChecks errorChecks,
                                                 const QString &bankFile,
                                                 const QString &bankPath,
                                                 FMOD_CREATESOUNDEXINFO &exinfo,
                                                 QByteArray &keyStorage)
{
    switch (errorChecks) {
    case ErrorChecks::InvalidRIFF:
    case ErrorChecks::InvalidFEV:
    case ErrorChecks::InvalidVersion:
    case ErrorChecks::InvalidLIST:
    case ErrorChecks::InvalidPROJ:
    case ErrorChecks::InvalidBNKI:
    case ErrorChecks::InvalidChunk:
    case ErrorChecks::ExtSndhOffsetSizeError:
    case ErrorChecks::NoFSBFoundInBank:
    case ErrorChecks::BankFileNotFound:
    case ErrorChecks::WriteFailure:
        emit updateConsole(GlobalErrors::errorToString(errorChecks) + bankFile);
        return errorChecks;
    case ErrorChecks::IsEncrypted:
        return handlePasswordProtectedBank(bankPath, exinfo, keyStorage);
    default:
        emit updateConsole(QStringLiteral("Unknown error with bank file: %1").arg(bankFile));
        return errorChecks;
    }
}

ErrorChecks ExtractWorker::handlePasswordProtectedBank(const QString &bankPath,
                                                       FMOD_CREATESOUNDEXINFO &exinfo,
                                                       QByteArray &keyStorage)
{
    const QFileInfo bankInfo(bankPath);
    const QDir bankDir(bankInfo.path());
    const QString passwordTextFile = bankDir.filePath(QStringLiteral("password.txt"));
    const QString passwordBankTextFile = bankDir.filePath(QStringLiteral("%1.txt").arg(bankInfo.completeBaseName()));

    // 优先使用同名 <Bank>.txt；没有则回退到全局 password.txt
    QString chosen;
    if (QFileInfo::exists(passwordBankTextFile))
        chosen = passwordBankTextFile;
    else if (QFileInfo::exists(passwordTextFile))
        chosen = passwordTextFile;

    if (chosen.isEmpty()) {
        emit updateConsole(QStringLiteral("%1%2 with password for decryption.")
                               .arg(GlobalErrors::errorToString(ErrorChecks::PasswordFileNotFound), passwordBankTextFile));
        return ErrorChecks::PasswordFileNotFound;
    }

    bool ok = false;
    QStringList lines = fileio::readTextFileToQStringList(chosen, &ok);
    if (!ok) {
        emit updateConsole(QStringLiteral("Error: cannot read password file: %1").arg(chosen));
        return ErrorChecks::PasswordFileNotFound;
    }

    QString password = lines.isEmpty() ? QString() : lines.first();
    while (password.endsWith(QLatin1Char('\r')))
        password.chop(1);

    if (password.isEmpty()) {
        emit updateConsole(QStringLiteral("%1%2\n").arg(GlobalErrors::errorToString(ErrorChecks::PasswordEmpty), chosen));
        return ErrorChecks::PasswordEmpty;
    }

    keyStorage = password.toUtf8();
    exinfo.encryptionkey = keyStorage.constData();

    emit updateConsole(QStringLiteral("Decrypting bank file with password from: %1").arg(QFileInfo(chosen).fileName()));
    return ErrorChecks::Success;
}

ErrorChecks ExtractWorker::processSubSounds(FMOD_SOUND *sound,
                                            const QFileInfo &bankFileInfo,
                                            const QString &wavDir,
                                            quint32 fsbIndex)
{
    FMOD_RESULT result;
    int numsubsounds = 0;

    const QString bankBase = bankFileInfo.completeBaseName();
    const QString wavPath = QStringLiteral("%1/%2[%3]/").arg(wavDir, bankBase).arg(fsbIndex);

    // 无条件创建输出目录，避免目录不存在时写入失败。
    QDir dir(wavPath);
    if (dir.exists())
        dir.removeRecursively();
    if (!QDir().mkpath(wavPath)) {
        emit updateConsole(QStringLiteral("Error: cannot create wav directory: %1").arg(wavPath));
        return ErrorChecks::WriteFailure;
    }

    result = FMOD_Sound_GetNumSubSounds(sound, &numsubsounds);
    if (result != FMOD_OK) {
        emit updateConsole(fmodErrorText(result));
        return ErrorChecks::WriteFailure;
    }

    QStringList txtFileNames;
    bool hadError = false;

    for (int j = 0; j < numsubsounds; ++j) {
        ScopedAutoreleasePool subsoundPool;
        FMOD_SOUND *sound_to_play = nullptr;
        FMOD_SOUND_TYPE stype;
        FMOD_SOUND_FORMAT sformat;

        unsigned int length = 0, dataLen = 0;
        const unsigned int nameLength = 256;
        int schannels = 0, sbits = 0, priority = 0;
        char subsoundsName[257] = {};
        float ssamplerate = 0;

        result = FMOD_Sound_GetSubSound(sound, j, &sound_to_play);
        if (result != FMOD_OK) {
            emit updateConsole(fmodErrorText(result));
            hadError = true;
            continue;
        }

        result = FMOD_Sound_SeekData(sound_to_play, 0);
        if (result == FMOD_OK)
            result = FMOD_Sound_GetDefaults(sound_to_play, &ssamplerate, &priority);
        if (result == FMOD_OK)
            result = FMOD_Sound_GetFormat(sound_to_play, &stype, &sformat, &schannels, &sbits);
        if (result == FMOD_OK)
            result = FMOD_Sound_GetLength(sound_to_play, &length, FMOD_TIMEUNIT_PCMBYTES);
        if (result == FMOD_OK)
            result = FMOD_Sound_GetName(sound_to_play, subsoundsName, static_cast<int>(nameLength));
        if (result != FMOD_OK) {
            emit updateConsole(fmodErrorText(result));
            FMOD_Sound_Release(sound_to_play);
            hadError = true;
            continue;
        }

        subsoundsName[256] = '\0';
        const QString rawSubsoundName = QString::fromUtf8(subsoundsName);
        QDir dir(wavPath);
        const QString baseName = safeWavBaseName(rawSubsoundName, j);
        QString subsoundName = baseName;
        QString fileName = QStringLiteral("%1.wav").arg(baseName);
        for (int suffix = j; dir.exists(fileName); ++suffix) {
            subsoundName = QStringLiteral("%1_%2").arg(baseName).arg(suffix);
            fileName = QStringLiteral("%1.wav").arg(subsoundName);
        }

        // 源样本布局：FMOD 2.x 对 Vorbis 解码为 float32，对 FADPCM/PCM 为 PCM16 等
        int srcBytesPerSample = 0;
        switch (sformat) {
        case FMOD_SOUND_FORMAT_PCM8: srcBytesPerSample = 1; break;
        case FMOD_SOUND_FORMAT_PCM16: srcBytesPerSample = 2; break;
        case FMOD_SOUND_FORMAT_PCM24: srcBytesPerSample = 3; break;
        case FMOD_SOUND_FORMAT_PCM32: srcBytesPerSample = 4; break;
        case FMOD_SOUND_FORMAT_PCMFLOAT: srcBytesPerSample = 4; break;
        default: break;
        }
        if (schannels <= 0 || srcBytesPerSample <= 0) {
            emit updateConsole(QStringLiteral("Error: unsupported decoded format for %1.wav (format=%2, %3ch, %4bit)")
                                   .arg(subsoundName).arg(static_cast<int>(sformat)).arg(schannels).arg(sbits));
            FMOD_Sound_Release(sound_to_play);
            hadError = true;
            continue;
        }

        const quint32 srcFrameBytes = static_cast<quint32>(srcBytesPerSample) * static_cast<quint32>(schannels);
        const quint32 totalFrames = length / srcFrameBytes;
        const quint32 sampleRate = (ssamplerate > 0.5f)
                                       ? static_cast<quint32>(std::lround(ssamplerate))
                                       : quint32(48000);

        const QString wavName = dir.absoluteFilePath(fileName);
        QSaveFile file(wavName);
        if (!file.open(QIODevice::WriteOnly)) {
            emit updateConsole(QStringLiteral("Wav File is not open for writing: %1").arg(wavName));
            FMOD_Sound_Release(sound_to_play);
            hadError = true;
            continue;
        }

        const quint32 outBlockAlign = static_cast<quint32>(schannels) * 2u;
        const quint64 outBytes = static_cast<quint64>(totalFrames) * outBlockAlign;

        // 单个文件超过 RIFF 32 位大小时报错跳过，避免写入截断的头部。
        if (outBytes > extract_limits::kMaxWavDataBytes) {
            emit updateConsole(QStringLiteral("Error: %1.wav is too large for WAV/RIFF (%2 bytes); skipped. Split the bank or use shorter audio.")
                                   .arg(subsoundName).arg(outBytes));
            FMOD_Sound_Release(sound_to_play);
            hadError = true;
            continue;
        }

        // 写入前检查剩余磁盘空间（额外预留 16 MiB），空间不足时跳过该文件。
        const QStorageInfo storage(m_paths.root());
        if (storage.isValid() && storage.bytesAvailable() >= 0
            && static_cast<quint64>(storage.bytesAvailable()) < outBytes + 16ull * 1024ull * 1024ull) {
            emit updateConsole(QStringLiteral("Error: not enough free disk space to extract %1.wav (need %2 MB, available %3 MB).")
                                   .arg(subsoundName)
                                   .arg((outBytes + 16ull * 1024ull * 1024ull) / (1024ull * 1024ull))
                                   .arg(static_cast<quint64>(storage.bytesAvailable()) / (1024ull * 1024ull)));
            FMOD_Sound_Release(sound_to_play);
            hadError = true;
            continue;
        }

        WAVHeader header;
        header.headerLength = static_cast<quint32>(36 + outBytes);
        header.numChannels = static_cast<quint16>(schannels);
        header.sampleRate = sampleRate;
        header.bytesPerSecond = sampleRate * outBlockAlign;
        header.bytesPerSample = static_cast<quint16>(outBlockAlign);
        header.bitsPerChannel = 16;
        header.dataSize = static_cast<quint32>(outBytes);

        if (file.write(reinterpret_cast<const char *>(&header), sizeof(header)) != static_cast<qint64>(sizeof(header))) {
            file.cancelWriting();
            emit updateConsole(QStringLiteral("Error: Failed to write wav header data!!!"));
            FMOD_Sound_Release(sound_to_play);
            hadError = true;
            continue;
        }

        // 按字节流读取解码样本，保留跨块未成帧的残余字节。
        const quint32 kChunkFrames = 16384;
        const quint32 kReadBytes = 65536;
        bool chunkError = false;
        bool eof = false;
        quint64 framesWritten = 0;
        QByteArray pending;
        QByteArray readBuf;
        QByteArray srcBuffer;
        QByteArray outBuffer;

        while (framesWritten < totalFrames) {
            const quint32 wantFrames = static_cast<quint32>(
                qMin<quint64>(kChunkFrames, static_cast<quint64>(totalFrames) - framesWritten));
            const quint32 needBytes = wantFrames * srcFrameBytes;

            while (!eof && pending.size() < static_cast<int>(needBytes)) {
                const quint32 request = qMin<quint32>(kReadBytes, needBytes - static_cast<quint32>(pending.size()));
                readBuf.resize(static_cast<int>(request));
                dataLen = 0;
                result = FMOD_Sound_ReadData(sound_to_play, readBuf.data(), request, &dataLen);
                if (result != FMOD_OK) {
                    emit updateConsole(fmodErrorText(result));
                    chunkError = true;
                    break;
                }
                if (dataLen == 0) {
                    eof = true;
                    break;
                }
                if (dataLen > request) {
                    emit updateConsole(QStringLiteral("Error: FMOD read exceeded requested buffer for %1.wav")
                                           .arg(subsoundName));
                    chunkError = true;
                    break;
                }
                pending.append(readBuf.constData(), static_cast<int>(dataLen));
            }
            if (chunkError)
                break;

            const int completeBytes = (pending.size() / static_cast<int>(srcFrameBytes)) * static_cast<int>(srcFrameBytes);
            if (completeBytes == 0) {
                if (!eof) {
                    emit updateConsole(QStringLiteral("Error: FMOD read made no frame progress for %1.wav").arg(subsoundName));
                    chunkError = true;
                }
                break;
            }

            const quint32 framesRead = static_cast<quint32>(completeBytes) / srcFrameBytes;
            const quint32 outSampleCount = framesRead * static_cast<quint32>(schannels);
            outBuffer.resize(static_cast<int>(outSampleCount * 2));
            convertSamplesToPcm16(sformat, sbits, pending.constData(), outSampleCount, outBuffer.data());

            if (file.write(outBuffer) != outBuffer.size()) {
                emit updateConsole(QStringLiteral("Error: Failed to write raw wav chunk audio data!!!"));
                chunkError = true;
                break;
            }
            pending.remove(0, completeBytes);
            framesWritten += framesRead;
        }

        if (!chunkError && framesWritten != totalFrames) {
            const quint64 actualBytes = framesWritten * outBlockAlign;
            header.headerLength = static_cast<quint32>(36 + actualBytes);
            header.dataSize = static_cast<quint32>(actualBytes);
            if (file.seek(0))
                file.write(reinterpret_cast<const char *>(&header), sizeof(header));
        }

        if (chunkError || !file.commit()) {
            file.cancelWriting();
            emit updateConsole(QStringLiteral("Wav writing failed: %1").arg(wavName));
            FMOD_Sound_Release(sound_to_play);
            hadError = true;
            continue;
        }

        const int subSoundsPercent = (numsubsounds > 0) ? 100 * (j + 1) / numsubsounds : 100;
        emit progressUpdated(subSoundsPercent);

        txtFileNames << QStringLiteral("%1.wav").arg(subsoundName);
        if (sformat == FMOD_SOUND_FORMAT_PCM16) {
            emit updateConsole(QStringLiteral("%1: (%2.wav) [Extracting] %3Hz %4ch PCM16")
                                   .arg(j).arg(subsoundName).arg(sampleRate).arg(schannels));
        } else {
            // 记录发生了格式转换的子声音
            emit updateConsole(QStringLiteral("%1: (%2.wav) [Extracting] %3Hz %4ch decoded->PCM16")
                                   .arg(j).arg(subsoundName).arg(sampleRate).arg(schannels));
        }

        FMOD_Sound_Release(sound_to_play);
    }

    writeFilenamesToFile(txtFileNames,
                         QStringLiteral("%1%2[%3].txt").arg(wavPath, bankBase).arg(fsbIndex));

    return hadError ? ErrorChecks::WriteFailure : ErrorChecks::Success;
}

void ExtractWorker::writeFilenamesToFile(const QStringList &filenames, const QString &outputFilePath)
{
    QString error;
    if (!fileio::writeTextFile(outputFilePath, filenames.join(QLatin1Char('\n')) + QLatin1Char('\n'), &error))
        emit updateConsole(QStringLiteral("Error opening file for writing: %1").arg(error));
}
