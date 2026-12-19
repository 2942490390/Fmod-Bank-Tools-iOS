#include "bank_controller.h"
#include "fileio.h"
#include "ios_file_bridge.h"

#include <QDir>
#include <QFileInfo>
#include <QSettings>
#include <QThread>
#include <QTimer>
#include <QUrl>

namespace {
constexpr int kMaxLogChars = 120000;
constexpr int kUiFlushIntervalMs = 80;
}

BankController::BankController(const AppPaths &paths, QObject *parent)
    : QObject(parent)
    , m_paths(paths)
{
    loadOptions();
    rescan();
    m_statusText = tr("就绪");
    refreshSafeArea();
    // 首帧布局完成后安全区尺寸才稳定，延迟刷新。
    QTimer::singleShot(300, this, &BankController::refreshSafeArea);
    QTimer::singleShot(900, this, &BankController::refreshSafeArea);

    // 系统外观：启动时读取一次，随后定时轮询 traitCollection。
    refreshTheme();
    m_themeTimer = new QTimer(this);
    m_themeTimer->setInterval(350);
    connect(m_themeTimer, &QTimer::timeout, this, &BankController::refreshTheme);
    m_themeTimer->start();

    // 定时合并日志与进度属性变化通知，降低高频信号触发的界面重绘频率。
    m_flushTimer = new QTimer(this);
    m_flushTimer->setSingleShot(true);
    m_flushTimer->setInterval(kUiFlushIntervalMs);
    connect(m_flushTimer, &QTimer::timeout, this, &BankController::flushUi);
}

void BankController::loadOptions()
{
    QSettings settings(m_paths.configFile(), QSettings::IniFormat);
    settings.beginGroup(QStringLiteral("Options"));
    m_options.format = settings.value(QStringLiteral("Format"), m_options.format).toString().toLower();
    if (m_options.format != QStringLiteral("vorbis")
        && m_options.format != QStringLiteral("pcm")
        && m_options.format != QStringLiteral("fadpcm")) {
        m_options.format = QStringLiteral("vorbis");
    }
    m_options.quality = qBound<unsigned int>(1, settings.value(QStringLiteral("Quality"), m_options.quality).toUInt(), 100);
    m_options.cpuThreads = qBound<unsigned int>(1, settings.value(QStringLiteral("CPUThreads"), m_options.cpuThreads).toUInt(),
                                                static_cast<unsigned int>(maxThreads()));
    m_options.defaultSettings = settings.value(QStringLiteral("DefaultSettings"), true).toBool();
    m_options.encodeSyncPoint = settings.value(QStringLiteral("EncodeSyncPoint"), true).toBool();
    m_options.looping = settings.value(QStringLiteral("Looping"), true).toBool();
    m_options.embededFileNames = settings.value(QStringLiteral("EmbededFileNames"), true).toBool();
    m_options.writePeakVolume = settings.value(QStringLiteral("WritePeakVolume"), true).toBool();
    settings.endGroup();
}

void BankController::saveOptions()
{
    QSettings settings(m_paths.configFile(), QSettings::IniFormat);
    settings.beginGroup(QStringLiteral("Options"));
    settings.setValue(QStringLiteral("Format"), m_options.format);
    settings.setValue(QStringLiteral("Quality"), static_cast<int>(m_options.quality));
    settings.setValue(QStringLiteral("CPUThreads"), static_cast<int>(m_options.cpuThreads));
    settings.setValue(QStringLiteral("DefaultSettings"), m_options.defaultSettings ? "true" : "false");
    settings.setValue(QStringLiteral("EncodeSyncPoint"), m_options.encodeSyncPoint ? "true" : "false");
    settings.setValue(QStringLiteral("Looping"), m_options.looping ? "true" : "false");
    settings.setValue(QStringLiteral("EmbededFileNames"), m_options.embededFileNames ? "true" : "false");
    settings.setValue(QStringLiteral("WritePeakVolume"), m_options.writePeakVolume ? "true" : "false");
    settings.endGroup();
    settings.sync();
}

bool BankController::builtinEncoder() const
{
#ifdef FMODBANK_FSBANK_SHIM
    return true;
#else
    return false;
#endif
}

void BankController::refreshSafeArea()
{
    const QVariantMap metrics = IosFileBridge::safeAreaMetrics();
    const int top = qRound(metrics.value(QStringLiteral("top")).toDouble());
    const int bottom = qRound(metrics.value(QStringLiteral("bottom")).toDouble());
    IosFileBridge::applyChromeColors(m_darkMode);
    if (top == m_safeTop && bottom == m_safeBottom)
        return;
    m_safeTop = top;
    m_safeBottom = bottom;
    emit uiMetricsChanged();
}

void BankController::refreshTheme()
{
    const bool dark = IosFileBridge::systemDarkMode();
    if (dark != m_darkMode) {
        m_darkMode = dark;
        IosFileBridge::applyChromeColors(m_darkMode);
        emit themeChanged();
        return;
    }
    IosFileBridge::applyChromeColors(dark);
}

int BankController::maxThreads() const
{
    // 给系统留出余量，最多 6 个编码线程（移动设备上过多线程反而因发热降频变慢）
    return qBound(1, QThread::idealThreadCount() - 1, 6);
}

QString BankController::platformNotice() const
{
    return tr("iOS 不支持密码查找：桌面版依赖 fsbext + Cheat Engine 读取游戏进程内存，"
              "而 iOS 没有 Cheat Engine，且系统沙盒禁止 App 读取其他进程的内存。\n"
              "请手动输入密码，或导入已准备好的 .txt 密码文件。");
}

QStringList BankController::passwordScopes() const
{
    QStringList scopes;
    for (const QString &bank : m_bankFiles)
        scopes << bankStem(bank);
    return scopes;
}

QString BankController::bankStem(const QString &bankFileName)
{
    QString stem = bankFileName;
    if (stem.endsWith(QStringLiteral(".bank"), Qt::CaseInsensitive))
        stem.chop(5);
    return stem;
}

void BankController::rescan()
{
    const QDir bankDir(m_paths.bankDir());
    m_bankFiles = bankDir.entryList(QStringList() << QStringLiteral("*.bank"), QDir::Files, QDir::Name);
    m_passwordFiles = bankDir.entryList(QStringList() << QStringLiteral("*.txt"), QDir::Files, QDir::Name);

    const QDir wavDir(m_paths.wavDir());
    QStringList groups;
    const QStringList subDirs = wavDir.entryList(QDir::Dirs | QDir::NoDotAndDotDot, QDir::Name);
    for (const QString &sub : subDirs) {
        // 仅列出真正包含提取产物的分组目录（避免把无关目录显示出来）
        const QDir subDir(wavDir.filePath(sub));
        if (!subDir.entryList(QStringList() << QStringLiteral("*.txt") << QStringLiteral("*.wav"), QDir::Files).isEmpty())
            groups << sub;
    }
    m_wavGroups = groups;

    const QDir buildDir(m_paths.buildDir());
    m_buildFiles = buildDir.entryList(QStringList() << QStringLiteral("*.bank"), QDir::Files, QDir::Name);

    emit filesChanged();
}

void BankController::refresh()
{
    rescan();
}

void BankController::setBusy(bool value)
{
    if (m_busy == value)
        return;
    m_busy = value;
    // 任务运行期间禁止自动锁屏，结束后恢复。
    IosFileBridge::setIdleTimerDisabled(value);
    IosFileBridge::setBackgroundExecutionEnabled(value);
    emit busyChanged();
}

void BankController::setStatus(const QString &text)
{
    if (m_statusText == text)
        return;
    m_statusText = text;
    emit statusTextChanged();
}

void BankController::setProgress(int value)
{
    value = qBound(0, value, 100);
    if (m_progress == value)
        return;
    m_progress = value;
    m_progressDirty = true;
    scheduleUiFlush();
}

void BankController::scheduleUiFlush()
{
    if (m_flushTimer && !m_flushTimer->isActive())
        m_flushTimer->start();
}

void BankController::flushUi()
{
    if (m_logDirty) {
        m_logDirty = false;
        emit logTextChanged();
    }
    if (m_progressDirty) {
        m_progressDirty = false;
        emit progressChanged();
    }
}

void BankController::setPasswordDraft(const QString &text)
{
    if (m_passwordDraft == text)
        return;
    m_passwordDraft = text;
    emit passwordDraftChanged();
}

void BankController::appendLog(const QString &line)
{
    if (m_logText.size() > kMaxLogChars)
        m_logText = m_logText.right(kMaxLogChars / 2);
    if (!m_logText.isEmpty() && !line.startsWith(QLatin1Char('\n')))
        m_logText.append(QLatin1Char('\n'));
    m_logText.append(line);
    m_logDirty = true;
    scheduleUiFlush();
}

void BankController::clearLog()
{
    m_logDirty = false;
    if (m_logText.isEmpty())
        return;
    m_logText.clear();
    emit logTextChanged();
}

int BankController::removeBankFiles(const QStringList &fileNames)
{
    if (m_busy) {
        setStatus(tr("正在处理任务，暂时无法删除 Bank"));
        return 0;
    }
    if (fileNames.isEmpty())
        return 0;

    const QDir bankDir(m_paths.bankDir());
    int removed = 0;
    for (const QString &requested : fileNames) {
        // 仅处理 bankDir 下的 .bank 文件名，拒绝包含路径分隔符的输入。
        const QString name = QFileInfo(requested).fileName();
        if (name != requested || name.isEmpty()
            || !name.endsWith(QStringLiteral(".bank"), Qt::CaseInsensitive)) {
            appendLog(tr("已跳过非法文件名：%1").arg(requested));
            continue;
        }
        const QString path = bankDir.filePath(name);
        if (!m_paths.isInsideRoot(path)) {
            appendLog(tr("已跳过越界路径：%1").arg(name));
            continue;
        }
        const QFileInfo info(path);
        if (!info.exists() || !info.isFile()) {
            appendLog(tr("文件不存在：%1").arg(name));
            continue;
        }
        if (QFile::remove(path)) {
            ++removed;
            appendLog(tr("已删除本地 Bank 文件：%1").arg(name));
        } else {
            appendLog(tr("删除失败：%1").arg(name));
        }
    }
    flushUi();
    rescan();
    setStatus(removed > 0 ? tr("已删除 %1 个 Bank").arg(removed) : tr("未删除任何 Bank"));
    return removed;
}

void BankController::handleTaskFinished(const QString &result)
{
    appendLog(result);
    flushUi();
    setStatus(result.trimmed());
    rescan();
}

QString BankController::passwordFilePath(const QString &scope) const
{
    QString name = fileio::sanitizeFileName(scope.trimmed());
    if (name.endsWith(QStringLiteral(".bank"), Qt::CaseInsensitive))
        name.chop(5);
    if (name.endsWith(QStringLiteral(".txt"), Qt::CaseInsensitive))
        name.chop(4);
    if (name.isEmpty())
        name = QStringLiteral("password");
    return QDir(m_paths.bankDir()).filePath(name + QStringLiteral(".txt"));
}

void BankController::importBanks()
{
    if (m_busy)
        return;
    setStatus(tr("请选择要导入的 .bank 文件…"));
    IosFileBridge::importFiles({QStringLiteral("bank")}, true, m_paths.bankDir(),
                               [this](const QStringList &copied) {
        if (copied.isEmpty()) {
            setStatus(tr("已取消导入"));
            return;
        }
        QStringList names;
        for (const QString &p : copied)
            names << QFileInfo(p).fileName();
        appendLog(tr("已导入 bank：%1").arg(names.join(QStringLiteral(", "))));
        setStatus(tr("已导入 %1 个 bank 文件").arg(copied.size()));
        rescan();
    });
}

void BankController::importWavs(const QString &group)
{
    if (m_busy)
        return;
    const QString cleanGroup = fileio::sanitizeFileName(group);
    if (cleanGroup.isEmpty()) {
        setStatus(tr("请先选择一个 WAV 分组"));
        return;
    }
    const QString destDir = QDir(m_paths.wavDir()).filePath(cleanGroup);
    if (!m_paths.isInsideRoot(destDir)) {
        setStatus(tr("目标目录越界，已拒绝"));
        return;
    }
    if (!QDir().mkpath(destDir)) {
        setStatus(tr("无法创建目录：%1").arg(destDir));
        return;
    }

    setStatus(tr("请选择要替换的 .wav 文件…"));
    IosFileBridge::importFiles({QStringLiteral("wav")}, true, destDir,
                               [this, cleanGroup](const QStringList &copied) {
        if (copied.isEmpty()) {
            setStatus(tr("已取消导入"));
            return;
        }
        QStringList names;
        for (const QString &p : copied)
            names << QFileInfo(p).fileName();
        appendLog(tr("已导入 wav 到 %1：%2").arg(cleanGroup, names.join(QStringLiteral(", "))));
        setStatus(tr("已导入 %1 个 wav 文件到 %2").arg(copied.size()).arg(cleanGroup));
        rescan();
    });
}

void BankController::pickPasswordFile()
{
    if (m_busy)
        return;
    // 选取的 txt 先复制到 bank 目录，再读取其内容填入输入框，由用户选择作用范围后保存
    setStatus(tr("请选择包含密码的 .txt 文件…"));
    IosFileBridge::importFiles({QStringLiteral("txt")}, false, m_paths.bankDir(),
                               [this](const QStringList &copied) {
        if (copied.isEmpty()) {
            setStatus(tr("已取消导入"));
            return;
        }
        bool ok = false;
        const QStringList lines = fileio::readTextFileToQStringList(copied.first(), &ok);
        if (!ok) {
            setStatus(tr("读取密码文件失败"));
            return;
        }
        QString pwd = lines.isEmpty() ? QString() : lines.first();
        while (pwd.endsWith(QLatin1Char('\r')))
            pwd.chop(1);
        setPasswordDraft(pwd);
        setStatus(tr("已从 %1 读取密码，请选择作用范围后点击“保存密码”")
                      .arg(QFileInfo(copied.first()).fileName()));
        rescan();
    });
}

void BankController::readPassword(const QString &scope)
{
    const QString path = passwordFilePath(scope);
    bool ok = false;
    const QStringList lines = fileio::readTextFileToQStringList(path, &ok);
    if (!ok) {
        setPasswordDraft(QString());
        return;
    }
    QString pwd = lines.isEmpty() ? QString() : lines.first();
    while (pwd.endsWith(QLatin1Char('\r')))
        pwd.chop(1);
    setPasswordDraft(pwd);
}

void BankController::applyPassword(const QString &scope, const QString &password)
{
    QString pwd = password;
    while (pwd.endsWith(QLatin1Char('\n')) || pwd.endsWith(QLatin1Char('\r')))
        pwd.chop(1);
    if (pwd.isEmpty()) {
        setStatus(tr("密码为空，未保存"));
        return;
    }
    const QString path = passwordFilePath(scope);
    if (!m_paths.isInsideRoot(path)) {
        setStatus(tr("目标路径越界，已拒绝"));
        return;
    }
    QString error;
    if (!fileio::writeTextFile(path, pwd, &error)) {
        setStatus(tr("保存密码失败：%1").arg(error));
        return;
    }
    appendLog(tr("已保存密码文件：%1").arg(QFileInfo(path).fileName()));
    setStatus(tr("已保存 %1").arg(QFileInfo(path).fileName()));
    rescan();
}

void BankController::clearPassword(const QString &scope)
{
    const QString path = passwordFilePath(scope);
    if (!QFileInfo::exists(path)) {
        setStatus(tr("没有可清除的密码文件"));
        return;
    }
    if (!QFile::remove(path)) {
        setStatus(tr("删除失败：%1").arg(QFileInfo(path).fileName()));
        return;
    }
    setPasswordDraft(QString());
    setStatus(tr("已删除 %1").arg(QFileInfo(path).fileName()));
    rescan();
}

void BankController::startExtract()
{
    if (m_busy)
        return;
    if (m_bankFiles.isEmpty()) {
        setStatus(tr("请先导入 .bank 文件"));
        return;
    }
    clearLog();
    setProgress(0);
    setBusy(true);
    setStatus(tr("正在提取…"));

    auto *worker = new ExtractWorker(m_paths);
    auto *thread = new QThread(this);
    m_worker = worker;
    m_thread = thread;
    worker->moveToThread(thread);

    connect(worker, &ExtractWorker::updateConsole, this, &BankController::appendLog, Qt::QueuedConnection);
    connect(worker, &ExtractWorker::progressUpdated, this, &BankController::setProgress, Qt::QueuedConnection);
    connect(worker, &ExtractWorker::taskFinished, this, &BankController::handleTaskFinished, Qt::QueuedConnection);
    connect(thread, &QThread::started, worker, &ExtractWorker::extract_fsb);
    connect(worker, &ExtractWorker::taskFinished, thread, &QThread::quit, Qt::QueuedConnection);
    connect(thread, &QThread::finished, worker, &QObject::deleteLater);
    connect(thread, &QThread::finished, this, [this]() {
        if (m_thread)
            m_thread->deleteLater();
        m_thread = nullptr;
        m_worker = nullptr;
        setProgress(0);
        setBusy(false);
        rescan();
    });
    thread->start();
}

void BankController::startRebuild()
{
    if (m_busy)
        return;
    if (m_wavGroups.isEmpty()) {
        setStatus(tr("还没有可重建的 wav 列表，请先提取 bank"));
        return;
    }
    clearLog();
    setProgress(0);
    setBusy(true);
    setStatus(tr("正在重建…"));

    const RebuildOptions options = m_options;
    auto *worker = new RebuildWorker(m_paths, options);
    auto *thread = new QThread(this);
    m_worker = worker;
    m_thread = thread;
    worker->moveToThread(thread);

    connect(worker, &RebuildWorker::updateConsole, this, &BankController::appendLog, Qt::QueuedConnection);
    connect(worker, &RebuildWorker::progressUpdated, this, &BankController::setProgress, Qt::QueuedConnection);
    connect(worker, &RebuildWorker::taskFinished, this, &BankController::handleTaskFinished, Qt::QueuedConnection);
    connect(thread, &QThread::started, worker, &RebuildWorker::rebuild_bank);
    connect(worker, &RebuildWorker::taskFinished, thread, &QThread::quit, Qt::QueuedConnection);
    connect(thread, &QThread::finished, worker, &QObject::deleteLater);
    connect(thread, &QThread::finished, this, [this]() {
        if (m_thread)
            m_thread->deleteLater();
        m_thread = nullptr;
        m_worker = nullptr;
        setProgress(0);
        setBusy(false);
        rescan();
    });
    thread->start();
}

void BankController::exportBuild()
{
    const QDir buildDir(m_paths.buildDir());
    const QStringList files = buildDir.entryList(QStringList() << QStringLiteral("*.bank"), QDir::Files, QDir::Name);
    if (files.isEmpty()) {
        setStatus(tr("还没有重建产物，请先执行重建"));
        return;
    }
    QStringList paths;
    for (const QString &f : files)
        paths << buildDir.filePath(f);
    IosFileBridge::sharePaths(paths);
    setStatus(tr("已打开导出面板（%1 个 bank）").arg(files.size()));
}

void BankController::exportWavGroup(const QString &group)
{
    const QString cleanGroup = fileio::sanitizeFileName(group);
    if (cleanGroup.isEmpty()) {
        setStatus(tr("请先选择一个 WAV 分组"));
        return;
    }
    const QDir groupDir(QDir(m_paths.wavDir()).filePath(cleanGroup));
    const QStringList files = groupDir.entryList(QDir::Files, QDir::Name);
    if (files.isEmpty()) {
        setStatus(tr("该分组下没有可导出的文件"));
        return;
    }
    QStringList paths;
    for (const QString &f : files)
        paths << groupDir.filePath(f);
    IosFileBridge::sharePaths(paths);
    setStatus(tr("已打开导出面板（%1 个文件）").arg(files.size()));
}

void BankController::setFormat(const QString &format)
{
    const QString v = format.toLower();
    if (v != QStringLiteral("vorbis") && v != QStringLiteral("pcm") && v != QStringLiteral("fadpcm"))
        return;
    if (m_options.format == v)
        return;
    m_options.format = v;
    saveOptions();
    emit optionsChanged();
}

void BankController::setQuality(int quality)
{
    quality = qBound(1, quality, 100);
    if (static_cast<int>(m_options.quality) == quality)
        return;
    m_options.quality = static_cast<unsigned int>(quality);
    saveOptions();
    emit optionsChanged();
}

void BankController::setThreads(int threads)
{
    threads = qBound(1, threads, maxThreads());
    if (static_cast<int>(m_options.cpuThreads) == threads)
        return;
    m_options.cpuThreads = static_cast<unsigned int>(threads);
    saveOptions();
    emit optionsChanged();
}

void BankController::setDefaultSettings(bool value)
{
    if (m_options.defaultSettings == value)
        return;
    m_options.defaultSettings = value;
    saveOptions();
    emit optionsChanged();
}

void BankController::setEncodeSyncPoint(bool value)
{
    if (m_options.encodeSyncPoint == value)
        return;
    m_options.encodeSyncPoint = value;
    saveOptions();
    emit optionsChanged();
}

void BankController::setLooping(bool value)
{
    if (m_options.looping == value)
        return;
    m_options.looping = value;
    saveOptions();
    emit optionsChanged();
}

void BankController::setEmbededFileNames(bool value)
{
    if (m_options.embededFileNames == value)
        return;
    m_options.embededFileNames = value;
    saveOptions();
    emit optionsChanged();
}

void BankController::setWritePeakVolume(bool value)
{
    if (m_options.writePeakVolume == value)
        return;
    m_options.writePeakVolume = value;
    saveOptions();
    emit optionsChanged();
}
