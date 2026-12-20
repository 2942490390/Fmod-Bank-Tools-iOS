#include "bank_extract.h"
#include "fileio.h"

#include <QDir>
#include <QFileInfo>
#include <QSaveFile>
#include <QVector>
#include <QtGlobal>

QString bank_extract::bankBaseName(const QString &bankPath)
{
    const QString name = QFileInfo(bankPath).fileName();
    if (name.endsWith(QStringLiteral(".bank"), Qt::CaseInsensitive))
        return name.left(name.size() - 5);
    return name;
}

QString bank_extract::readString(QDataStream &in, int length)
{
    QByteArray buffer(length, Qt::Uninitialized);
    if (in.readRawData(buffer.data(), length) != length)
        return QString();
    return QString::fromUtf8(buffer.constData(), length);
}

ErrorChecks bank_extract::extract(const QString &bankPath,
                                  const QString &fsbDir,
                                  quint32 &fsbCount,
                                  QStringList *writtenFsbPaths)
{
    fsbCount = 0;
    if (writtenFsbPaths)
        writtenFsbPaths->clear();

    ErrorChecks results = ErrorChecks::Success;
    QFile file(bankPath);

    if (!file.open(QIODevice::ReadOnly))
        return ErrorChecks::BankFileNotFound;

    const qint64 fileSize = file.size();
    QDataStream in(&file);
    in.setVersion(QDataStream::Qt_DefaultCompiledVersion);
    in.setByteOrder(QDataStream::LittleEndian);

    const QString magic = readString(in, 4);
    if (magic != QStringLiteral("RIFF"))
        return ErrorChecks::InvalidRIFF;

    if (!file.seek(0x08))
        return ErrorChecks::InvalidFEV;
    const QString fevString = readString(in, 4);
    if (fevString != QStringLiteral("FEV "))
        return ErrorChecks::InvalidFEV;

    if (!file.seek(0x14))
        return ErrorChecks::InvalidVersion;
    quint32 version = 0;
    in >> version;
    if (version == 0)
        return ErrorChecks::InvalidVersion;

    if (!file.seek(0x1c))
        return ErrorChecks::InvalidLIST;
    const QString listString = readString(in, 4);
    if (listString != QStringLiteral("LIST"))
        return ErrorChecks::InvalidLIST;

    // 跳过 LIST chunk 的长度字段，读取子块标记 PROJ / BNKI
    if (!file.seek(file.pos() + 0x04))
        return ErrorChecks::InvalidPROJ;
    const QString projString = readString(in, 4);
    if (projString != QStringLiteral("PROJ"))
        return ErrorChecks::InvalidPROJ;

    const QString bnkiString = readString(in, 4);
    if (bnkiString != QStringLiteral("BNKI"))
        return ErrorChecks::InvalidBNKI;

    QVector<quint32> sndh_fsbOffset;
    QVector<quint32> sndh_fsbSize;
    quint32 sndh_unknown = 0;
    quint32 chunk_size = 0;
    quint32 _fsbCount = 1;

    in >> chunk_size;
    if (in.status() != QDataStream::Ok)
        return ErrorChecks::InvalidChunk;
    if (static_cast<qint64>(chunk_size) > fileSize - file.pos())
        return ErrorChecks::InvalidChunk;
    if (!file.seek(file.pos() + chunk_size))
        return ErrorChecks::InvalidChunk;

    sndh_fsbOffset.resize(1);
    sndh_fsbOffset[0] = 0;
    sndh_fsbSize.resize(1);
    sndh_fsbSize[0] = 0;

    // 顺序扫描 chunk，定位 SNDH（内嵌 FSB 索引表）
    while (sndh_fsbOffset[0] == 0 && file.pos() < fileSize) {
        const qint64 chunkStart = file.pos();
        quint32 chunk_type = 0;
        quint32 chunkLen = 0;
        in >> chunk_type;
        in >> chunkLen;
        if (in.status() != QDataStream::Ok)
            return ErrorChecks::InvalidChunk;

        if (chunk_type == 0xFFFFFFFF || chunkLen == 0xFFFFFFFF)
            return ErrorChecks::InvalidChunk;
        // 块长度超出剩余文件大小视为损坏数据，直接报错返回。
        if (static_cast<qint64>(chunkLen) > fileSize - file.pos())
            return ErrorChecks::InvalidChunk;

        if (chunk_type == 0x48444E53) { // "SNDH"
            if (chunkLen == 0)
                return ErrorChecks::NoFSBFoundInBank;
            if (chunkLen < 4 || (chunkLen - 4) % 8 != 0)
                return ErrorChecks::InvalidChunk;

            const quint32 count = (chunkLen - 4) / 8;
            if (count == 0)
                return ErrorChecks::NoFSBFoundInBank;
            if (count > 65535)
                return ErrorChecks::InvalidChunk;

            _fsbCount = count;
            sndh_fsbOffset.resize(static_cast<int>(_fsbCount));
            sndh_fsbSize.resize(static_cast<int>(_fsbCount));
            in >> sndh_unknown;

            for (quint32 j = 0; j < _fsbCount; ++j) {
                in >> sndh_fsbOffset[static_cast<int>(j)];
                in >> sndh_fsbSize[static_cast<int>(j)];
                if (in.status() != QDataStream::Ok)
                    return ErrorChecks::InvalidChunk;
            }
            // 校验每个 FSB 区间都落在文件内
            for (quint32 j = 0; j < _fsbCount; ++j) {
                const quint32 off = sndh_fsbOffset[static_cast<int>(j)];
                const quint32 sz = sndh_fsbSize[static_cast<int>(j)];
                if (off == 0 || sz == 0)
                    return ErrorChecks::ExtSndhOffsetSizeError;
                if (static_cast<qint64>(off) > fileSize || static_cast<qint64>(sz) > fileSize - off)
                    return ErrorChecks::ExtSndhOffsetSizeError;
            }
            // 只有全部索引校验通过才对外报告数量；失败路径保持 fsbCount == 0
            fsbCount = _fsbCount;
        }

        if (!file.seek(chunkStart + 8 + chunkLen))
            return ErrorChecks::InvalidChunk;
    }

    if (sndh_fsbOffset[0] == 0 || sndh_fsbSize[0] == 0)
        return ErrorChecks::ExtSndhOffsetSizeError;

    if (!QDir().mkpath(fsbDir))
        return ErrorChecks::WriteFailure;

    const QString fsbNameTmp = bankBaseName(bankPath);
    const QDir outDir(fsbDir);

    for (quint32 j = 0; j < _fsbCount; ++j) {
        const quint32 offset = sndh_fsbOffset[static_cast<int>(j)];
        const quint32 size = sndh_fsbSize[static_cast<int>(j)];

        if (j == 0) {
            if (!file.seek(offset))
                return ErrorChecks::InvalidChunk;
            const QString fsbMagic = readString(in, 4);
            // 非明文 "FSB5" 视为加密 FSB
            if (fsbMagic != QStringLiteral("FSB5"))
                results = ErrorChecks::IsEncrypted;
        }

        if (!file.seek(offset))
            return ErrorChecks::InvalidChunk;

        const quint32 chunkCount = fileio::chunkAmount(size);
        const std::vector<quint64> chunkSizes = fileio::chunkSizes(static_cast<quint32>(size),
                                                                   static_cast<qint32>(chunkCount));

        const QString fsbPath = outDir.filePath(QStringLiteral("%1[%2].fsb").arg(fsbNameTmp).arg(j));
        QSaveFile fsboutFile(fsbPath);
        if (!fsboutFile.open(QIODevice::WriteOnly))
            return ErrorChecks::WriteFailure;

        for (quint32 k = 0; k < chunkCount; ++k) {
            const QByteArray chunkData = file.read(static_cast<qint64>(chunkSizes[k]));
            if (static_cast<quint64>(chunkData.size()) != chunkSizes[k]) {
                fsboutFile.cancelWriting();
                return ErrorChecks::InvalidChunk;
            }
            if (fsboutFile.write(chunkData) != chunkData.size()) {
                fsboutFile.cancelWriting();
                return ErrorChecks::WriteFailure;
            }
        }

        if (!fsboutFile.commit())
            return ErrorChecks::WriteFailure;
        if (writtenFsbPaths)
            writtenFsbPaths->append(fsbPath);
    }

    file.close();
    return results;
}
