/*
 * Copyright (C) 2022-2024 Apple Inc. All rights reserved.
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

#if !__has_feature(objc_arc)
#error This file requires ARC. Add the "-fobjc-arc" compiler flag for this file.
#endif

#import "config.h"

#if ENABLE(WK_WEB_EXTENSIONS)

#import "Helpers/cocoa/SiteIsolationTestUtilities.h"
#import "Helpers/cocoa/TestWebExtensionsDelegate.h"
#import "Helpers/cocoa/WebExtensionUtilities.h"
#import "InstanceMethodSwizzler.h"
#import <WebKit/WKPreferencesPrivate.h>
#import <WebKit/WKWebExtensionTabConfiguration.h>
#import <WebKit/WKWebExtensionWindowConfiguration.h>
#import <WebKit/WKWebViewConfigurationPrivate.h>
#import <WebKit/WKWebViewPrivate.h>
#import <WebKit/WKWebpagePreferencesPrivate.h>
#import <WebKit/_WKFeature.h>
#import <wtf/cocoa/TypeCastsCocoa.h>
#import <wtf/darwin/DispatchExtras.h>

#if PLATFORM(MAC)
static NSEvent *overriddenCurrentEvent;

static NSEvent *currentEventOverride(id, SEL)
{
    return overriddenCurrentEvent;
}
#endif

@interface TestWebExtensionManager () <WKWebExtensionControllerDelegatePrivate>
- (id)_takeTestMessage:(NSString *)message;
- (void)_recordFailureWithMessage:(NSString *)message sourceURL:(NSString *)sourceURL lineNumber:(unsigned)lineNumber;
- (nullable NSError *)_collectedFailuresError;
@end

namespace TestWebKitAPI::Util {

static bool shouldEnableSiteIsolationForWebExtensionsTest = false;

} // namespace TestWebKitAPI::Util

static NSError *managerError(NSString *description)
{
    return [NSError errorWithDomain:@"TestWebExtensionManager" code:1 userInfo:@{ NSLocalizedDescriptionKey: description }];
}

@implementation WKWebExtensionMatchPattern (TestWebKitAPIExtras)

+ (instancetype)testCachedPatternWithString:(NSString *)string
{
    return [self matchPatternWithString:string];
}

+ (instancetype)testCachedPatternWithScheme:(NSString *)scheme host:(NSString *)host path:(NSString *)path
{
    return [self matchPatternWithScheme:scheme host:host path:path];
}

@end

NSExceptionName testExceptionRaisedBySettingValue(id object, NSString *key, id value)
{
    @try {
        [object setValue:value forKey:key];
    } @catch (NSException *exception) {
        return exception.name;
    }

    return nil;
}

@implementation TestWebExtensionManager {
    bool _done;
    bool _receivedMessage;
    bool _runningTestFromQueue;
    NSString *_lastAssertionFailureMessage;
    NSMutableDictionary *_messages;
    NSMutableArray<TestWebExtensionWindow *> *_windows;
    void (^_doneHandler)(NSError *);
    NSMutableArray<NSString *> *_collectedFailures;
    NSString *_pendingTestMessage;
    void (^_pendingTestMessageHandler)(id, NSError *);
}

+ (BOOL)shouldEnableSiteIsolation
{
    return TestWebKitAPI::Util::shouldEnableSiteIsolationForWebExtensionsTest;
}

+ (void)setShouldEnableSiteIsolation:(BOOL)shouldEnableSiteIsolation
{
    TestWebKitAPI::Util::shouldEnableSiteIsolationForWebExtensionsTest = shouldEnableSiteIsolation;
}

- (instancetype)initForExtension:(WKWebExtension *)extension
{
    return [self initForExtension:extension extensionControllerConfiguration:nil];
}

- (instancetype)initWithManifest:(NSDictionary<NSString *, id> *)manifest resources:(NSDictionary<NSString *, id> *)resources
{
    return [self initWithManifest:manifest resources:resources extensionControllerConfiguration:nil usesEnhancedSecurity:NO];
}

- (instancetype)initWithManifest:(NSDictionary<NSString *, id> *)manifest resources:(NSDictionary<NSString *, id> *)resources extensionControllerConfiguration:(WKWebExtensionControllerConfiguration *)configuration usesEnhancedSecurity:(BOOL)usesEnhancedSecurity
{
    RetainPtr extension = adoptNS([[WKWebExtension alloc] _initWithManifestDictionary:manifest resources:resources]);
    return [self initForExtension:extension.get() extensionControllerConfiguration:configuration usesEnhancedSecurity:usesEnhancedSecurity];
}

- (instancetype)initForExtension:(WKWebExtension *)extension extensionControllerConfiguration:(WKWebExtensionControllerConfiguration *)configuration
{
    return [self initForExtension:extension extensionControllerConfiguration:configuration usesEnhancedSecurity:NO];
}

- (instancetype)initForExtension:(WKWebExtension *)extension extensionControllerConfiguration:(WKWebExtensionControllerConfiguration *)configuration usesEnhancedSecurity:(BOOL)usesEnhancedSecurity
{
    if (!(self = [super init]))
        return nil;

    if (!configuration)
        configuration = WKWebExtensionControllerConfiguration.nonPersistentConfiguration;

    TestWebKitAPI::setFeatureEnabled(configuration.webViewConfiguration, @"SiteIsolationEnabled", TestWebKitAPI::Util::shouldEnableSiteIsolationForWebExtensionsTest);

    _extension = extension;
    _context = [[WKWebExtensionContext alloc] initForExtension:extension];
    _controller = [[WKWebExtensionController alloc] initWithConfiguration:configuration];

    // Grant all requested API permissions.
    for (WKWebExtensionPermission permission in _extension.requestedPermissions)
        [_context setPermissionStatus:WKWebExtensionContextPermissionStatusGrantedExplicitly forPermission:permission];

    _controller._testingMode = YES;

    // This should always be self. If you need the delegate, use the controllerDelegate property.
    // Delegate method calls will be forwarded to the controllerDelegate.
    _controller.delegate = self;

    _internalDelegate = [[TestWebExtensionsDelegate alloc] init];

    auto *window = [[TestWebExtensionWindow alloc] initWithExtensionController:_controller usesPrivateBrowsing:NO usesEnhancedSecurity:usesEnhancedSecurity];
    auto *windows = [NSMutableArray arrayWithObject:window];

    _internalDelegate.openWindows = ^NSArray<id<WKWebExtensionWindow>> *(WKWebExtensionContext *) {
        return [windows copy];
    };

    _internalDelegate.focusedWindow = ^id<WKWebExtensionWindow>(WKWebExtensionContext *) {
        return window;
    };

#if PLATFORM(MAC)
    __weak TestWebExtensionManager *weakSelf = self;

    _internalDelegate.openNewWindow = ^(WKWebExtensionWindowConfiguration *configuration, WKWebExtensionContext *context, void (^completionHandler)(id<WKWebExtensionWindow>, NSError *)) {
        auto *newWindow = [weakSelf openNewWindowUsingPrivateBrowsing:configuration.shouldBePrivate];

        newWindow.windowType = configuration.windowType;
        newWindow.windowState = configuration.windowState;

        CGRect currentFrame = newWindow.frame;
        CGRect desiredFrame = configuration.frame;

        if (std::isnan(desiredFrame.size.width))
            desiredFrame.size.width = currentFrame.size.width;

        if (std::isnan(desiredFrame.size.height))
            desiredFrame.size.height = currentFrame.size.height;

        if (std::isnan(desiredFrame.origin.x))
            desiredFrame.origin.x = currentFrame.origin.x;

        CGRect screenFrame = newWindow.screenFrame;
        CGFloat screenTop = screenFrame.size.height + screenFrame.origin.y;
        if (std::isnan(desiredFrame.origin.y)) {
            // Calculate the current top to keep the top-left corner of the window at the same position if the height changed.
            CGFloat currentTop = screenTop - currentFrame.size.height - currentFrame.origin.y;
            desiredFrame.origin.y = screenTop - desiredFrame.size.height - currentTop;
        }

        newWindow.frame = desiredFrame;

        bool isFirstURL = true;
        for (NSURL *url in configuration.tabURLs) {
            auto *targetTab = isFirstURL ? newWindow.tabs.firstObject : [newWindow openNewTab];
            [targetTab changeWebViewIfNeededForURL:url forExtensionContext:context];
            [targetTab.webView loadRequest:[NSURLRequest requestWithURL:url]];
            isFirstURL = false;
        }

        completionHandler(newWindow, nil);
    };
#endif // PLATFORM(MAC)

    _internalDelegate.openNewTab = ^(WKWebExtensionTabConfiguration *configuration, WKWebExtensionContext *context, void (^completionHandler)(id<WKWebExtensionTab>, NSError *)) {
        auto *desiredWindow = dynamic_objc_cast<TestWebExtensionWindow>(configuration.window) ?: window;
        auto *newTab = [desiredWindow openNewTabAtIndex:configuration.index];

        if (configuration.url) {
            [newTab changeWebViewIfNeededForURL:configuration.url forExtensionContext:context];
            [newTab.webView loadRequest:[NSURLRequest requestWithURL:configuration.url]];
        }

        newTab.parentTab = configuration.parentTab;
        newTab.pinned = configuration.shouldBePinned;
        newTab.muted = configuration.shouldBeMuted;
        newTab.showingReaderMode = configuration.shouldReaderModeBeActive;
        newTab.selected = configuration.shouldAddToSelection;

        if (configuration.shouldBeActive)
            desiredWindow.activeTab = newTab;

        completionHandler(newTab, nil);
    };

    _windows = windows;
    _defaultWindow = window;
    _defaultTab = window.tabs.firstObject;
    _controllerDelegate = _internalDelegate;
    _testsAdded = [NSArray array];
    _testsStarted = [NSArray array];
    _testResults = [NSDictionary dictionary];

    return self;
}

- (void)dealloc
{
    [self unload];
}

- (BOOL)respondsToSelector:(SEL)selector
{
    return [_controllerDelegate respondsToSelector:selector] || [super respondsToSelector:selector];
}

- (id)forwardingTargetForSelector:(SEL)selector
{
    return [_controllerDelegate respondsToSelector:selector] ? _controllerDelegate : [super forwardingTargetForSelector:selector];
}

- (TestWebExtensionWindow *)openNewWindow
{
    return [self openNewWindowUsingPrivateBrowsing:NO];
}

- (TestWebExtensionWindow *)openNewWindowUsingPrivateBrowsing:(BOOL)usesPrivateBrowsing
{
    auto *newWindow = [[TestWebExtensionWindow alloc] initWithExtensionController:_controller usesPrivateBrowsing:usesPrivateBrowsing];

    __weak TestWebExtensionManager *weakSelf = self;
    __weak TestWebExtensionWindow *weakWindow = newWindow;

    newWindow.didFocus = ^{
        [weakSelf focusWindow:weakWindow];
    };

    newWindow.didClose = ^{
        [weakSelf closeWindow:weakWindow];
    };

    [_windows addObject:newWindow];
    [_controller didOpenWindow:newWindow];

    return newWindow;
}

- (void)focusWindow:(TestWebExtensionWindow *)window
{
    if (window) {
        [_windows removeObject:window];
        [_windows insertObject:window atIndex:0];
    }

    [_controller didFocusWindow:window];
}

- (void)closeWindow:(TestWebExtensionWindow *)window
{
    for (TestWebExtensionTab *tab in window.tabs)
        [window closeTab:tab windowIsClosing:YES];

    [_windows removeObject:window];
    _defaultWindow = _windows.firstObject;

    [_controller didCloseWindow:window];
    [_controller didFocusWindow:_defaultWindow];
}

- (void)sendTestMessage:(NSString *)message
{
    [self sendTestMessage:message withArgument:nil];
}

- (void)sendTestMessage:(NSString *)message withArgument:(id)argument
{
    [_context _sendTestMessage:message withArgument:argument];
}

- (void)sendTestStartedWithArgument:(id)argument
{
    [_context _sendTestStartedWithArgument:argument];
}

- (void)sendTestFinishedWithArgument:(id)argument
{
    [_context _sendTestFinishedWithArgument:argument];
}

- (NSArray<TestWebExtensionWindow *> *)windows
{
    // Copied so that a caller enumerating the result can open or close windows while it does.
    return [_windows copy];
}

- (void)load
{
    NSError *error;
    if ([_controller loadExtensionContext:_context error:&error] && !error)
        return;

    [self _recordFailureWithMessage:error.description ?: @"Failed to load the extension context." sourceURL:@(__FILE__) lineNumber:__LINE__];
}

- (void)unload
{
    NSError *error;
    if ([_controller unloadExtensionContext:_context error:&error] && !error)
        return;

    [self _recordFailureWithMessage:error.description ?: @"Failed to unload the extension context." sourceURL:@(__FILE__) lineNumber:__LINE__];
}

- (void)run
{
    _done = false;

    TestWebKitAPI::Util::run(&_done);
}

- (id)runUntilTestMessage:(NSString *)message
{
    if (id result = [self _takeTestMessage:message])
        return result;

    while (true) {
        _receivedMessage = false;

        TestWebKitAPI::Util::run(&_receivedMessage);

        if (id result = [self _takeTestMessage:message])
            return result;
    }
}

- (void)runWithCompletionHandler:(void (^)(NSError *))completionHandler
{
    if (_done) {
        _done = false;
        completionHandler([self _collectedFailuresError]);
        return;
    }

    _doneHandler = [completionHandler copy];
}

- (void)waitForTestMessage:(NSString *)message completionHandler:(void (^)(id, NSError *))completionHandler
{
    if (id argument = [self _takeTestMessage:message]) {
        completionHandler(argument, [self _collectedFailuresError]);
        return;
    }

    _pendingTestMessage = [message copy];
    _pendingTestMessageHandler = [completionHandler copy];
}

- (void)loadAndRunWithCompletionHandler:(void (^)(NSError *))completionHandler
{
    [self load];

    if (NSError *error = [self _collectedFailuresError]) {
        completionHandler(error);
        return;
    }

    [self runWithCompletionHandler:completionHandler];
}

#if PLATFORM(MAC)
- (void)performActionForTab:(id<WKWebExtensionTab>)tab withCurrentEvent:(NSEvent *)event
{
    overriddenCurrentEvent = event;
    InstanceMethodSwizzler swizzler(NSApplication.class, @selector(currentEvent), reinterpret_cast<IMP>(currentEventOverride));

    [_context performActionForTab:tab];

    overriddenCurrentEvent = nil;
}
#endif

- (void)waitForContextErrorWithCompletionHandler:(void (^)(NSError *))completionHandler
{
    if (_context.errors.count) {
        completionHandler([self _collectedFailuresError]);
        return;
    }

    __block void (^handler)(NSError *) = [completionHandler copy];
    __block id observer;
    __weak TestWebExtensionManager *weakSelf = self;

    auto finish = ^{
        if (!handler)
            return;

        [NSNotificationCenter.defaultCenter removeObserver:observer];
        observer = nil;

        auto completionHandler = handler;
        handler = nil;
        completionHandler([weakSelf _collectedFailuresError]);
    };

    observer = [NSNotificationCenter.defaultCenter addObserverForName:WKWebExtensionContextErrorsDidUpdateNotification object:_context queue:nil usingBlock:^(NSNotification *) {
        finish();
    }];

    // Stop waiting after 5 seconds, so that a test whose error never arrives fails its own expectations instead of hanging.
    dispatch_after(dispatch_time(DISPATCH_TIME_NOW, (int64_t)(5 * NSEC_PER_SEC)), mainDispatchQueueSingleton(), finish);
}

- (id)_takeTestMessage:(NSString *)message
{
    NSMutableArray *messagesArray = _messages[message];
    if (!messagesArray.count)
        return nil;

    id argument = messagesArray.firstObject;
    [messagesArray removeObjectAtIndex:0];

    return argument;
}

- (void)loadAndRun
{
    [self load];
    [self run];
}

- (void)done
{
    // Hand the completion to whoever is waiting for it. With nobody waiting, latch it instead, so
    // that a -runWithCompletionHandler: that arrives afterwards does not wait for a second one.
    if (auto handler = _doneHandler) {
        _doneHandler = nil;
        handler([self _collectedFailuresError]);
        return;
    }

    if (auto handler = _pendingTestMessageHandler) {
        auto *message = _pendingTestMessage;
        _pendingTestMessageHandler = nil;
        _pendingTestMessage = nil;

        handler(nil, [self _collectedFailuresError] ?: managerError([NSString stringWithFormat:@"The extension finished without sending the test message \"%@\".", message]));
        return;
    }

    _done = true;
}

- (void)_recordFailureWithMessage:(NSString *)message sourceURL:(NSString *)sourceURL lineNumber:(unsigned)lineNumber
{
    if (_collectsFailures) {
        if (!_collectedFailures)
            _collectedFailures = [NSMutableArray array];

        [_collectedFailures addObject:[NSString stringWithFormat:@"%@\n  at %@:%u", message, sourceURL, lineNumber]];
        return;
    }

    ::testing::internal::AssertHelper(::testing::TestPartResult::kNonFatalFailure, sourceURL.UTF8String, lineNumber, message.UTF8String) = ::testing::Message();
}

- (NSError *)_collectedFailuresError
{
    if (!_collectedFailures.count)
        return nil;

    auto *description = [_collectedFailures componentsJoinedByString:@"\n"];
    [_collectedFailures removeAllObjects];

    return managerError(description);
}

- (BOOL)checkCollectedFailuresWithError:(NSError **)error
{
    NSError *failure = [self _collectedFailuresError];
    if (!failure)
        return YES;

    if (error)
        *error = failure;

    return NO;
}

- (void)_webExtensionController:(WKWebExtensionController *)controller recordTestAssertionResult:(BOOL)result withMessage:(NSString *)message andSourceURL:(NSString *)sourceURL lineNumber:(unsigned)lineNumber
{
    if (result || _runningTestFromQueue)
        return;

    _lastAssertionFailureMessage = [message copy] ?: @"";

    if (!message.length)
        message = @"Assertion failed with no message.";

    [self _recordFailureWithMessage:message sourceURL:sourceURL lineNumber:lineNumber];
}

- (void)_webExtensionController:(WKWebExtensionController *)controller recordTestEqualityResult:(BOOL)result expectedValue:(NSString *)expectedValue actualValue:(NSString *)actualValue withMessage:(NSString *)message andSourceURL:(NSString *)sourceURL lineNumber:(unsigned)lineNumber
{
    if (result || _runningTestFromQueue)
        return;

    _lastAssertionFailureMessage = [message copy] ?: @"";

    if (!message.length)
        message = @"Expected equality of these values";

    if (_collectsFailures) {
        [self _recordFailureWithMessage:[NSString stringWithFormat:@"%@:\n  Actual: %@\nExpected: %@", message, actualValue, expectedValue] sourceURL:sourceURL lineNumber:lineNumber];
        return;
    }

    ::testing::internal::AssertHelper(::testing::TestPartResult::kNonFatalFailure, sourceURL.UTF8String, lineNumber, "") = ::testing::Message()
        << message.UTF8String << ":\n"
        << "  Actual: " << actualValue.UTF8String << "\n"
        << "Expected: " << expectedValue.UTF8String;
}

- (void)_webExtensionController:(WKWebExtensionController *)controller logTestMessage:(NSString *)message andSourceURL:(NSString *)sourceURL lineNumber:(unsigned)lineNumber
{
    printf("\n%s:%u\n%s\n\n", sourceURL.UTF8String, lineNumber, message.UTF8String);
}

- (void)_webExtensionController:(WKWebExtensionController *)controller receivedTestMessage:(NSString *)message withArgument:(id)argument andSourceURL:(NSString *)sourceURL lineNumber:(unsigned)lineNumber
{
    _receivedMessage = true;

    if (!_messages)
        _messages = [NSMutableDictionary dictionary];

    NSMutableArray *messagesArray = _messages[message];
    if (!messagesArray) {
        messagesArray = [NSMutableArray array];
        _messages[message] = messagesArray;
    }

    [messagesArray addObject:argument ?: NSNull.null];

    if (!_pendingTestMessageHandler)
        return;

    id pendingArgument = [self _takeTestMessage:_pendingTestMessage];
    if (!pendingArgument)
        return;

    auto handler = _pendingTestMessageHandler;
    _pendingTestMessageHandler = nil;
    _pendingTestMessage = nil;
    handler(pendingArgument, [self _collectedFailuresError]);
}

- (void)_webExtensionController:(WKWebExtensionController *)controller recordTestAddedWithName:(NSString *)testName andSourceURL:(NSString *)sourceURL lineNumber:(unsigned)lineNumber
{
    _testsAdded = [_testsAdded arrayByAddingObject:testName];
}

- (void)_webExtensionController:(WKWebExtensionController *)controller recordTestStartedWithName:(NSString *)testName andSourceURL:(NSString *)sourceURL lineNumber:(unsigned)lineNumber
{
    _runningTestFromQueue = YES;
    _testsStarted = [_testsStarted arrayByAddingObject:testName];
}

- (void)_webExtensionController:(WKWebExtensionController *)controller recordTestFinishedWithName:(NSString *)testName result:(BOOL)result message:(NSString *)message andSourceURL:(NSString *)sourceURL lineNumber:(unsigned)lineNumber
{
    if (_runningTestFromQueue && testName.length) {
        _runningTestFromQueue = NO;

        NSMutableDictionary<NSString *, id> *testResults = [_testResults mutableCopy];
        testResults[testName] = @(result);
        _testResults = [NSDictionary dictionaryWithDictionary:testResults];

        return;
    }

    // Record the failure before signalling, so that an async waiter cannot resume and finish the
    // test before the failure has been attributed to it. A failed assertion outside a queued test
    // also finishes the run, and has already been recorded with its details.
    bool repeatsAssertion = [_lastAssertionFailureMessage isEqualToString:message ?: @""];
    _lastAssertionFailureMessage = nil;

    if (!result && !repeatsAssertion) {
        if (!message.length)
            message = @"Test failed with no message.";

        [self _recordFailureWithMessage:message sourceURL:sourceURL lineNumber:lineNumber];
    }

    [self done];
}

+ (NSArray<NSString *> *)pathsOfOpenFilesContaining:(NSString *)substring
{
    RetainPtr paths = adoptNS([[NSMutableArray alloc] init]);

    int descriptorCount = getdtablesize();
    for (int descriptor = 0; descriptor < descriptorCount; ++descriptor) {
        std::array<char, MAXPATHLEN> path;
        if (fcntl(descriptor, F_GETPATH, path.data()) == -1)
            continue;

        RetainPtr pathString = [NSString stringWithUTF8String:path.data()];
        if ([pathString containsString:substring])
            [paths addObject:pathString.get()];
    }

    return paths.autorelease();
}

@end

static WKUserContentController *userContentController(BOOL usingPrivateBrowsing)
{
    static WKUserContentController *privateController = [[WKUserContentController alloc] init];
    static WKUserContentController *normalController = [[WKUserContentController alloc] init];
    return usingPrivateBrowsing ? privateController : normalController;
}

@interface TestWebExtensionTab () <WKNavigationDelegate>
@end

@implementation TestWebExtensionTab {
    __weak WKWebExtensionController *_extensionController;
}

- (instancetype)init
{
    return [self initWithWindow:nil extensionController:nil];
}

- (instancetype)initWithWindow:(TestWebExtensionWindow *)window extensionController:(WKWebExtensionController *)extensionController
{
    if (!(self = [super init]))
        return nil;

    _window = window;

    if (extensionController) {
        BOOL usingPrivateBrowsing = _window.usingPrivateBrowsing;

        auto *configuration = [[WKWebViewConfiguration alloc] init];
        configuration.webExtensionController = extensionController;
        configuration.websiteDataStore = usingPrivateBrowsing ? WKWebsiteDataStore.nonPersistentDataStore : extensionController.configuration.defaultWebsiteDataStore;
        configuration.userContentController = userContentController(usingPrivateBrowsing);

        TestWebKitAPI::setFeatureEnabled(configuration, @"SiteIsolationEnabled", TestWebKitAPI::Util::shouldEnableSiteIsolationForWebExtensionsTest);

        auto *preferences = configuration.preferences;
        preferences._developerExtrasEnabled = YES;

        if (_window.usingEnhancedSecurity) {
            for (_WKFeature *feature in [WKPreferences _features]) {
                if ([feature.key isEqualToString:@"EnhancedSecurityHeuristicsEnabled"])
                    [preferences _setEnabled:YES forFeature:feature];
            }
        }

        _webView = [[WKWebView alloc] initWithFrame:NSMakeRect(0, 0, 800, 600) configuration:configuration];
        _webView.navigationDelegate = self;

        _extensionController = extensionController;
    }

    return self;
}

- (void)assignWindow:(TestWebExtensionWindow *)window
{
    _window = window;
}

- (void)setWindow:(TestWebExtensionWindow *)newWindow
{
    auto *oldWindow = _window;

    _window = newWindow;

    NSUInteger oldIndex = oldWindow ? [oldWindow removeTab:self] : NSNotFound;
    if (newWindow)
        [newWindow insertTab:self atIndex:newWindow.tabs.count];

    [_extensionController didMoveTab:self fromIndex:oldIndex inWindow:oldWindow];
}

- (id<WKWebExtensionWindow>)windowForWebExtensionContext:(WKWebExtensionContext *)context
{
    return _window;
}

- (NSUInteger)indexInWindowForWebExtensionContext:(WKWebExtensionContext *)context
{
    return _window ? [_window.tabs indexOfObject:self] : NSNotFound;
}

- (void)changeWebViewIfNeededForURL:(NSURL *)url forExtensionContext:(WKWebExtensionContext *)context
{
    BOOL usingPrivateBrowsing = _window.usingPrivateBrowsing;

    if ([_webView.URL.scheme isEqualToString:url.scheme])
        return;

    BOOL isHTTPFamilyURL = [url.scheme hasPrefix:@"http"];
    auto *configuration = isHTTPFamilyURL ? [[WKWebViewConfiguration alloc] init] : context.webViewConfiguration;
    configuration.webExtensionController = _extensionController;
    if (isHTTPFamilyURL)
        configuration.websiteDataStore = usingPrivateBrowsing ? WKWebsiteDataStore.nonPersistentDataStore : _extensionController.configuration.defaultWebsiteDataStore;
    configuration.userContentController = userContentController(usingPrivateBrowsing);

    TestWebKitAPI::setFeatureEnabled(configuration, @"SiteIsolationEnabled", TestWebKitAPI::Util::shouldEnableSiteIsolationForWebExtensionsTest);

    auto *preferences = configuration.preferences;
    preferences._developerExtrasEnabled = YES;

    _webView = [[WKWebView alloc] initWithFrame:NSMakeRect(0, 0, 800, 600) configuration:configuration];
    _webView.navigationDelegate = self;
}

- (void)webView:(WKWebView *)webView didStartProvisionalNavigation:(WKNavigation *)navigation
{
    [_extensionController didChangeTabProperties:WKWebExtensionTabChangedPropertiesLoading forTab:self];
}

- (void)webView:(WKWebView *)webView didReceiveAuthenticationChallenge:(NSURLAuthenticationChallenge *)challenge completionHandler:(void (^)(NSURLSessionAuthChallengeDisposition, NSURLCredential *))completionHandler
{
    if ([challenge.protectionSpace.authenticationMethod isEqualToString:NSURLAuthenticationMethodServerTrust]) {
        completionHandler(NSURLSessionAuthChallengeUseCredential, [NSURLCredential credentialForTrust:challenge.protectionSpace.serverTrust]);
        return;
    }

    completionHandler(NSURLSessionAuthChallengePerformDefaultHandling, nil);
}

- (void)webView:(WKWebView *)webView didReceiveServerRedirectForProvisionalNavigation:(WKNavigation *)navigation
{
    [_extensionController didChangeTabProperties:WKWebExtensionTabChangedPropertiesLoading forTab:self];
}

- (void)webView:(WKWebView *)webView didFailNavigation:(WKNavigation *)navigation withError:(NSError *)error
{
    [_extensionController didChangeTabProperties:WKWebExtensionTabChangedPropertiesLoading forTab:self];
}

- (void)webView:(WKWebView *)webView didFinishNavigation:(WKNavigation *)navigation
{
    [_extensionController didChangeTabProperties:WKWebExtensionTabChangedPropertiesLoading | WKWebExtensionTabChangedPropertiesTitle | WKWebExtensionTabChangedPropertiesURL forTab:self];
}

- (WKWebView *)webViewForWebExtensionContext:(WKWebExtensionContext *)context
{
    return _webView;
}

- (NSURL *)urlForWebExtensionContext:(WKWebExtensionContext *)context
{
    return _overrideURL ?: _webView.URL;
}

- (BOOL)isReaderModeAvailableForWebExtensionContext:(WKWebExtensionContext *)context
{
    return !_readerModeUnavailable;
}

- (BOOL)isReaderModeActiveForWebExtensionContext:(WKWebExtensionContext *)context
{
    return _showingReaderMode;
}

- (void)setReaderModeActive:(BOOL)showing forWebExtensionContext:(WKWebExtensionContext *)context completionHandler:(void (^)(NSError *))completionHandler
{
    dispatch_async(mainDispatchQueueSingleton(), ^{
        if (self->_setReaderModeShowing)
            self->_setReaderModeShowing(showing);

        self->_showingReaderMode = showing;

        [self->_extensionController didChangeTabProperties:WKWebExtensionTabChangedPropertiesReaderMode forTab:self];

        completionHandler(nil);
    });
}

- (void)detectWebpageLocaleForWebExtensionContext:(WKWebExtensionContext *)context completionHandler:(void (^)(NSLocale *, NSError *))completionHandler
{
    dispatch_async(mainDispatchQueueSingleton(), ^{
        if (self->_webpageLocale)
            completionHandler(self->_webpageLocale(), nil);
        else
            completionHandler(nil, nil);
    });
}

- (void)reloadFromOrigin:(BOOL)fromOrigin forWebExtensionContext:(WKWebExtensionContext *)context completionHandler:(void (^)(NSError *))completionHandler
{
    dispatch_async(mainDispatchQueueSingleton(), ^{
        if (self->_reload)
            self->_reload(fromOrigin);
        else if (fromOrigin)
            [self->_webView reloadFromOrigin];
        else
            [self->_webView reload];

        completionHandler(nil);
    });
}

- (void)goBackForWebExtensionContext:(WKWebExtensionContext *)context completionHandler:(void (^)(NSError *))completionHandler
{
    dispatch_async(mainDispatchQueueSingleton(), ^{
        if (self->_goBack)
            self->_goBack();
        else
            [self->_webView goBack];

        completionHandler(nil);
    });
}

- (void)goForwardForWebExtensionContext:(WKWebExtensionContext *)context completionHandler:(void (^)(NSError *))completionHandler
{
    dispatch_async(mainDispatchQueueSingleton(), ^{
        if (self->_goForward)
            self->_goForward();
        else
            [self->_webView goForward];

        completionHandler(nil);
    });
}

- (id<WKWebExtensionTab>)parentTabForWebExtensionContext:(WKWebExtensionContext *)context
{
    return _parentTab;
}

- (void)setParentTab:(id<WKWebExtensionTab>)parentTab forWebExtensionContext:(WKWebExtensionContext *)context completionHandler:(void (^)(NSError *))completionHandler
{
    dispatch_async(mainDispatchQueueSingleton(), ^{
        self->_parentTab = dynamic_objc_cast<TestWebExtensionTab>(parentTab);

        completionHandler(nil);
    });
}

- (BOOL)isPinnedForWebExtensionContext:(WKWebExtensionContext *)context
{
    return _pinned;
}

- (void)setPinned:(BOOL)pinned forWebExtensionContext:(WKWebExtensionContext *)context completionHandler:(void (^)(NSError *))completionHandler
{
    dispatch_async(mainDispatchQueueSingleton(), ^{
        self->_pinned = pinned;

        [self->_extensionController didChangeTabProperties:WKWebExtensionTabChangedPropertiesPinned forTab:self];

        completionHandler(nil);
    });
}

- (BOOL)isMutedForWebExtensionContext:(WKWebExtensionContext *)context
{
    return _muted;
}

- (void)setMuted:(BOOL)muted forWebExtensionContext:(WKWebExtensionContext *)context completionHandler:(void (^)(NSError *))completionHandler
{
    dispatch_async(mainDispatchQueueSingleton(), ^{
        self->_muted = muted;

        [self->_extensionController didChangeTabProperties:WKWebExtensionTabChangedPropertiesMuted forTab:self];

        completionHandler(nil);
    });
}

- (void)duplicateUsingConfiguration:(WKWebExtensionTabConfiguration *)configuration forWebExtensionContext:(WKWebExtensionContext *)context completionHandler:(void (^)(id<WKWebExtensionTab> duplicatedTab, NSError *error))completionHandler
{
    dispatch_async(mainDispatchQueueSingleton(), ^{
        if (self->_duplicate)
            self->_duplicate(configuration, completionHandler);
        else
            completionHandler(nil, nil);
    });
}

- (void)activateForWebExtensionContext:(WKWebExtensionContext *)context completionHandler:(void (^)(NSError *))completionHandler
{
    dispatch_async(mainDispatchQueueSingleton(), ^{
        auto *previousActiveTab = self->_window.activeTab;
        self->_window.activeTab = self;

        self->_selected = YES;

        [self->_extensionController didActivateTab:self previousActiveTab:previousActiveTab];

        completionHandler(nil);
    });
}

- (BOOL)isSelectedForWebExtensionContext:(WKWebExtensionContext *)context
{
    return _selected || _window.activeTab == self;
}

- (void)setSelected:(BOOL)selected forWebExtensionContext:(WKWebExtensionContext *)context completionHandler:(void (^)(NSError *))completionHandler
{
    dispatch_async(mainDispatchQueueSingleton(), ^{
        self->_selected = selected;

        if (selected)
            [self->_extensionController didSelectTabs:@[ self ]];
        else
            [self->_extensionController didDeselectTabs:@[ self ]];

        completionHandler(nil);
    });
}

- (void)closeForWebExtensionContext:(WKWebExtensionContext *)context completionHandler:(void (^)(NSError *))completionHandler
{
    dispatch_async(mainDispatchQueueSingleton(), ^{
        [self->_window closeTab:self];

        completionHandler(nil);
    });
}

- (BOOL)shouldBypassPermissionsForWebExtensionContext:(WKWebExtensionContext *)context
{
    return _shouldBypassPermissions;
}

#if USE(APPLE_INTERNAL_SDK) && __has_include(<WebKitAdditions/WebExtensionUtilitiesAdditionsImpl.mm>)
#import <WebKitAdditions/WebExtensionUtilitiesAdditionsImpl.mm>
#endif

@end

@implementation TestWebExtensionWindow {
    __weak WKWebExtensionController *_extensionController;
    CGRect _previousFrame;
    NSMutableArray<TestWebExtensionTab *> *_tabs;
}

- (instancetype)init
{
    return [self initWithExtensionController:nil usesPrivateBrowsing:NO];
}

- (instancetype)initWithExtensionController:(WKWebExtensionController *)extensionController usesPrivateBrowsing:(BOOL)usesPrivateBrowsing
{
    return [self initWithExtensionController:extensionController usesPrivateBrowsing:usesPrivateBrowsing usesEnhancedSecurity:NO];
}

- (instancetype)initWithExtensionController:(WKWebExtensionController *)extensionController usesPrivateBrowsing:(BOOL)usesPrivateBrowsing usesEnhancedSecurity:(BOOL)usesEnhancedSecurity
{
    if (!(self = [super init]))
        return nil;

    _extensionController = extensionController;

    _windowState = WKWebExtensionWindowStateNormal;
    _windowType = WKWebExtensionWindowTypeNormal;
    _usingPrivateBrowsing = usesPrivateBrowsing;
    _usingEnhancedSecurity = usesEnhancedSecurity;
    _screenFrame = CGRectMake(0, 0, 1920, 1080);

#if PLATFORM(MAC)
    // This is 50pt from top on the screen in Mac screen coordinates.
    _frame = CGRectMake(100, _screenFrame.size.height - 600 - 50, 800, 600);
#else
    _frame = CGRectMake(100, 50, 800, 600);
#endif

    _previousFrame = CGRectNull;

    _tabs = [NSMutableArray array];
    _activeTab = [self openNewTab];

    return self;
}

- (NSArray<TestWebExtensionTab *> *)tabs
{
    return [_tabs copy];
}

- (void)setTabs:(NSArray<TestWebExtensionTab *> *)tabs
{
    auto *previousActiveTab = _activeTab;

    for (TestWebExtensionTab *tab in _tabs) {
        [tab.webView _close];
        tab.webView = nil;

        [_extensionController didCloseTab:tab windowIsClosing:NO];

        [tab assignWindow:nil];
    }

    _tabs = [tabs mutableCopy];
    _activeTab = _tabs.firstObject;

    for (TestWebExtensionTab *tab in _tabs)
        [_extensionController didOpenTab:tab];

    if (_activeTab)
        [_extensionController didActivateTab:_activeTab previousActiveTab:previousActiveTab];
}

- (NSUInteger)removeTab:(TestWebExtensionTab *)tab
{
    NSUInteger oldIndex = [_tabs indexOfObject:tab];
    if (oldIndex == NSNotFound)
        return oldIndex;

    [_tabs removeObjectAtIndex:oldIndex];

    if (_activeTab == tab)
        _activeTab = _tabs.firstObject;

    return oldIndex;
}

- (void)insertTab:(TestWebExtensionTab *)tab atIndex:(NSUInteger)index
{
    ASSERT(index <= _tabs.count);

    [_tabs insertObject:tab atIndex:index];
}

- (TestWebExtensionTab *)openNewTab
{
    return [self openNewTabAtIndex:_tabs.count];
}

- (TestWebExtensionTab *)openNewTabAtIndex:(NSUInteger)index
{
    index = MIN(index, _tabs.count);


    auto *newTab = [[TestWebExtensionTab alloc] initWithWindow:self extensionController:_extensionController];

    __weak TestWebExtensionTab *weakTab = newTab;

    newTab.duplicate = ^(WKWebExtensionTabConfiguration *configuration, void (^completionHandler)(TestWebExtensionTab *, NSError *)) {
        auto *desiredWindow = dynamic_objc_cast<TestWebExtensionWindow>(configuration.window) ?: weakTab.window;
        auto *duplicatedTab = [desiredWindow openNewTabAtIndex:configuration.index];

        [duplicatedTab.webView loadRequest:[NSURLRequest requestWithURL:weakTab.webView.URL]];

        duplicatedTab.selected = configuration.shouldAddToSelection;

        if (configuration.shouldBeActive)
            desiredWindow.activeTab = duplicatedTab;

        completionHandler(duplicatedTab, nil);
    };

    if (!_activeTab)
        _activeTab = newTab;


    [_tabs insertObject:newTab atIndex:index];
    [_extensionController didOpenTab:newTab];

    return newTab;
}

- (void)closeTab:(TestWebExtensionTab *)tab
{
    [self closeTab:tab windowIsClosing:NO];
}

- (void)closeTab:(TestWebExtensionTab *)tab windowIsClosing:(BOOL)windowIsClosing
{
    [tab.webView _close];
    tab.webView = nil;

    [_tabs removeObject:tab];

    if (tab == _activeTab) {
        _activeTab = _tabs.firstObject;

        if (_activeTab)
            [_extensionController didActivateTab:_activeTab previousActiveTab:tab];
    }

    [_extensionController didCloseTab:tab windowIsClosing:windowIsClosing];

    [tab assignWindow:nil];
}

- (void)replaceTab:(TestWebExtensionTab *)oldTab withTab:(TestWebExtensionTab *)newTab
{
    ASSERT([_tabs containsObject:oldTab]);
    ASSERT(![_tabs containsObject:newTab]);

    [oldTab.webView _close];
    oldTab.webView = nil;

    if (_activeTab == oldTab)
        _activeTab = newTab;

    [_tabs replaceObjectAtIndex:[_tabs indexOfObject:oldTab] withObject:newTab];
    [_extensionController didReplaceTab:oldTab withTab:newTab];

    [oldTab assignWindow:nil];
}

- (void)moveTab:(TestWebExtensionTab *)tab toIndex:(NSUInteger)newIndex
{
    if (tab.window != self) {
        TestWebExtensionWindow *oldWindow = tab.window;

        auto oldIndex = [oldWindow->_tabs indexOfObject:tab];
        ASSERT(oldIndex != NSNotFound);

        [oldWindow->_tabs removeObjectAtIndex:oldIndex];
        [_tabs insertObject:tab atIndex:newIndex];

        [tab assignWindow:self];

        [_extensionController didMoveTab:tab fromIndex:oldIndex inWindow:oldWindow];

        return;
    }

    auto oldIndex = [_tabs indexOfObject:tab];
    ASSERT(oldIndex != NSNotFound);

    [_tabs removeObjectAtIndex:oldIndex];
    [_tabs insertObject:tab atIndex:newIndex];

    [_extensionController didMoveTab:tab fromIndex:oldIndex inWindow:self];
}

- (NSArray<id<WKWebExtensionTab>> *)tabsForWebExtensionContext:(WKWebExtensionContext *)context
{
    return _tabs;
}

- (id<WKWebExtensionTab>)activeTabForWebExtensionContext:(WKWebExtensionContext *)context
{
    return _activeTab;
}

- (WKWebExtensionWindowType)windowTypeForWebExtensionContext:(WKWebExtensionContext *)context
{
    return _windowType;
}

- (WKWebExtensionWindowState)windowStateForWebExtensionContext:(WKWebExtensionContext *)context
{
    return _windowState;
}

- (void)setWindowState:(WKWebExtensionWindowState)state forWebExtensionContext:(WKWebExtensionContext *)context completionHandler:(void (^)(NSError *error))completionHandler
{
    dispatch_async(mainDispatchQueueSingleton(), ^{
        self->_windowState = state;

        if (state == WKWebExtensionWindowStateFullscreen) {
            self->_previousFrame = self->_frame;
            self->_frame = self->_screenFrame;
        } else if (!CGRectIsEmpty(self->_previousFrame)) {
            self->_frame = self->_previousFrame;
            self->_previousFrame = CGRectNull;
        }

        completionHandler(nil);
    });
}

- (BOOL)isPrivateForWebExtensionContext:(WKWebExtensionContext *)context
{
    return _usingPrivateBrowsing;
}

- (CGRect)screenFrameForWebExtensionContext:(WKWebExtensionContext *)context
{
    return _screenFrame;
}

- (CGRect)frameForWebExtensionContext:(WKWebExtensionContext *)context
{
    return _frame;
}

- (void)setFrame:(CGRect)frame forWebExtensionContext:(WKWebExtensionContext *)context completionHandler:(void (^)(NSError *error))completionHandler
{
    dispatch_async(mainDispatchQueueSingleton(), ^{
        self->_frame = frame;

        completionHandler(nil);
    });
}

- (void)focusForWebExtensionContext:(WKWebExtensionContext *)context completionHandler:(void (^)(NSError *error))completionHandler
{
    if (_didFocus)
        _didFocus();

    completionHandler(nil);
}

- (void)closeForWebExtensionContext:(WKWebExtensionContext *)context completionHandler:(void (^)(NSError *error))completionHandler
{
    dispatch_async(mainDispatchQueueSingleton(), ^{
        if (self->_didClose)
            self->_didClose();

        completionHandler(nil);
    });
}

@end

namespace TestWebKitAPI {
namespace Util {

RetainPtr<TestWebExtensionManager> parseExtension(NSDictionary *manifest, NSDictionary *resources, WKWebExtensionControllerConfiguration *configuration, BOOL usesEnhancedSecurity)
{
    RetainPtr extension = adoptNS([[WKWebExtension alloc] _initWithManifestDictionary:manifest resources:resources]);
    return adoptNS([[TestWebExtensionManager alloc] initForExtension:extension.get() extensionControllerConfiguration:configuration usesEnhancedSecurity:usesEnhancedSecurity]);
}

RetainPtr<TestWebExtensionManager> loadExtension(NSDictionary *manifest, NSDictionary *resources, WKWebExtensionControllerConfiguration *configuration, BOOL usesEnhancedSecurity)
{
    auto manager = parseExtension(manifest, resources, configuration, usesEnhancedSecurity);
    [manager load];
    return manager;
}

void loadAndRunExtension(NSDictionary *manifest, NSDictionary *resources, WKWebExtensionControllerConfiguration *configuration)
{
    [loadExtension(manifest, resources, configuration) run];
}

} // namespace Util
} // namespace TestWebKitAPI

#endif // ENABLE(WK_WEB_EXTENSIONS)
