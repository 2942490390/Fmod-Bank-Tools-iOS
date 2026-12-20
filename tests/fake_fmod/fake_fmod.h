#ifndef FBANK_FAKE_FMOD_H
#define FBANK_FAKE_FMOD_H

#include <QByteArray>
#include <QList>
#include <QString>
#include <QStringList>

/**
 * 仅用于 host 单元测试的 FMOD / FSBank 假实现（不进入 iOS App）。
 *
 * 约定：makeFsb 的 bits 若带 FakeBitsPcmFloat 标记，表示该子声音的原始 PCM 数据是
 * 32-bit float 小端样本（模拟 FMOD 2.x 对 Vorbis 的解码输出格式）。
 *
 * 假 FSB 布局（全小端）：
 *   magic[4] "FSB5"(明文) / "ENC5"(加密)
 *   u32 keyHash (FNV-1a，明文为 0)
 *   u32 sampleCount
 *   u32 sampleRate
 *   u32 channels
 *   u32 bits
 *   重复 sampleCount 次： u32 nameLen, name[nameLen], u32 dataLen, pcm[dataLen]
 */
namespace fakefsb {

constexpr quint32 FakeBitsPcmFloat = 0x80000020u; // 高 bit 标记 float32，低字节为位深 32

void reset();
void setReadChunkLimit(int bytes);

QByteArray makeFsb(const QString &encryptKey, quint32 sampleRate, quint16 channels, quint32 bits,
                   const QStringList &names, const QList<QByteArray> &pcmChunks);
QByteArray makeWav(quint32 sampleRate, quint16 channels, quint16 bits, const QByteArray &pcm);
QByteArray makeBank(const QByteArray &fsbBytes);

bool parseFsb(const QByteArray &fsb, QString *magic, QStringList *names, QList<QByteArray> *chunks,
              quint32 *rate, quint16 *channels, quint16 *bits);

QString lastFormat();
unsigned int lastQuality();
unsigned int lastBuildFlags();
QString lastEncryptKey();
bool lastHadEncryptKey();
QStringList lastInputs();
int buildCount();

} // namespace fakefsb

#endif // FBANK_FAKE_FMOD_H
