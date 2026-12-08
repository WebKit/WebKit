/*
 * Copyright (C) 2010-2016 Apple Inc. All rights reserved.
 *
 * Redistribution and use in source and binary forms, with or without
 * modification, are permitted provided that the following conditions
 * are met:
 * 1. Redistributions of source code must retain the above copyright
 *    notice, this list of conditions and the following disclaimer.
 * 2. Redistributions in binary form must reproduce the above copyright
 *    notice, this list of conditions and the following disclaimer in the
 *    documentation and/or other materials provided with the distribution.
 *
 * THIS SOFTWARE IS PROVIDED BY APPLE INC. AND ITS CONTRIBUTORS ``AS IS''
 * AND ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO,
 * THE IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR
 * PURPOSE ARE DISCLAIMED. IN NO EVENT SHALL APPLE INC. OR ITS CONTRIBUTORS
 * BE LIABLE FOR ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL, EXEMPLARY, OR
 * CONSEQUENTIAL DAMAGES (INCLUDING, BUT NOT LIMITED TO, PROCUREMENT OF
 * SUBSTITUTE GOODS OR SERVICES; LOSS OF USE, DATA, OR PROFITS; OR BUSINESS
 * INTERRUPTION) HOWEVER CAUSED AND ON ANY THEORY OF LIABILITY, WHETHER IN
 * CONTRACT, STRICT LIABILITY, OR TORT (INCLUDING NEGLIGENCE OR OTHERWISE)
 * ARISING IN ANY WAY OUT OF THE USE OF THIS SOFTWARE, EVEN IF ADVISED OF
 * THE POSSIBILITY OF SUCH DAMAGE.
 */

#import "AppDelegate.h"

#import "AutomationConnection.h"

#import "ExtensionManagerWindowController.h"
#import "SettingsController.h"
#import "WK1BrowserWindowController.h"
#import "WK2BrowserWindowController.h"
#import <UserNotifications/UNNotificationContent.h>
#import <UserNotifications/UserNotifications.h>
#import <WebKit/WKPreferencesPrivate.h>
#import <WebKit/WKProcessPoolPrivate.h>
#import <WebKit/WKUserContentControllerPrivate.h>
#import <WebKit/WKWebViewConfigurationPrivate.h>
#import <WebKit/WKWebsiteDataStorePrivate.h>
#import <WebKit/WebKit.h>
#import <WebKit/_WKAutomationSession.h>
#import <WebKit/_WKAutomationSessionConfiguration.h>
#import <WebKit/_WKAutomationSessionDelegate.h>
#import <WebKit/_WKFeature.h>
#import <WebKit/_WKNotificationData.h>
#import <WebKit/_WKProcessPoolConfiguration.h>
#import <WebKit/_WKWebsiteDataStoreConfiguration.h>
#import <notify.h>
#import <objc/runtime.h>

static const NSString * const kURLArgumentString = @"--url";
static const NSString * const kSiteIsolationArgumentString = @"--force-site-isolation";
static const NSString * const kWebInspectorArgumentString = @"--web-inspector";
static const NSString * const kAutomationFileDescriptorArgumentString = @"--automation-fd";
static const NSString * const kDownloadsDirectoryArgumentString = @"--downloads-directory";
static const NSString * const kStayBehindOtherAppsArgumentString = @"--stay-behind-other-apps";

static NSString *sTargetURL = nil;

// Force MiniBrowser to run with or without site isolation.
static BOOL sForceSiteIsolationSetting = NO;
static BOOL sShouldEnableSiteIsolation = NO;

static BOOL sOpenWebInspector = NO;

// Under automation, windows come in front of the windows of other apps, unless this is set.
static BOOL sStayBehindOtherApps = NO;

static const NSTimeInterval windowStateChangeTimeout = 5;
static const NSTimeInterval windowFramePollInterval = 0.1;
static const NSTimeInterval windowFrameSettleTime = 0.5;

// When minidriver launches MiniBrowser, it passes one end of the automation connection as --automation-fd <descriptor>.
static int sAutomationFileDescriptor = -1;

// This reads the arguments itself, because MiniBrowserUserDefaults() needs it before -_parseArguments runs.
static BOOL isControlledByAutomation(void)
{
    static BOOL controlledByAutomation;
    static dispatch_once_t onceToken;
    dispatch_once(&onceToken, ^{
        NSArray *arguments = [[NSProcessInfo processInfo] arguments];
        controlledByAutomation = [arguments containsObject:kAutomationFileDescriptorArgumentString];
    });
    return controlledByAutomation;
}

// Under automation, MiniBrowser acts as the active app, without activating. A browser under WebDriver is normally
// the active app, as Safari is, but only one app can be active at a time, and several MiniBrowsers can run tests side
// by side. In an app that isn't active, AppKit doesn't make windows key, -[NSWindow sendEvent:] takes a mouse down for
// the click that activates the app, so it never reaches the page, and menus don't perform their key equivalents.
@interface NSApplication (AppKitSPI)
- (BOOL)_isActiveApp;
@end

@interface BrowserApplication : NSApplication
@end

@implementation BrowserApplication

- (BOOL)_isActiveApp
{
    // AppKit asks this whether the system considers the app active: at launch, to make the app active, and later,
    // to check that it still is.
    return isControlledByAutomation() || [super _isActiveApp];
}

- (void)sendEvent:(NSEvent *)event
{
    // Another app becoming active, for example another MiniBrowser that launched, would make this one inactive.
    if (isControlledByAutomation() && event.type == NSEventTypeAppKitDefined && (event.subtype == NSEventSubtypeApplicationActivated || event.subtype == NSEventSubtypeApplicationDeactivated))
        return;
    [super sendEvent:event];
}

// AppKit asks for activation itself, for example to show an alert. With --stay-behind-other-apps, the app that the user
// works in stays active.
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wdeprecated-implementations"
- (void)activateIgnoringOtherApps:(BOOL)ignoreOtherApps
{
    if (sStayBehindOtherApps)
        return;
    [super activateIgnoringOtherApps:ignoreOtherApps];
}
#pragma clang diagnostic pop

- (void)activate
{
    if (sStayBehindOtherApps)
        return;
    [super activate];
}

@end

// When AppKit orders a window front, the window server only puts it in front of other apps' windows depending on the
// app's last event, so the first window that automation opens would stay behind them, and later ones wouldn't. With
// --stay-behind-other-apps, this keeps windows behind other apps' windows instead.
@interface BrowserWindow : NSWindow
@end

@implementation BrowserWindow

- (void)makeKeyAndOrderFront:(id)sender
{
    if (!isControlledByAutomation()) {
        [super makeKeyAndOrderFront:sender];
        return;
    }

    // Automation makes the window key and orders it front before every event that it sends. Each time, that's several
    // requests to the window server, which several MiniBrowsers running tests at once keep busy.
    if (self.isKeyWindow && self.isVisible)
        return;

    if (sStayBehindOtherApps && !self.isMiniaturized) {
        [self _orderFrontBehindOtherApps];
        [self makeKeyWindow];
        return;
    }

    // Restoring a minimized window brings it to the front, even with --stay-behind-other-apps.
    [super makeKeyAndOrderFront:sender];
    if (!sStayBehindOtherApps)
        [self orderFrontRegardless];
}

// Showing a sheet, such as a JavaScript alert, brings the window to the front. A sheet for a tab that isn't selected
// waits, and the window stays hidden.
- (void)beginSheet:(NSWindow *)sheetWindow completionHandler:(void (^)(NSModalResponse returnCode))handler
{
    [super beginSheet:sheetWindow completionHandler:handler];
    if (sStayBehindOtherApps && self.isVisible)
        [self _orderFrontBehindOtherApps];
}

- (void)beginCriticalSheet:(NSWindow *)sheetWindow completionHandler:(void (^)(NSModalResponse returnCode))handler
{
    [super beginCriticalSheet:sheetWindow completionHandler:handler];
    if (sStayBehindOtherApps && self.isVisible)
        [self _orderFrontBehindOtherApps];
}

// In front of the app's other windows, like ordering it front does, so that the window that automation opened or
// switched to last is the frontmost one. Without being in front of everything first.
- (void)_orderFrontBehindOtherApps
{
    for (NSWindow *window in NSApp.orderedWindows) {
        if (window != self && window.isVisible && [window isKindOfClass:BrowserWindow.class]) {
            [self orderWindow:NSWindowAbove relativeTo:window.windowNumber];
            return;
        }
    }
    [self orderBack:nil];
}

@end

enum {
    WebKit1NewWindowTag = 1,
    WebKit2NewWindowTag = 2,
    WebKit2NewSiteIsolationWindowTag = 5,
    WebKit1NewEditorTag = 3,
    WebKit2NewEditorTag = 4
};

@implementation NSApplication (MiniBrowserApplicationExtensions)

- (BrowserAppDelegate *)browserAppDelegate
{
    return (BrowserAppDelegate *)[self delegate];
}

@end

@interface NSApplication (TouchBar)
@property (getter=isAutomaticCustomizeTouchBarMenuItemEnabled) BOOL automaticCustomizeTouchBarMenuItemEnabled;

@property (readonly, nonatomic) WKWebViewConfiguration *defaultConfiguration;

@end

@interface BrowserAppDelegate () <AutomationConnectionDelegate, _WKAutomationSessionDelegate> {
    AutomationConnection *_automationConnection;
    _WKAutomationSession *_automationSession;
    id<NSObject> _automationActivity;
    WKWebExtensionController *_automationWebExtensionController API_AVAILABLE(macos(15.4));
    NSMutableDictionary<NSString *, WKWebExtensionContext *> *_automationWebExtensionContexts API_AVAILABLE(macos(15.4));
}
@end

@implementation BrowserAppDelegate

- (id)init
{
    self = [super init];
    if (self) {
        _browserWindowControllers = [[NSMutableSet alloc] init];
        _extensionManagerWindowController = [[ExtensionManagerWindowController alloc] init];
        _openNewWindowAtStartup = true;
        [UNUserNotificationCenter currentNotificationCenter].delegate = self;
    }

    return self;
}

NSUserDefaults *MiniBrowserUserDefaults(void)
{
    static NSUserDefaults *defaults;
    static dispatch_once_t onceToken;
    dispatch_once(&onceToken, ^{
        if (!isControlledByAutomation()) {
            defaults = NSUserDefaults.standardUserDefaults;
            return;
        }

        // Under automation, settings start from their defaults, so that a WebDriver session doesn't
        // depend on how MiniBrowser was set up by hand. They are kept apart from the user's settings,
        // and cleared at launch. Settings passed on the command line still apply.
        // FIXME: MiniBrowsers that run side by side share these settings. What one of them saves, like a notification
        // permission, the others get, until another one launches and clears them.
        NSString *automationSuiteName = @"org.webkit.MiniBrowser.Automation";
        defaults = [[NSUserDefaults alloc] initWithSuiteName:automationSuiteName];
        [defaults removePersistentDomainForName:automationSuiteName];
    });
    return defaults;
}

static BOOL enabledForFeature(_WKFeature *feature)
{
    if ([MiniBrowserUserDefaults() objectForKey:feature.key])
        return [MiniBrowserUserDefaults() boolForKey:feature.key];
    return [feature defaultValue];
}

static _WKFeature *featureForKey(NSString *key)
{
    for (_WKFeature *feature in [WKPreferences _features]) {
        if ([feature.key isEqualToString:key])
            return feature;
    }
    return nil;
}

- (WKWebsiteDataStore *)persistentDataStore
{
    static WKWebsiteDataStore *dataStore;

    if (!dataStore) {
        _WKWebsiteDataStoreConfiguration *configuration = [[_WKWebsiteDataStoreConfiguration alloc] init];
        configuration.networkCacheSpeculativeValidationEnabled = YES;

        // Push will only function if someone has taken the step to install the test daemon service, or otherwise host it manually.
        [configuration setWebPushMachServiceName:@"org.webkit.webpushtestdaemon.service"];

        if ([configuration respondsToSelector:@selector(setIsDeclarativeWebPushEnabled:)])
            [configuration setIsDeclarativeWebPushEnabled:enabledForFeature(featureForKey(@"DeclarativeWebPush"))];

        if ([configuration respondsToSelector:@selector(setIsBuiltInNotificationsEnabled:)])
            [configuration setIsBuiltInNotificationsEnabled:enabledForFeature(featureForKey(@"BuiltInNotificationsEnabled"))];

        dataStore = [[WKWebsiteDataStore alloc] _initWithConfiguration:configuration];
        dataStore._delegate = self;

        int token;
        notify_register_dispatch("org.webkit.MiniBrowser.clearAllData", &token, dispatch_get_main_queue(), ^(int unusedToken) {
            [dataStore removeDataOfTypes:WKWebsiteDataStore.allWebsiteDataTypes modifiedSince:[NSDate distantPast] completionHandler:^{
                NSLog(@"Removed all website data from default persistent data store.");
            }];
        });

        notify_register_dispatch("org.webkit.MiniBrowser.clearServiceWorkers", &token, dispatch_get_main_queue(), ^(int unusedToken) {
            [dataStore removeDataOfTypes:[NSSet setWithObject:WKWebsiteDataTypeServiceWorkerRegistrations] modifiedSince:[NSDate distantPast] completionHandler:^{
                NSLog(@"Removed all service workers from default persistent data store.");
            }];
        });
    }
    
    return dataStore;
}

- (NSDictionary<NSString *, NSNumber *> *)notificationPermissionsForWebsiteDataStore:(WKWebsiteDataStore *)dataStore
{
    return [MiniBrowserUserDefaults() dictionaryForKey:@"NotificationPermissions"];
}

- (void)userNotificationCenter:(UNUserNotificationCenter *)center didReceiveNotificationResponse:(UNNotificationResponse *)response withCompletionHandler:(void (^)(void))completionHandler
{
    if (![response.actionIdentifier isEqualToString:UNNotificationDefaultActionIdentifier]) {
        NSLog(@"Received UNNotificationResponse that was not for the default action: %@", response.actionIdentifier);
        completionHandler();
        return;
    }

    [self.persistentDataStore _processPersistentNotificationClick:response.notification.request.content.userInfo completionHandler:^(bool result) {
        if (!result)
            NSLog(@"_processPersistentNotificationClick failed");
        completionHandler();
    }];
}

- (void)websiteDataStore:(WKWebsiteDataStore *)dataStore showNotification:(_WKNotificationData *)notificationData
{
    UNMutableNotificationContent *content = [UNMutableNotificationContent new];

    NSLog(@"notificationData.title %@", notificationData.title);
    NSLog(@"notificationData.body  %@", notificationData.body);

    content.title = notificationData.title;
    content.body = notificationData.body;
    if ([notificationData respondsToSelector:@selector(alert)] && notificationData.alert == _WKNotificationAlertEnabled)
        content.sound = [UNNotificationSound defaultSound];

    NSString *notificationSource = notificationData.origin;

    content.subtitle = [NSString stringWithFormat:@"from %@", notificationSource];
    content.userInfo = notificationData.userInfo;

    UNNotificationRequest *request = [UNNotificationRequest requestWithIdentifier:notificationData.identifier content:content trigger:nil];
    UNUserNotificationCenter *center = [UNUserNotificationCenter currentNotificationCenter];
    UNAuthorizationOptions options = UNAuthorizationOptionBadge | UNAuthorizationOptionAlert | UNAuthorizationOptionSound;
    [center requestAuthorizationWithOptions:options completionHandler:^(BOOL granted, NSError *error) {
        if (error) {
            NSLog(@"Error acquiring notification permission: %@", error.description);
            return;
        }
        if (!granted) {
            NSLog(@"Notification permission was denied");
            return;
        }
        [center addNotificationRequest:request withCompletionHandler:^(NSError * _Nullable error) {
            if (error)
                NSLog(@"Failed to add web push notification request: %@", error.debugDescription);
        }];
    }];
}

static NSNumber *_currentBadge;
+ (NSNumber *)currentBadge
{
    return _currentBadge;
}

- (void)websiteDataStore:(WKWebsiteDataStore *)dataStore workerOrigin:(WKSecurityOrigin *)workerOrigin updatedAppBadge:(NSNumber *)badge
{
    _currentBadge = badge;

    for (BrowserWindowController *controller in _browserWindowControllers)
        [controller updateTitleForBadgeChange];
}

- (void)_processPendingPushMessages
{
    [[self persistentDataStore] _getPendingPushMessages:^(NSArray<NSDictionary *> *pendingPushMessages) {
        for (NSDictionary *message in pendingPushMessages) {
            [[self persistentDataStore] _processPushMessage:message completionHandler:^(bool success) {
            }];
        }
    }];
}

- (void)_handleURLEvent:(NSAppleEventDescriptor *)event withReplyEvent:(NSAppleEventDescriptor *)replyEvent
{
    NSAppleEventDescriptor *directAEDesc = [event paramDescriptorForKeyword:keyDirectObject];
    NSURL *url = [NSURL URLWithString:[directAEDesc stringValue]];
    if ([[url scheme] isEqualToString:@"x-webkit-app-launch"])
        [self _processPendingPushMessages];
}

- (void)awakeFromNib
{
    _settingsController = [[SettingsController alloc] initWithMenu:_settingsMenu];

#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wdeprecated-declarations"
    if ([_settingsController usesGameControllerFramework])
        [WKProcessPool _forceGameControllerFramework];
#pragma clang diagnostic pop

    if ([NSApp respondsToSelector:@selector(setAutomaticCustomizeTouchBarMenuItemEnabled:)])
        [NSApp setAutomaticCustomizeTouchBarMenuItemEnabled:YES];

    [[NSAppleEventManager sharedAppleEventManager] setEventHandler:self
                                                       andSelector:@selector(_handleURLEvent:withReplyEvent:)
                                                     forEventClass:kInternetEventClass
                                                        andEventID:(AEEventID)kAEGetURL];
    [[NSAppleEventManager sharedAppleEventManager] setEventHandler:self
                                                       andSelector:@selector(_handleURLEvent:withReplyEvent:)
                                                     forEventClass:'WWW!'
                                                        andEventID:'OURL'];
    [self _parseArguments];
}

- (void)_parseArguments
{
    NSArray *args = [[NSProcessInfo processInfo] arguments];

    const NSUInteger targetURLIndex = [args indexOfObject:kURLArgumentString];
    if (targetURLIndex != NSNotFound && targetURLIndex + 1 < [args count])
        sTargetURL = [args objectAtIndex:targetURLIndex + 1];

    const NSUInteger siteIsolationIndex = [args indexOfObject:kSiteIsolationArgumentString];
    sForceSiteIsolationSetting = (siteIsolationIndex != NSNotFound && siteIsolationIndex + 1 < [args count]);
    if (sForceSiteIsolationSetting) {
        sShouldEnableSiteIsolation = [[args objectAtIndex:siteIsolationIndex + 1] isEqualToString: @"YES"];
        if (sShouldEnableSiteIsolation)
            NSLog(@"Force enabling Site Isolation.");
        else
            NSLog(@"Force disabling Site Isolation.");
    }

    const NSUInteger webInspectorIndex = [args indexOfObject:kWebInspectorArgumentString];
    sOpenWebInspector = (webInspectorIndex != NSNotFound);

    sStayBehindOtherApps = isControlledByAutomation() && [args containsObject:kStayBehindOtherAppsArgumentString];

    const NSUInteger downloadsDirectoryIndex = [args indexOfObject:kDownloadsDirectoryArgumentString];
    if (downloadsDirectoryIndex != NSNotFound && downloadsDirectoryIndex + 1 < args.count)
        _downloadsDirectory = [NSURL fileURLWithPath:args[downloadsDirectoryIndex + 1] isDirectory:YES];
    else
        _downloadsDirectory = [NSFileManager.defaultManager URLsForDirectory:NSDownloadsDirectory inDomains:NSUserDomainMask].firstObject;

    const NSUInteger automationFileDescriptorIndex = [args indexOfObject:kAutomationFileDescriptorArgumentString];
    if (automationFileDescriptorIndex != NSNotFound && automationFileDescriptorIndex + 1 < args.count) {
        NSScanner *scanner = [NSScanner scannerWithString:args[automationFileDescriptorIndex + 1]];
        int fileDescriptor;
        if ([scanner scanInt:&fileDescriptor] && scanner.isAtEnd && fileDescriptor >= 0)
            sAutomationFileDescriptor = fileDescriptor;
    }

    if (self.isControlledByAutomation) {
        // Under automation, the automation session opens all windows.
        _openNewWindowAtStartup = false;
        // AppKit animates a sheet on the main thread, which blocks for about a quarter of a second
        // whenever a JavaScript dialog opens or closes.
        [[NSUserDefaults standardUserDefaults] registerDefaults:@{ @"NSSheetAnimationTime": @0 }];
    }
}

- (BOOL)isControlledByAutomation
{
    return isControlledByAutomation();
}

- (WKWebViewConfiguration *)defaultConfiguration
{
    static WKWebViewConfiguration *configuration;

    if (!configuration) {
        configuration = [[WKWebViewConfiguration alloc] init];
        configuration.websiteDataStore = self.isControlledByAutomation ? [WKWebsiteDataStore nonPersistentDataStore] : [self persistentDataStore];

#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wdeprecated-declarations"
        _WKProcessPoolConfiguration *processConfiguration = [[_WKProcessPoolConfiguration alloc] init];
        if (_settingsController.perWindowWebProcessesDisabled)
            processConfiguration.usesSingleWebProcess = YES;
        else {
            processConfiguration.usesWebProcessCache = YES;
            processConfiguration.prewarmsProcessesAutomatically = YES;
        }

        configuration.processPool = [[WKProcessPool alloc] _initWithConfiguration:processConfiguration];
#pragma clang diagnostic pop

        NSArray<_WKFeature *> *features = [WKPreferences _features];
        for (_WKFeature *feature in features) {
            if ([feature.key isEqualToString:@"MediaDevicesEnabled"])
                continue;

            [configuration.preferences _setEnabled:enabledForFeature(feature) forFeature:feature];
        }

        configuration.preferences.elementFullscreenEnabled = YES;
        configuration.preferences._allowsPictureInPictureMediaPlayback = YES;
        configuration.preferences._developerExtrasEnabled = YES;
        configuration.preferences._accessibilityIsolatedTreeEnabled = YES;
        configuration.preferences._pushAPIEnabled = YES;
        configuration.preferences._notificationsEnabled = YES;
        configuration.preferences._notificationEventEnabled = YES;
        configuration.preferences._appBadgeEnabled = YES;

        if (sForceSiteIsolationSetting) {
            if (sShouldEnableSiteIsolation)
                [configuration enableSiteIsolation];
            else {
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wdeprecated-declarations"
                configuration.preferences._siteIsolationEnabled = NO;
#pragma clang diagnostic pop
            }
        }

        if (self.isControlledByAutomation) {
            if (@available(macOS 15.4, *)) {
                WKWebExtensionControllerConfiguration *extensionControllerConfiguration = [WKWebExtensionControllerConfiguration nonPersistentConfiguration];
                extensionControllerConfiguration.defaultWebsiteDataStore = configuration.websiteDataStore;
                extensionControllerConfiguration.webViewConfiguration = configuration;
                _automationWebExtensionController = [[WKWebExtensionController alloc] initWithConfiguration:extensionControllerConfiguration];
                _automationWebExtensionContexts = [[NSMutableDictionary alloc] init];
                configuration.webExtensionController = _automationWebExtensionController;
            }
        }
    }

    configuration.suppressesIncrementalRendering = _settingsController.incrementalRenderingSuppressed;
    configuration.websiteDataStore._resourceLoadStatisticsEnabled = _settingsController.resourceLoadStatisticsEnabled;
    configuration._attachmentElementEnabled = _settingsController.attachmentElementEnabled != AttachmentElementEnabledStateDisabled ? YES : NO;
    configuration._attachmentWideLayoutEnabled = _settingsController.attachmentElementEnabled == AttachmentElementEnabledStateWideLayoutEnabled ? YES : NO;
    configuration._allowUniversalAccessFromFileURLs = _settingsController.allowUniversalAccessFromFileURLs;

    return configuration;
}

- (WKWebViewConfiguration *)defaultConfigurationForcingSiteIsolation:(BOOL)forceSiteIsolation
{
    if (!forceSiteIsolation)
        return self.defaultConfiguration;

    WKWebViewConfiguration *configuration = self.defaultConfiguration;
    if (configuration.siteIsolationEnabled)
        return configuration;

    configuration = configuration.copy;
    configuration.preferences = configuration.preferences.copy;
    [configuration enableSiteIsolation];
    return configuration;
}

- (WKPreferences *)defaultPreferences
{
    return self.defaultConfiguration.preferences;
}

- (BrowserWindowController *)createBrowserWindowController:(id)sender
{
    BrowserWindowController *controller = nil;
    BOOL useWebKit2 = NO;
    BOOL makeEditable = NO;
    BOOL forcesSiteIsolation = NO;

    BOOL hasNSIntegerTag = NO;
    if ([sender respondsToSelector:@selector(tag)]) {
        Method tagMethod = class_getInstanceMethod([sender class], @selector(tag));
        char *tagReturnType = method_copyReturnType(tagMethod);
        if (!strcmp(tagReturnType, @encode(NSInteger)))
            hasNSIntegerTag = YES;
        free(tagReturnType);
    }

    if (!hasNSIntegerTag) {
        useWebKit2 = _settingsController.useWebKit2ByDefault;
        makeEditable = _settingsController.createEditorByDefault;
    } else {
        NSInteger senderTag = (NSInteger)[sender performSelector:@selector(tag)];
        useWebKit2 = senderTag == WebKit2NewWindowTag || senderTag == WebKit2NewEditorTag || senderTag == WebKit2NewSiteIsolationWindowTag;
        forcesSiteIsolation = senderTag == WebKit2NewSiteIsolationWindowTag;
        makeEditable = senderTag == WebKit1NewEditorTag || senderTag == WebKit2NewEditorTag;
    }

    if (!useWebKit2)
        controller = [[WK1BrowserWindowController alloc] initWithWindowNibName:@"BrowserWindow"];
    else
        controller = [[WK2BrowserWindowController alloc] initWithConfiguration:[self defaultConfigurationForcingSiteIsolation:forcesSiteIsolation]];

    if (makeEditable)
        controller.editable = YES;

    if (!controller)
        return nil;

    [_browserWindowControllers addObject:controller];

    return controller;
}

- (NSString *)targetURL
{
    NSString *url = sTargetURL;
    sTargetURL = nil;

    if (!url || [url isEqualToString:@""])
        url = _settingsController.defaultURL;

    return url;
}

- (IBAction)newWindow:(id)sender
{
    BrowserWindowController *controller = [self createBrowserWindowController:sender];
    if (!controller)
        return;

    [[controller window] makeKeyAndOrderFront:sender];
    [controller loadURLString:[self targetURL]];

    if (sOpenWebInspector)
        [controller showHideWebInspector:sender];
}

- (IBAction)newPrivateWindow:(id)sender
{
    WKWebViewConfiguration *privateConfiguraton = [self.defaultConfiguration copy];
    privateConfiguraton.websiteDataStore = [WKWebsiteDataStore nonPersistentDataStore];

    BrowserWindowController *controller = [[WK2BrowserWindowController alloc] initWithConfiguration:privateConfiguraton];

    [[controller window] makeKeyAndOrderFront:sender];
    [_browserWindowControllers addObject:controller];

    [controller loadURLString:[self targetURL]];

    if (sOpenWebInspector)
        [controller showHideWebInspector:sender];
}

- (IBAction)newEditorWindow:(id)sender
{
    BrowserWindowController *controller = [self createBrowserWindowController:sender];
    if (!controller)
        return;

    [[controller window] makeKeyAndOrderFront:sender];
    [controller loadHTMLString:@"<html><body></body></html>"];
}

- (IBAction)newTab:(id)sender
{
    NSWindow *keyWindow = [NSApp keyWindow];
    BrowserWindowController *currentController = nil;

    if ([keyWindow.delegate isKindOfClass:[BrowserWindowController class]])
        currentController = (BrowserWindowController *)keyWindow.delegate;

    if (!currentController) {
        // No current window, create a new window instead
        [self newWindow:sender];
        return;
    }

    // Create new controller matching current window's type (WK1 vs WK2)
    BrowserWindowController *newController = nil;
    if ([currentController isKindOfClass:[WK2BrowserWindowController class]]) {
        WK2BrowserWindowController *wk2Controller = (WK2BrowserWindowController *)currentController;
        // Copy configuration from current window (preserves private browsing, site isolation, etc.)
        WKWebViewConfiguration *config = [wk2Controller.webView.configuration copy];
        newController = [[WK2BrowserWindowController alloc] initWithConfiguration:config];
    } else
        newController = [[WK1BrowserWindowController alloc] initWithWindowNibName:@"BrowserWindow"];

    if (!newController)
        return;

    [_browserWindowControllers addObject:newController];

    // Add as tab to current window
    [keyWindow addTabbedWindow:[newController window] ordered:NSWindowAbove];
    [[newController window] makeKeyAndOrderFront:sender];
    [newController loadURLString:[self targetURL]];
}

- (void)didCreateBrowserWindowController:(BrowserWindowController *)controller
{
    [_browserWindowControllers addObject:controller];
}

- (void)browserWindowWillClose:(NSWindow *)window
{
    [_browserWindowControllers removeObject:window.windowController];
}

- (NSSet<BrowserWindowController *> *)browserWindowControllers
{
    return [_browserWindowControllers copy];
}

- (void)applicationDidFinishLaunching:(NSNotification *)aNotification
{
    WebHistory *webHistory = [[WebHistory alloc] init];
    [WebHistory setOptionalSharedHistory:webHistory];

    [self _updateNewWindowKeyEquivalents];

    if (self.isControlledByAutomation)
        [self _startAutomation];

    if (!_openNewWindowAtStartup)
        return;

    if (_settingsController.createEditorByDefault)
        [self newEditorWindow:self];
    else
        [self newWindow:self];
}

- (BrowserWindowController *)frontmostBrowserWindowController
{
    for (NSWindow* window in [NSApp windows]) {
        id delegate = [window delegate];

        if (![delegate isKindOfClass:[BrowserWindowController class]])
            continue;

        BrowserWindowController *controller = (BrowserWindowController *)delegate;
        assert([_browserWindowControllers containsObject:controller]);
        return controller;
    }

    return nil;
}

- (BOOL)application:(NSApplication *)theApplication openFile:(NSString *)filename
{
    BrowserWindowController *controller = [self createBrowserWindowController:nil];
    if (!controller)
        return NO;

    NSURL *url = [NSURL URLWithString:filename];
    if (!url || !url.scheme)
        url = [NSURL fileURLWithPath:filename];

    [controller.window makeKeyAndOrderFront:self];
    [controller loadURLString:url.absoluteString];

    if (sOpenWebInspector)
        [controller showHideWebInspector:nil];

    _openNewWindowAtStartup = false;
    return YES;
}

- (IBAction)openDocument:(id)sender
{
    BrowserWindowController *browserWindowController = [self frontmostBrowserWindowController];

    if (browserWindowController) {
        NSOpenPanel *openPanel = [NSOpenPanel openPanel];
        [openPanel beginSheetModalForWindow:browserWindowController.window completionHandler:^(NSInteger result) {
            if (result != NSModalResponseOK)
                return;

            NSURL *url = [openPanel.URLs objectAtIndex:0];
            [browserWindowController loadURLString:[url absoluteString]];

            if (sOpenWebInspector)
                [browserWindowController showHideWebInspector:sender];
        }];
        return;
    }

    NSOpenPanel *openPanel = [NSOpenPanel openPanel];
    [openPanel beginWithCompletionHandler:^(NSInteger result) {
        if (result != NSModalResponseOK)
            return;

        BrowserWindowController *controller = [self createBrowserWindowController:nil];
        [controller.window makeKeyAndOrderFront:self];

        NSURL *url = [openPanel.URLs objectAtIndex:0];
        [controller loadURLString:[url absoluteString]];

        if (sOpenWebInspector)
            [controller showHideWebInspector:sender];
    }];
}

- (void)didChangeSettings
{
    [self _updateNewWindowKeyEquivalents];

    // Let all of the BrowserWindowControllers know that a setting changed, so they can attempt to dynamically update.
    for (BrowserWindowController *browserWindowController in _browserWindowControllers)
        [browserWindowController didChangeSettings];
}

- (void)_updateNewWindowKeyEquivalents
{
    NSEventModifierFlags webKit1Flags = _settingsController.useWebKit2ByDefault ? NSEventModifierFlagOption : 0;
    NSEventModifierFlags webKit2Flags = _settingsController.useWebKit2ByDefault ? 0 : NSEventModifierFlagOption;
    NSEventModifierFlags siteIsolationWebKit2Flags = webKit2Flags | NSEventModifierFlagControl;

    NSString *normalWindowEquivalent = _settingsController.createEditorByDefault ? @"N" : @"n";
    NSString *editorEquivalent = _settingsController.createEditorByDefault ? @"n" : @"N";

    _newWebKit1WindowItem.keyEquivalentModifierMask = NSEventModifierFlagCommand | webKit1Flags;
    _newWebKit2WindowItem.keyEquivalentModifierMask = NSEventModifierFlagCommand | webKit2Flags;
    _newWebKit2SiteIsolateWindowItem.keyEquivalentModifierMask = NSEventModifierFlagCommand | siteIsolationWebKit2Flags;
    _newWebKit1EditorItem.keyEquivalentModifierMask = NSEventModifierFlagCommand | webKit1Flags;
    _newWebKit2EditorItem.keyEquivalentModifierMask = NSEventModifierFlagCommand | webKit2Flags;

    _newWebKit1WindowItem.keyEquivalent = normalWindowEquivalent;
    _newWebKit2WindowItem.keyEquivalent = normalWindowEquivalent;
    _newWebKit2SiteIsolateWindowItem.keyEquivalent = normalWindowEquivalent;
    _newWebKit1EditorItem.keyEquivalent = editorEquivalent;
    _newWebKit2EditorItem.keyEquivalent = editorEquivalent;
}

- (IBAction)showExtensionsManager:(id)sender
{
    [_extensionManagerWindowController showWindow:sender];
}

- (WKUserContentController *)userContentContoller
{
    return self.defaultConfiguration.userContentController;
}

- (IBAction)fetchDefaultStoreWebsiteData:(id)sender
{
    [[self persistentDataStore] fetchDataRecordsOfTypes:[WKWebsiteDataStore allWebsiteDataTypes] completionHandler:^(NSArray *websiteDataRecords) {
        NSLog(@"did fetch default store website data %@.", websiteDataRecords);
    }];
}

- (IBAction)fetchAndClearDefaultStoreWebsiteData:(id)sender
{
    [[self persistentDataStore] fetchDataRecordsOfTypes:[WKWebsiteDataStore allWebsiteDataTypes] completionHandler:^(NSArray *websiteDataRecords) {
        [[self persistentDataStore] removeDataOfTypes:[WKWebsiteDataStore allWebsiteDataTypes] forDataRecords:websiteDataRecords completionHandler:^{
            [[self persistentDataStore] fetchDataRecordsOfTypes:[WKWebsiteDataStore allWebsiteDataTypes] completionHandler:^(NSArray *websiteDataRecords) {
                NSLog(@"did clear default store website data, after clearing data is %@.", websiteDataRecords);
            }];
        }];
    }];
}

- (IBAction)clearDefaultStoreWebsiteData:(id)sender
{
    [[self persistentDataStore] removeDataOfTypes:[WKWebsiteDataStore allWebsiteDataTypes] modifiedSince:[NSDate distantPast] completionHandler:^{
        NSLog(@"Did clear default store website data.");
    }];
}

#pragma mark Automation

- (void)_startAutomation
{
    if (sAutomationFileDescriptor < 0) {
        NSLog(@"%@ needs a file descriptor.", kAutomationFileDescriptorArgumentString);
        _exit(EXIT_FAILURE);
    }

    // Exit when minidriver does, however it exits. macOS has no parent-death signal, so watch
    // the parent process. This runs off the main thread, so it works even if the main thread hangs.
    // A parent process ID of 1 means that minidriver has exited already, and launchd adopted
    // MiniBrowser.
    pid_t parentProcessID = getppid();
    if (parentProcessID == 1)
        _exit(EXIT_SUCCESS);
    static dispatch_source_t parentExitSource;
    parentExitSource = dispatch_source_create(DISPATCH_SOURCE_TYPE_PROC, parentProcessID, DISPATCH_PROC_EXIT, dispatch_get_global_queue(QOS_CLASS_USER_INITIATED, 0));
    dispatch_source_set_event_handler(parentExitSource, ^{
        _exit(EXIT_SUCCESS);
    });
    dispatch_resume(parentExitSource);
    // The parent may have exited before the source was installed.
    if (getppid() != parentProcessID)
        _exit(EXIT_SUCCESS);

    // App Nap can throttle an app that the system doesn't consider active once other windows cover all of its windows.
    // Under automation, MiniBrowser only acts as the active app inside AppKit (see BrowserApplication).
    _automationActivity = [[NSProcessInfo processInfo] beginActivityWithOptions:NSActivityUserInitiatedAllowingIdleSystemSleep reason:@"MiniBrowser is controlled by automation"];

    // Launching from the app that the user works in made this one active. Give that back, before there are windows to
    // lose their key state.
    if (sStayBehindOtherApps)
        [NSApp deactivate];

    _automationConnection = [[AutomationConnection alloc] initWithFileDescriptor:sAutomationFileDescriptor delegate:self];
    if (!_automationConnection) {
        NSLog(@"Failed to open the automation connection on file descriptor %d.", sAutomationFileDescriptor);
        _exit(EXIT_FAILURE);
    }
    [_automationConnection open];
}

- (_WKAutomationSession *)automationConnection:(AutomationConnection *)connection createSessionWithIdentifier:(NSString *)identifier configuration:(_WKAutomationSessionConfiguration *)configuration
{
    _automationSession = [[_WKAutomationSession alloc] initWithConfiguration:configuration];
    _automationSession.sessionIdentifier = identifier;
    _automationSession.delegate = self;
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wdeprecated-declarations"
    [self.defaultConfiguration.processPool _setAutomationSession:_automationSession];
#pragma clang diagnostic pop
    return _automationSession;
}

- (BOOL)automationAcceptsInsecureCertificates
{
    return _automationSession.configuration.acceptInsecureCertificates;
}

- (NSString *)browserNameForAutomationConnection:(AutomationConnection *)connection
{
    return @"MiniBrowser";
}

- (NSString *)browserVersionForAutomationConnection:(AutomationConnection *)connection
{
    return [[NSBundle mainBundle] objectForInfoDictionaryKey:@"CFBundleShortVersionString"] ?: @"";
}

- (void)automationConnectionDidClose:(AutomationConnection *)connection
{
    // minidriver ended the session, or went away.
    [NSApp terminate:nil];
}

- (void)_automationSessionDidDisconnectFromRemote:(_WKAutomationSession *)automationSession
{
    if (@available(macOS 15.4, *)) {
        for (WKWebExtensionContext *context in _automationWebExtensionContexts.allValues)
            [_automationWebExtensionController unloadExtensionContext:context error:nil];
        [_automationWebExtensionContexts removeAllObjects];
    }

    // The session ended, for example on Delete Session. minidriver launches a MiniBrowser for each
    // session, and learns that the session ended when the connection closes.
    [NSApp terminate:nil];
}

- (NSWindow *)_frontmostAutomationWindow
{
    for (NSWindow *window in [NSApp orderedWindows]) {
        if (![window.delegate isKindOfClass:[WK2BrowserWindowController class]])
            continue;
        if (((WK2BrowserWindowController *)window.delegate).webView.configuration._isControlledByAutomation)
            return window;
    }
    return nil;
}

- (void)_automationSession:(_WKAutomationSession *)automationSession requestNewWebViewWithOptions:(_WKAutomationSessionBrowsingContextOptions)options completionHandler:(void (^)(WKWebView *))completionHandler
{
    WKWebViewConfiguration *configuration = [self.defaultConfiguration copy];
    configuration._controlledByAutomation = YES;

    // Not at launch, when the app that launched MiniBrowser made it active: by now, AppKit has checked with the system.
    static dispatch_once_t onceToken;
    dispatch_once(&onceToken, ^{
        if (!NSApp.isActive)
            NSLog(@"MiniBrowser isn't acting as the active app, so its pages will miss clicks, mouse moves and menu key equivalents from automation. Check -[BrowserApplication _isActiveApp].");
    });

    WK2BrowserWindowController *controller = [[WK2BrowserWindowController alloc] initWithConfiguration:configuration];
    [self didCreateBrowserWindowController:controller];

    // This is what Safari does under WebDriver. A new tab opens in the frontmost automation window,
    // unless that's a popup window, which can't have tabs. The tab isn't selected, so the page in the
    // selected tab stays visible. A new window comes in front of the other MiniBrowser windows and
    // becomes key. MiniBrowser doesn't activate: it acts as the active app already (see BrowserApplication).
    NSWindow *frontmostWindow = [self _frontmostAutomationWindow];
    if ((options & _WKAutomationSessionBrowsingContextOptionsPreferNewTab) && frontmostWindow && frontmostWindow.tabbingMode != NSWindowTabbingModeDisallowed) {
        NSWindowTabGroup *tabGroup = frontmostWindow.tabGroup;
        NSWindow *selectedWindow = tabGroup.selectedWindow;
        [tabGroup addWindow:controller.window];
        tabGroup.selectedWindow = selectedWindow;
    } else
        [controller.window makeKeyAndOrderFront:nil];
    [controller hideWebViewWhenTabIsInBackground];
    completionHandler(controller.webView);
}

- (_WKAutomationSessionBrowsingContextPresentation)_automationSession:(_WKAutomationSession *)automationSession currentPresentationForWebView:(WKWebView *)webView
{
    return webView.window.tabGroup.windows.count > 1 ? _WKAutomationSessionBrowsingContextPresentationTab : _WKAutomationSessionBrowsingContextPresentationWindow;
}

- (WK2BrowserWindowController *)_controllerForAutomationWebView:(WKWebView *)webView
{
    id controller = webView.UIDelegate;
    return [controller isKindOfClass:[WK2BrowserWindowController class]] ? controller : nil;
}

- (_WKAutomationSessionJavaScriptDialogType)_automationSession:(_WKAutomationSession *)automationSession typeOfCurrentJavaScriptDialogForWebView:(WKWebView *)webView
{
    WK2BrowserWindowController *controller = [self _controllerForAutomationWebView:webView];
    return controller ? controller.automationDialogType : _WKAutomationSessionJavaScriptDialogTypeNone;
}

- (BOOL)_automationSession:(_WKAutomationSession *)automationSession isShowingJavaScriptDialogForWebView:(WKWebView *)webView
{
    return [self _automationSession:automationSession typeOfCurrentJavaScriptDialogForWebView:webView] != _WKAutomationSessionJavaScriptDialogTypeNone;
}

- (NSString *)_automationSession:(_WKAutomationSession *)automationSession messageOfCurrentJavaScriptDialogForWebView:(WKWebView *)webView
{
    return [self _controllerForAutomationWebView:webView].automationDialogMessage;
}

- (NSString *)_automationSession:(_WKAutomationSession *)automationSession defaultTextOfCurrentJavaScriptDialogForWebView:(WKWebView *)webView
{
    return [self _controllerForAutomationWebView:webView].automationDialogDefaultText;
}

- (NSString *)_automationSession:(_WKAutomationSession *)automationSession userInputOfCurrentJavaScriptDialogForWebView:(WKWebView *)webView
{
    return [self _controllerForAutomationWebView:webView].automationDialogUserInput;
}

- (void)_automationSession:(_WKAutomationSession *)automationSession setUserInput:(NSString *)value forCurrentJavaScriptDialogForWebView:(WKWebView *)webView
{
    [self _controllerForAutomationWebView:webView].automationDialogUserInput = value;
}

- (void)_automationSession:(_WKAutomationSession *)automationSession acceptCurrentJavaScriptDialogForWebView:(WKWebView *)webView
{
    [[self _controllerForAutomationWebView:webView] completeAutomationDialogAccepting:YES];
}

- (void)_automationSession:(_WKAutomationSession *)automationSession dismissCurrentJavaScriptDialogForWebView:(WKWebView *)webView
{
    [[self _controllerForAutomationWebView:webView] completeAutomationDialogAccepting:NO];
}

- (void)_automationSession:(_WKAutomationSession *)automationSession requestSwitchToWebView:(WKWebView *)webView completionHandler:(void (^)(void))completionHandler
{
    // Like Safari, select the web view's tab, and bring its window to the front.
    NSWindow *window = webView.window;
    window.tabGroup.selectedWindow = window;
    [window makeKeyAndOrderFront:nil];
    completionHandler();
}

- (void)_waitForNotification:(NSNotificationName)name ofWindow:(NSWindow *)window until:(BOOL (^)(void))condition completionHandler:(void (^)(void))completionHandler
{
    if (condition()) {
        completionHandler();
        return;
    }

    __block BOOL done = NO;
    __block id observer = nil;
    void (^finish)(void) = ^{
        done = YES;
        [[NSNotificationCenter defaultCenter] removeObserver:observer];
        observer = nil;
        completionHandler();
    };

    observer = [[NSNotificationCenter defaultCenter] addObserverForName:name object:window queue:nil usingBlock:^(NSNotification *notification) {
        if (!done && condition())
            finish();
    }];

    dispatch_after(dispatch_time(DISPATCH_TIME_NOW, (int64_t)(windowStateChangeTimeout * NSEC_PER_SEC)), dispatch_get_main_queue(), ^{
        if (done)
            return;
        NSLog(@"Timed out waiting for %@ of window %@, reporting success anyway.", name, window);
        finish();
    });
}

- (void)_automationSession:(_WKAutomationSession *)automationSession requestHideWindowOfWebView:(WKWebView *)webView completionHandler:(void (^)(void))completionHandler
{
    NSWindow *window = webView.window;
    if (!window || window.isMiniaturized) {
        completionHandler();
        return;
    }

    // To WebDriver, a minimized window isn't maximized, but AppKit keeps the frame of a zoomed window when minimizing it.
    if (window.isZoomed)
        [window zoom:nil];

    [self _waitForNotification:NSWindowDidMiniaturizeNotification ofWindow:window until:^{
        return window.isMiniaturized;
    } completionHandler:completionHandler];
    [window miniaturize:nil];
}

- (void)_automationSession:(_WKAutomationSession *)automationSession requestRestoreWindowOfWebView:(WKWebView *)webView completionHandler:(void (^)(void))completionHandler
{
    NSWindow *window = webView.window;
    if (!window || !window.isMiniaturized) {
        completionHandler();
        return;
    }

    [self _waitForNotification:NSWindowDidDeminiaturizeNotification ofWindow:window until:^{
        return (BOOL)!window.isMiniaturized;
    } completionHandler:completionHandler];
    [window deminiaturize:nil];
}

- (void)_automationSession:(_WKAutomationSession *)automationSession requestMaximizeWindowOfWebView:(WKWebView *)webView completionHandler:(void (^)(void))completionHandler
{
    NSWindow *window = webView.window;
    if (!window) {
        completionHandler();
        return;
    }

    if (!window.isZoomed)
        [window zoom:nil];
    [self _waitForFrameOfWindowToSettle:window completionHandler:completionHandler];
}

- (void)_automationSession:(_WKAutomationSession *)automationSession loadWebExtensionWithOptions:(_WKAutomationSessionWebExtensionResourceOptions)options resource:(NSString *)resource completionHandler:(void (^)(NSString *))completionHandler API_AVAILABLE(macos(15.4))
{
    if (!resource.length) {
        completionHandler((NSString * _Nonnull)nil);
        return;
    }

    // Ensure _automationWebExtensionController is initialized even before any WebView is opened.
    (void)self.defaultConfiguration;
    if (!_automationWebExtensionController) {
        completionHandler((NSString * _Nonnull)nil);
        return;
    }

    NSURL *resourceURL = nil;
    NSURL *temporaryArchiveURL = nil;

    switch (options) {
    case _WKAutomationSessionWebExtensionResourceOptionsPath: {
        BOOL isDirectory = NO;
        if (![NSFileManager.defaultManager fileExistsAtPath:resource isDirectory:&isDirectory] || !isDirectory) {
            completionHandler((NSString * _Nonnull)nil);
            return;
        }
        resourceURL = [NSURL fileURLWithPath:resource isDirectory:YES];
        break;
    }
    case _WKAutomationSessionWebExtensionResourceOptionsArchivePath: {
        BOOL isDirectory = NO;
        if (![NSFileManager.defaultManager fileExistsAtPath:resource isDirectory:&isDirectory] || isDirectory) {
            completionHandler((NSString * _Nonnull)nil);
            return;
        }
        resourceURL = [NSURL fileURLWithPath:resource isDirectory:NO];
        break;
    }
    case _WKAutomationSessionWebExtensionResourceOptionsBase64: {
        NSData *archiveData = [[NSData alloc] initWithBase64EncodedString:resource options:NSDataBase64DecodingIgnoreUnknownCharacters];
        if (!archiveData.length) {
            completionHandler((NSString * _Nonnull)nil);
            return;
        }
        NSString *temporaryFileName = [NSString stringWithFormat:@"MiniBrowserWebExtension-%@.zip", NSUUID.UUID.UUIDString];
        temporaryArchiveURL = [NSURL fileURLWithPath:[NSTemporaryDirectory() stringByAppendingPathComponent:temporaryFileName] isDirectory:NO];
        if (![archiveData writeToURL:temporaryArchiveURL options:NSDataWritingAtomic error:nil]) {
            completionHandler((NSString * _Nonnull)nil);
            return;
        }
        resourceURL = temporaryArchiveURL;
        break;
    }
    }

    [WKWebExtension extensionWithResourceBaseURL:resourceURL completionHandler:^(WKWebExtension *extension, NSError *error) {
        if (temporaryArchiveURL)
            [NSFileManager.defaultManager removeItemAtURL:temporaryArchiveURL error:nil];

        if (!extension || error || extension.manifestVersion < 2) {
            completionHandler((NSString * _Nonnull)nil);
            return;
        }

        WKWebExtensionContext *context = [WKWebExtensionContext contextForExtension:extension];
        context.hasAccessToPrivateData = YES;
        for (WKWebExtensionPermission permission in extension.requestedPermissions)
            [context setPermissionStatus:WKWebExtensionContextPermissionStatusGrantedExplicitly forPermission:permission];
        for (WKWebExtensionMatchPattern *pattern in extension.allRequestedMatchPatterns)
            [context setPermissionStatus:WKWebExtensionContextPermissionStatusGrantedExplicitly forMatchPattern:pattern];

        NSError *loadError = nil;
        if (![self->_automationWebExtensionController loadExtensionContext:context error:&loadError] || loadError) {
            completionHandler((NSString * _Nonnull)nil);
            return;
        }

        self->_automationWebExtensionContexts[context.uniqueIdentifier] = context;
        completionHandler(context.uniqueIdentifier);
    }];
}

- (void)_automationSession:(_WKAutomationSession *)automationSession unloadWebExtensionWithIdentifier:(NSString *)identifier completionHandler:(void (^)(BOOL))completionHandler API_AVAILABLE(macos(15.4))
{
    WKWebExtensionContext *context = _automationWebExtensionContexts[identifier];
    if (!context) {
        completionHandler(NO);
        return;
    }

    NSError *unloadError = nil;
    BOOL unloaded = [_automationWebExtensionController unloadExtensionContext:context error:&unloadError];
    if (unloaded)
        [_automationWebExtensionContexts removeObjectForKey:identifier];
    completionHandler(unloaded);
}

- (nullable WKWebExtensionContext *)_automationSession:(_WKAutomationSession *)automationSession webExtensionContextForIdentifier:(NSString *)identifier API_AVAILABLE(macos(15.4))
{
    return _automationWebExtensionContexts[identifier];
}

- (void)_waitForFrameOfWindowToSettle:(NSWindow *)window completionHandler:(void (^)(void))completionHandler
{
    __block NSRect lastFrame = window.frame;
    __block NSRect lastVisibleFrame = window.screen.visibleFrame;
    __block NSUInteger unchangedPolls = 0;
    __block NSUInteger polls = 0;
    [NSTimer scheduledTimerWithTimeInterval:windowFramePollInterval repeats:YES block:^(NSTimer *timer) {
        polls++;
        NSRect frame = window.frame;
        NSRect visibleFrame = window.screen.visibleFrame;
        if (NSEqualRects(frame, lastFrame) && NSEqualRects(visibleFrame, lastVisibleFrame))
            unchangedPolls++;
        else {
            unchangedPolls = 0;
            lastFrame = frame;
            lastVisibleFrame = visibleFrame;
        }

        BOOL settled = unchangedPolls * windowFramePollInterval >= windowFrameSettleTime;
        if (!settled && polls * windowFramePollInterval < windowStateChangeTimeout)
            return;
        if (!settled)
            NSLog(@"Timed out waiting for the frame of window %@ to settle, reporting success anyway.", window);
        [timer invalidate];
        completionHandler();
    }];
}

@end
