#import <UIKit/UIKit.h>
#import <UniformTypeIdentifiers/UniformTypeIdentifiers.h>
#import <AVFoundation/AVFoundation.h>

#include "ios_file_bridge.h"

#include <QString>
#include <QDir>
#include <QVariantMap>

// 持有正在进行的 picker delegate（UIDocumentPickerViewController.delegate 是 weak）。
// 用静态 NSMutableArray 保活，兼容 ARC / MRC 两种编译模式（不显式调用 retain/release）。
static NSMutableArray *gActiveDelegates = nil;

static UIViewController *fbtTopViewController(void)
{
    UIWindow *keyWindow = nil;
    for (UIScene *scene in UIApplication.sharedApplication.connectedScenes) {
        if (scene.activationState == UISceneActivationStateForegroundActive &&
            [scene isKindOfClass:[UIWindowScene class]]) {
            UIWindowScene *windowScene = (UIWindowScene *)scene;
            for (UIWindow *window in windowScene.windows) {
                if (window.isKeyWindow) {
                    keyWindow = window;
                    break;
                }
            }
            if (keyWindow)
                break;
        }
    }
    if (!keyWindow) {
        for (UIWindow *window in UIApplication.sharedApplication.windows) {
            if (window.isKeyWindow) {
                keyWindow = window;
                break;
            }
        }
    }

    UIViewController *controller = keyWindow.rootViewController;
    while (controller.presentedViewController)
        controller = controller.presentedViewController;
    return controller;
}

static UIWindow *fbtForegroundKeyWindow(void)
{
    UIWindow *window = nil;
    for (UIScene *scene in UIApplication.sharedApplication.connectedScenes) {
        if (![scene isKindOfClass:[UIWindowScene class]])
            continue;
        UIWindowScene *windowScene = (UIWindowScene *)scene;
        if (scene.activationState == UISceneActivationStateForegroundActive) {
            for (UIWindow *w in windowScene.windows) {
                if (w.isKeyWindow) {
                    window = w;
                    break;
                }
            }
        }
        if (!window && windowScene.windows.count > 0)
            window = windowScene.windows.firstObject;
        if (window)
            break;
    }
    if (!window && UIApplication.sharedApplication.windows.count > 0)
        window = UIApplication.sharedApplication.windows.firstObject;
    return window;
}

static UIBackgroundTaskIdentifier gBackgroundTask = UIBackgroundTaskInvalid;
static AVAudioPlayer *gSilentPlayer = nil;
static UIView *gTopChromeFill = nil;
static UIView *gBottomChromeFill = nil;

static NSData *fbtSilentWavData(void)
{
    const uint32_t sampleRate = 44100;
    const uint32_t frames = 44100;
    const uint32_t dataSize = frames * 2;
    NSMutableData *data = [NSMutableData dataWithLength:44 + dataSize];
    if (!data)
        return nil;
    uint8_t *p = (uint8_t *)data.mutableBytes;
    uint32_t v = 0;
    uint16_t s = 0;
    memcpy(p, "RIFF", 4);
    v = 36 + dataSize;
    memcpy(p + 4, &v, 4);
    memcpy(p + 8, "WAVEfmt ", 8);
    v = 16;
    memcpy(p + 16, &v, 4);
    s = 1;
    memcpy(p + 20, &s, 2);
    s = 1;
    memcpy(p + 22, &s, 2);
    v = sampleRate;
    memcpy(p + 24, &v, 4);
    v = sampleRate * 2;
    memcpy(p + 28, &v, 4);
    s = 2;
    memcpy(p + 32, &s, 2);
    s = 16;
    memcpy(p + 34, &s, 2);
    memcpy(p + 36, "data", 4);
    v = dataSize;
    memcpy(p + 40, &v, 4);
    return data;
}

void IosFileBridge::setBackgroundExecutionEnabled(bool enabled)
{
    void (^apply)(void) = ^{
        if (enabled) {
            if (gBackgroundTask == UIBackgroundTaskInvalid) {
                gBackgroundTask = [UIApplication.sharedApplication
                    beginBackgroundTaskWithName:@"FmodBankTools"
                              expirationHandler:^{
                    if (gBackgroundTask != UIBackgroundTaskInvalid) {
                        [UIApplication.sharedApplication endBackgroundTask:gBackgroundTask];
                        gBackgroundTask = UIBackgroundTaskInvalid;
                    }
                }];
            }
            if (!gSilentPlayer) {
                AVAudioSession *session = AVAudioSession.sharedInstance;
                NSError *error = nil;
                [session setCategory:AVAudioSessionCategoryPlayback
                         withOptions:AVAudioSessionCategoryOptionMixWithOthers
                               error:&error];
                if (error) {
                    error = nil;
                    [session setCategory:AVAudioSessionCategoryPlayback error:&error];
                }
                [session setActive:YES error:&error];
                NSData *wav = fbtSilentWavData();
                if (wav) {
                    gSilentPlayer = [[AVAudioPlayer alloc] initWithData:wav error:&error];
                    if (gSilentPlayer) {
                        gSilentPlayer.numberOfLoops = -1;
                        gSilentPlayer.volume = 1.0;
                        [gSilentPlayer prepareToPlay];
                    }
                }
            }
            if (gSilentPlayer)
                [gSilentPlayer play];
        } else {
            if (gSilentPlayer) {
                [gSilentPlayer stop];
                gSilentPlayer = nil;
            }
            [AVAudioSession.sharedInstance setActive:NO
                                         withOptions:AVAudioSessionSetActiveOptionNotifyOthersOnDeactivation
                                               error:nil];
            if (gBackgroundTask != UIBackgroundTaskInvalid) {
                [UIApplication.sharedApplication endBackgroundTask:gBackgroundTask];
                gBackgroundTask = UIBackgroundTaskInvalid;
            }
        }
    };
    if ([NSThread isMainThread])
        apply();
    else
        dispatch_async(dispatch_get_main_queue(), apply);
}

void IosFileBridge::applyChromeColors(bool dark)
{
    void (^apply)(void) = ^{
        UIWindow *window = fbtForegroundKeyWindow();
        if (!window && UIApplication.sharedApplication.windows.count > 0)
            window = UIApplication.sharedApplication.windows.firstObject;
        if (!window)
            return;

        UIColor *bgColor = dark
            ? [UIColor colorWithRed:11.0 / 255.0 green:15.0 / 255.0 blue:23.0 / 255.0 alpha:1.0]
            : [UIColor colorWithRed:243.0 / 255.0 green:246.0 / 255.0 blue:251.0 / 255.0 alpha:1.0];
        UIColor *barColor = dark
            ? [UIColor colorWithRed:23.0 / 255.0 green:28.0 / 255.0 blue:38.0 / 255.0 alpha:1.0]
            : [UIColor whiteColor];

        window.backgroundColor = bgColor;
        if (window.rootViewController.view)
            window.rootViewController.view.backgroundColor = bgColor;

        if (!gTopChromeFill) {
            gTopChromeFill = [[UIView alloc] initWithFrame:CGRectZero];
            gTopChromeFill.userInteractionEnabled = NO;
        }
        if (!gBottomChromeFill) {
            gBottomChromeFill = [[UIView alloc] initWithFrame:CGRectZero];
            gBottomChromeFill.userInteractionEnabled = NO;
        }
        gTopChromeFill.backgroundColor = bgColor;
        gBottomChromeFill.backgroundColor = barColor;
        const CGRect bounds = window.bounds;
        const UIEdgeInsets insets = window.safeAreaInsets;
        gTopChromeFill.frame = CGRectMake(0, 0, bounds.size.width, insets.top);
        gBottomChromeFill.frame = CGRectMake(0, bounds.size.height - insets.bottom,
                                             bounds.size.width, insets.bottom);
        [window addSubview:gTopChromeFill];
        [window addSubview:gBottomChromeFill];
    };
    if ([NSThread isMainThread])
        apply();
    else
        dispatch_async(dispatch_get_main_queue(), apply);
}

void IosFileBridge::setIdleTimerDisabled(bool disabled)
{
    void (^apply)(void) = ^{
        UIApplication.sharedApplication.idleTimerDisabled = disabled ? YES : NO;
    };
    if ([NSThread isMainThread])
        apply();
    else
        dispatch_async(dispatch_get_main_queue(), apply);
}

bool IosFileBridge::systemDarkMode()
{
    __block bool dark = false;
    void (^read)(void) = ^{
        if (@available(iOS 13.0, *)) {
            UIUserInterfaceStyle style = UIUserInterfaceStyleUnspecified;
            UIWindow *window = fbtForegroundKeyWindow();
            if (window)
                style = window.traitCollection.userInterfaceStyle;
            if (style == UIUserInterfaceStyleUnspecified)
                style = UIScreen.mainScreen.traitCollection.userInterfaceStyle;
            dark = (style == UIUserInterfaceStyleDark);
        }
    };
    if ([NSThread isMainThread])
        read();
    else
        dispatch_sync(dispatch_get_main_queue(), read);
    return dark;
}

QVariantMap IosFileBridge::safeAreaMetrics()
{
    __block UIEdgeInsets insets = UIEdgeInsetsZero;
    void (^read)(void) = ^{
        UIWindow *window = nil;
        for (UIScene *scene in UIApplication.sharedApplication.connectedScenes) {
            if ([scene isKindOfClass:[UIWindowScene class]]) {
                UIWindowScene *windowScene = (UIWindowScene *)scene;
                if (scene.activationState == UISceneActivationStateForegroundActive) {
                    for (UIWindow *w in windowScene.windows) {
                        if (w.isKeyWindow) {
                            window = w;
                            break;
                        }
                    }
                }
                if (!window && !windowScene.windows.firstObject)
                    continue;
                if (!window && windowScene.windows.count > 0)
                    window = windowScene.windows.firstObject;
            }
            if (window)
                break;
        }
        if (!window && UIApplication.sharedApplication.windows.count > 0)
            window = UIApplication.sharedApplication.windows.firstObject;
        if (window) {
            if (@available(iOS 11.0, *))
                insets = window.safeAreaInsets;
        }
    };
    if ([NSThread isMainThread])
        read();
    else
        dispatch_sync(dispatch_get_main_queue(), read);

    QVariantMap map;
    map.insert(QStringLiteral("top"), insets.top);
    map.insert(QStringLiteral("bottom"), insets.bottom);
    return map;
}

@interface FBTImportDelegate : NSObject <UIDocumentPickerDelegate>
@property (nonatomic, copy) NSString *destDir;
@property (nonatomic, copy) void (^completion)(NSArray<NSString *> *);
- (void)finishWithPaths:(NSArray<NSString *> *)paths;
@end

@implementation FBTImportDelegate

- (void)documentPicker:(UIDocumentPickerViewController *)controller
 didPickDocumentsAtURLs:(NSArray<NSURL *> *)urls
{
    NSMutableArray<NSString *> *copiedPaths = [NSMutableArray array];
    NSString *destDir = self.destDir;
    NSFileManager *fm = [NSFileManager defaultManager];

    BOOL isDir = NO;
    if (![fm fileExistsAtPath:destDir isDirectory:&isDir]) {
        [fm createDirectoryAtPath:destDir withIntermediateDirectories:YES attributes:nil error:nil];
    }

    for (NSURL *url in urls) {
        NSString *name = url.lastPathComponent;
        if (name.length == 0)
            continue;

        // 只取文件名部分，杜绝路径穿越
        name = name.lastPathComponent;
        NSString *destPath = [destDir stringByAppendingPathComponent:name];
        [fm removeItemAtPath:destPath error:nil];

        NSError *error = nil;
        if ([fm copyItemAtURL:url toURL:[NSURL fileURLWithPath:destPath] error:&error]) {
            [copiedPaths addObject:destPath];
        } else {
            NSLog(@"[FmodBankTools] import copy failed: %@", error);
        }
    }

    [self finishWithPaths:copiedPaths];
}

- (void)documentPickerWasCancelled:(UIDocumentPickerViewController *)controller
{
    [self finishWithPaths:@[]];
}

- (void)finishWithPaths:(NSArray<NSString *> *)paths
{
    void (^completion)(NSArray<NSString *> *) = self.completion;
    self.completion = nil;
    [gActiveDelegates removeObject:self];
    if (completion)
        completion(paths);
}

@end

static void fbtPresentImport(const QStringList &extensions,
                             bool multiple,
                             const QString &destDir,
                             const std::function<void(const QStringList &)> &onCompleted)
{
    @autoreleasepool {
        UIViewController *presenter = fbtTopViewController();
        if (!presenter) {
            if (onCompleted)
                onCompleted(QStringList());
            return;
        }
        if (!gActiveDelegates)
            gActiveDelegates = [NSMutableArray array];

        // 复制回调，供异步 block 持有
        const std::function<void(const QStringList &)> callback = onCompleted;

        FBTImportDelegate *delegate = [[FBTImportDelegate alloc] init];
        delegate.destDir = destDir.toNSString();
        delegate.completion = ^(NSArray<NSString *> *paths) {
            QStringList result;
            for (NSString *p in paths)
                result.append(QString::fromNSString(p));
            if (callback)
                callback(result);
        };
        [gActiveDelegates addObject:delegate];

        NSMutableArray<UTType *> *types = [NSMutableArray array];
        for (const QString &ext : extensions) {
            UTType *type = [UTType typeWithFilenameExtension:ext.toNSString()];
            if (type)
                [types addObject:type];
        }
        // 未知扩展名（如 .bank）在部分系统上拿不到动态 UTType 时退回通用类型
        [types addObject:UTTypeData];

        UIDocumentPickerViewController *picker =
            [[UIDocumentPickerViewController alloc] initForOpeningContentTypes:types asCopy:YES];
        picker.delegate = delegate;
        picker.allowsMultipleSelection = multiple;
        picker.modalPresentationStyle = UIModalPresentationFormSheet;
        [presenter presentViewController:picker animated:YES completion:nil];
    }
}

static void fbtPresentShare(const QStringList &paths)
{
    @autoreleasepool {
        UIViewController *presenter = fbtTopViewController();
        if (!presenter || paths.isEmpty())
            return;

        NSMutableArray *items = [NSMutableArray array];
        NSFileManager *fm = [NSFileManager defaultManager];
        for (const QString &p : paths) {
            NSString *path = p.toNSString();
            if ([fm fileExistsAtPath:path])
                [items addObject:[NSURL fileURLWithPath:path]];
        }
        if (items.count == 0)
            return;

        UIActivityViewController *activity =
            [[UIActivityViewController alloc] initWithActivityItems:items applicationActivities:nil];

        // iPad 必须设置 popover 锚点，否则 present 会崩溃
        if (activity.popoverPresentationController) {
            activity.popoverPresentationController.sourceView = presenter.view;
            activity.popoverPresentationController.sourceRect =
                CGRectMake(presenter.view.bounds.size.width / 2.0,
                           presenter.view.bounds.size.height / 2.0, 1.0, 1.0);
            activity.popoverPresentationController.permittedArrowDirections = 0;
        }

        [presenter presentViewController:activity animated:YES completion:nil];
    }
}

void IosFileBridge::importFiles(const QStringList &extensions,
                                bool multiple,
                                const QString &destDir,
                                const std::function<void(const QStringList &)> &onCompleted)
{
    fbtPresentImport(extensions, multiple, destDir, onCompleted);
}

void IosFileBridge::sharePaths(const QStringList &paths)
{
    fbtPresentShare(paths);
}
