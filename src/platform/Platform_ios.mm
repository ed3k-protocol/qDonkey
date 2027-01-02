#include "platform/Platform.h"

#include "core/Log.h"

#import <BackgroundTasks/BackgroundTasks.h>
#import <Foundation/Foundation.h>
#import <Security/Security.h>
#import <UIKit/UIKit.h>
#import <UserNotifications/UserNotifications.h>
#import <objc/runtime.h>

#include <QDesktopServices>
#include <QGuiApplication>
#include <QInputMethod>
#include <QInputMethodQueryEvent>
#include <QUrl>
#include <QWindow>

#include <atomic>
#include <memory>
#include <utility>

namespace qdonkey::platform {

namespace {

NSString* const kCheckTask = @"org.emule-qt.qdonkey.check";   // Info.plist BGTaskSchedulerPermittedIdentifiers
NSString* const kKeychainService = @"org.emule-qt.qdonkey";

std::function<void(std::function<void()>)> g_checkHandler;
BGTask* g_pendingTask = nil;   // came before main() set the handler
int g_checkMinutes = 0;

UIBackgroundTaskIdentifier g_keepTask = UIBackgroundTaskInvalid;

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

std::function<void(const QString&)> g_tapHandler;
QString g_pendingTap;   // tapped before main() set the handler

/// The link of a message's chat in its notification
NSString* const kChatKey = @"chat";

} // namespace
} // namespace qdonkey::platform

/// eD2K links: Qt's scene delegate turns them into a QUrl, which refuses "ed2k://|file|...", and the
/// link is gone. They are taken out before it and go on wrapped (CoreClient::openUrl)
@interface QDonkeyLinks : NSObject
@end

@implementation QDonkeyLinks
+ (void)load
{
    const SEL sel = @selector(scene:openURLContexts:);
    const Method method = class_getInstanceMethod(objc_getClass("QIOSWindowSceneDelegate"), sel);
    if (!method)
        return;   // another Qt: only eD2K links are lost
    using Open = void (*)(id, SEL, UIScene*, NSSet<UIOpenURLContext*>*);
    static const Open qtOpen = reinterpret_cast<Open>(method_getImplementation(method));
    method_setImplementation(method, imp_implementationWithBlock(^(id self, UIScene* scene, NSSet<UIOpenURLContext*>* contexts) {
        NSMutableSet<UIOpenURLContext*>* rest = [NSMutableSet set];
        for (UIOpenURLContext* c in contexts) {
            if ([c.URL.scheme caseInsensitiveCompare:@"ed2k"] != NSOrderedSame) {
                [rest addObject:c];
                continue;
            }
            const QString link = QString::fromNSString(c.URL.absoluteString);
            QDesktopServices::openUrl(QUrl(QStringLiteral("qdonkey://add?link=")
                                           + QString::fromLatin1(QUrl::toPercentEncoding(link))));
        }
        if (rest.count > 0)
            qtOpen(self, sel, scene, rest);
    }));
}
@end

/// Taps on notifications
@interface QDonkeyNotificationDelegate : NSObject <UNUserNotificationCenterDelegate>
@end

@implementation QDonkeyNotificationDelegate
- (void)userNotificationCenter:(UNUserNotificationCenter*)center
    didReceiveNotificationResponse:(UNNotificationResponse*)response
             withCompletionHandler:(void (^)(void))done
{
    Q_UNUSED(center)
    using namespace qdonkey::platform;
    NSString* chat = response.notification.request.content.userInfo[kChatKey];
    if ([chat isKindOfClass:NSString.class]) {
        const QString link = QString::fromNSString(chat);
        dispatch_async(dispatch_get_main_queue(), ^{
            if (g_tapHandler)
                g_tapHandler(link);
            else
                g_pendingTap = link;
        });
    }
    done();
}
@end

namespace qdonkey::platform {

namespace {

QDonkeyNotificationDelegate* g_notifications = nil;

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
        // the tap that started the app comes right after launch
        [[NSNotificationCenter defaultCenter] addObserverForName:UIApplicationDidFinishLaunchingNotification
                                                          object:nil
                                                           queue:nil
                                                      usingBlock:^(NSNotification*) {
            g_notifications = [[QDonkeyNotificationDelegate alloc] init];
            [UNUserNotificationCenter currentNotificationCenter].delegate = g_notifications;
        }];
    }
}

NSMutableDictionary* keychainQuery(const QString& name)
{
    return [@{(__bridge id)kSecClass: (__bridge id)kSecClassGenericPassword,
              (__bridge id)kSecAttrService: kKeychainService,
              (__bridge id)kSecAttrAccount: name.toNSString()} mutableCopy];
}

/// @p chat: the link of a message's chat, empty for anything else
void post(NSString* ident, const QString& title, const QString& text, const QString& chat)
{
    UNMutableNotificationContent* content = [[UNMutableNotificationContent alloc] init];
    content.title = title.toNSString();
    content.body = text.toNSString();
    content.sound = UNNotificationSound.defaultSound;
    if (!chat.isEmpty()) {
        content.threadIdentifier = chat.toNSString();
        content.userInfo = @{kChatKey: chat.toNSString()};
    }
    UNNotificationRequest* req = [UNNotificationRequest requestWithIdentifier:ident content:content trigger:nil];
    [[UNUserNotificationCenter currentNotificationCenter] addNotificationRequest:req withCompletionHandler:nil];
}

UIViewController* topController()
{
    UIWindow* window = nil;
    for (UIScene* scene in UIApplication.sharedApplication.connectedScenes) {
        if (![scene isKindOfClass:UIWindowScene.class])
            continue;
        for (UIWindow* w in static_cast<UIWindowScene*>(scene).windows)
            // Qt's window is not always the key one: then the one shown
            if (w.isKeyWindow || (!window && !w.isHidden && w.rootViewController))
                window = w;
    }
    UIViewController* vc = window.rootViewController;
    while (vc.presentedViewController)
        vc = vc.presentedViewController;
    return vc;
}

/// A text field has the focus: the keyboard is wanted
bool isTyping()
{
    QObject* focus = QGuiApplication::focusObject();
    if (!focus)
        return false;
    QInputMethodQueryEvent query(Qt::ImEnabled);
    QCoreApplication::sendEvent(focus, &query);
    return query.value(Qt::ImEnabled).toBool();
}

/// The system's share sheet for @p item (NSURL, NSString)
bool showShareSheet(id item)
{
    UIViewController* top = topController();
    if (!top)
        return false;
    UIActivityViewController* sheet = [[UIActivityViewController alloc] initWithActivityItems:@[item]
                                                                        applicationActivities:nil];
    // iPad: a popover needs an anchor
    sheet.popoverPresentationController.sourceView = top.view;
    sheet.popoverPresentationController.sourceRect = CGRectMake(CGRectGetMidX(top.view.bounds),
                                                                CGRectGetMidY(top.view.bounds), 1, 1);
    [top presentViewController:sheet animated:YES completion:nil];
    return true;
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
    post([NSString stringWithFormat:@"qdonkey-%d", id], title, text, {});
}

void notifyMessage(const QString& chat, const QString& title, const QString& text)
{
    post(NSUUID.UUID.UUIDString, title, text, chat);
}

void clearMessages(const QString& chat)
{
    UNUserNotificationCenter* center = [UNUserNotificationCenter currentNotificationCenter];
    NSString* thread = chat.toNSString();
    [center getDeliveredNotificationsWithCompletionHandler:^(NSArray<UNNotification*>* list) {
        NSMutableArray<NSString*>* gone = [NSMutableArray array];
        for (UNNotification* n in list)
            if ([n.request.content.threadIdentifier isEqualToString:thread])
                [gone addObject:n.request.identifier];
        if (gone.count > 0)
            [center removeDeliveredNotificationsWithIdentifiers:gone];
    }];
}

void startLinkTaken()
{
}

void setNotificationHandler(std::function<void(const QString&)> handler)
{
    g_tapHandler = std::move(handler);
    if (g_tapHandler && !g_pendingTap.isEmpty())
        g_tapHandler(std::exchange(g_pendingTap, QString()));
}

void keepScreenOn(bool on)
{
    UIApplication.sharedApplication.idleTimerDisabled = on;
}

void hideKeyboard()
{
    [UIApplication.sharedApplication sendAction:@selector(resignFirstResponder) to:nil from:nil forEvent:nil];
    // Qt shifts its view (sublayerTransform) to keep the cursor above the keyboard and follows the
    // system's keyboard notifications; one missed in the background leaves the shift. After the slide out:
    dispatch_after(dispatch_time(DISPATCH_TIME_NOW, 400 * NSEC_PER_MSEC), dispatch_get_main_queue(), ^{
        UIView* view = topController().view;
        if (!view || isTyping() || CATransform3DIsIdentity(view.layer.sublayerTransform))
            return;
        logInfo(QStringLiteral("keyboard gone, the window was still shifted: put back"));
        view.layer.sublayerTransform = CATransform3DIdentity;
        [view setNeedsLayout];
    });
}

void reopenEditMenu()
{
    // deprecated, but what Qt 6.12 shows its menu with
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wdeprecated-declarations"
    [UIMenuController.sharedMenuController hideMenu];
    // Qt reopens it only when it catches the menu closing; after the fade out:
    dispatch_after(dispatch_time(DISPATCH_TIME_NOW, 400 * NSEC_PER_MSEC), dispatch_get_main_queue(), ^{
        UIMenuController* menu = UIMenuController.sharedMenuController;
        QWindow* window = QGuiApplication::focusWindow();
        if (menu.menuVisible || !window
            || QInputMethod::queryFocusObject(Qt::ImCurrentSelection, QVariant()).toString().isEmpty())
            return;
        const QInputMethod* im = QGuiApplication::inputMethod();
        [menu showMenuFromView:(__bridge UIView*)reinterpret_cast<void*>(window->winId())
                          rect:im->cursorRectangle().united(im->anchorRectangle()).toCGRect()];
    });
#pragma clang diagnostic pop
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

void keepRunning(bool on)
{
    UIApplication* app = UIApplication.sharedApplication;
    if (on == (g_keepTask != UIBackgroundTaskInvalid))
        return;
    const auto end = [app] {
        const UIBackgroundTaskIdentifier task = std::exchange(g_keepTask, UIBackgroundTaskInvalid);
        if (task != UIBackgroundTaskInvalid)
            [app endBackgroundTask:task];
    };
    if (!on) {
        end();
        return;
    }
    // not ended in time = the system kills the app
    g_keepTask = [app beginBackgroundTaskWithName:@"core link" expirationHandler:^{ end(); }];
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
    return showShareSheet([NSURL fileURLWithPath:path.toNSString()]);   // Open in, Save to Files
}

bool shareFile(const QString& path)
{
    return showShareSheet([NSURL fileURLWithPath:path.toNSString()]);
}

bool shareText(const QString& text)
{
    return showShareSheet(text.toNSString());
}

} // namespace qdonkey::platform
