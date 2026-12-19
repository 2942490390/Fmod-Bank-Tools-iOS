#ifndef FMODBANK_AUTORELEASE_POOL_H
#define FMODBANK_AUTORELEASE_POOL_H

#include <QtGlobal>

/**
 * 工作线程上的 Objective-C autorelease pool 作用域守卫。
 * 在 Apple 平台通过 objc_autoreleasePoolPush/Pop 管理 autoreleased 对象，其他平台为空操作。
 */
#if defined(Q_OS_IOS) || defined(Q_OS_MACOS) || defined(__APPLE__)
extern "C" void *objc_autoreleasePoolPush(void);
extern "C" void objc_autoreleasePoolPop(void *pool);

class ScopedAutoreleasePool
{
public:
    ScopedAutoreleasePool() : m_pool(objc_autoreleasePoolPush()) {}
    ~ScopedAutoreleasePool() { objc_autoreleasePoolPop(m_pool); }

    ScopedAutoreleasePool(const ScopedAutoreleasePool &) = delete;
    ScopedAutoreleasePool &operator=(const ScopedAutoreleasePool &) = delete;

private:
    void *m_pool;
};
#else
class ScopedAutoreleasePool
{
public:
    ScopedAutoreleasePool() = default;
};
#endif

#endif // FMODBANK_AUTORELEASE_POOL_H
