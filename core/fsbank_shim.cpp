// iOS 上没有官方 FSBank 静态库（FMOD 仅随桌面 SDK 提供 FSBank），本文件实现一个
// 兼容 FSBank C API 的轻量替代层，供 rebuild_worker 在 iOS 上完成 .bank 重建。
//
// 实现范围：
//   - 把 WAV（PCM 8/16/24/32-bit 或 float32）编码为 FSB5 的 PCM16 子声音；
//   - 多子声音 FSB5（32 字节对齐、可选名称表）、可选 FSB 加密；
//   - FSBank 进度项队列，供现有 bankProgress() 正常输出日志与进度。
//
// 限制：不实现 Vorbis/FADPCM 压缩；无论调用方请求哪种格式，都输出 PCM16（未压缩），
// 由 rebuild_worker 在日志中明确提示用户。输出的 FSB5 遵循 FMOD 2.x 格式，可被 FMOD 加载与解码。
#include "fsbank.h"

#include <QByteArray>
#include <QFile>
#include <QSaveFile>
#include <QFileInfo>
#include <QVector>
#include <QQueue>
#include <cmath>
#include <cstring>
#include <cstdint>
#include <limits>
#include <utility>
#include <vector>

namespace {

const quint32 kFreqTable[] = {4000, 8000, 11000, 11025, 16000, 22050, 24000, 32000, 44100, 48000, 96000};
const int kFreqTableSize = static_cast<int>(sizeof(kFreqTable) / sizeof(kFreqTable[0]));

struct PcmSound
{
    int channels = 0;
    quint32 rate = 0;
    quint64 frames = 0;
    QByteArray pcm; // interleaved int16 little-endian
};

struct ExtraChunk
{
    quint32 type = 0; // 1=channels, 2=frequency
    QByteArray payload;
};

bool g_initialized = false;
bool g_cancelRequested = false;
QQueue<FSBANK_PROGRESSITEM *> g_progressQueue;
QByteArray g_lastFsb;

quint16 rd16(const uchar *p) { return static_cast<quint16>(p[0] | (p[1] << 8)); }
quint32 rd32(const uchar *p)
{
    return static_cast<quint32>(p[0]) | (static_cast<quint32>(p[1]) << 8)
           | (static_cast<quint32>(p[2]) << 16) | (static_cast<quint32>(p[3]) << 24);
}

void appendU32(QByteArray &out, quint32 v)
{
    uchar b[4] = {static_cast<uchar>(v & 0xFF), static_cast<uchar>((v >> 8) & 0xFF),
                  static_cast<uchar>((v >> 16) & 0xFF), static_cast<uchar>((v >> 24) & 0xFF)};
    out.append(reinterpret_cast<const char *>(b), 4);
}

void appendU64(QByteArray &out, quint64 v)
{
    for (int i = 0; i < 8; ++i)
        out.append(static_cast<char>((v >> (8 * i)) & 0xFF));
}

// fsbext 中记录的 FMOD FSB 加解密位重排（对合函数，D(D(x)) == x）
uchar fsbdec(uchar t)
{
    return static_cast<uchar>((((((((t & 64) | (t >> 2)) >> 2) | (t & 32)) >> 2) | (t & 16)) >> 1)
                              | (((((((t & 2) | (t << 2)) << 2) | (t & 4)) << 2) | (t & 8)) << 1));
}

void encryptFsb(QByteArray &buf, const QByteArray &key)
{
    if (key.isEmpty())
        return;
    const int klen = key.size();
    for (int i = 0; i < buf.size(); ++i) {
        const uchar p = static_cast<uchar>(buf.at(i));
        const uchar k = static_cast<uchar>(key.at(i % klen));
        buf[i] = static_cast<char>(fsbdec(static_cast<uchar>(p ^ k)));
    }
}

int clampToInt16(double v)
{
    if (v > 32767.0) return 32767;
    if (v < -32768.0) return -32768;
    return static_cast<int>(std::lround(v));
}

bool loadWav(const QString &path, PcmSound &out, FSBANK_RESULT &err)
{
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly)) {
        err = FSBANK_ERR_FILE_NOTFOUND;
        return false;
    }
    if (f.size() < 44 || f.size() > std::numeric_limits<int>::max()) {
        err = (f.size() > std::numeric_limits<int>::max()) ? FSBANK_ERR_MEMORY : FSBANK_ERR_INVALID_FORMAT;
        return false;
    }
    const QByteArray file = f.readAll();
    f.close();
    if (file.size() != static_cast<int>(f.size())) {
        err = FSBANK_ERR_MEMORY;
        return false;
    }

    if (file.size() < 44 || std::memcmp(file.constData(), "RIFF", 4) != 0
        || std::memcmp(file.constData() + 8, "WAVE", 4) != 0) {
        err = FSBANK_ERR_INVALID_FORMAT;
        return false;
    }

    const uchar *base = reinterpret_cast<const uchar *>(file.constData());
    const int total = file.size();
    int pos = 12;
    quint16 formatTag = 0, channels = 0, blockAlign = 0, bits = 0;
    quint32 rate = 0;
    bool haveFmt = false;
    int dataPos = -1, dataLen = 0;

    while (pos + 8 <= total) {
        const uchar *ck = base + pos;
        const quint32 ckSize = rd32(ck + 4);
        const int payload = pos + 8;
        if (ckSize > static_cast<quint32>(total) || pos + 8 + static_cast<qint64>(ckSize) > total)
            break;
        if (std::memcmp(ck, "fmt ", 4) == 0 && ckSize >= 16) {
            formatTag = rd16(base + payload);
            channels = rd16(base + payload + 2);
            rate = rd32(base + payload + 4);
            blockAlign = rd16(base + payload + 12);
            bits = rd16(base + payload + 14);
            if (formatTag == 0xFFFE && ckSize >= 26)
                formatTag = rd16(base + payload + 24); // WAVE_FORMAT_EXTENSIBLE 的子格式
            haveFmt = true;
        } else if (std::memcmp(ck, "data", 4) == 0) {
            dataPos = payload;
            dataLen = static_cast<int>(ckSize);
            break;
        }
        const qint64 nextPos = static_cast<qint64>(payload) + ckSize + (ckSize & 1u);
        if (nextPos > total)
            break;
        pos = static_cast<int>(nextPos); // RIFF 块 2 字节对齐
    }

    if (!haveFmt || dataPos < 0 || channels == 0 || rate == 0) {
        err = FSBANK_ERR_INVALID_FORMAT;
        return false;
    }
    if (formatTag != 1 && formatTag != 3) {
        err = FSBANK_ERR_ENCODER_NOTSUPPORTED;
        return false;
    }
    if (channels != 1 && channels != 2 && channels != 6 && channels != 8) {
        err = FSBANK_ERR_ENCODER_NOTSUPPORTED;
        return false;
    }
    if (bits != 8 && bits != 16 && bits != 24 && bits != 32) {
        err = FSBANK_ERR_INVALID_FORMAT;
        return false;
    }

    const int bytesPerSample = bits / 8;
    const int frameBytes = bytesPerSample * channels;
    if (blockAlign != 0 && blockAlign != frameBytes) {
        err = FSBANK_ERR_INVALID_FORMAT;
        return false;
    }
    const qint64 frames64 = static_cast<qint64>(dataLen) / frameBytes;
    if (frames64 <= 0 || frames64 >= (1LL << 30)) {
        err = FSBANK_ERR_INVALID_FORMAT;
        return false;
    }
    const int frames = static_cast<int>(frames64);
    const qint64 pcmBytes64 = frames64 * channels * 2;
    if (pcmBytes64 <= 0 || pcmBytes64 > std::numeric_limits<int>::max()) {
        err = FSBANK_ERR_MEMORY;
        return false;
    }

    // 统一转换成 PCM16 LE
    QByteArray pcm;
    pcm.resize(static_cast<int>(pcmBytes64));
    short *dst = reinterpret_cast<short *>(pcm.data());
    const uchar *src = base + dataPos;
    const int sampleCount = frames * channels;

    if (formatTag == 3 && bits == 32) {
        for (int i = 0; i < sampleCount; ++i) {
            float fv = 0.0f;
            std::memcpy(&fv, src + i * 4, 4);
            dst[i] = static_cast<short>(clampToInt16(static_cast<double>(fv) * 32767.0));
        }
    } else if (bits == 16 && formatTag == 1) {
        std::memcpy(dst, src, static_cast<size_t>(sampleCount) * 2);
    } else if (bits == 8) {
        for (int i = 0; i < sampleCount; ++i)
            dst[i] = static_cast<short>((static_cast<int>(src[i]) - 128) << 8);
    } else if (bits == 24) {
        for (int i = 0; i < sampleCount; ++i) {
            const uchar *p = src + i * 3;
            qint32 v = static_cast<qint32>(p[0]) | (static_cast<qint32>(p[1]) << 8) | (static_cast<qint32>(p[2]) << 16);
            if (v & 0x800000)
                v |= ~0xFFFFFF;
            dst[i] = static_cast<short>(v >> 8);
        }
    } else { // 32-bit PCM
        for (int i = 0; i < sampleCount; ++i) {
            const uchar *p = src + i * 4;
            qint32 v = static_cast<qint32>(rd32(p));
            dst[i] = static_cast<short>(v >> 16);
        }
    }

    out.channels = channels;
    out.rate = rate;
    out.frames = static_cast<quint64>(frames);
    out.pcm = std::move(pcm);
    err = FSBANK_OK;
    return true;
}

quint32 appendSampleHeader(QByteArray &headers, const PcmSound &s, quint64 offset)
{
    if ((offset % 32ULL) != 0 || (offset / 32ULL) > 0x7FFFFFFULL || s.frames > 0x3FFFFFFFULL)
        return 0;
    int freqIdx = 0;
    bool needFreqChunk = true;
    for (int i = 0; i < kFreqTableSize; ++i) {
        if (kFreqTable[i] == s.rate) {
            freqIdx = i;
            needFreqChunk = false;
            break;
        }
    }
    quint32 channelCode = 0;
    if (s.channels == 1) channelCode = 0;
    else if (s.channels == 2) channelCode = 1;
    else if (s.channels == 6) channelCode = 2;
    else if (s.channels == 8) channelCode = 3;

    QVector<ExtraChunk> extras;
    if (needFreqChunk) {
        ExtraChunk c; c.type = 2;
        appendU32(c.payload, s.rate);
        extras.append(c);
    }

    quint64 v = 0;
    if (!extras.isEmpty())
        v |= 1ULL;
    v |= static_cast<quint64>(freqIdx) << 1;
    v |= static_cast<quint64>(channelCode) << 5;
    v |= (offset / 32ULL) << 7;
    v |= (s.frames & 0x3FFFFFFFULL) << 34;
    appendU64(headers, v);

    for (int i = 0; i < extras.size(); ++i) {
        const bool hasNext = (i + 1 < extras.size());
        if (extras.at(i).payload.size() > 0xFFFFFF || extras.at(i).type > 0x7F)
            return 0;
        const quint32 word = (hasNext ? 1u : 0u)
                             | (static_cast<quint32>(extras.at(i).payload.size()) << 1)
                             | (extras.at(i).type << 25);
        appendU32(headers, word);
        headers.append(extras.at(i).payload);
    }
    return static_cast<quint32>(headers.size());
}

} // namespace

extern "C" {

FSBANK_RESULT FB_API FSBank_MemoryInit(FSBANK_MEMORY_ALLOC_CALLBACK, FSBANK_MEMORY_REALLOC_CALLBACK, FSBANK_MEMORY_FREE_CALLBACK)
{
    return FSBANK_OK; // 使用 Qt/系统堆，忽略自定义分配器
}

FSBANK_RESULT FB_API FSBank_Init(FSBANK_FSBVERSION version, FSBANK_INITFLAGS, unsigned int, const char *)
{
    if (version != FSBANK_FSBVERSION_FSB5)
        return FSBANK_ERR_INVALID_PARAM;
    g_initialized = true;
    g_cancelRequested = false;
    qDeleteAll(g_progressQueue);
    g_progressQueue.clear();
    g_lastFsb.clear();
    return FSBANK_OK;
}

FSBANK_RESULT FB_API FSBank_Release()
{
    qDeleteAll(g_progressQueue);
    g_progressQueue.clear();
    g_lastFsb.clear();
    g_initialized = false;
    return FSBANK_OK;
}

FSBANK_RESULT FB_API FSBank_Build(const FSBANK_SUBSOUND *subSounds, unsigned int numSubSounds,
                                  FSBANK_FORMAT, FSBANK_BUILDFLAGS buildFlags, unsigned int,
                                  const char *encryptKey, const char *outputFileName)
{
    if (!g_initialized)
        return FSBANK_ERR_UNINITIALIZED;
    if (!subSounds || numSubSounds == 0 || numSubSounds > 100000u || !outputFileName || !outputFileName[0])
        return FSBANK_ERR_INVALID_PARAM;

    g_cancelRequested = false;
    qDeleteAll(g_progressQueue);
    g_progressQueue.clear();
    g_lastFsb.clear();

    std::vector<PcmSound> sounds(numSubSounds);
    std::vector<QString> names(numSubSounds);
    for (unsigned int i = 0; i < numSubSounds; ++i) {
        if (g_cancelRequested)
            return FSBANK_ERR_CANCELLED;
        const FSBANK_SUBSOUND &sub = subSounds[i];
        if (sub.numFiles != 1 || !sub.fileNames || !sub.fileNames[0] || !sub.fileNames[0][0])
            return FSBANK_ERR_INVALID_PARAM;
        const QString path = QString::fromUtf8(sub.fileNames[0]);
        FSBANK_RESULT loadErr = FSBANK_OK;
        if (!loadWav(path, sounds[i], loadErr))
            return loadErr;
        names[i] = QFileInfo(path).completeBaseName();
        if (names[i].isEmpty())
            names[i] = QStringLiteral("sound%1").arg(i);
    }

    // 1) 计算每个子声音在 data 区的偏移（32 字节对齐）
    QVector<quint64> offsets(static_cast<int>(numSubSounds), 0);
    quint64 dataCursor = 0;
    for (unsigned int i = 0; i < numSubSounds; ++i) {
        offsets[i] = dataCursor;
        dataCursor += static_cast<quint64>(sounds[i].pcm.size());
        dataCursor = (dataCursor + 31ULL) & ~31ULL;
    }
    if (dataCursor == 0)
        return FSBANK_ERR_INVALID_PARAM;
    if ((dataCursor / 32ULL) > 0x7FFFFFFULL || dataCursor > static_cast<quint64>(std::numeric_limits<int>::max() - 4096))
        return FSBANK_ERR_MEMORY;

    // 2) 样本头区
    QByteArray sampleHeaders;
    sampleHeaders.reserve(static_cast<int>(numSubSounds) * 16);
    for (unsigned int i = 0; i < numSubSounds; ++i) {
        if (appendSampleHeader(sampleHeaders, sounds[i], offsets[i]) == 0
            || sampleHeaders.size() > std::numeric_limits<int>::max() / 2) {
            return FSBANK_ERR_MEMORY;
        }
    }
    const int baseSampleHeaderSize = sampleHeaders.size();

    // 3) 名称表：n 个 u32 偏移 + NUL 结尾字符串；pad 让数据区起点 32 字节对齐
    QByteArray nameTable;
    const bool writeNames = !(buildFlags & FSBANK_BUILD_FSB5_DONTWRITENAMES);
    if (writeNames) {
        const int n = static_cast<int>(numSubSounds);
        QVector<quint32> nameOffsets(n, 0);
        QByteArray strings;
        for (int i = 0; i < n; ++i) {
            const QByteArray utf8 = names[i].toUtf8();
            const qint64 offset64 = static_cast<qint64>(n) * 4 + strings.size();
            if (offset64 > 0xFFFFFFFFLL || offset64 + utf8.size() + 1 > std::numeric_limits<int>::max())
                return FSBANK_ERR_MEMORY;
            nameOffsets[i] = static_cast<quint32>(offset64);
            strings.append(utf8);
            strings.append('\0');
        }
        for (int i = 0; i < n; ++i)
            appendU32(nameTable, nameOffsets[i]);
        nameTable.append(strings);
    }
    const qint64 headerBase = 60LL + baseSampleHeaderSize + nameTable.size();
    const int pad = static_cast<int>((32 - (headerBase % 32)) % 32);
    if (pad > 0) {
        if (writeNames)
            nameTable.append(QByteArray(pad, '\0'));
        else
            sampleHeaders.append(QByteArray(pad, '\0'));
    }
    const int sampleHeaderSize = sampleHeaders.size();
    const int nameTableSize = writeNames ? nameTable.size() : 0;
    const quint64 dataSize = dataCursor;

    // 4) 组装 FSB5（直接在单一缓冲中写入数据区，避免整段二次拷贝）
    const qint64 totalSize = 60LL + sampleHeaderSize + nameTableSize + static_cast<qint64>(dataSize);
    if (totalSize <= 0 || totalSize > std::numeric_limits<int>::max())
        return FSBANK_ERR_MEMORY;

    QByteArray fsb;
    fsb.reserve(static_cast<int>(totalSize));
    fsb.append("FSB5", 4);
    appendU32(fsb, 1);                                        // version
    appendU32(fsb, numSubSounds);                             // numSamples
    appendU32(fsb, static_cast<quint32>(sampleHeaderSize));   // sampleHeadersSize
    appendU32(fsb, static_cast<quint32>(nameTableSize));      // nameTableSize
    appendU32(fsb, static_cast<quint32>(dataSize));           // dataSize
    appendU32(fsb, 2);                                        // mode = PCM16
    fsb.append(QByteArray(8, '\0'));                          // flags/zero
    fsb.append(QByteArray(16, '\0'));                         // hash
    fsb.append(QByteArray(8, '\0'));                          // sub-hash
    Q_ASSERT(fsb.size() == 60);
    fsb.append(sampleHeaders);
    fsb.append(nameTable);

    for (unsigned int i = 0; i < numSubSounds; ++i) {
        fsb.append(sounds[i].pcm);
        const int padTo32 = static_cast<int>((32 - (fsb.size() % 32)) % 32);
        if (padTo32 > 0)
            fsb.append(QByteArray(padTo32, '\0'));
        QByteArray().swap(sounds[i].pcm);
    }
    const int dataPad = static_cast<int>((32 - (fsb.size() % 32)) % 32);
    if (dataPad > 0)
        fsb.append(QByteArray(dataPad, '\0'));
    if (fsb.size() < 60 + sampleHeaderSize + nameTableSize + static_cast<int>(dataSize)
        || fsb.size() > std::numeric_limits<int>::max())
        return FSBANK_ERR_MEMORY;

    // 5) 可选加密（与官方 FSBank 输出一致，已用 FMOD 2.01.09 验证）
    if (encryptKey && encryptKey[0]) {
        const QByteArray key = QByteArray::fromRawData(encryptKey, static_cast<int>(std::strlen(encryptKey)));
        encryptFsb(fsb, key);
    }

    // 6) 写文件
    const QString outPath = QString::fromUtf8(outputFileName);
    QSaveFile out(outPath);
    if (!out.open(QIODevice::WriteOnly))
        return FSBANK_ERR_FILE_OS;
    if (out.write(fsb) != fsb.size()) {
        out.cancelWriting();
        return FSBANK_ERR_FILE_OS;
    }
    if (!out.commit())
        return FSBANK_ERR_FILE_OS;

    g_lastFsb = std::move(fsb);
    for (unsigned int i = 0; i < numSubSounds; ++i) {
        auto *item = new FSBANK_PROGRESSITEM;
        item->subSoundIndex = static_cast<int>(i);
        item->threadIndex = 0;
        item->state = FSBANK_STATE_FINISHED;
        item->stateData = nullptr;
        g_progressQueue.enqueue(item);
    }
    return FSBANK_OK;
}

FSBANK_RESULT FB_API FSBank_FetchFSBMemory(const void **data, unsigned int *length)
{
    if (!g_initialized)
        return FSBANK_ERR_UNINITIALIZED;
    if (!data || !length)
        return FSBANK_ERR_INVALID_PARAM;
    *data = g_lastFsb.constData();
    *length = static_cast<unsigned int>(g_lastFsb.size());
    return FSBANK_OK;
}

FSBANK_RESULT FB_API FSBank_BuildCancel()
{
    if (!g_initialized)
        return FSBANK_ERR_UNINITIALIZED;
    g_cancelRequested = true;
    return FSBANK_OK;
}

FSBANK_RESULT FB_API FSBank_FetchNextProgressItem(const FSBANK_PROGRESSITEM **progressItem)
{
    if (!g_initialized)
        return FSBANK_ERR_UNINITIALIZED;
    if (!progressItem)
        return FSBANK_ERR_INVALID_PARAM;
    if (g_progressQueue.isEmpty()) {
        *progressItem = nullptr;
        return FSBANK_OK;
    }
    *progressItem = g_progressQueue.dequeue();
    return FSBANK_OK;
}

FSBANK_RESULT FB_API FSBank_ReleaseProgressItem(const FSBANK_PROGRESSITEM *progressItem)
{
    delete progressItem;
    return FSBANK_OK;
}

FSBANK_RESULT FB_API FSBank_MemoryGetStats(unsigned int *currentAllocated, unsigned int *maximumAllocated)
{
    if (currentAllocated)
        *currentAllocated = static_cast<unsigned int>(g_lastFsb.size());
    if (maximumAllocated)
        *maximumAllocated = static_cast<unsigned int>(g_lastFsb.size());
    return FSBANK_OK;
}

} // extern "C"
