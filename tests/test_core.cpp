#include <QtTest>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <cstring>

#include "app_paths.h"
#include "bank_extract.h"
#include "extract_worker.h"
#include "fileio.h"
#include "fake_fmod.h"
#include "rebuild_worker.h"
#include "fsb5_validate.h"

namespace {

bool writeFile(const QString &path, const QByteArray &bytes)
{
    QDir().mkpath(QFileInfo(path).absolutePath());
    QFile f(path);
    if (!f.open(QIODevice::WriteOnly | QIODevice::Truncate))
        return false;
    return f.write(bytes) == bytes.size();
}

QByteArray readFile(const QString &path)
{
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly))
        return QByteArray();
    return f.readAll();
}

// 构造一个 2 个子声音的明文/加密假 bank
QByteArray makeSampleBank(const QString &encryptKey = QString())
{
    const QByteArray pcm0(100, '\x11');
    const QByteArray pcm1(252, '\x22');
    const QByteArray fsb = fakefsb::makeFsb(encryptKey, 48000, 2, 16,
                                            {QStringLiteral("s_alpha"), QStringLiteral("s_beta")},
                                            {pcm0, pcm1});
    return fakefsb::makeBank(fsb);
}

struct WorkerRun {
    QStringList finished;
    QStringList logs;
    QList<int> progress;
};

WorkerRun runExtract(const AppPaths &paths)
{
    WorkerRun run;
    ExtractWorker worker(paths, false);
    QObject::connect(&worker, &ExtractWorker::taskFinished, [&run](QString s) { run.finished << s; });
    QObject::connect(&worker, &ExtractWorker::updateConsole, [&run](QString s) { run.logs << s; });
    QObject::connect(&worker, &ExtractWorker::progressUpdated, [&run](int v) { run.progress << v; });
    worker.extract_fsb();
    return run;
}

WorkerRun runRebuild(const AppPaths &paths, const RebuildOptions &options = RebuildOptions())
{
    WorkerRun run;
    RebuildWorker worker(paths, options);
    QObject::connect(&worker, &RebuildWorker::taskFinished, [&run](QString s) { run.finished << s; });
    QObject::connect(&worker, &RebuildWorker::updateConsole, [&run](QString s) { run.logs << s; });
    QObject::connect(&worker, &RebuildWorker::progressUpdated, [&run](int v) { run.progress << v; });
    worker.rebuild_bank();
    return run;
}


QByteArray makeValidFsb5Bytes(bool badExtraChunk = false, bool badOffset = false,
                              bool badDataSize = false, bool truncatedHeader = false)
{
    QByteArray fsb;
    fsb.reserve(96 + 16);
    auto putU32 = [&fsb](quint32 v) {
        for (int i = 0; i < 4; ++i)
            fsb.append(static_cast<char>((v >> (8 * i)) & 0xFF));
    };
    auto putU64 = [&fsb](quint64 v) {
        for (int i = 0; i < 8; ++i)
            fsb.append(static_cast<char>((v >> (8 * i)) & 0xFF));
    };
    const quint32 numSamples = 1;
    const quint32 sampleHeaderSize = badExtraChunk ? 12 : 8;
    const quint32 nameTableSize = 0;
    const quint32 dataSize = badDataSize ? 999999 : 16;
    fsb.append("FSB5", 4);
    putU32(1);
    putU32(numSamples);
    putU32(sampleHeaderSize);
    putU32(nameTableSize);
    putU32(dataSize);
    putU32(2);
    fsb.append(QByteArray(8, 0));
    fsb.append(QByteArray(16, 0));
    fsb.append(QByteArray(8, 0));

    quint64 v = 0;
    if (badExtraChunk)
        v |= 1ULL;
    const quint64 offsetUnits = badOffset ? 1000 : 0;
    v |= (offsetUnits & 0x7FFFFFFULL) << 7;
    v |= 1ULL << 34;
    putU64(v);
    if (badExtraChunk) {
        const quint32 word = (100u << 1); // size 100 overruns 12-byte sample header area
        putU32(word);
    }
    if (!truncatedHeader) {
        // data padded to 32-byte boundary of data start is not checked; add 16 data bytes
        while (fsb.size() % 32 != 0)
            fsb.append('\0');
        fsb.append(QByteArray(16, '\0'));
    }
    return fsb;
}

QByteArray makeRealFsb5Bank(const QByteArray &fsb)
{
    return fakefsb::makeBank(fsb);
}

} // namespace

class CoreTests : public QObject
{
    Q_OBJECT

private slots:
    void initTestCase() { fakefsb::reset(); }

    // ---- fileio ----
    void chunkMath()
    {
        QCOMPARE(fileio::chunkAmount(0), quint32(0));
        QCOMPARE(fileio::chunkAmount(1), quint32(1));
        QCOMPARE(fileio::chunkAmount(262144), quint32(1));
        QCOMPARE(fileio::chunkAmount(262145), quint32(2));
        QCOMPARE(fileio::chunkAmount(0, 0), quint32(0)); // chunkSize 为 0 时返回 0

        const auto s1 = fileio::chunkSizes(262145, 2);
        QCOMPARE(s1.size(), size_t(2));
        QCOMPARE(s1[0], quint64(262144));
        QCOMPARE(s1[1], quint64(1));

        const auto s2 = fileio::chunkSizes(100, 1);
        QCOMPARE(s2.size(), size_t(1));
        QCOMPARE(s2[0], quint64(100));

        const auto s3 = fileio::chunkSizes(0, 0);
        QVERIFY(s3.empty());
    }

    void textFileReadingMissingDoesNotThrow()
    {
        QTemporaryDir tmp;
        QVERIFY(tmp.isValid());
        bool ok = true;
        const QStringList missing = fileio::readTextFileToQStringList(tmp.filePath("nope.txt"), &ok);
        QVERIFY(missing.isEmpty());
        QVERIFY(!ok); // 失败时返回 false，不抛出异常

        const QString p = tmp.filePath("pwd.txt");
        QVERIFY(writeFile(p, "secret\r\nignored\n"));
        ok = false;
        const QStringList lines = fileio::readTextFileToQStringList(p, &ok);
        QVERIFY(ok);
        QCOMPARE(lines.size(), 2);
        QCOMPARE(lines.at(0), QStringLiteral("secret")); // QTextStream 已剥离 \r\n

        const QString empty = tmp.filePath("empty.txt");
        QVERIFY(writeFile(empty, QByteArray()));
        ok = false;
        const QStringList emptyLines = fileio::readTextFileToQStringList(empty, &ok);
        QVERIFY(ok);
        QCOMPARE(emptyLines.size(), 1);
        QVERIFY(emptyLines.first().isEmpty());
    }

    void sanitizeFileName()
    {
        QCOMPARE(fileio::sanitizeFileName(QStringLiteral("../../evil")), QStringLiteral(".._.._evil"));
        QVERIFY(fileio::sanitizeFileName(QStringLiteral("..")).isEmpty());
        QCOMPARE(fileio::sanitizeFileName(QStringLiteral("Weapons[0]")), QStringLiteral("Weapons[0]"));
    }

    // ---- app paths ----
    void pathsLayoutAndGuard()
    {
        QTemporaryDir tmp;
        QVERIFY(tmp.isValid());
        const AppPaths paths(tmp.filePath("docs"));
        QVERIFY(paths.bankDir().endsWith("/docs/bank"));
        QVERIFY(paths.ensureLayout());
        QVERIFY(QFileInfo(paths.root()).isDir());
        QVERIFY(QFileInfo(paths.bankDir()).isDir());
        QVERIFY(QFileInfo(paths.wavDir()).isDir());
        QVERIFY(QFileInfo(paths.buildDir()).isDir());
        QVERIFY(QFileInfo(paths.fsbDir()).isDir());
        QVERIFY(QFileInfo(paths.cacheDir()).isDir());

        QVERIFY(paths.isInsideRoot(paths.bankDir() + "/x.bank"));
        QVERIFY(!paths.isInsideRoot(paths.root() + "/../escape.bank"));
        QVERIFY(!paths.isInsideRoot(QStringLiteral("/etc/hosts")));
    }

    // ---- bank_extract ----
    void syntheticBankExtract()
    {
        QTemporaryDir tmp;
        QVERIFY(tmp.isValid());
        const QByteArray bank = makeSampleBank();
        const QString bankPath = tmp.filePath("TestBank.bank");
        QVERIFY(writeFile(bankPath, bank));

        quint32 count = 0;
        QStringList written;
        const ErrorChecks r = bank_extract::extract(bankPath, tmp.filePath("fsb"), count, &written);
        QCOMPARE(r, ErrorChecks::Success);
        QCOMPARE(count, quint32(1));
        QCOMPARE(written.size(), 1);
        QVERIFY(QFileInfo::exists(tmp.filePath("fsb/TestBank[0].fsb")));

        QString magic;
        QStringList names;
        QList<QByteArray> chunks;
        quint32 rate = 0;
        quint16 channels = 0, bits = 0;
        QVERIFY(fakefsb::parseFsb(readFile(written.first()), &magic, &names, &chunks, &rate, &channels, &bits));
        QCOMPARE(magic, QStringLiteral("FSB5"));
        QCOMPARE(names, QStringList({QStringLiteral("s_alpha"), QStringLiteral("s_beta")}));
        QCOMPARE(rate, quint32(48000));
        QCOMPARE(channels, quint16(2));
        QCOMPARE(bits, quint16(16));
        QCOMPARE(chunks.at(0).size(), 100);
        QCOMPARE(chunks.at(1).size(), 252);
    }

    void malformedBankRejected_data()
    {
        QTest::addColumn<QByteArray>("bank");
        QTest::addColumn<int>("expected"); // ErrorChecks 整型值

        QByteArray valid = makeSampleBank();
        QTest::newRow("bad-magic") << QByteArray("XXXX") + valid.mid(4) << int(ErrorChecks::InvalidRIFF);
        QTest::newRow("bad-fev") << valid.left(8) + QByteArray("NOPE") + valid.mid(12) << int(ErrorChecks::InvalidFEV);
        QTest::newRow("bad-version") << valid.left(0x14) + QByteArray(4, '\0') + valid.mid(0x18) << int(ErrorChecks::InvalidVersion);
        QTest::newRow("bad-list") << valid.left(0x1c) + QByteArray("NOPE") + valid.mid(0x20) << int(ErrorChecks::InvalidLIST);
        QTest::newRow("bad-proj") << valid.left(0x24) + QByteArray("NOPE") + valid.mid(0x28) << int(ErrorChecks::InvalidPROJ);
        QTest::newRow("bad-bnki") << valid.left(0x28) + QByteArray("NOPE") + valid.mid(0x2c) << int(ErrorChecks::InvalidBNKI);
        QTest::newRow("truncated") << valid.left(0x38) << int(ErrorChecks::InvalidChunk);
        QTest::newRow("bad-chunk-ffff") << valid.left(0x30) + QByteArray("\xff\xff\xff\xff", 4) + valid.mid(0x34)
                                       << int(ErrorChecks::InvalidChunk);
        QTest::newRow("out-of-range-offset") << valid.left(0x3c) + QByteArray("\x00\x00\x01\x00", 4) + valid.mid(0x40)
                                             << int(ErrorChecks::ExtSndhOffsetSizeError);
        QTest::newRow("tiny") << QByteArray("RIFF") << int(ErrorChecks::InvalidFEV);
    }

    void malformedBankRejected()
    {
        QFETCH(QByteArray, bank);
        QFETCH(int, expected);

        QTemporaryDir tmp;
        QVERIFY(tmp.isValid());
        const QString bankPath = tmp.filePath("Broken.bank");
        QVERIFY(writeFile(bankPath, bank));

        quint32 count = 123; // 故意给非零初值，验证 extract 会归零
        const ErrorChecks r = bank_extract::extract(bankPath, tmp.filePath("fsb"), count);
        QCOMPARE(int(r), expected);
        QCOMPARE(count, quint32(0));
    }

    // ---- ExtractWorker ----
    void extractWorkerCreatesLayoutFromScratch()
    {
        QTemporaryDir tmp;
        QVERIFY(tmp.isValid());
        // 仅创建 bank 目录，验证 wav/build/fsb 不存在时提取仍能创建并写入
        const AppPaths paths(tmp.filePath("root"));
        QVERIFY(writeFile(paths.bankDir() + "/TestBank.bank", makeSampleBank()));

        const WorkerRun run = runExtract(paths);
        QVERIFY2(run.finished.size() == 1, "taskFinished 应只发出一次");
        QVERIFY2(run.finished.first().contains(QStringLiteral("Extracting Bank files has finished")),
                 qPrintable(run.finished.first()));

        const QString groupDir = paths.wavDir() + "/TestBank[0]";
        QVERIFY(QFileInfo(groupDir).isDir());
        QVERIFY(QFileInfo::exists(groupDir + "/s_alpha.wav"));
        QVERIFY(QFileInfo::exists(groupDir + "/s_beta.wav"));
        QVERIFY(QFileInfo::exists(groupDir + "/TestBank[0].txt"));

        const QStringList listed = fileio::readTextFileToQStringList(groupDir + "/TestBank[0].txt");
        QCOMPARE(listed, QStringList({QStringLiteral("s_alpha.wav"), QStringLiteral("s_beta.wav")}));

        const QByteArray wav = readFile(groupDir + "/s_alpha.wav");
        QCOMPARE(wav.size(), 44 + 100);
        QCOMPARE(wav.left(4), QByteArray("RIFF"));
        QCOMPARE(wav.mid(8, 4), QByteArray("WAVE"));
        // 标准 44 字节头：fmt 块长度 16 @0x10，声道 2 @0x16，采样率 48000 @0x18，
        // blockAlign=4 @0x20，位深 16 @0x22，dataSize=100 @0x28
        QCOMPARE(wav.mid(4, 4), QByteArray("\x88\x00\x00\x00", 4)); // 36 + 100
        QCOMPARE(wav.mid(16, 4), QByteArray("\x10\x00\x00\x00", 4));
        QCOMPARE(wav.mid(22, 2), QByteArray("\x02\x00", 2));
        QCOMPARE(wav.mid(24, 4), QByteArray("\x80\xbb\x00\x00", 4));
        QCOMPARE(wav.mid(32, 2), QByteArray("\x04\x00", 2));
        QCOMPARE(wav.mid(34, 2), QByteArray("\x10\x00", 2));
        QCOMPARE(wav.mid(40, 4), QByteArray("\x64\x00\x00\x00", 4));
        QCOMPARE(wav.mid(44), QByteArray(100, '\x11'));

        // 再跑一次（wav 目录已存在，验证覆盖重建而非叠加）
        const WorkerRun run2 = runExtract(paths);
        QVERIFY(run2.finished.first().contains(QStringLiteral("Extracting Bank files has finished")));
        QCOMPARE(QDir(groupDir).entryList(QDir::Files).size(), 3);
    }

    void extractFloat32DecodedToPcm16()
    {
        // 验证 FMOD 解码为 32-bit float 的样本会转换为 16-bit 整数 PCM。
        QTemporaryDir tmp;
        QVERIFY(tmp.isValid());
        const AppPaths paths(tmp.filePath("root"));
        QVERIFY(writeFile(paths.bankDir() + "/FloatBank.bank", [&]() {
            QByteArray pcm;
            const float samples[4] = {0.5f, -0.5f, 1.0f, -1.0f};
            for (float f : samples) {
                char b[4];
                std::memcpy(b, &f, 4);
                pcm.append(b, 4);
            }
            const QByteArray fsb = fakefsb::makeFsb(QString(), 44100, 1, fakefsb::FakeBitsPcmFloat,
                                                    {QStringLiteral("f32")}, {pcm});
            return fakefsb::makeBank(fsb);
        }()));

        const WorkerRun run = runExtract(paths);
        QVERIFY2(run.finished.first().contains(QStringLiteral("Extracting Bank files has finished")),
                 qPrintable(run.finished.first() + "\n" + run.logs.join("\n")));

        const QByteArray wav = readFile(paths.wavDir() + "/FloatBank[0]/f32.wav");
        QCOMPARE(wav.size(), 44 + 8);
        QCOMPARE(wav.mid(16, 4), QByteArray("\x10\x00\x00\x00", 4)); // fmt 16
        QCOMPARE(wav.mid(22, 2), QByteArray("\x01\x00", 2));           // mono
        QCOMPARE(wav.mid(24, 4), QByteArray("\x44\xac\x00\x00", 4)); // 44100
        QCOMPARE(wav.mid(32, 2), QByteArray("\x02\x00", 2));           // blockAlign 2
        QCOMPARE(wav.mid(34, 2), QByteArray("\x10\x00", 2));           // bits 16
        QCOMPARE(wav.mid(40, 4), QByteArray("\x08\x00\x00\x00", 4)); // dataSize 8
        // 0.5→16384, -0.5→-16384, 1.0→32767, -1.0→-32767
        const QByteArray expected = QByteArray("\x00\x40\x00\xc0\xff\x7f\x01\x80", 8);
        QCOMPARE(wav.mid(44), expected);
        QVERIFY(run.logs.join("\n").contains(QStringLiteral("decoded->PCM16")));
    }

    void extractNoBanksReportsNotFound()
    {
        QTemporaryDir tmp;
        QVERIFY(tmp.isValid());
        const AppPaths paths(tmp.filePath("root"));
        QVERIFY(paths.ensureLayout());
        const WorkerRun run = runExtract(paths);
        QCOMPARE(run.finished.size(), 1);
        QVERIFY(run.finished.first().contains(QStringLiteral("source bank file does not exist")));
    }

    void extractBrokenBankDoesNotCrash()
    {
        QTemporaryDir tmp;
        QVERIFY(tmp.isValid());
        const AppPaths paths(tmp.filePath("root"));
        QVERIFY(paths.ensureLayout());
        QVERIFY(writeFile(paths.bankDir() + "/Broken.bank", QByteArray("NOTABANKFILE")));

        // 验证提取失败后 fsbCount 为 0，不会进入 FSB 循环
        const WorkerRun run = runExtract(paths);
        QCOMPARE(run.finished.size(), 1);
        QVERIFY(run.finished.first().contains(QStringLiteral("unsuccessful")));
        QVERIFY(!QFileInfo::exists(paths.wavDir() + "/Broken[0]"));
    }

    // ---- 加密 bank ----
    void encryptedBankPasswordFlows()
    {
        QTemporaryDir tmp;
        QVERIFY(tmp.isValid());
        const AppPaths paths(tmp.filePath("root"));
        QVERIFY(paths.ensureLayout());
        QVERIFY(writeFile(paths.bankDir() + "/EncBank.bank", makeSampleBank(QStringLiteral("secret123"))));

        // A. 没有密码文件 → 明确提示缺密码，不崩溃
        {
            const WorkerRun run = runExtract(paths);
            QCOMPARE(run.finished.size(), 1);
            QVERIFY(run.finished.first().contains(QStringLiteral("unsuccessful")));
            const QString allLogs = run.logs.join("\n");
            QVERIFY2(allLogs.contains(QStringLiteral("Can't find password.txt")), qPrintable(allLogs));
            QVERIFY(!QFileInfo::exists(paths.wavDir() + "/EncBank[0]/s_alpha.wav"));
        }

        // B. 全局 password.txt 密码错误 → 失败且无 wav
        {
            QVERIFY(writeFile(paths.bankDir() + "/password.txt", "wrongpass\n"));
            const WorkerRun run = runExtract(paths);
            QVERIFY(run.finished.first().contains(QStringLiteral("unsuccessful")));
            QVERIFY(!QFileInfo::exists(paths.wavDir() + "/EncBank[0]/s_alpha.wav"));
        }

        // C. 全局 password.txt 密码正确 → 成功
        {
            QVERIFY(writeFile(paths.bankDir() + "/password.txt", "secret123\n"));
            const WorkerRun run = runExtract(paths);
            QVERIFY2(run.finished.first().contains(QStringLiteral("Extracting Bank files has finished")),
                     qPrintable(run.finished.first() + "\n" + run.logs.join("\n")));
            QVERIFY(QFileInfo::exists(paths.wavDir() + "/EncBank[0]/s_alpha.wav"));
        }

        // D. 同名 <Bank>.txt 优先于错误的全局 password.txt
        {
            QVERIFY(writeFile(paths.bankDir() + "/password.txt", "wrongpass\n"));
            QVERIFY(writeFile(paths.bankDir() + "/EncBank.txt", "secret123\r\n"));
            QVERIFY(QDir(paths.wavDir() + "/EncBank[0]").removeRecursively());
            const WorkerRun run = runExtract(paths);
            QVERIFY2(run.finished.first().contains(QStringLiteral("Extracting Bank files has finished")),
                     qPrintable(run.finished.first() + "\n" + run.logs.join("\n")));
            QVERIFY(QFileInfo::exists(paths.wavDir() + "/EncBank[0]/s_alpha.wav"));
        }
    }

    // ---- RebuildWorker ----
    void rebuildRoundTrip()
    {
        QTemporaryDir tmp;
        QVERIFY(tmp.isValid());
        const AppPaths paths(tmp.filePath("root"));
        QVERIFY(paths.ensureLayout());
        QVERIFY(writeFile(paths.bankDir() + "/TestBank.bank", makeSampleBank()));

        const WorkerRun extractRun = runExtract(paths);
        QVERIFY2(extractRun.finished.first().contains(QStringLiteral("Extracting Bank files has finished")),
                 qPrintable(extractRun.finished.first() + "\n" + extractRun.logs.join("\n")));

        // 替换第一个 wav 为更短的新 PCM（64 字节 0xAB），第二个保持不变
        const QString groupDir = paths.wavDir() + "/TestBank[0]";
        const QByteArray newPcm(64, '\xab');
        QVERIFY(writeFile(groupDir + "/s_alpha.wav", fakefsb::makeWav(48000, 2, 16, newPcm)));

        fakefsb::reset();
        const WorkerRun rebuildRun = runRebuild(paths);
        QVERIFY2(rebuildRun.finished.first().contains(QStringLiteral("Rebuilding Bank files has finished")),
                 qPrintable(rebuildRun.finished.first() + "\n" + rebuildRun.logs.join("\n")));
        QCOMPARE(fakefsb::buildCount(), 1);
        QCOMPARE(fakefsb::lastFormat(), QStringLiteral("Vorbis"));
        QVERIFY(fakefsb::lastEncryptKey().isEmpty());
        QVERIFY(fakefsb::lastInputs().size() == 2);
        QVERIFY(fakefsb::lastInputs().first().endsWith("/TestBank[0]/s_alpha.wav"));

        const QString builtBank = paths.buildDir() + "/TestBank.bank";
        QVERIFY(QFileInfo::exists(builtBank));

        // 提取 → 重建 → 再提取：新 bank 应可被再次解析与解码
        const AppPaths verifyPaths(tmp.filePath("verify"));
        QVERIFY(verifyPaths.ensureLayout());
        QVERIFY(writeFile(verifyPaths.bankDir() + "/TestBank.bank", readFile(builtBank)));

        const WorkerRun verifyRun = runExtract(verifyPaths);
        QVERIFY2(verifyRun.finished.first().contains(QStringLiteral("Extracting Bank files has finished")),
                 qPrintable(verifyRun.finished.first() + "\n" + verifyRun.logs.join("\n")));

        const QString newGroup = verifyPaths.wavDir() + "/TestBank[0]";
        const QByteArray alphaWav = readFile(newGroup + "/s_alpha.wav");
        const QByteArray betaWav = readFile(newGroup + "/s_beta.wav");
        QCOMPARE(alphaWav.size(), 44 + 64);
        QCOMPARE(alphaWav.mid(44), newPcm);
        QCOMPARE(betaWav.size(), 44 + 252);
        QCOMPARE(betaWav.mid(44), QByteArray(252, '\x22'));
        const QStringList newList = fileio::readTextFileToQStringList(newGroup + "/TestBank[0].txt");
        QCOMPARE(newList, QStringList({QStringLiteral("s_alpha.wav"), QStringLiteral("s_beta.wav")}));

        // 重建后的 bank 文件大小字段自洽（size-8 与 RIFF 头一致）
        const QByteArray rebuilt = readFile(builtBank);
        const quint32 riffSize = static_cast<quint32>(static_cast<unsigned char>(rebuilt.at(4)))
                                 | (static_cast<quint32>(static_cast<unsigned char>(rebuilt.at(5))) << 8)
                                 | (static_cast<quint32>(static_cast<unsigned char>(rebuilt.at(6))) << 16)
                                 | (static_cast<quint32>(static_cast<unsigned char>(rebuilt.at(7))) << 24);
        QCOMPARE(riffSize, static_cast<quint32>(rebuilt.size() - 8));
    }

    void rebuildOptionsAndEncryption()
    {
        QTemporaryDir tmp;
        QVERIFY(tmp.isValid());
        const AppPaths paths(tmp.filePath("root"));
        QVERIFY(paths.ensureLayout());
        QVERIFY(writeFile(paths.bankDir() + "/TestBank.bank", makeSampleBank()));
        const WorkerRun firstExtract = runExtract(paths);
        QVERIFY2(firstExtract.finished.first().contains(QStringLiteral("Extracting Bank files has finished")),
                 qPrintable(firstExtract.logs.join("\n")));

        // 存在密码文件时，重建产物应使用同一密码加密
        QVERIFY(writeFile(paths.bankDir() + "/TestBank.txt", "newkey987\n"));

        RebuildOptions opts;
        opts.format = QStringLiteral("pcm");
        opts.quality = 55;
        opts.cpuThreads = 1;
        opts.defaultSettings = false;
        opts.encodeSyncPoint = false;
        opts.looping = false;
        opts.embededFileNames = false;
        opts.writePeakVolume = true;

        fakefsb::reset();
        const WorkerRun run = runRebuild(paths, opts);
        QVERIFY2(run.finished.first().contains(QStringLiteral("Rebuilding Bank files has finished")),
                 qPrintable(run.finished.first() + "\n" + run.logs.join("\n")));

        QCOMPARE(fakefsb::lastFormat(), QStringLiteral("PCM"));
        QCOMPARE(fakefsb::lastQuality(), 55u);
        QVERIFY(fakefsb::lastHadEncryptKey());
        QCOMPARE(fakefsb::lastEncryptKey(), QStringLiteral("newkey987"));

        const unsigned int flags = fakefsb::lastBuildFlags();
        QVERIFY(flags & FSBANK_BUILD_DISABLESYNCPOINTS);
        QVERIFY(flags & FSBANK_BUILD_DONTLOOP);
        QVERIFY(flags & FSBANK_BUILD_FSB5_DONTWRITENAMES);
        QVERIFY(flags & FSBANK_BUILD_WRITEPEAKVOLUME);

        // 产物应能用新密码解开
        quint32 count = 0;
        const QString builtBank = paths.buildDir() + "/TestBank.bank";
        const QString fsbOut = tmp.filePath("checkfsb");
        QCOMPARE(bank_extract::extract(builtBank, fsbOut, count), ErrorChecks::IsEncrypted);
        QCOMPARE(count, quint32(1));
        QString magic;
        QVERIFY(fakefsb::parseFsb(readFile(fsbOut + "/TestBank[0].fsb"), &magic, nullptr, nullptr, nullptr, nullptr, nullptr));
        QCOMPARE(magic, QStringLiteral("ENC5"));
    }

    void rebuildTxtWithoutGroupSuffix()
    {
        QTemporaryDir tmp;
        QVERIFY(tmp.isValid());
        const AppPaths paths(tmp.filePath("root"));
        QVERIFY(paths.ensureLayout());
        QVERIFY(writeFile(paths.bankDir() + "/Solo.bank", makeSampleBank()));

        // 验证 txt 名无 "[0]" 后缀时仍能正确解析 bank 名与分组
        const QString soloDir = paths.wavDir() + "/Solo";
        QVERIFY(writeFile(soloDir + "/s_alpha.wav", fakefsb::makeWav(48000, 2, 16, QByteArray(100, '\x11'))));
        QVERIFY(writeFile(soloDir + "/s_beta.wav", fakefsb::makeWav(48000, 2, 16, QByteArray(250, '\x22'))));
        QVERIFY(writeFile(soloDir + "/Solo.txt", "s_alpha.wav\ns_beta.wav\n"));

        fakefsb::reset();
        const WorkerRun run = runRebuild(paths);
        QVERIFY2(run.finished.first().contains(QStringLiteral("Rebuilding Bank files has finished")),
                 qPrintable(run.finished.first() + "\n" + run.logs.join("\n")));
        QVERIFY(QFileInfo::exists(paths.buildDir() + "/Solo.bank"));
    }

    void rebuildMissingWavFailsCleanly()
    {
        QTemporaryDir tmp;
        QVERIFY(tmp.isValid());
        const AppPaths paths(tmp.filePath("root"));
        QVERIFY(paths.ensureLayout());
        QVERIFY(writeFile(paths.bankDir() + "/TestBank.bank", makeSampleBank()));
        const WorkerRun extractRun = runExtract(paths);
        QVERIFY2(extractRun.finished.first().contains(QStringLiteral("Extracting Bank files has finished")),
                 qPrintable(extractRun.logs.join("\n")));
        QVERIFY(QFile::remove(paths.wavDir() + "/TestBank[0]/s_beta.wav"));

        fakefsb::reset();
        const WorkerRun run = runRebuild(paths);
        QVERIFY(run.finished.size() == 1);
        QVERIFY(run.finished.first().contains(QStringLiteral("unsuccessful")));
        QVERIFY(!QFileInfo::exists(paths.buildDir() + "/TestBank.bank"));
    }

    void rebuildNoTxtReportsError()
    {
        QTemporaryDir tmp;
        QVERIFY(tmp.isValid());
        const AppPaths paths(tmp.filePath("root"));
        QVERIFY(paths.ensureLayout());
        const WorkerRun run = runRebuild(paths);
        QCOMPARE(run.finished.size(), 1);
        QVERIFY(run.finished.first().contains(QStringLiteral("could not find txt wav lists")));
    }

    void fsb5ValidatorBoundaries()
    {
        QTemporaryDir tmp;
        QVERIFY(tmp.isValid());
        const QString validPath = tmp.filePath("valid.fsb");
        QVERIFY(writeFile(validPath, makeValidFsb5Bytes()));
        fsb5::HeaderInfo info;
        QString err;
        QVERIFY2(fsb5::validateFile(validPath, &info, &err), qPrintable(err));
        QCOMPARE(info.numSamples, quint32(1));
        QCOMPARE(info.sampleHeaderSize, quint32(8));
        QCOMPARE(info.decodedBytesEstimate, quint64(2)); // 1 mono PCM16 frame
        QVERIFY(info.dataStart >= 60);

        const QString extraPath = tmp.filePath("extra.fsb");
        QVERIFY(writeFile(extraPath, makeValidFsb5Bytes(true)));
        QVERIFY(!fsb5::validateFile(extraPath, &info, &err));
        QVERIFY(err.contains(QStringLiteral("extra chunk")));

        const QString offsetPath = tmp.filePath("offset.fsb");
        QVERIFY(writeFile(offsetPath, makeValidFsb5Bytes(false, true)));
        QVERIFY(!fsb5::validateFile(offsetPath, &info, &err));
        QVERIFY(err.contains(QStringLiteral("data offset")));

        const QString dataPath = tmp.filePath("data.fsb");
        QVERIFY(writeFile(dataPath, makeValidFsb5Bytes(false, false, true)));
        QVERIFY(!fsb5::validateFile(dataPath, &info, &err));
        QVERIFY(err.contains(QStringLiteral("dataSize")));

        const QString shortPath = tmp.filePath("short.fsb");
        QVERIFY(writeFile(shortPath, QByteArray("FSB5")));
        QVERIFY(!fsb5::validateFile(shortPath, &info, &err));
    }

    void extractMalformedFsbIsSkippedAndOtherBankContinues()
    {
        QTemporaryDir tmp;
        QVERIFY(tmp.isValid());
        const AppPaths paths(tmp.filePath("root"));
        QVERIFY(paths.ensureLayout());
        QVERIFY(writeFile(paths.bankDir() + "/Bad.bank", makeRealFsb5Bank(makeValidFsb5Bytes(true))));

        ExtractWorker worker(paths, true);
        WorkerRun run;
        QObject::connect(&worker, &ExtractWorker::taskFinished, [&run](QString s) { run.finished << s; });
        QObject::connect(&worker, &ExtractWorker::updateConsole, [&run](QString s) { run.logs << s; });
        worker.extract_fsb();
        QCOMPARE(run.finished.size(), 1);
        QVERIFY(run.finished.first().contains(QStringLiteral("unsuccessful")));
        QVERIFY(run.logs.join("\n").contains(QStringLiteral("failed FSB5 validation")));
        const QDir wavGroup(paths.wavDir() + "/Bad[0]");
        QVERIFY(wavGroup.entryList(QDir::Files).isEmpty());
    }

    void extractSanitizesSubsoundFileNames()
    {
        QTemporaryDir tmp;
        QVERIFY(tmp.isValid());
        const AppPaths paths(tmp.filePath("root"));
        QVERIFY(paths.ensureLayout());
        const QString longName = QString(100, QChar(0x4E2D)); // 100 个中文字符
        const QByteArray pcm(64, '\x33');
        const QByteArray fsb = fakefsb::makeFsb(QString(), 48000, 2, 16,
                                                {QStringLiteral("dir/evil:name"), longName},
                                                {pcm, pcm});
        QVERIFY(writeFile(paths.bankDir() + "/Names.bank", fakefsb::makeBank(fsb)));
        fakefsb::reset();
        const WorkerRun run = runExtract(paths);
        QVERIFY2(run.finished.first().contains(QStringLiteral("Extracting Bank files has finished")),
                 qPrintable(run.logs.join("\n")));
        const QDir group(paths.wavDir() + "/Names[0]");
        const QStringList files = group.entryList(QDir::Files, QDir::Name);
        QCOMPARE(files.size(), 3); // 2 wav + txt
        QVERIFY(files.contains(QStringLiteral("dir_evil_name.wav")));
        QVERIFY(!QDir(paths.wavDir() + "/Names[0]/dir").exists());
        for (const QString &f : files) {
            if (f.endsWith(".wav"))
                QVERIFY(f.toUtf8().size() <= 255);
        }
    }

    void extractHandlesUnalignedShortReads()
    {
        QTemporaryDir tmp;
        QVERIFY(tmp.isValid());
        const AppPaths paths(tmp.filePath("root"));
        QVERIFY(paths.ensureLayout());
        const QByteArray pcm(5000, '\x7f'); // 5000 bytes = 2500 frames mono PCM16
        const QByteArray fsb = fakefsb::makeFsb(QString(), 48000, 1, 16,
                                                {QStringLiteral("shortread")}, {pcm});
        QVERIFY(writeFile(paths.bankDir() + "/Read.bank", fakefsb::makeBank(fsb)));
        fakefsb::reset();
        fakefsb::setReadChunkLimit(3071); // 奇数短读，跨帧边界
        const WorkerRun run = runExtract(paths);
        QVERIFY2(run.finished.first().contains(QStringLiteral("Extracting Bank files has finished")),
                 qPrintable(run.logs.join("\n")));
        const QByteArray wav = readFile(paths.wavDir() + "/Read[0]/shortread.wav");
        QCOMPARE(wav.size(), 44 + pcm.size());
        QCOMPARE(wav.mid(44), pcm);
        QCOMPARE(wav.mid(40, 4), QByteArray("\x88\x13\x00\x00", 4)); // dataSize 5000
    }

    void rebuildBrokenBankFailsCleanly()
    {
        QTemporaryDir tmp;
        QVERIFY(tmp.isValid());
        const AppPaths paths(tmp.filePath("root"));
        QVERIFY(paths.ensureLayout());
        QVERIFY(writeFile(paths.bankDir() + "/Bad.bank", QByteArray("GARBAGE")));
        const QString dir = paths.wavDir() + "/Bad[0]";
        QVERIFY(writeFile(dir + "/a.wav", fakefsb::makeWav(48000, 2, 16, QByteArray(32, '\x01'))));
        QVERIFY(writeFile(dir + "/Bad[0].txt", "a.wav\n"));

        const WorkerRun run = runRebuild(paths);
        QVERIFY(run.finished.size() == 1);
        QVERIFY(run.finished.first().contains(QStringLiteral("unsuccessful")));
        QVERIFY(!QFileInfo::exists(paths.buildDir() + "/Bad.bank"));
    }
};

QTEST_GUILESS_MAIN(CoreTests)
#include "test_core.moc"
