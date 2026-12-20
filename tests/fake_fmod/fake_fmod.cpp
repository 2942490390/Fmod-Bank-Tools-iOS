#include "fake_fmod.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QVector>

#include <fmod.h>
#include <fsbank.h>

#include <cstring>
#include <memory>
#include <string>
#include <vector>

// ============================================================
// 常量与工具
// ============================================================
namespace {
int gReadChunkLimit = 0;

quint32 fnv1a(const QByteArray &data)
{
    quint32 hash = 2166136261u;
    for (const char c : data) {
        hash ^= static_cast<unsigned char>(c);
        hash *= 16777619u;
    }
    return hash;
}

void putU16(QByteArray &b, quint16 v)
{
    b.append(static_cast<char>(v & 0xff));
    b.append(static_cast<char>((v >> 8) & 0xff));
}

void putU32(QByteArray &b, quint32 v)
{
    b.append(static_cast<char>(v & 0xff));
    b.append(static_cast<char>((v >> 8) & 0xff));
    b.append(static_cast<char>((v >> 16) & 0xff));
    b.append(static_cast<char>((v >> 24) & 0xff));
}

quint16 getU16(const QByteArray &b, int pos)
{
    return static_cast<quint16>(static_cast<unsigned char>(b.at(pos)))
           | (static_cast<quint16>(static_cast<unsigned char>(b.at(pos + 1))) << 8);
}

quint32 getU32(const QByteArray &b, int pos)
{
    return static_cast<quint32>(static_cast<unsigned char>(b.at(pos)))
           | (static_cast<quint32>(static_cast<unsigned char>(b.at(pos + 1))) << 8)
           | (static_cast<quint32>(static_cast<unsigned char>(b.at(pos + 2))) << 16)
           | (static_cast<quint32>(static_cast<unsigned char>(b.at(pos + 3))) << 24);
}

struct FakeSample {
    std::string name;
    std::vector<unsigned char> data;
};

struct FakeFsb {
    bool encrypted = false;
    quint32 keyHash = 0;
    quint32 sampleRate = 48000;
    quint32 channels = 2;
    quint32 bits = 16;
    bool isFloat = false;
    std::vector<FakeSample> samples;
};

bool parseFsbObject(const QByteArray &bytes, FakeFsb *out)
{
    if (bytes.size() < 28)
        return false;
    const QByteArray magic = bytes.left(4);
    if (magic != "FSB5" && magic != "ENC5")
        return false;

    FakeFsb fsb;
    fsb.encrypted = (magic == "ENC5");
    fsb.keyHash = getU32(bytes, 4);
    const quint32 sampleCount = getU32(bytes, 8);
    fsb.sampleRate = getU32(bytes, 12);
    fsb.channels = getU32(bytes, 16);
    const quint32 rawBits = getU32(bytes, 20);
    fsb.isFloat = (rawBits & 0x80000000u) != 0;
    fsb.bits = rawBits & 0xFFu;

    int pos = 24;
    for (quint32 i = 0; i < sampleCount; ++i) {
        if (pos + 4 > bytes.size())
            return false;
        const quint32 nameLen = getU32(bytes, pos);
        pos += 4;
        if (nameLen > 4096 || pos + static_cast<int>(nameLen) + 4 > bytes.size())
            return false;
        FakeSample sample;
        sample.name.assign(bytes.constData() + pos, nameLen);
        pos += static_cast<int>(nameLen);
        const quint32 dataLen = getU32(bytes, pos);
        pos += 4;
        if (dataLen > static_cast<quint32>(bytes.size() - pos))
            return false;
        sample.data.assign(reinterpret_cast<const unsigned char *>(bytes.constData() + pos),
                           reinterpret_cast<const unsigned char *>(bytes.constData() + pos) + dataLen);
        pos += static_cast<int>(dataLen);
        fsb.samples.push_back(std::move(sample));
    }
    if (pos != bytes.size())
        return false;
    if (out)
        *out = std::move(fsb);
    return true;
}

bool readWholeFile(const QString &path, QByteArray *out)
{
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly))
        return false;
    *out = f.readAll();
    return true;
}

struct WavInfo {
    quint32 sampleRate = 0;
    quint16 channels = 0;
    quint16 bits = 0;
    QByteArray pcm;
    bool valid = false;
};

WavInfo parseWav(const QByteArray &wav)
{
    WavInfo info;
    if (wav.size() < 44 || wav.left(4) != "RIFF" || wav.mid(8, 4) != "WAVE")
        return info;

    int pos = 12;
    while (pos + 8 <= wav.size()) {
        const QByteArray id = wav.mid(pos, 4);
        const quint32 sz = getU32(wav, pos + 4);
        const int body = pos + 8;
        if (id == "fmt " && sz >= 16 && body + 16 <= wav.size()) {
            info.channels = getU16(wav, body + 2);
            info.sampleRate = getU32(wav, body + 4);
            info.bits = getU16(wav, body + 14);
        } else if (id == "data") {
            const int available = wav.size() - body;
            const int len = qMin<qint64>(sz, available);
            if (len > 0)
                info.pcm = wav.mid(body, len);
            else
                info.pcm.clear();
            info.valid = info.channels > 0 && info.sampleRate > 0 && info.bits > 0;
            return info;
        }
        pos = body + static_cast<int>(sz) + static_cast<int>(sz & 1u);
    }
    return info;
}

// ---- 测试观测状态 ----
QString gLastFormat;
unsigned int gLastQuality = 0;
unsigned int gLastBuildFlags = 0;
QString gLastEncryptKey;
bool gLastHadEncryptKey = false;
QStringList gLastInputs;
int gBuildCount = 0;

std::vector<FSBANK_PROGRESSITEM> gProgressItems;
size_t gProgressIndex = 0;
bool gFsbankInitialized = false;

} // namespace

// ============================================================
// fakefsb 测试辅助
// ============================================================
namespace fakefsb {

void reset()
{
    gLastFormat.clear();
    gLastQuality = 0;
    gLastBuildFlags = 0;
    gLastEncryptKey.clear();
    gLastHadEncryptKey = false;
    gLastInputs.clear();
    gBuildCount = 0;
    gProgressItems.clear();
    gProgressIndex = 0;
    gReadChunkLimit = 0;
}

void setReadChunkLimit(int bytes)
{
    gReadChunkLimit = bytes > 0 ? bytes : 0;
}

QByteArray makeFsb(const QString &encryptKey, quint32 sampleRate, quint16 channels, quint32 bits,
                   const QStringList &names, const QList<QByteArray> &pcmChunks)
{
    QByteArray out;
    if (encryptKey.isEmpty()) {
        out.append("FSB5", 4);
        putU32(out, 0);
    } else {
        out.append("ENC5", 4);
        putU32(out, fnv1a(encryptKey.toUtf8()));
    }
    const int count = qMin(names.size(), pcmChunks.size());
    putU32(out, static_cast<quint32>(count));
    putU32(out, sampleRate);
    putU32(out, channels);
    putU32(out, bits);
    for (int i = 0; i < count; ++i) {
        const QByteArray name = names.at(i).toUtf8();
        putU32(out, static_cast<quint32>(name.size()));
        out.append(name);
        putU32(out, static_cast<quint32>(pcmChunks.at(i).size()));
        out.append(pcmChunks.at(i));
    }
    return out;
}

QByteArray makeWav(quint32 sampleRate, quint16 channels, quint16 bits, const QByteArray &pcm)
{
    QByteArray out;
    const quint16 bytesPerSample = static_cast<quint16>(bits / 8);
    out.reserve(44 + pcm.size());
    out.append("RIFF", 4);
    putU32(out, static_cast<quint32>(36 + pcm.size()));
    out.append("WAVE", 4);
    out.append("fmt ", 4);
    putU32(out, 16);
    putU16(out, 1);
    putU16(out, channels);
    putU32(out, sampleRate);
    putU32(out, sampleRate * channels * bytesPerSample);
    putU16(out, static_cast<quint16>(channels * bytesPerSample));
    putU16(out, bits);
    out.append("data", 4);
    putU32(out, static_cast<quint32>(pcm.size()));
    out.append(pcm);
    return out;
}

QByteArray makeBank(const QByteArray &fsbBytes)
{
    // 头部 0x30 字节；SNDH 位于 0x30，SND 数据块位于 0x44
    QByteArray out;
    out.append("RIFF", 4); // 0x00
    putU32(out, 0);        // 0x04 稍后回填 size - 8
    out.append("FEV ", 4); // 0x08
    out.append(QByteArray(8, '\0')); // 0x0c..0x13
    putU32(out, 1);        // 0x14 version
    out.append(QByteArray(4, '\0')); // 0x18..0x1b
    out.append("LIST", 4); // 0x1c
    putU32(out, 0);        // 0x20 LIST size
    out.append("PROJ", 4); // 0x24
    out.append("BNKI", 4); // 0x28
    putU32(out, 0);        // 0x2c BNKI chunk_size = 0
    Q_ASSERT(out.size() == 0x30);

    // SNDH 条目里的 offset 指向 FSB 数据本体（"FSB5" 魔数所在位置）：
    // 0x44 是 "SND " 块头，0x4c 才是 FSB 数据起点
    const quint32 fsbOffset = 0x4c;
    out.append("SNDH", 4);        // 0x30
    putU32(out, 4 + 8);           // 0x34 chunk size
    putU32(out, 0);               // 0x38 unknown
    putU32(out, fsbOffset);       // 0x3c offset
    putU32(out, static_cast<quint32>(fsbBytes.size())); // 0x40 size
    Q_ASSERT(out.size() == 0x44);

    out.append("SND ", 4);        // 0x44
    putU32(out, static_cast<quint32>(fsbBytes.size())); // 0x48
    Q_ASSERT(out.size() == fsbOffset);
    out.append(fsbBytes);

    const quint32 total = static_cast<quint32>(out.size());
    const QByteArray sizeBytes = [&]() {
        QByteArray b;
        putU32(b, total - 8);
        return b;
    }();
    out.replace(4, 4, sizeBytes);
    return out;
}

bool parseFsb(const QByteArray &fsb, QString *magic, QStringList *names, QList<QByteArray> *chunks,
              quint32 *rate, quint16 *channels, quint16 *bits)
{
    FakeFsb parsed;
    if (!parseFsbObject(fsb, &parsed))
        return false;
    if (magic)
        *magic = parsed.encrypted ? QStringLiteral("ENC5") : QStringLiteral("FSB5");
    if (rate)
        *rate = parsed.sampleRate;
    if (channels)
        *channels = static_cast<quint16>(parsed.channels);
    if (bits)
        *bits = static_cast<quint16>(parsed.bits);
    if (names)
        names->clear();
    if (chunks)
        chunks->clear();
    for (const FakeSample &s : parsed.samples) {
        if (names)
            names->append(QString::fromStdString(s.name));
        if (chunks)
            chunks->append(QByteArray(reinterpret_cast<const char *>(s.data.data()), static_cast<int>(s.data.size())));
    }
    return true;
}

QString lastFormat() { return gLastFormat; }
unsigned int lastQuality() { return gLastQuality; }
unsigned int lastBuildFlags() { return gLastBuildFlags; }
QString lastEncryptKey() { return gLastEncryptKey; }
bool lastHadEncryptKey() { return gLastHadEncryptKey; }
QStringList lastInputs() { return gLastInputs; }
int buildCount() { return gBuildCount; }

} // namespace fakefsb

// ============================================================
// 假 FMOD Core API
// ============================================================
struct FMOD_SYSTEM {
    quint32 magic = 0x53595354;
};

struct FMOD_SOUND {
    std::shared_ptr<std::vector<FakeSample>> samples;
    int index = -1; // -1 = 父 FSB 容器
    size_t readPos = 0;
    quint32 sampleRate = 48000;
    int channels = 2;
    int bits = 16;
    bool isFloat = false;
};

namespace {

bool openFakeFsb(const char *path, const FMOD_CREATESOUNDEXINFO *exinfo, FakeFsb *out)
{
    if (!path)
        return false;
    QByteArray bytes;
    if (!readWholeFile(QString::fromUtf8(path), &bytes))
        return false;
    FakeFsb fsb;
    if (!parseFsbObject(bytes, &fsb))
        return false;
    if (fsb.encrypted) {
        if (!exinfo || !exinfo->encryptionkey)
            return false;
        const QByteArray key(exinfo->encryptionkey);
        if (key.isEmpty() || fnv1a(key) != fsb.keyHash)
            return false;
    }
    *out = std::move(fsb);
    return true;
}

FMOD_SOUND_FORMAT formatForBits(int bits)
{
    switch (bits) {
    case 8: return FMOD_SOUND_FORMAT_PCM8;
    case 16: return FMOD_SOUND_FORMAT_PCM16;
    case 24: return FMOD_SOUND_FORMAT_PCM24;
    case 32: return FMOD_SOUND_FORMAT_PCM32;
    default: return FMOD_SOUND_FORMAT_PCM16;
    }
}

} // namespace

extern "C" {

FMOD_RESULT F_API FMOD_System_Create(FMOD_SYSTEM **system)
{
    if (!system)
        return FMOD_ERR_INVALID_PARAM;
    *system = new FMOD_SYSTEM();
    return FMOD_OK;
}

FMOD_RESULT F_API FMOD_System_Release(FMOD_SYSTEM *system)
{
    delete system;
    return FMOD_OK;
}

FMOD_RESULT F_API FMOD_System_SetOutput(FMOD_SYSTEM *system, FMOD_OUTPUTTYPE)
{
    return system ? FMOD_OK : FMOD_ERR_INVALID_PARAM;
}

FMOD_RESULT F_API FMOD_System_Init(FMOD_SYSTEM *system, int, FMOD_INITFLAGS, void *)
{
    return system ? FMOD_OK : FMOD_ERR_INVALID_PARAM;
}

FMOD_RESULT F_API FMOD_System_CreateSound(FMOD_SYSTEM *system, const char *name_or_data, FMOD_MODE,
                                          FMOD_CREATESOUNDEXINFO *exinfo, FMOD_SOUND **sound)
{
    if (!system || !name_or_data || !sound)
        return FMOD_ERR_INVALID_PARAM;

    FakeFsb fsb;
    if (!openFakeFsb(name_or_data, exinfo, &fsb))
        return FMOD_ERR_FORMAT;

    auto samples = std::make_shared<std::vector<FakeSample>>(std::move(fsb.samples));
    auto *fsbSound = new FMOD_SOUND();
    fsbSound->samples = samples;
    fsbSound->index = -1;
    fsbSound->sampleRate = fsb.sampleRate;
    fsbSound->channels = static_cast<int>(fsb.channels);
    fsbSound->bits = static_cast<int>(fsb.bits);
    fsbSound->isFloat = fsb.isFloat;
    *sound = fsbSound;
    return FMOD_OK;
}

FMOD_RESULT F_API FMOD_Sound_Release(FMOD_SOUND *sound)
{
    delete sound;
    return FMOD_OK;
}

FMOD_RESULT F_API FMOD_Sound_GetNumSubSounds(FMOD_SOUND *sound, int *numsubsounds)
{
    if (!sound || !numsubsounds)
        return FMOD_ERR_INVALID_PARAM;
    *numsubsounds = (sound->index < 0 && sound->samples) ? static_cast<int>(sound->samples->size()) : 0;
    return FMOD_OK;
}

FMOD_RESULT F_API FMOD_Sound_GetSubSound(FMOD_SOUND *sound, int index, FMOD_SOUND **subsound)
{
    if (!sound || !subsound || !sound->samples)
        return FMOD_ERR_INVALID_PARAM;
    if (index < 0 || index >= static_cast<int>(sound->samples->size()))
        return FMOD_ERR_INVALID_PARAM;

    auto *child = new FMOD_SOUND();
    child->samples = sound->samples;
    child->index = index;
    child->sampleRate = sound->sampleRate;
    child->channels = sound->channels;
    child->bits = sound->bits;
    child->isFloat = sound->isFloat;
    *subsound = child;
    return FMOD_OK;
}

FMOD_RESULT F_API FMOD_Sound_SeekData(FMOD_SOUND *sound, unsigned int)
{
    if (!sound)
        return FMOD_ERR_INVALID_PARAM;
    sound->readPos = 0;
    return FMOD_OK;
}

FMOD_RESULT F_API FMOD_Sound_GetDefaults(FMOD_SOUND *sound, float *frequency, int *priority)
{
    if (!sound)
        return FMOD_ERR_INVALID_PARAM;
    if (frequency)
        *frequency = static_cast<float>(sound->sampleRate);
    if (priority)
        *priority = 128;
    return FMOD_OK;
}

FMOD_RESULT F_API FMOD_Sound_GetFormat(FMOD_SOUND *sound, FMOD_SOUND_TYPE *type, FMOD_SOUND_FORMAT *format,
                                       int *channels, int *bits)
{
    if (!sound)
        return FMOD_ERR_INVALID_PARAM;
    if (type)
        *type = FMOD_SOUND_TYPE_UNKNOWN;
    if (format)
        *format = sound->isFloat ? FMOD_SOUND_FORMAT_PCMFLOAT : formatForBits(sound->bits);
    if (channels)
        *channels = sound->channels;
    if (bits)
        *bits = sound->bits;
    return FMOD_OK;
}

FMOD_RESULT F_API FMOD_Sound_GetLength(FMOD_SOUND *sound, unsigned int *length, FMOD_TIMEUNIT lengthtype)
{
    if (!sound || !length || !sound->samples || sound->index < 0)
        return FMOD_ERR_INVALID_PARAM;
    if (lengthtype != FMOD_TIMEUNIT_PCMBYTES)
        return FMOD_ERR_INVALID_PARAM;
    *length = static_cast<unsigned int>((*sound->samples)[static_cast<size_t>(sound->index)].data.size());
    return FMOD_OK;
}

FMOD_RESULT F_API FMOD_Sound_GetName(FMOD_SOUND *sound, char *name, int namelen)
{
    if (!sound || !name || namelen <= 0 || !sound->samples || sound->index < 0)
        return FMOD_ERR_INVALID_PARAM;
    const std::string &n = (*sound->samples)[static_cast<size_t>(sound->index)].name;
    const int copyLen = qMin<int>(namelen - 1, static_cast<int>(n.size()));
    std::memcpy(name, n.data(), static_cast<size_t>(copyLen));
    name[copyLen] = '\0';
    return FMOD_OK;
}

FMOD_RESULT F_API FMOD_Sound_ReadData(FMOD_SOUND *sound, void *buffer, unsigned int length, unsigned int *read)
{
    if (!sound || !buffer || !read || !sound->samples || sound->index < 0)
        return FMOD_ERR_INVALID_PARAM;

    const auto &data = (*sound->samples)[static_cast<size_t>(sound->index)].data;
    if (sound->readPos >= data.size()) {
        *read = 0;
        return FMOD_OK;
    }
    const size_t available = data.size() - sound->readPos;
    size_t n = qMin<size_t>(length, available);
    if (gReadChunkLimit > 0)
        n = qMin<size_t>(n, static_cast<size_t>(gReadChunkLimit));
    std::memcpy(buffer, data.data() + sound->readPos, n);
    sound->readPos += n;
    *read = static_cast<unsigned int>(n);
    return FMOD_OK;
}

} // extern "C"

// ============================================================
// 假 FSBank API
// ============================================================
extern "C" {

FSBANK_RESULT FB_API FSBank_Init(FSBANK_FSBVERSION, FSBANK_INITFLAGS, unsigned int, const char *)
{
    gProgressItems.clear();
    gProgressIndex = 0;
    gFsbankInitialized = true;
    return FSBANK_OK;
}

FSBANK_RESULT FB_API FSBank_Release()
{
    gFsbankInitialized = false;
    return FSBANK_OK;
}

FSBANK_RESULT FB_API FSBank_Build(const FSBANK_SUBSOUND *subSounds, unsigned int numSubSounds,
                                  FSBANK_FORMAT encodeFormat, FSBANK_BUILDFLAGS buildFlags,
                                  unsigned int quality, const char *encryptKey, const char *outputFileName)
{
    if (!subSounds || numSubSounds == 0 || !outputFileName)
        return FSBANK_ERR_INVALID_PARAM;
    if (!gFsbankInitialized)
        return FSBANK_ERR_UNINITIALIZED;

    ++gBuildCount;
    gLastBuildFlags = static_cast<unsigned int>(buildFlags);
    gLastQuality = quality;
    switch (encodeFormat) {
    case FSBANK_FORMAT_PCM: gLastFormat = QStringLiteral("PCM"); break;
    case FSBANK_FORMAT_FADPCM: gLastFormat = QStringLiteral("FADPCM"); break;
    case FSBANK_FORMAT_VORBIS: gLastFormat = QStringLiteral("Vorbis"); break;
    default: gLastFormat = QStringLiteral("Other"); break;
    }

    QByteArray keyBytes;
    if (encryptKey) {
        keyBytes = QByteArray(encryptKey);
        gLastHadEncryptKey = true;
        gLastEncryptKey = QString::fromUtf8(keyBytes);
    } else {
        gLastHadEncryptKey = false;
        gLastEncryptKey.clear();
    }

    gLastInputs.clear();
    WavInfo first;
    QList<QByteArray> chunks;
    QStringList names;

    for (unsigned int i = 0; i < numSubSounds; ++i) {
        const FSBANK_SUBSOUND &sub = subSounds[i];
        if (sub.numFiles < 1 || !sub.fileNames || !sub.fileNames[0])
            return FSBANK_ERR_INVALID_PARAM;
        const QString path = QString::fromUtf8(sub.fileNames[0]);
        gLastInputs << path;

        QByteArray wavBytes;
        if (!readWholeFile(path, &wavBytes))
            return FSBANK_ERR_FILE_NOTFOUND;
        const WavInfo info = parseWav(wavBytes);
        if (!info.valid)
            return FSBANK_ERR_INVALID_FORMAT;

        if (i == 0) {
            first = info;
        } else if (info.sampleRate != first.sampleRate || info.channels != first.channels || info.bits != first.bits) {
            return FSBANK_ERR_INVALID_FORMAT;
        }

        names << QFileInfo(path).completeBaseName();
        chunks << info.pcm;
    }

    const QByteArray fsb = fakefsb::makeFsb(gLastEncryptKey, first.sampleRate, first.channels, first.bits, names, chunks);

    QFile out(QString::fromUtf8(outputFileName));
    if (!out.open(QIODevice::WriteOnly | QIODevice::Truncate))
        return FSBANK_ERR_FILE_OS;
    if (out.write(fsb) != fsb.size())
        return FSBANK_ERR_FILE_OS;
    out.close();

    // 排队进度项：每个子声音一个 FINISHED（与真实 FSBank 的最终态一致）
    gProgressItems.clear();
    gProgressIndex = 0;
    for (unsigned int i = 0; i < numSubSounds; ++i) {
        FSBANK_PROGRESSITEM item = {};
        item.subSoundIndex = static_cast<int>(i);
        item.threadIndex = 0;
        item.state = FSBANK_STATE_FINISHED;
        item.stateData = nullptr;
        gProgressItems.push_back(item);
    }
    return FSBANK_OK;
}

FSBANK_RESULT FB_API FSBank_FetchNextProgressItem(const FSBANK_PROGRESSITEM **progressItem)
{
    if (!progressItem)
        return FSBANK_ERR_INVALID_PARAM;
    if (gProgressIndex >= gProgressItems.size()) {
        *progressItem = nullptr;
        return FSBANK_OK;
    }
    *progressItem = &gProgressItems[gProgressIndex++];
    return FSBANK_OK;
}

FSBANK_RESULT FB_API FSBank_ReleaseProgressItem(const FSBANK_PROGRESSITEM *)
{
    return FSBANK_OK;
}

} // extern "C"
