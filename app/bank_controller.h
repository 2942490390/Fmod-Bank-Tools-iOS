#ifndef FBANK_BANK_CONTROLLER_H
#define FBANK_BANK_CONTROLLER_H

#include <QObject>
#include <QString>
#include <QStringList>

#include "app_paths.h"
#include "extract_worker.h"
#include "rebuild_worker.h"

class QThread;
class QTimer;

/**
 * QML 与 core 之间的唯一桥梁：
 *  - 暴露目录扫描结果（bankFiles / wavGroups / buildFiles / passwordFiles）
 *  - 触发系统文件选择器（导入 bank / wav / 密码 txt）与分享面板（导出）
 *  - 管理 ExtractWorker / RebuildWorker 的后台线程生命周期
 *  - 持久化重建选项到 Documents/config.ini
 */
class BankController : public QObject
{
    Q_OBJECT

    Q_PROPERTY(bool busy READ busy NOTIFY busyChanged)
    Q_PROPERTY(int progress READ progress NOTIFY progressChanged)
    Q_PROPERTY(QString logText READ logText NOTIFY logTextChanged)
    Q_PROPERTY(QString statusText READ statusText NOTIFY statusTextChanged)
    Q_PROPERTY(QString passwordDraft READ passwordDraft WRITE setPasswordDraft NOTIFY passwordDraftChanged)
    Q_PROPERTY(QStringList bankFiles READ bankFiles NOTIFY filesChanged)
    Q_PROPERTY(QStringList wavGroups READ wavGroups NOTIFY filesChanged)
    Q_PROPERTY(QStringList buildFiles READ buildFiles NOTIFY filesChanged)
    Q_PROPERTY(QStringList passwordFiles READ passwordFiles NOTIFY filesChanged)
    Q_PROPERTY(QStringList passwordScopes READ passwordScopes NOTIFY filesChanged)
    Q_PROPERTY(QString dataDir READ dataDir CONSTANT)
    Q_PROPERTY(QString platformNotice READ platformNotice CONSTANT)
    Q_PROPERTY(int maxThreads READ maxThreads CONSTANT)
    Q_PROPERTY(int safeTop READ safeTop NOTIFY uiMetricsChanged)
    Q_PROPERTY(int safeBottom READ safeBottom NOTIFY uiMetricsChanged)
    Q_PROPERTY(bool builtinEncoder READ builtinEncoder CONSTANT)
    Q_PROPERTY(bool darkMode READ darkMode NOTIFY themeChanged)

    Q_PROPERTY(QString format READ format WRITE setFormat NOTIFY optionsChanged)
    Q_PROPERTY(int quality READ quality WRITE setQuality NOTIFY optionsChanged)
    Q_PROPERTY(int threads READ threads WRITE setThreads NOTIFY optionsChanged)
    Q_PROPERTY(bool defaultSettings READ defaultSettings WRITE setDefaultSettings NOTIFY optionsChanged)
    Q_PROPERTY(bool encodeSyncPoint READ encodeSyncPoint WRITE setEncodeSyncPoint NOTIFY optionsChanged)
    Q_PROPERTY(bool looping READ looping WRITE setLooping NOTIFY optionsChanged)
    Q_PROPERTY(bool embededFileNames READ embededFileNames WRITE setEmbededFileNames NOTIFY optionsChanged)
    Q_PROPERTY(bool writePeakVolume READ writePeakVolume WRITE setWritePeakVolume NOTIFY optionsChanged)

public:
    explicit BankController(const AppPaths &paths, QObject *parent = nullptr);

    bool busy() const { return m_busy; }
    int progress() const { return m_progress; }
    QString logText() const { return m_logText; }
    QString statusText() const { return m_statusText; }
    QString passwordDraft() const { return m_passwordDraft; }
    QStringList bankFiles() const { return m_bankFiles; }
    QStringList wavGroups() const { return m_wavGroups; }
    QStringList buildFiles() const { return m_buildFiles; }
    QStringList passwordFiles() const { return m_passwordFiles; }
    QStringList passwordScopes() const;
    QString dataDir() const { return m_paths.root(); }
    QString platformNotice() const;
    int maxThreads() const;
    int safeTop() const { return m_safeTop; }
    int safeBottom() const { return m_safeBottom; }
    bool builtinEncoder() const;
    bool darkMode() const { return m_darkMode; }

    QString format() const { return m_options.format; }
    int quality() const { return static_cast<int>(m_options.quality); }
    int threads() const { return static_cast<int>(m_options.cpuThreads); }
    bool defaultSettings() const { return m_options.defaultSettings; }
    bool encodeSyncPoint() const { return m_options.encodeSyncPoint; }
    bool looping() const { return m_options.looping; }
    bool embededFileNames() const { return m_options.embededFileNames; }
    bool writePeakVolume() const { return m_options.writePeakVolume; }

    void setPasswordDraft(const QString &text);
    void setFormat(const QString &format);
    void setQuality(int quality);
    void setThreads(int threads);
    void setDefaultSettings(bool value);
    void setEncodeSyncPoint(bool value);
    void setLooping(bool value);
    void setEmbededFileNames(bool value);
    void setWritePeakVolume(bool value);

    Q_INVOKABLE void refresh();
    Q_INVOKABLE void importBanks();
    Q_INVOKABLE void importWavs(const QString &group);
    Q_INVOKABLE void pickPasswordFile();
    Q_INVOKABLE void readPassword(const QString &scope);
    Q_INVOKABLE void applyPassword(const QString &scope, const QString &password);
    Q_INVOKABLE void clearPassword(const QString &scope);
    Q_INVOKABLE void startExtract();
    Q_INVOKABLE void startRebuild();
    Q_INVOKABLE void exportBuild();
    Q_INVOKABLE void exportWavGroup(const QString &group);
    Q_INVOKABLE void clearLog();
    Q_INVOKABLE int removeBankFiles(const QStringList &fileNames);
    Q_INVOKABLE void refreshSafeArea();
    Q_INVOKABLE void refreshTheme();

signals:
    void busyChanged();
    void progressChanged();
    void logTextChanged();
    void statusTextChanged();
    void passwordDraftChanged();
    void filesChanged();
    void optionsChanged();
    void uiMetricsChanged();
    void themeChanged();

private slots:
    void appendLog(const QString &line);
    void setProgress(int value);
    void handleTaskFinished(const QString &result);

private:
    void setBusy(bool value);
    void setStatus(const QString &text);
    void loadOptions();
    void saveOptions();
    QString passwordFilePath(const QString &scope) const;
    void rescan();
    void flushUi();
    void scheduleUiFlush();
    static QString bankStem(const QString &bankFileName);

    AppPaths m_paths;
    RebuildOptions m_options;

    bool m_busy = false;
    int m_progress = 0;
    int m_safeTop = 0;
    int m_safeBottom = 0;
    bool m_darkMode = false;
    QString m_logText;
    QString m_statusText;
    QString m_passwordDraft;
    QStringList m_bankFiles;
    QStringList m_wavGroups;
    QStringList m_buildFiles;
    QStringList m_passwordFiles;

    QThread *m_thread = nullptr;
    QTimer *m_themeTimer = nullptr;
    QTimer *m_flushTimer = nullptr;
    bool m_logDirty = false;
    bool m_progressDirty = false;
    QObject *m_worker = nullptr;
};

#endif // FBANK_BANK_CONTROLLER_H
