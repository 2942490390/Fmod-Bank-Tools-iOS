#ifndef REBUILD_WORKER_H
#define REBUILD_WORKER_H

#include <QObject>
#include <QThread>
#include <QFile>
#include <QDir>
#include <QDirIterator>
#include <QFileInfo>

#include "app_paths.h"
#include "global_errors.h"
#include "fmod_text.h"

/** 重建参数（对应桌面版 config.ini 的 [Options] 段）。 */
struct RebuildOptions {
    QString format = QStringLiteral("vorbis"); // vorbis | pcm | fadpcm
    unsigned int quality = 92;
    unsigned int cpuThreads = 2;
    bool defaultSettings = true;
    bool encodeSyncPoint = true;
    bool looping = true;
    bool embededFileNames = true;
    bool writePeakVolume = true;
};

/**
 * 重建任务执行器：扫描 AppPaths::wavDir() 下所有 <Bank>[n].txt，
 * 把 txt 中列出的 wav 用 FSBank 编码成 FSB，再回填进原 .bank 骨架输出到 buildDir。
 */
class RebuildWorker : public QObject
{
    Q_OBJECT
public:
    RebuildWorker(const AppPaths &paths, const RebuildOptions &options, QObject *parent = nullptr);

private:
    ErrorChecks bankProgress(const QStringList &wavList);
    ErrorChecks bankRebuild(const QString &bankFile, const QString &buildPath);
    QByteArray readBytes(QDataStream &in, int size);
    QString readPasswordForBank(const QString &bankBase, bool *ok, bool *empty);

    AppPaths m_paths;
    RebuildOptions m_options;

public slots:
    void rebuild_bank();

signals:
    void progressUpdated(int value);
    void updateConsole(QString result);
    void taskFinished(QString result);
};

#endif // REBUILD_WORKER_H
