#ifndef FBANK_FMOD_TEXT_H
#define FBANK_FMOD_TEXT_H

#include <QString>

// 兼容返回 QString 与返回 const char* 的 FMOD/FSBank 错误字符串接口。
#include "fmod.h"
#include "fmod_errors.h"
#include "fsbank.h"
#include "fsbank_errors.h"

inline QString fmodErrorText(const char *text)
{
    return QString::fromUtf8(text ? text : "");
}

inline QString fmodErrorText(const QString &text)
{
    return text;
}

inline QString fmodErrorText(FMOD_RESULT result)
{
    return fmodErrorText(FMOD_ErrorString(result));
}

inline QString fsbankErrorText(const char *text)
{
    return QString::fromUtf8(text ? text : "");
}

inline QString fsbankErrorText(const QString &text)
{
    return text;
}

inline QString fsbankErrorText(FSBANK_RESULT result)
{
    return fsbankErrorText(FSBank_ErrorString(result));
}

#endif // FBANK_FMOD_TEXT_H
