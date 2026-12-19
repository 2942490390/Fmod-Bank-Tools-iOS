#include "app_paths.h"

#include <QDir>
#include <QFileInfo>

AppPaths::AppPaths(const QString &rootDir)
{
    m_root = QDir::cleanPath(rootDir);
}

QString AppPaths::bankDir() const
{
    return m_root + QStringLiteral("/bank");
}

QString AppPaths::wavDir() const
{
    return m_root + QStringLiteral("/wav");
}

QString AppPaths::buildDir() const
{
    return m_root + QStringLiteral("/build");
}

QString AppPaths::fsbDir() const
{
    return m_root + QStringLiteral("/fsb");
}

QString AppPaths::cacheDir() const
{
    return m_root + QStringLiteral("/fsbcache");
}

QString AppPaths::configFile() const
{
    return m_root + QStringLiteral("/config.ini");
}

bool AppPaths::ensureLayout(QString *error) const
{
    if (m_root.isEmpty()) {
        if (error)
            *error = QStringLiteral("AppPaths root is empty");
        return false;
    }

    const QStringList dirs = {root(), bankDir(), wavDir(), buildDir(), fsbDir(), cacheDir()};
    QDir dir;
    for (const QString &d : dirs) {
        if (!dir.mkpath(d)) {
            if (error)
                *error = QStringLiteral("Cannot create directory: %1").arg(d);
            return false;
        }
    }
    return true;
}

bool AppPaths::isInsideRoot(const QString &path) const
{
    if (m_root.isEmpty() || path.isEmpty())
        return false;

    const QString rootAbs = QDir::cleanPath(QFileInfo(m_root).absoluteFilePath());
    const QString pathAbs = QDir::cleanPath(QFileInfo(path).absoluteFilePath());
    if (pathAbs == rootAbs)
        return true;
    return pathAbs.startsWith(rootAbs + QLatin1Char('/'));
}
