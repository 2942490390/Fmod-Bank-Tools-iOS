#include "fsb5_validate.h"

#include <QFile>
#include <QFileInfo>
#include <QtGlobal>

namespace {

constexpr qint64 kHeaderSize = 0x3C;

quint32 readU32(const uchar *p)
{
    return static_cast<quint32>(p[0])
           | (static_cast<quint32>(p[1]) << 8)
           | (static_cast<quint32>(p[2]) << 16)
           | (static_cast<quint32>(p[3]) << 24);
}

quint64 readU64(const uchar *p)
{
    return static_cast<quint64>(readU32(p))
           | (static_cast<quint64>(readU32(p + 4)) << 32);
}

bool fail(QString *error, const QString &message)
{
    if (error)
        *error = message;
    return false;
}

} // namespace

bool fsb5::validateFile(const QString &path, HeaderInfo *info, QString *error)
{
    if (error)
        error->clear();
    if (info)
        *info = HeaderInfo();

    QFile file(path);
    if (!file.open(QIODevice::ReadOnly))
        return fail(error, QStringLiteral("cannot open FSB file"));
    const qint64 fileSize = file.size();
    if (fileSize < kHeaderSize)
        return fail(error, QStringLiteral("file smaller than FSB5 header (%1 bytes)").arg(fileSize));

    QByteArray header = file.read(kHeaderSize);
    if (header.size() != kHeaderSize)
        return fail(error, QStringLiteral("short read on FSB5 header"));
    const uchar *h = reinterpret_cast<const uchar *>(header.constData());
    if (QByteArray::fromRawData(reinterpret_cast<const char *>(h), 4) != QByteArrayLiteral("FSB5"))
        return fail(error, QStringLiteral("magic is not plaintext FSB5"));

    HeaderInfo parsed;
    parsed.version = readU32(h + 0x04);
    parsed.numSamples = readU32(h + 0x08);
    parsed.sampleHeaderSize = readU32(h + 0x0C);
    parsed.nameTableSize = readU32(h + 0x10);
    parsed.dataSize = readU32(h + 0x14);
    parsed.mode = readU32(h + 0x18);
    parsed.dataStart = static_cast<quint64>(kHeaderSize) + parsed.sampleHeaderSize + parsed.nameTableSize;

    if (parsed.version == 0 || parsed.version > 0xFFFFu)
        return fail(error, QStringLiteral("unsupported FSB5 version %1").arg(parsed.version));
    if (parsed.numSamples == 0 || parsed.numSamples > 1000000u)
        return fail(error, QStringLiteral("invalid numSamples %1").arg(parsed.numSamples));
    if (parsed.sampleHeaderSize == 0 || parsed.sampleHeaderSize > static_cast<quint64>(fileSize - kHeaderSize))
        return fail(error, QStringLiteral("sampleHeaderSize %1 exceeds file size").arg(parsed.sampleHeaderSize));
    if (parsed.nameTableSize > static_cast<quint64>(fileSize - kHeaderSize - parsed.sampleHeaderSize))
        return fail(error, QStringLiteral("nameTableSize %1 exceeds file size").arg(parsed.nameTableSize));
    if (parsed.dataStart > static_cast<quint64>(fileSize))
        return fail(error, QStringLiteral("data start %1 exceeds file size").arg(parsed.dataStart));
    if (parsed.dataSize > static_cast<quint64>(fileSize) - parsed.dataStart)
        return fail(error, QStringLiteral("dataSize %1 exceeds remaining file size").arg(parsed.dataSize));
    if (parsed.dataSize == 0)
        return fail(error, QStringLiteral("dataSize is zero"));

    const quint64 headerBytes = parsed.sampleHeaderSize;
    QByteArray sampleHeaders = file.read(static_cast<qint64>(headerBytes));
    if (static_cast<quint64>(sampleHeaders.size()) != headerBytes)
        return fail(error, QStringLiteral("short read on sample header area"));
    const uchar *sb = reinterpret_cast<const uchar *>(sampleHeaders.constData());
    const int bytesPerSample = (parsed.mode == 15 || parsed.mode == 11 || parsed.mode == 12
                                || parsed.mode == 13 || parsed.mode == 14 || parsed.mode == 5
                                || parsed.mode == 4 || parsed.mode == 3) ? 4 : 2;
    static const quint32 kChannelMap[4] = {1, 2, 6, 8};
    quint64 decodedEstimate = 0;

    quint64 pos = 0;
    for (quint32 i = 0; i < parsed.numSamples; ++i) {
        if (pos + 8 > headerBytes)
            return fail(error, QStringLiteral("sample %1 header overruns sample header area").arg(i));
        const quint64 v = readU64(sb + pos);
        pos += 8;
        const bool extraFlag = (v & 1ULL) != 0;
        const quint64 offsetUnits = (v >> 7) & 0x7FFFFFFULL;
        const quint64 sampleFrames = v >> 34;
        if (offsetUnits * 32ULL > parsed.dataSize)
            return fail(error, QStringLiteral("sample %1 data offset %2 exceeds data area")
                                   .arg(i).arg(offsetUnits * 32ULL));
        if (sampleFrames == 0)
            return fail(error, QStringLiteral("sample %1 has zero frames").arg(i));
        const quint32 channelCode = static_cast<quint32>((v >> 5) & 0x3ULL);
        const quint64 sampleBytes = sampleFrames * kChannelMap[channelCode] * static_cast<quint64>(bytesPerSample);
        if (decodedEstimate > (1ULL << 60) - sampleBytes)
            decodedEstimate = (1ULL << 60);
        else
            decodedEstimate += sampleBytes;

        if (extraFlag) {
            bool hasNext = true;
            int chunkGuard = 0;
            while (hasNext) {
                if (++chunkGuard > 16)
                    return fail(error, QStringLiteral("sample %1 has too many extra header chunks").arg(i));
                if (pos + 4 > headerBytes)
                    return fail(error, QStringLiteral("sample %1 extra chunk header overruns area").arg(i));
                const quint32 chunk = readU32(sb + pos);
                pos += 4;
                hasNext = (chunk & 1u) != 0;
                const quint32 chunkSize = (chunk >> 1) & 0xFFFFFFu;
                if (pos + chunkSize > headerBytes)
                    return fail(error, QStringLiteral("sample %1 extra chunk size %2 overruns area")
                                           .arg(i).arg(chunkSize));
                pos += chunkSize;
            }
        }
    }

    if (pos > headerBytes)
        return fail(error, QStringLiteral("sample header chain exceeds sampleHeaderSize"));

    parsed.decodedBytesEstimate = decodedEstimate;
    if (info)
        *info = parsed;
    return true;
}
