#include "fileio.h"

#include <QSaveFile>
#include <QTextStream>
#include <vector>
#include <cmath>

quint32 fileio::chunkAmount(quint32 unCompressedSize, quint32 chunkSize)
{
    if (chunkSize == 0)
        return 0; // chunkSize 为 0 时直接返回，避免除零

    quint32 chunkCount = unCompressedSize / chunkSize;
    if (unCompressedSize % chunkSize != 0)
        ++chunkCount;
    return (unCompressedSize == 0) ? 0 : chunkCount;
}

std::vector<quint64> fileio::chunkSizes(quint32 unCompressedSize, qint32 chunkAmount, quint32 chunkSize)
{
    if (chunkAmount <= 0)
        return {};

    std::vector<quint64> chunkS(static_cast<size_t>(chunkAmount), 0);

    if (unCompressedSize < chunkSize) {
        chunkS[0] = unCompressedSize;
        return chunkS;
    }

    const int fullChunks = static_cast<int>(unCompressedSize / chunkSize);
    const int remainder = static_cast<int>(unCompressedSize % chunkSize);

    if (fullChunks >= chunkAmount) {
        for (int i = 0; i < chunkAmount; ++i)
            chunkS[static_cast<size_t>(i)] = chunkSize;
        return chunkS;
    }

    for (int i = 0; i < fullChunks; ++i)
        chunkS[static_cast<size_t>(i)] = chunkSize;

    if (fullChunks < chunkAmount)
        chunkS[static_cast<size_t>(fullChunks)] = remainder;

    return chunkS;
}

QString fileio::resolveFolderPath(const QString &inputPath)
{
    QString resolvedPath;
    if (QFileInfo(inputPath).isAbsolute())
        resolvedPath = QDir::cleanPath(inputPath);
    else
        resolvedPath = QDir::current().absoluteFilePath(inputPath);
    return QDir::cleanPath(resolvedPath);
}

QStringList fileio::readTextFileToQStringList(const QString &filePath, bool *ok)
{
    QStringList stringList;
    if (ok)
        *ok = false;

    QFile file(filePath);
    if (!file.open(QIODevice::ReadOnly | QIODevice::Text))
        return stringList;

    QTextStream in(&file);
    while (!in.atEnd())
        stringList.append(in.readLine());

    if (stringList.isEmpty())
        stringList.append(QString());

    file.close();
    if (ok)
        *ok = true;
    return stringList;
}

bool fileio::writeTextFile(const QString &filePath, const QString &content, QString *error)
{
    QSaveFile file(filePath);
    if (!file.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
        if (error)
            *error = file.errorString();
        return false;
    }
    const QByteArray bytes = content.toUtf8();
    if (file.write(bytes) != bytes.size()) {
        if (error)
            *error = file.errorString();
        file.cancelWriting();
        return false;
    }
    if (!file.commit()) {
        if (error)
            *error = file.errorString();
        return false;
    }
    return true;
}

QString fileio::sanitizeFileName(const QString &name)
{
    QString out;
    out.reserve(name.size());
    for (const QChar c : name) {
        const ushort u = c.unicode();
        if (c == QLatin1Char('/') || c == QLatin1Char('\\') || c == QLatin1Char(':'))
            out.append(QLatin1Char('_'));
        else if (u < 0x20 || u == 0x7f)
            continue;
        else
            out.append(c);
    }
    out = out.trimmed();
    if (out == QStringLiteral(".") || out == QStringLiteral(".."))
        out.clear();
    return out;
}
