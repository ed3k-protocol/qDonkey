#include "platform/Platform.h"

#include "core/Log.h"

#import <BackgroundTasks/BackgroundTasks.h>
#import <Foundation/Foundation.h>
#import <Security/Security.h>
#import <UIKit/UIKit.h>
#import <UserNotifications/UserNotifications.h>

#include <QCoreApplication>

#include <atomic>
#include <memory>

namespace qdonkey::platform {

namespace {

NSString* const kCheckTask = @"org.emule-qt.qdonkey.check";   // Info.plist BGTaskSchedulerPermittedIdentifiers
NSString* const kKeychainService = @"org.emule-qt.qdonkey";

std::function<void(std::function<void()>)> g_checkHandler;
BGTask* g_pendingTask = nil;   // came before main() set the handler
int g_checkMinutes = 0;

void submitCheck()
{
    if (g_checkMinutes <= 0)
        return;
    BGAppRefreshTaskRequest* req = [[BGAppRefreshTaskRequest alloc] initWithIdentifier:kCheckTask];
    req.earliestBeginDate = [NSDate dateWithTimeIntervalSinceNow:g_checkMinutes * 60.0];
    NSError* err = nil;
    if (![[BGTaskScheduler sharedScheduler] submitTaskRequest:req error:&err])
        logWarning(QStringLiteral("Finish check not scheduled: %1").arg(QString::fromNSString(err.localizedDescription)));
}

void runTask(BGTask* task)
{
    submitCheck();   // the next one
    // completed once: by the check or the system, whose expiration handler runs on another queue
    auto over = std::make_shared<std::atomic<bool>>(false);
    const auto finished = [task, over] {
        dispatch_async(dispatch_get_main_queue(), ^{
            if (over->exchange(true))
                return;
            [task setTaskCompletedWithSuccess:YES];
        });
    };
    task.expirationHandler = ^{
        if (!over->exchange(true))
            [task setTaskCompletedWithSuccess:NO];
    };
    g_checkHandler(finished);
}

/// before launch ends (BGTaskScheduler wants it then): Qt calls main() later
__attribute__((constructor)) void registerCheckTask()
{
    @autoreleasepool {
        [[BGTaskScheduler sharedScheduler] registerForTaskWithIdentifier:kCheckTask
                                                              usingQueue:dispatch_get_main_queue()
                                                           launchHandler:^(BGTask* task) {
            if (g_checkHandler)
                runTask(task);
            else
                g_pendingTask = task;
        }];
        [[NSNotificationCenter defaultCenter] addObserverForName:UIApplicationDidEnterBackgroundNotification
                                                          object:nil
                                                           queue:nil
                                                      usingBlock:^(NSNotification*) { submitCheck(); }];
    }
}

NSMutableDictionary* keychainQuery(const QString& name)
{
    return [@{(__bridge id)kSecClass: (__bridge id)kSecClassGenericPassword,
              (__bridge id)kSecAttrService: kKeychainService,
              (__bridge id)kSecAttrAccount: name.toNSString()} mutableCopy];
}

UIViewController* topController()
{
    UIWindow* window = nil;
    for (UIScene* scene in UIApplication.sharedApplication.connectedScenes) {
        if (![scene isKindOfClass:UIWindowScene.class])
            continue;
        for (UIWindow* w in static_cast<UIWindowScene*>(scene).windows)
            if (w.isKeyWindow)
                window = w;
    }
    UIViewController* vc = window.rootViewController;
    while (vc.presentedViewController)
        vc = vc.presentedViewController;
    return vc;
}

} // namespace

bool systemPowerSave()
{
    return NSProcessInfo.processInfo.lowPowerModeEnabled;
}

void requestNotifications()
{
    [[UNUserNotificationCenter currentNotificationCenter]
        requestAuthorizationWithOptions:(UNAuthorizationOptionAlert | UNAuthorizationOptionSound)
                      completionHandler:^(BOOL, NSError*) {}];
}

void notify(int id, const QString& title, const QString& text)
{
    UNMutableNotificationContent* content = [[UNMutableNotificationContent alloc] init];
    content.title = title.toNSString();
    content.body = text.toNSString();
    content.sound = UNNotificationSound.defaultSound;
    NSString* ident = [NSString stringWithFormat:@"qdonkey-%d", id];
    UNNotificationRequest* req = [UNNotificationRequest requestWithIdentifier:ident content:content trigger:nil];
    [[UNUserNotificationCenter currentNotificationCenter] addNotificationRequest:req withCompletionHandler:nil];
}

void scheduleCheck(int minutes)
{
    g_checkMinutes = minutes;
    if (minutes <= 0)
        [[BGTaskScheduler sharedScheduler] cancelTaskRequestWithIdentifier:kCheckTask];
    else
        submitCheck();
}

void checkDone()
{
    QMetaObject::invokeMethod(QCoreApplication::instance(), &QCoreApplication::quit, Qt::QueuedConnection);
}

void setCheckHandler(std::function<void(std::function<void()>)> handler)
{
    g_checkHandler = std::move(handler);
    if (g_checkHandler && g_pendingTask) {
        BGTask* task = g_pendingTask;
        g_pendingTask = nil;
        runTask(task);
    }
}

std::optional<QByteArray> secret(const QString& name)
{
    NSMutableDictionary* q = keychainQuery(name);
    q[(__bridge id)kSecReturnData] = @YES;
    q[(__bridge id)kSecMatchLimit] = (__bridge id)kSecMatchLimitOne;
    CFTypeRef out = nullptr;
    if (SecItemCopyMatching((__bridge CFDictionaryRef)q, &out) != errSecSuccess || !out)
        return std::nullopt;
    NSData* data = (__bridge_transfer NSData*)out;
    return QByteArray::fromNSData(data);
}

bool setSecret(const QString& name, const QByteArray& value)
{
    NSMutableDictionary* q = keychainQuery(name);
    NSDictionary* attrs = @{(__bridge id)kSecValueData: value.toNSData(),
                            (__bridge id)kSecAttrAccessible: (__bridge id)kSecAttrAccessibleAfterFirstUnlockThisDeviceOnly};
    OSStatus st = SecItemUpdate((__bridge CFDictionaryRef)q, (__bridge CFDictionaryRef)attrs);
    if (st == errSecItemNotFound) {
        [q addEntriesFromDictionary:attrs];
        st = SecItemAdd((__bridge CFDictionaryRef)q, nullptr);
    }
    if (st != errSecSuccess)
        logWarning(QStringLiteral("Keychain: %1 not stored (%2)").arg(name, QString::number(int(st))));
    return st == errSecSuccess;
}

void removeSecret(const QString& name)
{
    SecItemDelete((__bridge CFDictionaryRef)keychainQuery(name));
}

bool secretsProtected()
{
    return true;
}

bool openFile(const QString& path)
{
    UIViewController* top = topController();
    if (!top)
        return false;
    NSURL* url = [NSURL fileURLWithPath:path.toNSString()];
    UIActivityViewController* sheet = [[UIActivityViewController alloc] initWithActivityItems:@[url]
                                                                        applicationActivities:nil];
    // iPad: a popover needs an anchor
    sheet.popoverPresentationController.sourceView = top.view;
    sheet.popoverPresentationController.sourceRect = CGRectMake(CGRectGetMidX(top.view.bounds),
                                                                CGRectGetMidY(top.view.bounds), 1, 1);
    [top presentViewController:sheet animated:YES completion:nil];
    return true;
}

} // namespace qdonkey::platform
