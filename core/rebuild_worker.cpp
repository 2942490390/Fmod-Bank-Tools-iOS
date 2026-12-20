#include "rebuild_worker.h"
#include "fileio.h"
#include "autorelease_pool.h"

#include <QFileInfoList>
#include <QRegularExpression>
#include <QVector>
#include <QByteArray>
#include <vector>
#include <cstring>
#include <QThread>
#include <limits>

RebuildWorker::RebuildWorker(const AppPaths &paths, const RebuildOptions &options, QObject *parent)
    : QObject(parent)
    , m_paths(paths)
    , m_options(options)
{
}

QString RebuildWorker::readPasswordForBank(const QString &bankBase, bool *ok, bool *empty)
{
    if (ok)
        *ok = false;
    if (empty)
        *empty = false;

    const QDir bankDir(m_paths.bankDir());
    const QString globalPwd = bankDir.filePath(QStringLiteral("password.txt"));
    const QString bankPwd = bankDir.filePath(QStringLiteral("%1.txt").arg(bankBase));

    QString chosen;
    if (QFileInfo::exists(bankPwd))
        chosen = bankPwd;
    else if (QFileInfo::exists(globalPwd))
        chosen = globalPwd;
    else
        return QString();

    bool readOk = false;
    const QStringList lines = fileio::readTextFileToQStringList(chosen, &readOk);
    if (!readOk) {
        if (ok)
            *ok = false;
        return chosen; // 路径存在但不可读
    }
    if (ok)
        *ok = true;

    QString pwd = lines.isEmpty() ? QString() : lines.first();
    while (pwd.endsWith(QLatin1Char('\r')))
        pwd.chop(1);
    if (pwd.isEmpty() && empty)
        *empty = true;
    return pwd;
}

void RebuildWorker::rebuild_bank()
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

    // 收集 wav 目录下所有列表 txt（递归子目录）
    QStringList wavTxtList;
    QDirIterator it(m_paths.wavDir(), QStringList() << QStringLiteral("*.txt"), QDir::Files, QDirIterator::Subdirectories);
    while (it.hasNext())
        wavTxtList << it.next();
    wavTxtList.sort();

    if (wavTxtList.isEmpty()) {
        emit taskFinished(GlobalErrors::errorToString(ErrorChecks::TextWavFileOpenFailure));
        emit progressUpdated(0);
        return;
    }

    // 本任务内所有跳过的错误都记录，末尾统一报告失败
    static const QRegularExpression groupSuffixRe(QStringLiteral("\\[\\d+\\]$"));

    int i = 0;
    for (const QString &wavTxt : wavTxtList) {
        const QFileInfo wavFileInfo(wavTxt);
        const QString groupName = wavFileInfo.completeBaseName(); // 形如 Weapons[0]

        // 去掉分组名末尾的 "[数字]" 后缀；没有后缀时保留原名。
        QString bankName = groupName;
        bankName.remove(groupSuffixRe);
        if (bankName.isEmpty())
            bankName = groupName;

        bool readOk = false;
        QStringList wavFiles = fileio::readTextFileToQStringList(wavTxt, &readOk);
        if (!readOk) {
            emit updateConsole(QStringLiteral("Error: cannot read wav list: %1").arg(wavTxt));
            hadError = true;
            continue;
        }
        wavFiles.removeAll(QString());
        if (wavFiles.isEmpty()) {
            emit updateConsole(QStringLiteral("Error: wav list is empty: %1").arg(wavTxt));
            hadError = true;
            continue;
        }

        const QString newLine = (i == 0) ? QString() : QStringLiteral("\n");
        emit updateConsole(QStringLiteral("%1Fmod Bank file: %2.bank").arg(newLine, bankName));

        const QString bankFilePath = QDir(m_paths.bankDir()).filePath(QStringLiteral("%1.bank").arg(bankName));
        const QString bankBasePath = QDir(m_paths.bankDir()).filePath(bankName);

        QString formatLabel = QStringLiteral("Vorbis");
        FSBANK_FORMAT fsbankFormat = FSBANK_FORMAT_VORBIS;
        if (m_options.format == QStringLiteral("pcm")) {
            formatLabel = QStringLiteral("PCM");
            fsbankFormat = FSBANK_FORMAT_PCM;
        } else if (m_options.format == QStringLiteral("fadpcm")) {
            formatLabel = QStringLiteral("FADPCM");
            fsbankFormat = FSBANK_FORMAT_FADPCM;
        }
#ifdef FMODBANK_FSBANK_SHIM
        // iOS 没有官方 FSBank 库，本项目内置兼容编码器输出 PCM16（未压缩）。
        if (m_options.format != QStringLiteral("pcm")) {
            emit updateConsole(QStringLiteral("Note: iOS has no official FSBank library; "
                                              "requested %1 will be written as uncompressed PCM16 FSB5. "
                                              "Rebuilt bank will be larger but loadable by FMOD.")
                                   .arg(formatLabel));
        }
        formatLabel = QStringLiteral("PCM16 (iOS built-in encoder)");
        fsbankFormat = FSBANK_FORMAT_PCM;
#endif
        emit updateConsole(QStringLiteral("Format: %1").arg(formatLabel));
        emit updateConsole(QStringLiteral("Thread Count: %1\n").arg(m_options.cpuThreads));

        if (!QFileInfo::exists(bankFilePath)) {
            emit updateConsole(QStringLiteral("Aborting bank rebuilding, can't find - %1.bank").arg(bankBasePath));
            hadError = true;
            continue;
        }

        emit updateConsole(QStringLiteral("ReBuilding %1.bank has started, Please wait.....\n").arg(bankName));

        // FSBank 初始化
        const QByteArray cacheDirArray = m_paths.cacheDir().toUtf8();
        FSBANK_RESULT fsResult = FSBank_Init(FSBANK_FSBVERSION_FSB5,
                                             FSBANK_INIT_GENERATEPROGRESSITEMS,
                                             m_options.cpuThreads,
                                             cacheDirArray.constData());
        if (fsResult != FSBANK_OK) {
            emit updateConsole(fsbankErrorText(fsResult));
            FSBank_Release();
            hadError = true;
            continue;
        }

        // 仅在存在密码文件时启用加密
        QByteArray keyStorage;
        {
            bool pwdOk = false, pwdEmpty = false;
            const QString pwd = readPasswordForBank(bankName, &pwdOk, &pwdEmpty);
            if (pwdEmpty) {
                emit updateConsole(QStringLiteral("Password file is empty: %1\n").arg(bankName));
                FSBank_Release();
                hadError = true;
                continue;
            }
            if (!pwd.isEmpty() && pwdOk) {
                keyStorage = pwd.toUtf8();
                emit updateConsole(QStringLiteral("Encrypting bank file with password from %1.txt\n").arg(bankName));
            } else if (!pwdOk && !pwd.isEmpty()) {
                emit updateConsole(QStringLiteral("Error: cannot read password file for %1").arg(bankName));
                FSBank_Release();
                hadError = true;
                continue;
            }
        }

        FSBANK_BUILDFLAGS fsbankBuildFlags = FSBANK_BUILD_DEFAULT;
        if (!m_options.defaultSettings) {
            if (!m_options.encodeSyncPoint)
                fsbankBuildFlags = static_cast<FSBANK_BUILDFLAGS>(fsbankBuildFlags | FSBANK_BUILD_DISABLESYNCPOINTS);
            if (!m_options.looping)
                fsbankBuildFlags = static_cast<FSBANK_BUILDFLAGS>(fsbankBuildFlags | FSBANK_BUILD_DONTLOOP);
            if (!m_options.embededFileNames)
                fsbankBuildFlags = static_cast<FSBANK_BUILDFLAGS>(fsbankBuildFlags | FSBANK_BUILD_FSB5_DONTWRITENAMES);
            if (m_options.writePeakVolume)
                fsbankBuildFlags = static_cast<FSBANK_BUILDFLAGS>(fsbankBuildFlags | FSBANK_BUILD_WRITEPEAKVOLUME);
        }

        // 构造 subsound 数组；路径字节数组先全部就绪再取指针，避免容器扩容使指针悬空
        const int wavCount = wavFiles.size();
        std::vector<QByteArray> pathBytes(static_cast<size_t>(wavCount));
        std::vector<char *> pathPtrs(static_cast<size_t>(wavCount), nullptr);
        std::vector<FSBANK_SUBSOUND> subsounds(static_cast<size_t>(wavCount));
        const QDir wavRoot(m_paths.wavDir());

        for (int j = 0; j < wavCount; ++j) {
            const QString wavFilePath = wavRoot.filePath(QStringLiteral("%1/%2").arg(groupName, wavFiles.at(j)));
            pathBytes[static_cast<size_t>(j)] = wavFilePath.toUtf8();
            pathPtrs[static_cast<size_t>(j)] = pathBytes[static_cast<size_t>(j)].data();

            FSBANK_SUBSOUND &subsound = subsounds[static_cast<size_t>(j)];
            std::memset(&subsound, 0, sizeof(FSBANK_SUBSOUND));
            subsound.numFiles = 1;
            subsound.fileNames = &pathPtrs[static_cast<size_t>(j)];
        }

        // 若 txt 名缺少 "[n]" 后缀，分组名按 "<Bank>[0]" 处理，使中间 FSB 与输出分组命名一致。
        QString fsbGroupName = groupName;
        if (!groupSuffixRe.match(groupName).hasMatch())
            fsbGroupName = QStringLiteral("%1[0]").arg(bankName);
        const QString outFsbPath = QDir(m_paths.fsbDir()).filePath(QStringLiteral("%1.fsb").arg(fsbGroupName));
        QByteArray outFsbBytes = outFsbPath.toUtf8();

        fsResult = FSBank_Build(subsounds.data(),
                                static_cast<unsigned int>(subsounds.size()),
                                fsbankFormat,
                                fsbankBuildFlags,
                                m_options.quality,
                                keyStorage.isEmpty() ? nullptr : keyStorage.constData(),
                                outFsbBytes.constData());
        if (fsResult != FSBANK_OK) {
            emit updateConsole(fsbankErrorText(fsResult));
            FSBank_Release();
            emit progressUpdated(0);
            hadError = true;
            continue;
        }

        // FSBank_Build 是阻塞调用，进度项在返回后排队；这里消费并处理失败态
        const ErrorChecks progResult = bankProgress(wavFiles);
        if (progResult != ErrorChecks::Success) {
            FSBank_Release();
            emit progressUpdated(0);
            hadError = true;
            continue;
        }

        fsResult = FSBank_Release();
        if (fsResult != FSBANK_OK) {
            emit updateConsole(fsbankErrorText(fsResult));
            hadError = true;
            continue;
        }

        const ErrorChecks rebuildResult = bankRebuild(bankFilePath, m_paths.buildDir());
        if (rebuildResult != ErrorChecks::Success)
            hadError = true;

        emit progressUpdated(0);
        i++;
    }

    if (!hadError)
        emit taskFinished(GlobalErrors::errorToString(ErrorChecks::RebSuccess));
    else
        emit taskFinished(QStringLiteral("Bank Rebuild was unsuccessful !!!! See the log for details."));

    emit progressUpdated(0);
}

ErrorChecks RebuildWorker::bankProgress(const QStringList &wavList)
{
    const FSBANK_PROGRESSITEM *progressItem = nullptr;
    int index = 0;
    bool failed = false;

    while (true) {
        const FSBANK_RESULT fetchResult = FSBank_FetchNextProgressItem(&progressItem);
        if (fetchResult != FSBANK_OK || progressItem == nullptr)
            break;

        QString soundName = QStringLiteral("Global");
        if (progressItem->subSoundIndex >= 0 && progressItem->subSoundIndex < wavList.size())
            soundName = wavList.at(progressItem->subSoundIndex);

        switch (progressItem->state) {
        case FSBANK_STATE_PREPROCESSING:
            emit updateConsole(QStringLiteral("[%1] Preprocessing...").arg(soundName));
            break;
        case FSBANK_STATE_ANALYSING:
            emit updateConsole(QStringLiteral("[%1] Analysing...").arg(soundName));
            break;
        case FSBANK_STATE_DECODING:
            emit updateConsole(QStringLiteral("[%1] Decoding...").arg(soundName));
            break;
        case FSBANK_STATE_ENCODING:
            emit updateConsole(QStringLiteral("[%1] Encoding...").arg(soundName));
            break;
        case FSBANK_STATE_WRITING:
            emit updateConsole(QStringLiteral("[%1] Writing to disk...").arg(soundName));
            break;

        case FSBANK_STATE_FINISHED: {
            emit updateConsole(QStringLiteral("[%1] Finished processing successfully.").arg(soundName));
            if (!wavList.isEmpty() && progressItem->subSoundIndex >= 0) {
                const int totalPercent = 100 * (index + 1) / wavList.size();
                emit progressUpdated(totalPercent);
                index++;
            }
            break;
        }

        case FSBANK_STATE_WARNING: {
            if (progressItem->stateData) {
                const auto *warnData = static_cast<const FSBANK_STATEDATA_WARNING *>(progressItem->stateData);
                emit updateConsole(QStringLiteral("\nWarning on [%1]: %2 (Code: %3)")
                                       .arg(soundName, QString::fromUtf8(warnData->warningString))
                                       .arg(warnData->warnCode));
            } else {
                emit updateConsole(QStringLiteral("\nWarning, there is an issue with %1").arg(soundName));
            }
            break;
        }

        case FSBANK_STATE_FAILED: {
            if (progressItem->stateData) {
                const auto *failData = static_cast<const FSBANK_STATEDATA_FAILED *>(progressItem->stateData);
                emit updateConsole(QStringLiteral("\nError on [%1]: %2 (Code: %3)")
                                       .arg(soundName, QString::fromUtf8(failData->errorString))
                                       .arg(failData->errorCode));
            } else {
                emit updateConsole(QStringLiteral("\nError: %1 failed to build.").arg(soundName));
            }
            failed = true;
            break;
        }

        default:
            emit updateConsole(QStringLiteral("\nUnknown progress state encountered."));
            break;
        }

        FSBank_ReleaseProgressItem(progressItem);
        progressItem = nullptr;

        if (failed)
            break;

        QThread::msleep(5);
    }

    return failed ? ErrorChecks::WriteFailure : ErrorChecks::Success;
}

ErrorChecks RebuildWorker::bankRebuild(const QString &bankFile, const QString &buildPath)
{
    QFile file(bankFile);
    if (!file.open(QIODevice::ReadOnly)) {
        emit updateConsole(QStringLiteral("\nError opening file: %1").arg(bankFile));
        return ErrorChecks::BankFileOpenError;
    }

    const qint64 fileSize = file.size();
    QDataStream in(&file);
    in.setVersion(QDataStream::Qt_DefaultCompiledVersion);
    in.setByteOrder(QDataStream::LittleEndian);

    const QByteArray magicArray = readBytes(in, 4);
    if (magicArray != "RIFF") {
        emit updateConsole(GlobalErrors::errorToString(ErrorChecks::InvalidRIFF));
        return ErrorChecks::InvalidRIFF;
    }

    file.seek(0x08);
    const QByteArray fevStringArray = readBytes(in, 4);
    if (fevStringArray != "FEV ") {
        emit updateConsole(GlobalErrors::errorToString(ErrorChecks::InvalidFEV));
        return ErrorChecks::InvalidFEV;
    }

    file.seek(0x14);
    quint32 version = 0;
    in >> version;
    if (version == 0) {
        emit updateConsole(GlobalErrors::errorToString(ErrorChecks::InvalidVersion));
        return ErrorChecks::InvalidVersion;
    }

    file.seek(0x1c);
    const QByteArray listStringArray = readBytes(in, 4);
    if (listStringArray != "LIST") {
        emit updateConsole(GlobalErrors::errorToString(ErrorChecks::InvalidLIST));
        return ErrorChecks::InvalidLIST;
    }

    file.seek(file.pos() + 0x04);
    const QByteArray projStringArray = readBytes(in, 4);
    if (projStringArray != "PROJ") {
        emit updateConsole(GlobalErrors::errorToString(ErrorChecks::InvalidPROJ));
        return ErrorChecks::InvalidPROJ;
    }

    const QByteArray bnkiStringArray = readBytes(in, 4);
    if (bnkiStringArray != "BNKI") {
        emit updateConsole(GlobalErrors::errorToString(ErrorChecks::InvalidBNKI));
        return ErrorChecks::InvalidBNKI;
    }

    QVector<quint32> sndh_fsbOffset, sndh_fsbSize, snd_location, snd_buffer;
    quint32 chunk_size = 0, sndh_unknown = 0, fsbCount = 1, sndh_location = 0;

    in >> chunk_size;
    if (in.status() != QDataStream::Ok || static_cast<qint64>(chunk_size) > fileSize - file.pos()) {
        emit updateConsole(GlobalErrors::errorToString(ErrorChecks::InvalidChunk));
        return ErrorChecks::InvalidChunk;
    }
    file.seek(file.pos() + chunk_size);

    sndh_fsbOffset.resize(1);
    sndh_fsbOffset[0] = 0;
    sndh_fsbSize.resize(1);
    sndh_fsbSize[0] = 0;
    snd_location.resize(1);
    snd_location[0] = 0;

    while (snd_location[0] == 0 && file.pos() < fileSize) {
        const qint64 chunkStart = file.pos();
        quint32 chunk_type = 0, chunkLen = 0;
        in >> chunk_type;
        in >> chunkLen;
        if (in.status() != QDataStream::Ok) {
            emit updateConsole(GlobalErrors::errorToString(ErrorChecks::InvalidChunk));
            return ErrorChecks::InvalidChunk;
        }
        if (chunk_type == 0xFFFFFFFF || chunkLen == 0xFFFFFFFF) {
            emit updateConsole(GlobalErrors::errorToString(ErrorChecks::InvalidChunk));
            return ErrorChecks::InvalidChunk;
        }
        if (static_cast<qint64>(chunkLen) > fileSize - file.pos()) {
            emit updateConsole(GlobalErrors::errorToString(ErrorChecks::InvalidChunk));
            return ErrorChecks::InvalidChunk;
        }

        switch (chunk_type) {
        case 0x48444E53: { // "SNDH"
            if (chunkLen < 4 || (chunkLen - 4) % 8 != 0) {
                emit updateConsole(GlobalErrors::errorToString(ErrorChecks::InvalidChunk));
                return ErrorChecks::InvalidChunk;
            }
            const quint32 count = (chunkLen - 4) / 8;
            if (count == 0 || count > 65535) {
                emit updateConsole(GlobalErrors::errorToString(ErrorChecks::InvalidChunk));
                return ErrorChecks::InvalidChunk;
            }
            fsbCount = count;
            sndh_fsbOffset.resize(static_cast<int>(fsbCount));
            sndh_fsbSize.resize(static_cast<int>(fsbCount));
            in >> sndh_unknown;
            sndh_location = static_cast<quint32>(file.pos());

            for (quint32 j = 0; j < fsbCount; ++j) {
                in >> sndh_fsbOffset[static_cast<int>(j)];
                in >> sndh_fsbSize[static_cast<int>(j)];
                if (in.status() != QDataStream::Ok) {
                    emit updateConsole(GlobalErrors::errorToString(ErrorChecks::InvalidChunk));
                    return ErrorChecks::InvalidChunk;
                }
            }
            for (quint32 j = 0; j < fsbCount; ++j) {
                const quint32 off = sndh_fsbOffset[static_cast<int>(j)];
                const quint32 sz = sndh_fsbSize[static_cast<int>(j)];
                if (off == 0 || sz == 0
                    || static_cast<qint64>(off) > fileSize
                    || static_cast<quint64>(sz) > static_cast<quint64>(fileSize - off)) {
                    emit updateConsole(GlobalErrors::errorToString(ErrorChecks::InvalidChunk));
                    return ErrorChecks::InvalidChunk;
                }
            }
            break;
        }
        case 0x4C425453: { // "STBL"
            const qint64 currentPos = file.pos();
            if (chunkLen != 0) {
                file.seek(currentPos + chunkLen);
                quint32 chunkTypeHash = 0;
                in >> chunkTypeHash;
                switch (chunkTypeHash) {
                case 0x20444E53: // "SND "
                case 0x48534148: // "HASH"
                    break;
                default:
                    chunkLen += 1;
                    break;
                }
            }
            file.seek(currentPos + chunkLen);
            continue;
        }
        case 0x20444E53: { // "SND "
            snd_location.resize(static_cast<int>(fsbCount));
            snd_location[0] = static_cast<quint32>(file.pos() - 8);
            snd_buffer.resize(static_cast<int>(fsbCount));
            if (chunkLen < sndh_fsbSize[0]) {
                emit updateConsole(GlobalErrors::errorToString(ErrorChecks::InvalidChunk));
                return ErrorChecks::InvalidChunk;
            }
            snd_buffer[0] = chunkLen - sndh_fsbSize[0];

            if (fsbCount > 1) {
                for (quint32 j = 0; j < fsbCount - 1; ++j) {
                    snd_location[static_cast<int>(j + 1)] = sndh_fsbOffset[static_cast<int>(j)] + sndh_fsbSize[static_cast<int>(j)];
                    file.seek(snd_location[static_cast<int>(j + 1)] + 4);
                    quint32 nextChunkSize = 0;
                    in >> nextChunkSize;
                    if (in.status() != QDataStream::Ok || nextChunkSize < sndh_fsbSize[static_cast<int>(j + 1)]
                        || static_cast<qint64>(nextChunkSize) > fileSize) {
                        emit updateConsole(GlobalErrors::errorToString(ErrorChecks::InvalidChunk));
                        return ErrorChecks::InvalidChunk;
                    }
                    const quint32 padBytes = nextChunkSize - sndh_fsbSize[static_cast<int>(j + 1)];
                    if (static_cast<qint64>(padBytes) > fileSize) {
                        emit updateConsole(GlobalErrors::errorToString(ErrorChecks::InvalidChunk));
                        return ErrorChecks::InvalidChunk;
                    }
                    snd_buffer[static_cast<int>(j + 1)] = padBytes;
                }
            }
            break;
        }
        default:
            break;
        }

        if (!file.seek(chunkStart + 8 + chunkLen)) {
            emit updateConsole(GlobalErrors::errorToString(ErrorChecks::InvalidChunk));
            return ErrorChecks::InvalidChunk;
        }
    }

    const QString bankName = file.fileName();
    if (sndh_fsbOffset[0] == 0 || sndh_fsbSize[0] == 0) {
        emit updateConsole(QStringLiteral("%1%2").arg(GlobalErrors::errorToString(ErrorChecks::RebSndhOffsetSizeError), bankName));
        return ErrorChecks::RebSndhOffsetSizeError;
    }
    if (sndh_location == 0) {
        emit updateConsole(QStringLiteral("%1%2").arg(GlobalErrors::errorToString(ErrorChecks::RebSndhLocationError), bankName));
        return ErrorChecks::RebSndhLocationError;
    }
    if (snd_location[0] == 0) {
        emit updateConsole(QStringLiteral("%1%2").arg(GlobalErrors::errorToString(ErrorChecks::RebSndLocationError), bankName));
        return ErrorChecks::RebSndLocationError;
    }
    if (sndh_fsbOffset.size() < static_cast<int>(fsbCount)
        || sndh_fsbSize.size() < static_cast<int>(fsbCount)
        || snd_buffer.size() < static_cast<int>(fsbCount)
        || snd_location.size() < static_cast<int>(fsbCount)
        || static_cast<qint64>(sndh_location) + static_cast<qint64>(fsbCount) * 8 > fileSize) {
        emit updateConsole(GlobalErrors::errorToString(ErrorChecks::InvalidChunk));
        return ErrorChecks::InvalidChunk;
    }

    // 读取原始 bank 头部（至第一个 SND 数据块前），原样写入输出
    if (sndh_fsbOffset[0] > static_cast<quint32>(std::numeric_limits<int>::max())) {
        emit updateConsole(GlobalErrors::errorToString(ErrorChecks::InvalidChunk));
        return ErrorChecks::InvalidChunk;
    }
    if (!file.seek(0)) {
        emit updateConsole(GlobalErrors::errorToString(ErrorChecks::InvalidChunk));
        return ErrorChecks::InvalidChunk;
    }
    const QByteArray bankHeader = readBytes(in, static_cast<int>(sndh_fsbOffset[0]));
    file.close();
    if (static_cast<quint32>(bankHeader.size()) != sndh_fsbOffset[0]) {
        emit updateConsole(GlobalErrors::errorToString(ErrorChecks::InvalidChunk));
        return ErrorChecks::InvalidChunk;
    }

    if (!QDir().mkpath(buildPath)) {
        emit updateConsole(QStringLiteral("Rebuilding Bank Error, cannot create: %1").arg(buildPath));
        return ErrorChecks::WriteFailure;
    }

    const QFileInfo fileInfo(bankName);
    const QString bankNameTmp = fileInfo.fileName();
    QFile bankoutFile(QDir(buildPath).filePath(bankNameTmp));
    if (!bankoutFile.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
        emit updateConsole(QStringLiteral("\nRebuilding Bank Error, writing to: %1%2").arg(buildPath, bankNameTmp));
        return ErrorChecks::WriteFailure;
    }

    bankoutFile.write(bankHeader);

    QVector<quint32> fsbSizes;
    fsbSizes.resize(static_cast<int>(fsbCount));
    fsbSizes[0] = 0;

    QString bankStem = bankNameTmp;
    if (bankStem.endsWith(QStringLiteral(".bank"), Qt::CaseInsensitive))
        bankStem.chop(5);
    const QString fsbBase = QDir(m_paths.fsbDir()).filePath(bankStem);

    for (quint32 i = 0; i < fsbCount; ++i) {
        const QString fsbFilePath = QStringLiteral("%1[%2].fsb").arg(fsbBase).arg(i);
        const QFileInfo info(fsbFilePath);
        if (info.exists() && info.size() > 0
            && static_cast<quint64>(info.size()) <= std::numeric_limits<quint32>::max()) {
            fsbSizes[static_cast<int>(i)] = static_cast<quint32>(info.size());
        } else {
            emit updateConsole(QStringLiteral("%1%2").arg(GlobalErrors::errorToString(ErrorChecks::RebNoFSBFound), fsbFilePath));
            bankoutFile.close();
            return ErrorChecks::RebNoFSBFound;
        }
    }

    if (fsbCount > 1) {
        for (quint32 i = 0; i < fsbCount - 1; ++i) {
            const quint64 nextOffset = static_cast<quint64>(sndh_fsbOffset[static_cast<int>(i)])
                                       + fsbSizes[static_cast<int>(i)]
                                       + snd_buffer[static_cast<int>(i + 1)] + 8ULL;
            if (nextOffset > std::numeric_limits<quint32>::max()) {
                emit updateConsole(GlobalErrors::errorToString(ErrorChecks::InvalidChunk));
                bankoutFile.close();
                return ErrorChecks::InvalidChunk;
            }
            sndh_fsbOffset[static_cast<int>(i + 1)] = static_cast<quint32>(nextOffset);
        }
    }

    // 回填 SNDH 索引表（新的偏移与大小）
    bankoutFile.seek(sndh_location);
    for (quint32 i = 0; i < fsbCount; ++i) {
        bankoutFile.write(reinterpret_cast<const char *>(&sndh_fsbOffset[static_cast<int>(i)]), 4);
        bankoutFile.write(reinterpret_cast<const char *>(&fsbSizes[static_cast<int>(i)]), 4);
    }

    bankoutFile.flush();
    bankoutFile.seek(snd_location[0]);

    for (quint32 i = 0; i < fsbCount; ++i) {
        const QString fsbFilePath = QStringLiteral("%1[%2].fsb").arg(fsbBase).arg(i);
        QFile fsbInFile(fsbFilePath);
        if (!fsbInFile.open(QIODevice::ReadOnly)) {
            emit updateConsole(QStringLiteral("\nRebuilding Bank Error, reading: %1").arg(fsbFilePath));
            bankoutFile.close();
            return ErrorChecks::NoFSBFoundInBank;
        }

        // 使用绑定到 fsbInFile 的独立数据流读取 FSB 数据。
        QDataStream fsbIn(&fsbInFile);
        fsbIn.setVersion(QDataStream::Qt_DefaultCompiledVersion);
        fsbIn.setByteOrder(QDataStream::LittleEndian);

        const quint64 fsbTmpSize64 = static_cast<quint64>(fsbSizes[static_cast<int>(i)]) + snd_buffer[static_cast<int>(i)];
        if (fsbTmpSize64 > std::numeric_limits<quint32>::max()) {
            emit updateConsole(GlobalErrors::errorToString(ErrorChecks::InvalidChunk));
            bankoutFile.close();
            return ErrorChecks::InvalidChunk;
        }
        bankoutFile.write("SND ", 4);
        const quint32 fsbTmpSize = static_cast<quint32>(fsbTmpSize64);
        bankoutFile.write(reinterpret_cast<const char *>(&fsbTmpSize), 4);

        const quint32 bufferSize = snd_buffer[static_cast<int>(i)];
        if (bufferSize != 0) {
            const QByteArray buffer(static_cast<int>(bufferSize), '\0');
            bankoutFile.write(buffer);
        }

        const quint32 chunkCount = fileio::chunkAmount(fsbSizes[static_cast<int>(i)]);
        const std::vector<quint64> chunkSizes = fileio::chunkSizes(fsbSizes[static_cast<int>(i)], static_cast<qint32>(chunkCount));

        for (quint32 k = 0; k < chunkCount; ++k) {
            const QByteArray fsbBuffer = readBytes(fsbIn, static_cast<int>(chunkSizes[k]));
            if (static_cast<quint64>(fsbBuffer.size()) != chunkSizes[k]) {
                emit updateConsole(QStringLiteral("\nRebuilding Bank Error, short read: %1").arg(fsbFilePath));
                fsbInFile.close();
                bankoutFile.close();
                return ErrorChecks::WriteFailure;
            }
            bankoutFile.write(fsbBuffer);
        }

        fsbInFile.close();
    }

    const quint32 headerSize = static_cast<quint32>(bankoutFile.size()) - 8;
    bankoutFile.seek(4);
    bankoutFile.write(reinterpret_cast<const char *>(&headerSize), 4);

    bankoutFile.flush();
    bankoutFile.close();
    return ErrorChecks::Success;
}

QByteArray RebuildWorker::readBytes(QDataStream &in, int size)
{
    if (size <= 0)
        return QByteArray();
    QByteArray buffer(size, 0);
    const int got = in.readRawData(buffer.data(), size);
    if (got <= 0)
        return QByteArray();
    buffer.resize(got);
    return buffer;
}
