#include "platform/Platform.h"

#import <Foundation/Foundation.h>
#import <UserNotifications/UserNotifications.h>

namespace qdonkey::platform {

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

} // namespace qdonkey::platform
