/*
 * Copyright (C) 2019-2022 Apple Inc. All rights reserved.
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

#import "config.h"

#import "NSAttributedStringPrivate.h"

#import "ProcessActivityGroup.h"
#import "WKErrorInternal.h"
#import "WKWebViewInternal.h"
#import "WebPageProxy.h"
#import "WebProcessProxy.h"
#import <WebKit/WKNavigationActionPrivate.h>
#import <WebKit/WKNavigationDelegate.h>
#import <WebKit/WKPreferencesPrivate.h>
#import <WebKit/WKProcessPoolPrivate.h>
#import <WebKit/WKWebViewConfigurationPrivate.h>
#import <WebKit/WKWebViewPrivate.h>
#import <WebKit/WKWebsiteDataStore.h>
#import <WebKit/WKWebsiteDataStorePrivate.h>
#import <WebKit/_WKProcessPoolConfiguration.h>
#import <WebKit/_WKWebsiteDataStoreConfiguration.h>
#import <pal/cocoa/SPIConstants.h>
#import <wtf/Box.h>
#import <wtf/Deque.h>
#import <wtf/MemoryPressureHandler.h>
#import <wtf/cocoa/TypeCastsCocoa.h>
#import <wtf/darwin/DispatchExtras.h>

#if PLATFORM(IOS_FAMILY)
#import <UIKitSPI.h>
#endif

NSString * const NSReadAccessURLDocumentOption = @"ReadAccessURL";
NSString * const _WKReadAccessFileURLsOption = @"_WKReadAccessFileURLsOption";
NSString * const _WKAllowNetworkLoadsOption = @"_WKAllowNetworkLoadsOption";
NSString * const _WKSourceApplicationBundleIdentifierOption = @"_WKSourceApplicationBundleIdentifierOption";

// FIXME (264780): This should ideally default to `NO`, but making this change would break
// copy/paste from Chrome or Firefox on macOS into TextEdit and other native apps.
constexpr BOOL shouldAllowNetworkLoadsByDefault = YES;
constexpr CGRect webViewRect = { { 0, 0 }, { 800, 600 } };
constexpr NSTimeInterval defaultTimeoutInterval = 60;
constexpr NSTimeInterval purgeWebViewCacheDelay = 15;
constexpr NSUInteger maximumWebViewCacheSize = 3;
constexpr NSUInteger maximumReadOnlyAccessPaths = 2;

@interface _WKAttributedStringNavigationDelegate : NSObject <WKNavigationDelegate>

@property (nonatomic, copy) void (^webContentProcessDidTerminate)(WKWebView *);
@property (nonatomic, copy) void (^decidePolicyForNavigationAction)(WKNavigationAction *, void (^)(WKNavigationActionPolicy));
@property (nonatomic, copy) void (^didFailProvisionalNavigation)(WKWebView *, WKNavigation *, NSError *);
@property (nonatomic, copy) void (^didFailNavigation)(WKWebView *, WKNavigation *, NSError *);
@property (nonatomic, copy) void (^didFinishNavigation)(WKWebView *, WKNavigation *);

@end

@implementation _WKAttributedStringNavigationDelegate

- (void)dealloc
{
    [_webContentProcessDidTerminate release];
    _webContentProcessDidTerminate = nil;
    [_decidePolicyForNavigationAction release];
    _decidePolicyForNavigationAction = nil;
    [_didFailProvisionalNavigation release];
    _didFailProvisionalNavigation = nil;
    [_didFailNavigation release];
    _didFailNavigation = nil;
    [_didFinishNavigation release];
    _didFinishNavigation = nil;

    [super dealloc];
}

- (void)webViewWebContentProcessDidTerminate:(WKWebView *)webView
{
    if (_webContentProcessDidTerminate)
        _webContentProcessDidTerminate(webView);
}

- (void)webView:(WKWebView *)webView decidePolicyForNavigationAction:(WKNavigationAction *)navigationAction decisionHandler:(void (^)(WKNavigationActionPolicy))decisionHandler
{
    if (_decidePolicyForNavigationAction)
        return _decidePolicyForNavigationAction(navigationAction, decisionHandler);
    decisionHandler(WKNavigationActionPolicyAllow);
}

- (void)webView:(WKWebView *)webView didFailProvisionalNavigation:(WKNavigation *)navigation withError:(NSError *)error
{
    if (_didFailProvisionalNavigation)
        _didFailProvisionalNavigation(webView, navigation, error);
}

- (void)webView:(WKWebView *)webView didFailNavigation:(WKNavigation *)navigation withError:(NSError *)error
{
    if (_didFailNavigation)
        _didFailNavigation(webView, navigation, error);
}

- (void)webView:(WKWebView *)webView didFinishNavigation:(WKNavigation *)navigation
{
    if (_didFinishNavigation)
        _didFinishNavigation(webView, navigation);
}

@end

@interface _WKAttributedStringWebViewCache : NSObject

+ (RetainPtr<WKWebView>)retrieveOrCreateWebView;
+ (void)cacheWebView:(WKWebView *)webView;
+ (void)invalidateGlobalConfigurationIfNeeded:(NSDictionary<NSAttributedStringDocumentReadingOptionKey, id> *)options;
+ (void)validateEntry:(id)maybeFileURL;

@end

@implementation _WKAttributedStringWebViewCache

+ (NSMutableArray<WKWebView *> *)cache
{
    static NeverDestroyed<RetainPtr<NSMutableArray>> s_cache = adoptNS([[NSMutableArray alloc] initWithCapacity:maximumWebViewCacheSize]);
    return s_cache.get().get();
}

NODELETE static RetainPtr<WKWebViewConfiguration>& globalConfiguration()
{
    static NeverDestroyed<RetainPtr<WKWebViewConfiguration>> configuration;
    return configuration;
}

NODELETE static RetainPtr<NSString>& sourceApplicationBundleIdentifier()
{
    static NeverDestroyed<RetainPtr<NSString>> identifier;
    return identifier;
}

static BOOL shouldAllowNetworkLoads = shouldAllowNetworkLoadsByDefault;

static NSMutableArray<NSURL *> *readOnlyAccessPathsSingleton()
{
    static NeverDestroyed<RetainPtr<NSMutableArray>> readOnlyAccessPaths = adoptNS([[NSMutableArray alloc] initWithCapacity:maximumReadOnlyAccessPaths]);
    return readOnlyAccessPaths.get().get();
}

+ (WKWebViewConfiguration *)configuration
{
    auto& configuration = globalConfiguration();
    if (!configuration) {
        configuration = adoptNS([[WKWebViewConfiguration alloc] init]);

        ALLOW_DEPRECATED_DECLARATIONS_BEGIN
        RetainPtr<WKProcessPool> processPool;
        if (readOnlyAccessPathsSingleton().count) {
            RELEASE_ASSERT(readOnlyAccessPathsSingleton().count <= 2);
            auto processPoolConfiguration = adoptNS([[_WKProcessPoolConfiguration alloc] init]);
            [processPoolConfiguration setAdditionalReadAccessAllowedURLs:readOnlyAccessPathsSingleton()];
            processPool = adoptNS([[WKProcessPool alloc] _initWithConfiguration:processPoolConfiguration.get()]);
        } else
            processPool = adoptNS([[WKProcessPool alloc] init]).get();
        ALLOW_DEPRECATED_DECLARATIONS_END

        auto dataStore = [] {
            auto identifier = sourceApplicationBundleIdentifier();
            if (!identifier)
                return retainPtr([WKWebsiteDataStore nonPersistentDataStore]);

            auto configuration = adoptNS([[_WKWebsiteDataStoreConfiguration alloc] initNonPersistentConfiguration]);
            [configuration setSourceApplicationBundleIdentifier:identifier.get()];
            return adoptNS([[WKWebsiteDataStore alloc] _initWithConfiguration:configuration.get()]);
        }();

        ALLOW_DEPRECATED_DECLARATIONS_BEGIN
        [configuration setProcessPool:processPool.get()];
        ALLOW_DEPRECATED_DECLARATIONS_END
        [configuration setWebsiteDataStore:dataStore.get()];
        [configuration setMediaTypesRequiringUserActionForPlayback:WKAudiovisualMediaTypeAll];
        [configuration _setAllowsJavaScriptMarkup:NO];
        [configuration _setAllowsMetaRefresh:NO];
        [configuration _setAttachmentElementEnabled:YES];
        [configuration preferences]._extensibleSSOEnabled = NO;
        [configuration _setInvisibleAutoplayNotPermitted:YES];
        [configuration _setMediaDataLoadsAutomatically:NO];
        [configuration _setNeedsStorageAccessFromFileURLsQuirk:NO];
#if PLATFORM(IOS_FAMILY)
        [configuration setAllowsInlineMediaPlayback:NO];
        [configuration _setClientNavigationsRunAtForegroundPriority:YES];
#endif

        [configuration preferences]._defaultFontSize = 12;

        if (!shouldAllowNetworkLoads)
            [configuration _setAllowedNetworkHosts:NSSet.set];
    }

    return configuration.get();
}

+ (void)clearConfiguration
{
    globalConfiguration() = nil;
}

+ (void)clearConfigurationAndRaiseExceptionIfNecessary:(NSString *)errorMessage
{
    if (!errorMessage)
        return;

    if (readOnlyAccessPathsSingleton().count) {
        [readOnlyAccessPathsSingleton() removeAllObjects];
        [self clearConfiguration];
    }
    [NSException raise:NSInvalidArgumentException format:@"%@", errorMessage];
}

+ (void)validateEntry:(id)maybeFileURL
{
    NSString *errorMessage = nil;
    auto* url = dynamic_objc_cast<NSURL>(maybeFileURL);
    if (!url)
        errorMessage = @"The NSArray associated with _WKReadAccessFileURLsOption may only contain NSURL objects.";
    else if (!url.isFileURL)
        errorMessage = @"_WKReadAccessFileURLsOption requires its NSURL objects to be file URLs.";

    [self clearConfigurationAndRaiseExceptionIfNecessary:errorMessage];
}

+ (void)maybeUpdateShouldAllowNetworkLoads:(id)allowNetworkLoadsValue
{
    if (!allowNetworkLoadsValue) {
        if (shouldAllowNetworkLoads != shouldAllowNetworkLoadsByDefault) {
            shouldAllowNetworkLoads = shouldAllowNetworkLoadsByDefault;
            [self clearConfiguration];
        }
        return;
    }

    auto *allowNetworkLoadsAsNumber = dynamic_objc_cast<NSNumber>(allowNetworkLoadsValue);
    if (!allowNetworkLoadsAsNumber)
        [self clearConfigurationAndRaiseExceptionIfNecessary:@"The value associated with _WKAllowNetworkLoadsOption must be an NSNumber."];

    if (allowNetworkLoadsAsNumber.boolValue == shouldAllowNetworkLoads)
        return;

    shouldAllowNetworkLoads = allowNetworkLoadsAsNumber.boolValue;
    [self clearConfiguration];
}

+ (void)maybeUpdateSourceApplicationBundleIdentifier:(id)identifierValue
{
    if (!identifierValue) {
        if (sourceApplicationBundleIdentifier()) {
            sourceApplicationBundleIdentifier() = nil;
            [self clearConfiguration];
        }
        return;
    }

    auto identifier = dynamic_objc_cast<NSString>(identifierValue);
    if (!identifier)
        [self clearConfigurationAndRaiseExceptionIfNecessary:@"The value associated with _WKSourceApplicationBundleIdentifierOption must be an NSString."];

    if ([sourceApplicationBundleIdentifier() isEqualToString:identifier])
        return;

    sourceApplicationBundleIdentifier() = identifier;
    [self clearConfiguration];
}

+ (void)maybeConsumeBundlePaths:(id)maybeReadAccessFileURLs
{
    NSString *errorMessage = nil;
    auto* readAccessFileURLs = dynamic_objc_cast<NSArray<NSURL *>>(maybeReadAccessFileURLs);
    if (!readAccessFileURLs)
        errorMessage = @"The value associated with _WKReadAccessFileURLsOption must be an NSArray of NSURL objects.";
    else if (readAccessFileURLs.count > maximumReadOnlyAccessPaths)
        errorMessage = @"_WKReadAccessFileURLsOption may have at most two additional directories.";

    [self clearConfigurationAndRaiseExceptionIfNecessary:errorMessage];

    for (id fileURL in readAccessFileURLs)
        [self validateEntry:fileURL];

    if ([readAccessFileURLs isEqualToArray:readOnlyAccessPathsSingleton()])
        return;

    if (readAccessFileURLs)
        [readOnlyAccessPathsSingleton() setArray:readAccessFileURLs];
    else
        [readOnlyAccessPathsSingleton() removeAllObjects];
    [self clearConfiguration];
}

+ (void)invalidateGlobalConfigurationIfNeeded:(NSDictionary<NSAttributedStringDocumentReadingOptionKey, id> *)options
{
    if (RetainPtr<id> maybeReadAccessFileURLs = options[_WKReadAccessFileURLsOption])
        [self maybeConsumeBundlePaths:maybeReadAccessFileURLs.get()];

    [self maybeUpdateShouldAllowNetworkLoads:options[_WKAllowNetworkLoadsOption]];
    [self maybeUpdateSourceApplicationBundleIdentifier:options[_WKSourceApplicationBundleIdentifierOption]];
}

+ (RetainPtr<WKWebView>)retrieveOrCreateWebView
{
    [self resetPurgeDelay];

    static dispatch_once_t onceToken;
    dispatch_once(&onceToken, ^{
        MemoryPressureHandler::singleton().setLowMemoryHandler([self] (Critical, Synchronous) {
            [self purgeAllWebViews];
        });
    });

    RetainPtr<NSMutableArray<WKWebView *>> cache = self.cache;
    if (cache.get().count) {
        RetainPtr<WKWebView> webView = cache.get().lastObject;
        [cache removeLastObject];
        return webView;
    }

    return adoptNS([[WKWebView alloc] initWithFrame:webViewRect configuration:retainPtr(self.configuration).get()]);
}

+ (void)cacheWebView:(WKWebView *)webView
{
    RetainPtr<NSMutableArray<WKWebView *>> cache = self.cache;
    if (cache.get().count >= maximumWebViewCacheSize)
        return;

    [cache addObject:webView];
}

+ (void)resetPurgeDelay
{
    static const auto purgeSelector = @selector(purgeSingleWebView);
    [NSObject cancelPreviousPerformRequestsWithTarget:self selector:purgeSelector object:nil];
    [self performSelector:purgeSelector withObject:nil afterDelay:purgeWebViewCacheDelay];
}

+ (void)purgeSingleWebView
{
    [NSObject cancelPreviousPerformRequestsWithTarget:self selector:_cmd object:nil];

    RetainPtr<NSMutableArray<WKWebView *>> cache = self.cache;
    if (!cache.get().count)
        return;

    [retainPtr(cache.get().lastObject) _close];
    [cache removeLastObject];

    if (!cache.get().count) {
        [self clearConfiguration];
        return;
    }

    // Keep going until every view is removed, or the delay is reset.
    [self performSelector:_cmd withObject:nil afterDelay:purgeWebViewCacheDelay];
}

+ (void)purgeAllWebViews
{
    RetainPtr<NSMutableArray<WKWebView *>> cache = self.cache;
    if (!cache.get().count)
        return;

    [cache makeObjectsPerformSelector:@selector(_close)];
    [cache removeAllObjects];

    [self clearConfiguration];
}

@end

@implementation NSAttributedString (WKPrivate)

+ (void)_loadFromHTMLWithOptions:(NSDictionary<NSAttributedStringDocumentReadingOptionKey, id> *)options contentLoader:(WKNavigation *(^)(WKWebView *))loadWebContent completionHandler:(NSAttributedStringCompletionHandler)completionHandler
{
    if (options[PAL::NSWebPreferencesDocumentOption])
        [NSException raise:NSInvalidArgumentException format:@"NSWebPreferencesDocumentOption option is not supported"];
    if (options[PAL::NSWebResourceLoadDelegateDocumentOption])
        [NSException raise:NSInvalidArgumentException format:@"NSWebResourceLoadDelegateDocumentOption option is not supported"];
    if (options[@"WebPolicyDelegate"])
        [NSException raise:NSInvalidArgumentException format:@"WebPolicyDelegate option is not supported"];

    auto runConversion = ^{
        __block auto finished = NO;

        [_WKAttributedStringWebViewCache invalidateGlobalConfigurationIfNeeded:options];
        __block auto webView = [_WKAttributedStringWebViewCache retrieveOrCreateWebView];
        __block auto navigationDelegate = adoptNS([[_WKAttributedStringNavigationDelegate alloc] init]);

        __block RetainPtr<WKNavigation> contentNavigation;

        webView.get().navigationDelegate = navigationDelegate.get();

        bool useTextKit1ListMarkerFormat = true;
        if (auto* listMarkerFormatOption = dynamic_objc_cast<NSNumber>(options[NSTextKit1ListMarkerFormatDocumentOption]))
            useTextKit1ListMarkerFormat = listMarkerFormatOption.boolValue;
ALLOW_NEW_API_WITHOUT_GUARDS_BEGIN
        else if ([NSTextList respondsToSelector:@selector(includesTextListMarkers)])
            useTextKit1ListMarkerFormat = NSTextList.includesTextListMarkers;
ALLOW_NEW_API_WITHOUT_GUARDS_END

        if (auto* textZoomFactor = dynamic_objc_cast<NSNumber>(options[PAL::NSTextSizeMultiplierDocumentOption]))
            webView.get()._textZoomFactor = textZoomFactor.doubleValue;
        else
            webView.get()._textZoomFactor = 1;

        __block RefPtr<WebKit::ProcessActivityGroup> attributedStringActivity;
        auto finish = ^(NSAttributedString *attributedString, NSDictionary<NSAttributedStringDocumentAttributeKey, id> *attributes, NSError *error) {
            if (finished)
                return;

            attributedStringActivity = nullptr;
            finished = YES;

            webView.get().navigationDelegate = nil;
            navigationDelegate = nil;
            contentNavigation = nil;

            if (!error)
                [_WKAttributedStringWebViewCache cacheWebView:webView.get()];
            webView = nil;

            // Make the string be an instance of the receiver class.
            RetainPtr<NSAttributedString> newAttributedString;
            if (attributedString && self != attributedString.class)
                newAttributedString = adoptNS([[self alloc] initWithAttributedString:attributedString]);
            else
                newAttributedString = attributedString;

            // Make the document attributes immutable.
            RetainPtr<NSDictionary<NSAttributedStringDocumentAttributeKey, id>> newAttributes;
            if ([attributes isKindOfClass:NSMutableDictionary.class])
                newAttributes = adoptNS([[NSDictionary alloc] initWithDictionary:attributes]);
            else
                newAttributes = attributes;

            completionHandler(newAttributedString.get(), newAttributes.get(), error);
        };

        auto cancel = ^(WKErrorCode errorCode, NSError* underlyingError) {
            finish(nil, nil, createNSError(errorCode, underlyingError).get());
        };

        navigationDelegate.get().decidePolicyForNavigationAction = ^(WKNavigationAction *action, void (^decisionHandler)(WKNavigationActionPolicy)) {
            if ([action._mainFrameNavigation isEqual:contentNavigation.get()])
                return decisionHandler(WKNavigationActionPolicyAllow);
            decisionHandler(WKNavigationActionPolicyCancel);
        };

        navigationDelegate.get().webContentProcessDidTerminate = ^(WKWebView *) {
            cancel(WKErrorWebContentProcessTerminated, nil);
        };

        navigationDelegate.get().didFailProvisionalNavigation = ^(WKWebView *, WKNavigation *, NSError *error) {
            cancel(WKErrorAttributedStringContentFailedToLoad, error);
        };

        navigationDelegate.get().didFailNavigation = ^(WKWebView *, WKNavigation *, NSError *error) {
            cancel(WKErrorAttributedStringContentFailedToLoad, error);
        };

        navigationDelegate.get().didFinishNavigation = ^(WKWebView *, WKNavigation *) {
            if (finished)
                return;

            navigationDelegate = nil;

            [webView _getContentsAsAttributedStringUsingTextKit1ListMarkerFormat:useTextKit1ListMarkerFormat completionHandler:^(NSAttributedString *attributedString, NSDictionary<NSAttributedStringDocumentAttributeKey, id> *documentAttributes, NSError *error) {
                if (error)
                    return cancel(WKErrorUnknown, error);
                finish(attributedString, documentAttributes, nil);
            }];
        };

        auto timeoutInterval = defaultTimeoutInterval;
        if (auto* timeoutOption = dynamic_objc_cast<NSNumber>(options[PAL::NSTimeoutDocumentOption])) {
            if (timeoutOption.doubleValue >= 0)
                timeoutInterval = timeoutOption.doubleValue;
        }

        dispatch_after(dispatch_time(DISPATCH_TIME_NOW, timeoutInterval * NSEC_PER_SEC), mainDispatchQueueSingleton(), ^{
            if (finished)
                return;
            cancel(WKErrorAttributedStringContentLoadTimedOut, nil);
        });

        contentNavigation = loadWebContent(webView.get());
        if (!finished)
            attributedStringActivity = protect(protect(*[webView _page])->activityGroupContext())->foregroundProcessActivityGroup("NSAttributedString serialization"_s);

        ASSERT(contentNavigation);
        ASSERT(webView.get().loading);
    };

    if ([NSThread isMainThread])
        runConversion();
    else
        dispatch_async(mainDispatchQueueSingleton(), runConversion);
}

@end

@implementation NSAttributedString (NSAttributedStringWebKitAdditions)

+ (void)loadFromHTMLWithRequest:(NSURLRequest *)request options:(NSDictionary<NSAttributedStringDocumentReadingOptionKey, id> *)options completionHandler:(NSAttributedStringCompletionHandler)completionHandler
{
    [self _loadFromHTMLWithOptions:options contentLoader:^WKNavigation *(WKWebView *webView) {
        return [webView loadRequest:request];
    } completionHandler:completionHandler];
}

+ (void)loadFromHTMLWithFileURL:(NSURL *)fileURL options:(NSDictionary<NSAttributedStringDocumentReadingOptionKey, id> *)options completionHandler:(NSAttributedStringCompletionHandler)completionHandler
{
    [self _loadFromHTMLWithOptions:options contentLoader:^WKNavigation *(WKWebView *webView) {
        RetainPtr readAccessURL = dynamic_objc_cast<NSURL>(options[NSReadAccessURLDocumentOption]);
        return [webView loadFileURL:fileURL allowingReadAccessToURL:readAccessURL.get()];
    } completionHandler:completionHandler];
}

+ (void)loadFromHTMLWithString:(NSString *)string options:(NSDictionary<NSAttributedStringDocumentReadingOptionKey, id> *)options completionHandler:(NSAttributedStringCompletionHandler)completionHandler
{
    [self _loadFromHTMLWithOptions:options contentLoader:^WKNavigation *(WKWebView *webView) {
        RetainPtr baseURL = dynamic_objc_cast<NSURL>(options[PAL::NSBaseURLDocumentOption]);
        return [webView loadHTMLString:string baseURL:baseURL.get()];
    } completionHandler:completionHandler];
}

+ (void)loadFromHTMLWithData:(NSData *)data options:(NSDictionary<NSAttributedStringDocumentReadingOptionKey, id> *)options completionHandler:(NSAttributedStringCompletionHandler)completionHandler
{
    [self _loadFromHTMLWithOptions:options contentLoader:^WKNavigation *(WKWebView *webView) {
        RetainPtr textEncodingName = dynamic_objc_cast<NSString>(options[PAL::NSTextEncodingNameDocumentOption]);
        auto characterEncoding = static_cast<NSStringEncoding>(dynamic_objc_cast<NSNumber>(options[NSCharacterEncodingDocumentOption]).unsignedIntegerValue);
        RetainPtr baseURL = dynamic_objc_cast<NSURL>(options[PAL::NSBaseURLDocumentOption]);

        if (characterEncoding && !textEncodingName) {
            auto stringEncoding = CFStringConvertNSStringEncodingToEncoding(characterEncoding);
            if (stringEncoding != kCFStringEncodingInvalidId)
                textEncodingName = bridge_cast(CFStringConvertEncodingToIANACharSetName(stringEncoding));
        }

        return [webView loadData:data MIMEType:@"text/html" characterEncodingName:textEncodingName.get() baseURL:baseURL.get()];
    } completionHandler:completionHandler];
}

@end
