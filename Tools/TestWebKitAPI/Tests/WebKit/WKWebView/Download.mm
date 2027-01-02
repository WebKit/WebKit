/*
 * Copyright (C) 2014-2020 Apple Inc. All rights reserved.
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
#import <WebKit/WKFoundation.h>

#import "Helpers/cocoa/HTTPServer.h"
#import "Helpers/PlatformUtilities.h"
#import "Helpers/Test.h"
#import "Helpers/cocoa/SiteIsolationTestUtilities.h"
#import "Helpers/cocoa/TestDownloadDelegate.h"
#import "Helpers/cocoa/TestLegacyDownloadDelegate.h"
#import "Helpers/cocoa/TestNavigationDelegate.h"
#import "Helpers/cocoa/TestProtocol.h"
#import "Helpers/cocoa/TestUIDelegate.h"
#import "Helpers/cocoa/TestWKWebView.h"
#import <Foundation/NSURLResponse.h>
#import <WebKit/WKDownload.h>
#import <WebKit/WKDownloadDelegate.h>
#import <WebKit/WKErrorPrivate.h>
#import <WebKit/WKErrorRef.h>
#import <WebKit/WKNavigationDelegatePrivate.h>
#import <WebKit/WKNavigationResponsePrivate.h>
#import <WebKit/WKProcessPoolPrivate.h>
#import <WebKit/WKUIDelegatePrivate.h>
#import <WebKit/WKURLSchemeHandler.h>
#import <WebKit/WKURLSchemeTask.h>
#import <WebKit/WKWebView.h>
#import <WebKit/WKWebViewConfiguration.h>
#import <WebKit/WKWebViewConfigurationPrivate.h>
#import <WebKit/WKWebpagePreferences.h>
#import <WebKit/WKWebpagePreferencesPrivate.h>
#import <WebKit/WKWebsiteDataStorePrivate.h>
#import <WebKit/_WKDownload.h>
#import <WebKit/_WKDownloadDelegate.h>
#import <WebKit/_WKFrameTreeNode.h>
#import <WebKit/_WKProcessPoolConfiguration.h>
#import <WebKit/_WKWebsiteDataStoreConfiguration.h>
#import <pal/spi/cf/CFNetworkSPI.h>
#import <wtf/BlockPtr.h>
#import <wtf/FileSystem.h>
#import <wtf/MainThread.h>
#import <wtf/MonotonicTime.h>
#import <wtf/RetainPtr.h>
#import <wtf/StdLibExtras.h>
#import <wtf/WeakObjCPtr.h>
#import <wtf/cocoa/TypeCastsCocoa.h>
#import <wtf/darwin/DispatchExtras.h>
#import <wtf/text/MakeString.h>
#import <wtf/text/WTFString.h>

#if PLATFORM(MAC)
#include <pal/spi/mac/QuarantineSPI.h>
#endif

static unsigned redirectCount = 0;
static bool hasReceivedResponse;
static NSURL *sourceURL = [NSBundle.test_resourcesBundle URLForResource:@"simple" withExtension:@"html"];
static WKWebView* expectedOriginatingWebView;
static bool expectedUserInitiatedState = false;

@interface LegacyDownloadDelegateBase : NSObject <_WKDownloadDelegate>
- (void)notifyDone;
- (void)waitUntilDone;
- (void)waitUntilDoneAllowingEarlyCompletion;
@end

@implementation LegacyDownloadDelegateBase {
    bool _done;
}

- (void)notifyDone
{
    _done = true;
}

- (void)waitUntilDone
{
    EXPECT_FALSE(_done);
    [self waitUntilDoneAllowingEarlyCompletion];
}

- (void)waitUntilDoneAllowingEarlyCompletion
{
    TestWebKitAPI::Util::run(&_done);
    _done = false;
}

@end

@interface DownloadDelegate : LegacyDownloadDelegateBase
@end

@implementation DownloadDelegate {
    RetainPtr<_WKDownload> _download;
    String _destinationPath;
    long long _expectedContentLength;
    uint64_t _receivedContentLength;
}

- (void)_downloadDidStart:(_WKDownload *)download
{
    EXPECT_NULL(_download);
    EXPECT_NOT_NULL(download);
    EXPECT_TRUE([[[[download request] URL] path] isEqualToString:[sourceURL path]]);
    EXPECT_EQ(expectedUserInitiatedState, download.wasUserInitiated);
    _download = download;
}

- (void)_download:(_WKDownload *)download didReceiveResponse:(NSURLResponse *)response
{
    hasReceivedResponse = true;
    EXPECT_EQ(_download, download);
    EXPECT_TRUE(_expectedContentLength == 0);
    EXPECT_TRUE(_receivedContentLength == 0);
    EXPECT_TRUE([[[response URL] path] isEqualToString:[sourceURL path]]);
    _expectedContentLength = [response expectedContentLength];
}

- (void)_download:(_WKDownload *)download didReceiveData:(uint64_t)length
{
    EXPECT_EQ(_download, download);
    _receivedContentLength += length;
}

IGNORE_WARNINGS_BEGIN("deprecated-implementations")
- (NSString *)_download:(_WKDownload *)download decideDestinationWithSuggestedFilename:(NSString *)filename allowOverwrite:(BOOL *)allowOverwrite
IGNORE_WARNINGS_END
{
    EXPECT_TRUE(hasReceivedResponse);
    EXPECT_EQ(_download, download);

    _destinationPath = FileSystem::createTemporaryFile("TestWebKitAPI"_s);
    EXPECT_TRUE(!_destinationPath.isEmpty());

    *allowOverwrite = YES;
    return _destinationPath.createNSString().autorelease();
}

- (void)_downloadDidFinish:(_WKDownload *)download
{
    EXPECT_EQ(_download, download);
    EXPECT_EQ(expectedUserInitiatedState, download.wasUserInitiated);
    EXPECT_TRUE(_expectedContentLength == NSURLResponseUnknownLength || static_cast<uint64_t>(_expectedContentLength) == _receivedContentLength);
    EXPECT_TRUE([[NSFileManager defaultManager] contentsEqualAtPath:_destinationPath.createNSString().get() andPath:[sourceURL path]]);
    FileSystem::deleteFile(_destinationPath.impl());
    [self notifyDone];
}

@end

TEST(_WKDownload, DownloadDelegate)
{
    RetainPtr<WKProcessPool> processPool = adoptNS([[WKProcessPool alloc] init]);
    RetainPtr downloadDelegate = adoptNS([[DownloadDelegate alloc] init]);
    [processPool _setDownloadDelegate:downloadDelegate.get()];

    @autoreleasepool {
        EXPECT_EQ(downloadDelegate.get(), [processPool _downloadDelegate]);
    }

    downloadDelegate = nil;
    EXPECT_NULL([processPool _downloadDelegate]);
}

static void runTest(id<WKNavigationDelegate> navigationDelegate, LegacyDownloadDelegateBase *downloadDelegate, NSURL *url)
{
    RetainPtr<WKWebView> webView = adoptNS([[WKWebView alloc] initWithFrame:NSMakeRect(0, 0, 800, 600)]);
    [webView setNavigationDelegate:navigationDelegate];
    [[[webView configuration] processPool] _setDownloadDelegate:downloadDelegate];

    hasReceivedResponse = false;
    expectedUserInitiatedState = false;
    [webView loadRequest:[NSURLRequest requestWithURL:url]];
    [downloadDelegate waitUntilDone];
}

@interface DownloadNavigationDelegate : NSObject <WKNavigationDelegate>
@end

@implementation DownloadNavigationDelegate
- (void)webView:(WKWebView *)webView decidePolicyForNavigationAction:(WKNavigationAction *)navigationAction decisionHandler:(void (^)(WKNavigationActionPolicy))decisionHandler
{
    decisionHandler(_WKNavigationActionPolicyDownload);
}
@end

TEST(_WKDownload, DownloadRequest)
{
    runTest(adoptNS([[DownloadNavigationDelegate alloc] init]).get(), adoptNS([[DownloadDelegate alloc] init]).get(), sourceURL);
}

@interface ConvertResponseToDownloadNavigationDelegate : NSObject <WKNavigationDelegate>
@end

@implementation ConvertResponseToDownloadNavigationDelegate
- (void)webView:(WKWebView *)webView decidePolicyForNavigationResponse:(WKNavigationResponse *)navigationResponse decisionHandler:(void (^)(WKNavigationResponsePolicy))decisionHandler
{
    decisionHandler(WKNavigationResponsePolicyDownload);
}
@end

TEST(_WKDownload, ConvertResponseToDownload)
{
    runTest(adoptNS([[ConvertResponseToDownloadNavigationDelegate alloc] init]).get(), adoptNS([[DownloadDelegate alloc] init]).get(), sourceURL);
}

@interface FailingDownloadDelegate : LegacyDownloadDelegateBase
@end

@implementation FailingDownloadDelegate

- (void)_downloadDidFinish:(_WKDownload *)download
{
    EXPECT_TRUE(false);
    [self notifyDone];
}

- (void)_download:(_WKDownload *)download didFailWithError:(NSError *)error
{
    [self notifyDone];
}

- (void)_downloadDidCancel:(_WKDownload *)download
{
    EXPECT_TRUE(false);
    [self notifyDone];
}

@end

TEST(_WKDownload, DownloadMissingResource)
{
    runTest(adoptNS([[DownloadNavigationDelegate alloc] init]).get(), adoptNS([[FailingDownloadDelegate alloc] init]).get(), [NSURL URLWithString:@"non-existant-scheme://"]);
}

@interface CancelledDownloadDelegate : LegacyDownloadDelegateBase
@end

@implementation CancelledDownloadDelegate

- (void)_downloadDidStart:(_WKDownload *)download
{
    [download cancel];
}

- (void)_downloadDidFinish:(_WKDownload *)download
{
    EXPECT_TRUE(false);
    [self notifyDone];
}

- (void)_download:(_WKDownload *)download didFailWithError:(NSError *)error
{
    EXPECT_TRUE(false);
    [self notifyDone];
}

- (void)_downloadDidCancel:(_WKDownload *)download
{
    [self notifyDone];
}

@end

TEST(_WKDownload, CancelDownload)
{
    runTest(adoptNS([[DownloadNavigationDelegate alloc] init]).get(), adoptNS([[CancelledDownloadDelegate alloc] init]).get(), sourceURL);
}

@interface OriginatingWebViewDownloadDelegate : LegacyDownloadDelegateBase
- (instancetype)initWithWebView:(WKWebView *)webView;
@end

@implementation OriginatingWebViewDownloadDelegate {
    RetainPtr<WKWebView> _webView;
}

- (instancetype)initWithWebView:(WKWebView *)webView
{
    if (!(self = [super init]))
        return nil;

    _webView = webView;
    return self;
}

- (void)_downloadDidStart:(_WKDownload *)download
{
    EXPECT_EQ([download originatingWebView], _webView);
    [_webView _killWebContentProcessAndResetState];
    _webView = nullptr;

    WTF::callOnMainThread([strongSelf = retainPtr(self), download = retainPtr(download)] {
        EXPECT_NULL([download originatingWebView]);
        [strongSelf notifyDone];
    });
}

@end

TEST(_WKDownload, OriginatingWebView)
{
    RetainPtr<DownloadNavigationDelegate> navigationDelegate = adoptNS([[DownloadNavigationDelegate alloc] init]);                 
    RetainPtr<OriginatingWebViewDownloadDelegate> downloadDelegate;
    @autoreleasepool {
        RetainPtr<WKWebView> webView = adoptNS([[WKWebView alloc] initWithFrame:NSMakeRect(0, 0, 800, 600)]);
        [webView setNavigationDelegate:navigationDelegate.get()];
        downloadDelegate = adoptNS([[OriginatingWebViewDownloadDelegate alloc] initWithWebView:webView.get()]);
        [[[webView configuration] processPool] _setDownloadDelegate:downloadDelegate.get()];
        [webView loadRequest:[NSURLRequest requestWithURL:sourceURL]];
    }

    [downloadDelegate waitUntilDone];
}

@interface DownloadRequestOriginalURLDelegate : LegacyDownloadDelegateBase
- (instancetype)initWithExpectedOriginalURL:(NSURL *)expectOriginalURL;
@end

@implementation DownloadRequestOriginalURLDelegate {
    NSURL *_expectedOriginalURL;
}

- (instancetype)initWithExpectedOriginalURL:(NSURL *)expectedOriginalURL
{
    if (!(self = [super init]))
        return nil;

    _expectedOriginalURL = expectedOriginalURL;
    return self;
}

- (void)_downloadDidStart:(_WKDownload *)download
{
    if ([_expectedOriginalURL isEqual:sourceURL])
        EXPECT_TRUE(!download.request.mainDocumentURL);
    else
        EXPECT_TRUE([_expectedOriginalURL isEqual:download.request.mainDocumentURL]);
    [self notifyDone];
}

@end

@interface DownloadRequestOriginalURLNavigationDelegate : NSObject <WKNavigationDelegate>
@end

@implementation DownloadRequestOriginalURLNavigationDelegate
- (void)webView:(WKWebView *)webView decidePolicyForNavigationAction:(WKNavigationAction *)navigationAction decisionHandler:(void (^)(WKNavigationActionPolicy))decisionHandler
{
    if ([navigationAction.request.URL isEqual:sourceURL])
        decisionHandler(_WKNavigationActionPolicyDownload);
    else
        decisionHandler(WKNavigationActionPolicyAllow);
}
@end

TEST(_WKDownload, DownloadRequestOriginalURL)
{
    NSURL *originalURL = [NSBundle.test_resourcesBundle URLForResource:@"DownloadRequestOriginalURL" withExtension:@"html"];
    runTest(adoptNS([[DownloadRequestOriginalURLNavigationDelegate alloc] init]).get(), adoptNS([[DownloadRequestOriginalURLDelegate alloc] initWithExpectedOriginalURL:originalURL]).get(), originalURL);
}

TEST(_WKDownload, DownloadRequestOriginalURLFrame)
{
    NSURL *originalURL = [NSBundle.test_resourcesBundle URLForResource:@"DownloadRequestOriginalURL2" withExtension:@"html"];
    runTest(adoptNS([[DownloadRequestOriginalURLNavigationDelegate alloc] init]).get(), adoptNS([[DownloadRequestOriginalURLDelegate alloc] initWithExpectedOriginalURL:originalURL]).get(), originalURL);
}

TEST(_WKDownload, DownloadRequestOriginalURLDirectDownload)
{
    runTest(adoptNS([[DownloadRequestOriginalURLNavigationDelegate alloc] init]).get(), adoptNS([[DownloadRequestOriginalURLDelegate alloc] initWithExpectedOriginalURL:sourceURL]).get(), sourceURL);
}

TEST(_WKDownload, DownloadRequestOriginalURLDirectDownloadWithLoadedContent)
{
    RetainPtr webView = adoptNS([[WKWebView alloc] initWithFrame:NSMakeRect(0, 0, 800, 600)]);
    RetainPtr navigationDelegate = adoptNS([[DownloadRequestOriginalURLNavigationDelegate alloc] init]);
    [webView setNavigationDelegate:navigationDelegate.get()];
    RetainPtr downloadDelegate = adoptNS([[DownloadRequestOriginalURLDelegate alloc] initWithExpectedOriginalURL:sourceURL]);
    [[[webView configuration] processPool] _setDownloadDelegate:downloadDelegate.get()];

    expectedUserInitiatedState = false;
    NSURL *contentURL = [NSBundle.test_resourcesBundle URLForResource:@"simple2" withExtension:@"html"];
    // Here is to test if the original URL can be set correctly when the current document
    // is completely unrelated to the download.
    [webView loadRequest:[NSURLRequest requestWithURL:contentURL]];
    [webView loadRequest:[NSURLRequest requestWithURL:sourceURL]];
    [downloadDelegate waitUntilDone];
}

@interface BlobDownloadDelegate : LegacyDownloadDelegateBase
@end

@implementation BlobDownloadDelegate {
    RetainPtr<_WKDownload> _download;
    String _destinationPath;
    long long _expectedContentLength;
    uint64_t _receivedContentLength;
}

- (void)_downloadDidStart:(_WKDownload *)download
{
    EXPECT_NULL(_download);
    EXPECT_NOT_NULL(download);
    EXPECT_TRUE([[[[download request] URL] scheme] isEqualToString:@"blob"]);
    EXPECT_EQ(expectedUserInitiatedState, download.wasUserInitiated);
    _download = download;
}

- (void)_download:(_WKDownload *)download didReceiveResponse:(NSURLResponse *)response
{
    hasReceivedResponse = true;
    EXPECT_EQ(_download, download);
    EXPECT_EQ(_expectedContentLength, 0U);
    EXPECT_EQ(_receivedContentLength, 0U);
    EXPECT_TRUE([[[response URL] scheme] isEqualToString:@"blob"]);
    _expectedContentLength = [response expectedContentLength];
}

- (void)_download:(_WKDownload *)download didReceiveData:(uint64_t)length
{
    EXPECT_EQ(_download, download);
    _receivedContentLength += length;
}

IGNORE_WARNINGS_BEGIN("deprecated-implementations")
- (NSString *)_download:(_WKDownload *)download decideDestinationWithSuggestedFilename:(NSString *)filename allowOverwrite:(BOOL *)allowOverwrite
IGNORE_WARNINGS_END
{
    EXPECT_TRUE(hasReceivedResponse);
    EXPECT_EQ(_download, download);

    _destinationPath = FileSystem::createTemporaryFile("TestWebKitAPI"_s);
    EXPECT_TRUE(!_destinationPath.isEmpty());

    *allowOverwrite = YES;
    return _destinationPath.createNSString().autorelease();
}

- (void)_downloadDidFinish:(_WKDownload *)download
{
    EXPECT_EQ(_download, download);
    EXPECT_EQ(expectedUserInitiatedState, download.wasUserInitiated);
    EXPECT_TRUE(_expectedContentLength == NSURLResponseUnknownLength || static_cast<uint64_t>(_expectedContentLength) == _receivedContentLength);
    NSString* expectedContent = @"{\"x\":42,\"s\":\"hello, world\"}";
    NSData* expectedData = [expectedContent dataUsingEncoding:NSUTF8StringEncoding];
    EXPECT_TRUE([[[NSFileManager defaultManager] contentsAtPath:_destinationPath.createNSString().get()] isEqualToData:expectedData]);
    FileSystem::deleteFile(_destinationPath.impl());
    [self notifyDone];
}

@end

@interface DownloadBlobURLNavigationDelegate : NSObject <WKNavigationDelegate>
@end

@implementation DownloadBlobURLNavigationDelegate
- (void)webView:(WKWebView *)webView decidePolicyForNavigationAction:(WKNavigationAction *)navigationAction decisionHandler:(void (^)(WKNavigationActionPolicy))decisionHandler
{
    if ([navigationAction.request.URL.scheme isEqualToString:@"blob"])
        decisionHandler(_WKNavigationActionPolicyDownload);
    else
        decisionHandler(WKNavigationActionPolicyAllow);
}
@end

TEST(_WKDownload, DownloadRequestBlobURL)
{
    NSURL *originalURL = [NSBundle.test_resourcesBundle URLForResource:@"DownloadRequestBlobURL" withExtension:@"html"];
    runTest(adoptNS([[DownloadBlobURLNavigationDelegate alloc] init]).get(), adoptNS([[BlobDownloadDelegate alloc] init]).get(), originalURL);
}

@interface RedirectedDownloadDelegate : LegacyDownloadDelegateBase
@end

@implementation RedirectedDownloadDelegate {
    String _destinationPath;
}

- (void)_downloadDidStart:(_WKDownload *)download
{
    EXPECT_NOT_NULL(download);
    EXPECT_EQ(expectedOriginatingWebView, download.originatingWebView);
    EXPECT_EQ(expectedUserInitiatedState, download.wasUserInitiated);
}

IGNORE_WARNINGS_BEGIN("deprecated-implementations")
- (NSString *)_download:(_WKDownload *)download decideDestinationWithSuggestedFilename:(NSString *)filename allowOverwrite:(BOOL *)allowOverwrite
IGNORE_WARNINGS_END
{
    _destinationPath = FileSystem::createTemporaryFile("TestWebKitAPI"_s);
    EXPECT_TRUE(!_destinationPath.isEmpty());
    *allowOverwrite = YES;
    return _destinationPath.createNSString().autorelease();
}

- (void)_download:(_WKDownload *)download didReceiveServerRedirectToURL:(NSURL *)url
{
    if (!redirectCount)
        EXPECT_STREQ("http://redirect/?pass", [url.absoluteString UTF8String]);
    else
        EXPECT_STREQ("http://pass/", [url.absoluteString UTF8String]);
    ++redirectCount = true;
}

- (void)_downloadDidFinish:(_WKDownload *)download
{
    EXPECT_EQ(expectedUserInitiatedState, download.wasUserInitiated);

    NSArray<NSURL *> *redirectChain = download.redirectChain;
    EXPECT_EQ(3U, redirectChain.count);
    if (redirectChain.count > 0)
        EXPECT_STREQ("http://redirect/?redirect/?pass", [redirectChain[0].absoluteString UTF8String]);
    if (redirectChain.count > 1)
        EXPECT_STREQ("http://redirect/?pass", [redirectChain[1].absoluteString UTF8String]);
    if (redirectChain.count > 2)
        EXPECT_STREQ("http://pass/", [redirectChain[2].absoluteString UTF8String]);

    FileSystem::deleteFile(_destinationPath.impl());
    [self notifyDone];
}

@end

TEST(_WKDownload, RedirectedDownload)
{
    [TestProtocol registerWithScheme:@"http"];

    redirectCount = 0;

    RetainPtr configuration = adoptNS([[WKWebViewConfiguration alloc] init]);
    RetainPtr webView = adoptNS([[TestWKWebView alloc] initWithFrame:CGRectMake(0, 0, 800, 600) configuration:configuration.get()]);
    RetainPtr downloadDelegate = adoptNS([[RedirectedDownloadDelegate alloc] init]);
    [[[webView configuration] processPool] _setDownloadDelegate:downloadDelegate.get()];

    // Do 2 loads in the same view to make sure the redirect chain is properly cleared between loads.
    [webView synchronouslyLoadHTMLString:@"<div>First load</div>"];
    [webView synchronouslyLoadHTMLString:@"<a id='link' href='http://redirect/?redirect/?pass'>test</a>"];

    expectedOriginatingWebView = webView.get();
    expectedUserInitiatedState = true;

    RetainPtr navigationDelegate = adoptNS([[DownloadNavigationDelegate alloc] init]);
    [webView setNavigationDelegate:navigationDelegate.get()];
    [webView objectByEvaluatingJavaScriptWithUserGesture:@"document.getElementById('link').click();"];

    [downloadDelegate waitUntilDoneAllowingEarlyCompletion];
    EXPECT_EQ(1U, redirectCount);

    [TestProtocol unregister];
}

TEST(_WKDownload, RedirectedLoadConvertedToDownload)
{
    [TestProtocol registerWithScheme:@"http"];

    RetainPtr navigationDelegate = adoptNS([[ConvertResponseToDownloadNavigationDelegate alloc] init]);
    RetainPtr downloadDelegate = adoptNS([[RedirectedDownloadDelegate alloc] init]);

    RetainPtr webView = adoptNS([[WKWebView alloc] initWithFrame:NSMakeRect(0, 0, 800, 600)]);
    [webView setNavigationDelegate:navigationDelegate.get()];
    [[[webView configuration] processPool] _setDownloadDelegate:downloadDelegate.get()];

    expectedOriginatingWebView = webView.get();
    expectedUserInitiatedState = false;
    redirectCount = 0;
    hasReceivedResponse = false;
    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"http://redirect/?redirect/?pass"]]];
    [downloadDelegate waitUntilDone];
    EXPECT_EQ(0U, redirectCount);

    [TestProtocol unregister];
}

TEST(_WKDownload, RedirectedSubframeLoadConvertedToDownload)
{
    [TestProtocol registerWithScheme:@"http"];

    RetainPtr navigationDelegate = adoptNS([[ConvertResponseToDownloadNavigationDelegate alloc] init]);
    RetainPtr downloadDelegate = adoptNS([[RedirectedDownloadDelegate alloc] init]);

    RetainPtr webView = adoptNS([[WKWebView alloc] initWithFrame:NSMakeRect(0, 0, 800, 600)]);
    [webView setNavigationDelegate:navigationDelegate.get()];
    [[[webView configuration] processPool] _setDownloadDelegate:downloadDelegate.get()];

    expectedOriginatingWebView = webView.get();
    expectedUserInitiatedState = false;
    redirectCount = 0;
    hasReceivedResponse = false;
    [webView loadHTMLString:@"<body><iframe src='http://redirect/?redirect/?pass'></iframe></body>" baseURL:nil];
    [downloadDelegate waitUntilDone];
    EXPECT_EQ(0U, redirectCount);

    [TestProtocol unregister];
}

TEST(_WKDownload, RedirectedSubframeLoadConvertedToDownloadWithSiteIsolation)
{
    [TestProtocol registerWithScheme:@"http"];

    RetainPtr navigationDelegate = adoptNS([[ConvertResponseToDownloadNavigationDelegate alloc] init]);
    RetainPtr downloadDelegate = adoptNS([[RedirectedDownloadDelegate alloc] init]);

    RetainPtr configuration = adoptNS([[WKWebViewConfiguration alloc] init]);
    TestWebKitAPI::enableSiteIsolation(configuration.get());
    TestWebKitAPI::setFeatureEnabled(configuration.get(), @"SiteIsolationSharedProcessEnabled", false);

    RetainPtr webView = adoptNS([[WKWebView alloc] initWithFrame:NSMakeRect(0, 0, 800, 600) configuration:configuration.get()]);
    [webView setNavigationDelegate:navigationDelegate.get()];
    [[[webView configuration] processPool] _setDownloadDelegate:downloadDelegate.get()];

    expectedOriginatingWebView = webView.get();
    expectedUserInitiatedState = false;
    redirectCount = 0;
    hasReceivedResponse = false;
    [webView loadHTMLString:@"<body><iframe src='http://redirect/?redirect/?pass'></iframe></body>" baseURL:[NSURL URLWithString:@"http://pass/"]];
    [downloadDelegate waitUntilDone];
    EXPECT_EQ(0U, redirectCount);

    [TestProtocol unregister];
}

static bool downloadHasDecidedDestination;

@interface CancelDownloadWhileDecidingDestinationDelegate : LegacyDownloadDelegateBase
@end

@implementation CancelDownloadWhileDecidingDestinationDelegate
- (void)_downloadDidFinish:(_WKDownload *)download
{
    EXPECT_TRUE(false);
    [self notifyDone];
}

- (void)_download:(_WKDownload *)download didFailWithError:(NSError *)error
{
    EXPECT_TRUE(false);
    [self notifyDone];
}

- (void)_downloadDidCancel:(_WKDownload *)download
{
    [self notifyDone];
}

- (void)_download:(_WKDownload *)download decideDestinationWithSuggestedFilename:(NSString *)filename completionHandler:(void (^)(BOOL allowOverwrite, NSString *destination))completionHandler
{
    [download cancel];
    [self waitUntilDone];
    completionHandler(YES, @"/tmp/WebKitAPITest/_WKDownload");
    downloadHasDecidedDestination = true;
}
@end

TEST(_WKDownload, DownloadCanceledWhileDecidingDestination)
{
    [TestProtocol registerWithScheme:@"http"];

    RetainPtr navigationDelegate = adoptNS([[DownloadNavigationDelegate alloc] init]);
    RetainPtr downloadDelegate = adoptNS([[CancelDownloadWhileDecidingDestinationDelegate alloc] init]);

    RetainPtr webView = adoptNS([[WKWebView alloc] initWithFrame:NSMakeRect(0, 0, 800, 600)]);
    [webView setNavigationDelegate:navigationDelegate.get()];
    [[[webView configuration] processPool] _setDownloadDelegate:downloadDelegate.get()];

    downloadHasDecidedDestination = false;
    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"http://pass"]]];

    TestWebKitAPI::Util::run(&downloadHasDecidedDestination);

    [TestProtocol unregister];
}

@interface BlobWithUSDZExtensionDownloadDelegate : LegacyDownloadDelegateBase
@end

@implementation BlobWithUSDZExtensionDownloadDelegate {
    String _destinationPath;
}

- (void)_download:(_WKDownload *)download decideDestinationWithSuggestedFilename:(NSString *)filename completionHandler:(void (^)(BOOL allowOverwrite, NSString *destination))completionHandler
{
    EXPECT_TRUE([filename hasSuffix:@".usdz"]);

    _destinationPath = FileSystem::createTemporaryFile(String { filename });
    EXPECT_TRUE(!_destinationPath.isEmpty());

    completionHandler(YES, _destinationPath.createNSString().get());
}

- (void)_downloadDidFinish:(_WKDownload *)download
{
    FileSystem::deleteFile(_destinationPath.impl());
    [self notifyDone];
}

@end

TEST(_WKDownload, SystemPreviewUSDZBlobNaming)
{
    NSURL *originalURL = [NSBundle.test_resourcesBundle URLForResource:@"SystemPreviewBlobNaming" withExtension:@"html"];
    runTest(adoptNS([[DownloadBlobURLNavigationDelegate alloc] init]).get(), adoptNS([[BlobWithUSDZExtensionDownloadDelegate alloc] init]).get(), originalURL);
}

@interface DownloadAttributeTestDelegate : NSObject <WKNavigationDelegate, _WKDownloadDelegate>
@property (nonatomic, readonly) bool didFinishNavigation;
@property (nonatomic, readonly) bool didStartProvisionalNavigation;
@property (nonatomic, readonly) bool downloadDidStart;
@property (nonatomic) WKNavigationActionPolicy navigationActionPolicy;
@end

@implementation DownloadAttributeTestDelegate

- (instancetype)init
{
    if ((self = [super init]))
        _navigationActionPolicy = WKNavigationActionPolicyAllow;

    return self;
}

- (void)waitForDidFinishNavigation
{
    TestWebKitAPI::Util::run(&_didFinishNavigation);
    _didStartProvisionalNavigation = false;
    _didFinishNavigation = false;
}

- (void)waitForDownloadDidStart
{
    TestWebKitAPI::Util::run(&_downloadDidStart);
}

- (void)webView:(WKWebView *)webView didFinishNavigation:(WKNavigation *)navigation
{
    _didFinishNavigation = true;
}

- (void)webView:(WKWebView *)webView didStartProvisionalNavigation:(WKNavigation *)navigation
{
    _didStartProvisionalNavigation = true;
}

- (void)webView:(WKWebView *)webView decidePolicyForNavigationAction:(WKNavigationAction *)navigationAction decisionHandler:(void (^)(WKNavigationActionPolicy))decisionHandler
{
    decisionHandler(_navigationActionPolicy);
}

- (void)_downloadDidStart:(_WKDownload *)download
{
    _downloadDidStart = true;
}

@end

TEST(_WKDownload, DownloadAttributeDoesNotStartDownloads)
{
    RetainPtr delegate = adoptNS([[DownloadAttributeTestDelegate alloc] init]);

    RetainPtr configuration = adoptNS([[WKWebViewConfiguration alloc] init]);
    configuration.get()._allowTopNavigationToDataURLs = YES;
    RetainPtr webView = adoptNS([[WKWebView alloc] initWithFrame:NSMakeRect(0, 0, 800, 600) configuration:configuration.get()]);

    [webView setNavigationDelegate:delegate.get()];
    [webView configuration].processPool._downloadDelegate = delegate.get();

    [webView loadHTMLString:@"<a id='link' href='data:,test' download>Click me!</a>" baseURL:nil];
    [delegate waitForDidFinishNavigation];

    [webView evaluateJavaScript:@"document.getElementById('link').click();" completionHandler:nil];
    [delegate waitForDidFinishNavigation];
    EXPECT_FALSE([delegate downloadDidStart]);
}

TEST(_WKDownload, StartDownloadWithDownloadAttribute)
{
    RetainPtr delegate = adoptNS([[DownloadAttributeTestDelegate alloc] init]);

    RetainPtr configuration = adoptNS([[WKWebViewConfiguration alloc] init]);
    configuration.get()._allowTopNavigationToDataURLs = YES;
    RetainPtr webView = adoptNS([[WKWebView alloc] initWithFrame:NSMakeRect(0, 0, 800, 600) configuration:configuration.get()]);

    [webView setNavigationDelegate:delegate.get()];
    [webView configuration].processPool._downloadDelegate = delegate.get();

    [webView loadHTMLString:@"<a id='link' href='data:,test' download>Click me!</a>" baseURL:nil];
    [delegate waitForDidFinishNavigation];

    [delegate setNavigationActionPolicy:_WKNavigationActionPolicyDownload];
    [webView evaluateJavaScript:@"document.getElementById('link').click();" completionHandler:nil];
    [delegate waitForDownloadDidStart];
    EXPECT_FALSE([delegate didStartProvisionalNavigation]);
}

static bool didDownloadStart;

@interface WaitUntilDownloadCanceledDelegate : LegacyDownloadDelegateBase
@end

@implementation WaitUntilDownloadCanceledDelegate

- (void)_downloadDidStart:(_WKDownload *)download
{
    didDownloadStart = true;
    [download.originatingWebView _killWebContentProcessAndResetState];
}

- (void)_download:(_WKDownload *)download didFailWithError:(NSError *)error
{
    EXPECT_WK_STREQ(error.domain, NSURLErrorDomain);
    EXPECT_EQ(error.code, NSURLErrorCancelled);
    [self notifyDone];
}

@end

TEST(_WKDownload, CrashAfterDownloadDidFinishWhenDownloadProxyHoldsTheLastRefOnWebProcessPool)
{
    RetainPtr navigationDelegate = adoptNS([[DownloadNavigationDelegate alloc] init]);
    RetainPtr downloadDelegate = adoptNS([[WaitUntilDownloadCanceledDelegate alloc] init]);
    WeakObjCPtr<WKProcessPool> processPool;
    @autoreleasepool {
        RetainPtr<WKWebView> webView = adoptNS([[WKWebView alloc] initWithFrame:NSMakeRect(0, 0, 800, 600)]);
        [webView setNavigationDelegate:navigationDelegate.get()];
        processPool = [webView configuration].processPool;
        [webView configuration].processPool._downloadDelegate = downloadDelegate.get();
        [webView loadRequest:[NSURLRequest requestWithURL:sourceURL]];

        didDownloadStart = false;
        TestWebKitAPI::Util::run(&didDownloadStart);
    }

    [downloadDelegate waitUntilDoneAllowingEarlyCompletion];
    EXPECT_NULL(processPool.get());
}

static bool receivedData;
static RetainPtr<NSString> destination;

@interface DownloadMonitorTestDelegate : NSObject <_WKDownloadDelegate>
- (void)waitForDidFail;
- (void)stopWaitingForDidFail;
@end

@implementation DownloadMonitorTestDelegate {
    bool didFail;
}

- (void)_downloadDidStart:(_WKDownload *)download
{
    didDownloadStart = true;
}

- (void)_download:(_WKDownload *)download didFailWithError:(NSError *)error
{
    EXPECT_WK_STREQ(error.domain, NSURLErrorDomain);
    EXPECT_EQ(error.code, NSURLErrorCancelled);
    didFail = true;
}

- (void)waitForDidFail
{
    didFail = false;
    while (!didFail)
        TestWebKitAPI::Util::spinRunLoop();
}

- (void)stopWaitingForDidFail
{
    EXPECT_FALSE(didFail);
    didFail = true;
}

- (void)_download:(_WKDownload *)download decideDestinationWithSuggestedFilename:(NSString *)filename completionHandler:(void (^)(BOOL allowOverwrite, NSString *destination))completionHandler
{
    EXPECT_TRUE([filename isEqualToString:@"filename.dat"]);
    destination = [NSTemporaryDirectory() stringByAppendingPathComponent:filename];
    completionHandler(YES, destination.get());
}

- (void)_download:(_WKDownload *)download didReceiveData:(uint64_t)length
{
    receivedData = true;
}

@end

namespace TestWebKitAPI {

void respondSlowly(const Connection& connection, double kbps)
{
    EXPECT_TRUE(isMainThread());

    const double writesPerSecond = 100;
    Vector<uint8_t> writeBuffer(static_cast<size_t>(1024 * kbps / writesPerSecond));
    auto before = MonotonicTime::now();
    connection.send(WTF::move(writeBuffer), [=] {
        double writeDuration = (MonotonicTime::now() - before).seconds();
        double desiredSleep = 1.0 / writesPerSecond;
        if (writeDuration < desiredSleep)
            usleep(USEC_PER_SEC * (desiredSleep - writeDuration));
        respondSlowly(connection, kbps);
    });
}

static RetainPtr<DownloadMonitorTestDelegate> monitorDelegate()
{
    static RetainPtr delegate = adoptNS([DownloadMonitorTestDelegate new]);
    return delegate;
}

RetainPtr<WKWebView> webViewWithDownloadMonitorSpeedMultiplier(size_t multiplier)
{
    static RetainPtr navigationDelegate = adoptNS([DownloadNavigationDelegate new]);
    RetainPtr processPoolConfiguration = adoptNS([_WKProcessPoolConfiguration new]);
    RetainPtr processPool = adoptNS([[WKProcessPool alloc] _initWithConfiguration:processPoolConfiguration.get()]);
    RetainPtr dataStoreConfiguration = adoptNS([_WKWebsiteDataStoreConfiguration new]);
    [dataStoreConfiguration setTestSpeedMultiplier:multiplier];
    RetainPtr webViewConfiguration = adoptNS([WKWebViewConfiguration new]);
    [webViewConfiguration setWebsiteDataStore:adoptNS([[WKWebsiteDataStore alloc] _initWithConfiguration:dataStoreConfiguration.get()]).get()];
    RetainPtr webView = adoptNS([[WKWebView alloc] initWithFrame:NSMakeRect(0, 0, 800, 600) configuration:webViewConfiguration.get()]);
    [webView setNavigationDelegate:navigationDelegate.get()];
    [webView configuration].processPool._downloadDelegate = monitorDelegate().get();
    return webView;
}

enum class AppReturnsToForeground : bool { No, Yes };
    
void downloadAtRate(double desiredKbps, unsigned speedMultiplier, AppReturnsToForeground returnToForeground = AppReturnsToForeground::No)
{
    HTTPServer server([=](const Connection& connection) {
        connection.receiveHTTPRequest([=](Vector<char>&&) {
            constexpr auto responseHeader =
            "HTTP/1.1 200 OK\r\n"
            "Content-Disposition: attachment; filename=\"filename.dat\"\r\n"
            "Content-Length: 100000000\r\n\r\n"_s;
            connection.send(responseHeader, [=] {
                respondSlowly(connection, desiredKbps);
            });
        });
    });
    
    auto webView = webViewWithDownloadMonitorSpeedMultiplier(speedMultiplier);
    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:[NSString stringWithFormat:@"http://127.0.0.1:%d/", server.port()]]]];
    receivedData = false;
    Util::run(&receivedData);
    // Start the DownloadMonitor's timer.
    [[webView configuration].websiteDataStore _synthesizeAppIsBackground:YES];
    if (returnToForeground == AppReturnsToForeground::Yes)
        [[webView configuration].websiteDataStore _synthesizeAppIsBackground:NO];
    [monitorDelegate() waitForDidFail];
    [[NSFileManager defaultManager] removeItemAtURL:[NSURL fileURLWithPath:destination.get() isDirectory:NO] error:nil];
}

TEST(_WKDownload, DownloadMonitorCancel)
{
    downloadAtRate(0.5, 120); // Should cancel in ~0.5 seconds
    downloadAtRate(1.5, 120); // Should cancel in ~2.5 seconds
}

TEST(_WKDownload, DISABLED_DownloadMonitorSurvive)
{
    __block BOOL timeoutReached = NO;
    dispatch_after(dispatch_time(DISPATCH_TIME_NOW, 2.5 * NSEC_PER_SEC), mainDispatchQueueSingleton(), ^{
        [monitorDelegate() stopWaitingForDidFail];
        timeoutReached = YES;
    });

    // Simulates an hour of downloading 150kb/s in 1 second.
    // Timeout should be reached before this is cancelled because the download rate is high enough.
    downloadAtRate(150.0, 3600);
    EXPECT_TRUE(timeoutReached);
}

// FIXME when rdar://129011312 is resolved.
#if PLATFORM(IOS)
TEST(_WKDownload, DISABLED_DownloadMonitorReturnToForeground)
#else
TEST(_WKDownload, DownloadMonitorReturnToForeground)
#endif
{
    __block BOOL timeoutReached = NO;
    dispatch_after(dispatch_time(DISPATCH_TIME_NOW, 2.5 * NSEC_PER_SEC), mainDispatchQueueSingleton(), ^{
        [monitorDelegate() stopWaitingForDidFail];
        timeoutReached = YES;
    });
    downloadAtRate(0.5, 120, AppReturnsToForeground::Yes);
    EXPECT_TRUE(timeoutReached);
}

} // namespace TestWebKitAPI

@interface TestDownloadNavigationResponseFromMemoryCacheDelegate : LegacyDownloadDelegateBase <WKNavigationDelegate>
@property (nonatomic) WKNavigationResponsePolicy responsePolicy;
@property (nonatomic, readonly) BOOL didFailProvisionalNavigation;
@property (nonatomic, readonly) BOOL didFinishNavigation;
@property (nonatomic, readonly) BOOL didStartDownload;
@end

@implementation TestDownloadNavigationResponseFromMemoryCacheDelegate

- (void)webView:(WKWebView *)webView didStartProvisionalNavigation:(WKNavigation *)navigation
{
    _didFailProvisionalNavigation = NO;
    _didFinishNavigation = NO;
    _didStartDownload = NO;
}

- (void)webView:(WKWebView *)webView didFailProvisionalNavigation:(WKNavigation *)navigation withError:(NSError *)error
{
    EXPECT_EQ(_WKErrorCodeFrameLoadInterruptedByPolicyChange, error.code);
    EXPECT_FALSE(_didFinishNavigation);
    EXPECT_WK_STREQ(_WKLegacyErrorDomain, error.domain);
    _didFailProvisionalNavigation = YES;
    if (_responsePolicy != WKNavigationResponsePolicyDownload || _didStartDownload)
        [self notifyDone];
}

- (void)webView:(WKWebView *)webView didFinishNavigation:(WKNavigation *)navigation
{
    EXPECT_FALSE(_didFailProvisionalNavigation);
    _didFinishNavigation = YES;
    if (_responsePolicy != WKNavigationResponsePolicyDownload || _didStartDownload)
        [self notifyDone];
}

- (void)_downloadDidStart:(_WKDownload *)download
{
    _didStartDownload = YES;
    if (_didFailProvisionalNavigation || _didFinishNavigation)
        [self notifyDone];
}

- (void)webView:(WKWebView *)webView decidePolicyForNavigationResponse:(WKNavigationResponse *)navigationResponse decisionHandler:(void (^)(WKNavigationResponsePolicy))decisionHandler
{
    decisionHandler(_responsePolicy);
}

@end

TEST(WebKit, DownloadNavigationResponseFromMemoryCache)
{
    [TestProtocol registerWithScheme:@"http"];
    TestProtocol.additionalResponseHeaders = @{ @"Cache-Control" : @"max-age=3600" };

    RetainPtr delegate = adoptNS([[TestDownloadNavigationResponseFromMemoryCacheDelegate alloc] init]);
    RetainPtr webView = adoptNS([[WKWebView alloc] init]);
    [webView setNavigationDelegate:delegate.get()];
    [webView configuration].processPool._downloadDelegate = delegate.get();

    NSURL *firstURL = [NSURL URLWithString:@"http://bundle-file/simple.html"];
    [delegate setResponsePolicy:WKNavigationResponsePolicyAllow];
    [webView loadRequest:[NSURLRequest requestWithURL:firstURL]];
    [delegate waitUntilDone];
    EXPECT_FALSE([delegate didFailProvisionalNavigation]);
    EXPECT_FALSE([delegate didStartDownload]);
    EXPECT_TRUE([delegate didFinishNavigation]);
    EXPECT_WK_STREQ(firstURL.absoluteString, [webView URL].absoluteString);

    NSURL *secondURL = [NSURL URLWithString:@"http://bundle-file/simple2.html"];
    [delegate setResponsePolicy:WKNavigationResponsePolicyDownload];
    [webView loadRequest:[NSURLRequest requestWithURL:secondURL]];
    [delegate waitUntilDone];
    EXPECT_FALSE([delegate didFinishNavigation]);
    EXPECT_TRUE([delegate didFailProvisionalNavigation]);
    EXPECT_TRUE([delegate didStartDownload]);
    EXPECT_WK_STREQ(firstURL.absoluteString, [webView URL].absoluteString);

    [delegate setResponsePolicy:WKNavigationResponsePolicyAllow];
    [webView loadRequest:[NSURLRequest requestWithURL:secondURL]];
    [delegate waitUntilDone];
    EXPECT_FALSE([delegate didFailProvisionalNavigation]);
    EXPECT_FALSE([delegate didStartDownload]);
    EXPECT_TRUE([delegate didFinishNavigation]);
    EXPECT_WK_STREQ(secondURL.absoluteString, [webView URL].absoluteString);

    [delegate setResponsePolicy:WKNavigationResponsePolicyAllow];
    [webView goBack];
    [delegate waitUntilDone];
    EXPECT_FALSE([delegate didFailProvisionalNavigation]);
    EXPECT_FALSE([delegate didStartDownload]);
    EXPECT_TRUE([delegate didFinishNavigation]);
    EXPECT_WK_STREQ(firstURL.absoluteString, [webView URL].absoluteString);

    [delegate setResponsePolicy:WKNavigationResponsePolicyDownload];
    [webView loadRequest:[NSURLRequest requestWithURL:secondURL]];
    [delegate waitUntilDone];
    EXPECT_FALSE([delegate didFinishNavigation]);
    EXPECT_TRUE([delegate didFailProvisionalNavigation]);
    EXPECT_TRUE([delegate didStartDownload]);
    EXPECT_WK_STREQ(firstURL.absoluteString, [webView URL].absoluteString);

    TestProtocol.additionalResponseHeaders = nil;
    [TestProtocol unregister];
}

@interface DownloadObserver : NSObject
@property (nonatomic, copy) void (^progressChangeCallback)(int64_t, int64_t);
@end

@implementation DownloadObserver

- (void)observeValueForKeyPath:(NSString *)keyPath ofObject:(id)object change:(NSDictionary<NSString *, id> *)change context:(void *)context
{
    if (self.progressChangeCallback) {
        NSProgress *progress = (NSProgress *)object;
        self.progressChangeCallback(progress.completedUnitCount, progress.totalUnitCount);
    }
}

@end

@interface DownloadCancelingDelegate : NSObject <WKDownloadDelegate>
@property (readonly) RetainPtr<NSData> resumeData;
@property (readonly) RetainPtr<NSString> path;
- (void)waitForResumeData;
@end

@implementation DownloadCancelingDelegate {
    RetainPtr<DownloadObserver> _observer;
}

- (void)download:(WKDownload *)download decideDestinationUsingResponse:(NSURLResponse *)response suggestedFilename:(NSString *)suggestedFilename completionHandler:(void (^)(NSURL *destination))completionHandler
{
    _path = createNSString(FileSystem::createTemporaryFile("TestWebKitAPI"_s)).get();
    EXPECT_TRUE(_path && [_path.get() length]);
    FileSystem::deleteFile(String(_path.get()).impl());

    _observer = adoptNS([DownloadObserver new]);
    _observer.get().progressChangeCallback = ^(int64_t bytesWritten, int64_t totalByteCount) {
        if (bytesWritten == 5000) {
            [download cancel:^(NSData *resumeData) {
                EXPECT_NOT_NULL(resumeData);
                _resumeData = resumeData;
            }];
        }
    };
    [download.progress addObserver:_observer.get() forKeyPath:@"completedUnitCount" options:NSKeyValueObservingOptionNew | NSKeyValueObservingOptionInitial context:nil];

    completionHandler([NSURL fileURLWithPath:_path.get()]);
}

- (void)waitForResumeData
{
    EXPECT_NULL(_resumeData);
    while (!_resumeData)
        TestWebKitAPI::Util::spinRunLoop();
}

@end

TEST(WKDownload, ResumedDownloadCanHandleAuthenticationChallenge)
{
    using namespace TestWebKitAPI;

    HTTPServer server([receivedFirstConnection = false] (Connection connection) mutable {
        if (!std::exchange(receivedFirstConnection, true)) {
            connection.receiveHTTPRequest([=](Vector<char>&&) {
                constexpr auto responseHeader =
                "HTTP/1.1 200 OK\r\n"
                "ETag: test\r\n"
                "Content-Length: 10000\r\n\r\n"_s;
                connection.send(responseHeader, [=] {
                    connection.send(Vector<uint8_t>(FillWith { }, 5000, 0));
                });
            });
            return;
        }
        connection.receiveHTTPRequest([=](Vector<char>&&) {
            constexpr auto challengeHeader =
            "HTTP/1.1 401 Unauthorized\r\n"
            "Date: Sat, 23 Mar 2019 06:29:01 GMT\r\n"
            "Content-Length: 0\r\n"
            "WWW-Authenticate: Basic realm=\"testrealm\"\r\n\r\n"_s;
            connection.send(challengeHeader, [=] {
                connection.receiveHTTPRequest([=](Vector<char>&&) {
                    constexpr auto responseHeader =
                    "HTTP/1.1 206 Partial Content\r\n"
                    "ETag: test\r\n"
                    "Content-Range: bytes 5000-9999/10000\r\n"
                    "Content-Length: 5000\r\n\r\n"_s;
                    connection.send(responseHeader, [=] {
                        connection.send(Vector<uint8_t>(FillWith { }, 5000, 1));
                    });
                });
            });
        });
    });

    RetainPtr webView = adoptNS([WKWebView new]);
    RetainPtr delegate1 = adoptNS([DownloadCancelingDelegate new]);

    NSURLRequest *request = [NSURLRequest requestWithURL:[NSURL URLWithString:[NSString stringWithFormat:@"http://127.0.0.1:%d/", server.port()]]];
    [webView startDownloadUsingRequest:request completionHandler:^(WKDownload *download) {
        download.delegate = delegate1.get();
    }];

    [delegate1 waitForResumeData];
    RetainPtr delegate2 = adoptNS([TestDownloadDelegate new]);
    __block bool didReceiveAuthenticationChallenge = false;
    delegate2.get().didReceiveAuthenticationChallenge = ^(WKDownload *, NSURLAuthenticationChallenge *, void (^completionHandler)(NSURLSessionAuthChallengeDisposition, NSURLCredential *)) {
        didReceiveAuthenticationChallenge = true;
        completionHandler(NSURLSessionAuthChallengeUseCredential, nil);
    };
    [webView resumeDownloadFromResumeData:[delegate1 resumeData].get() completionHandler:^(WKDownload *download) {
        download.delegate = delegate2.get();
    }];

    [delegate2 waitForDownloadDidFinish];
    EXPECT_TRUE(didReceiveAuthenticationChallenge);
}

template<size_t length>
String longString(Latin1Character c)
{
    Vector<Latin1Character> vector(FillWith { }, length, c);
    return vector.span();
}

enum class IncludeETag : bool { No, Yes };
enum class TerminateAfterFirstReply : bool { No, Yes };

static TestWebKitAPI::HTTPServer downloadTestServer(IncludeETag includeETag = IncludeETag::Yes, Function<void(TestWebKitAPI::Connection)>&& terminator = nullptr)
{
    return { [includeETag, terminator = WTF::move(terminator), connectionCount = 0](TestWebKitAPI::Connection connection) mutable {
        switch (++connectionCount) {
        case 1:
            connection.receiveHTTPRequest([includeETag, connection, terminator = WTF::move(terminator)] (Vector<char>&&) mutable {
                auto response = makeString(
                    "HTTP/1.1 200 OK\r\n"_s,
                    includeETag == IncludeETag::Yes ? "ETag: test\r\n"_s : ""_s,
                    "Content-Length: 10000\r\n"
                    "Content-Disposition: attachment; filename=\"example.txt\"\r\n"
                    "\r\n"_s, longString<5000>('a')
                );
                connection.send(WTF::move(response), [connection, terminator = WTF::move(terminator)] () mutable {
                    if (terminator)
                        terminator(connection);
                });
            });
            break;
        case 2:
            connection.receiveHTTPRequest([=](Vector<char>&& request) {
                EXPECT_TRUE(contains(request.span(), "Range: bytes=5000-\r\n"_span));
                connection.send(makeString(
                    "HTTP/1.1 206 Partial Content\r\n"
                    "ETag: test\r\n"
                    "Content-Length: 5000\r\n"
                    "Content-Range: bytes 5000-9999/10000\r\n"
                    "\r\n"_s, longString<5000>('b')
                ));
            });
            break;
        default:
            ASSERT_NOT_REACHED();
        }
    }};
}

static void checkResumedDownloadContents(NSURL *file)
{
    NSData *fileContents = [NSData dataWithContentsOfURL:file];
    EXPECT_EQ(fileContents.length, 10000u);
    EXPECT_TRUE(fileContents.bytes);
    if (fileContents.bytes && fileContents.length == 10000u) {
        for (size_t i = 0; i < 5000; i++)
            EXPECT_EQ(static_cast<const char*>(fileContents.bytes)[i], 'a');
        for (size_t i = 5000; i < 10000; i++)
            EXPECT_EQ(static_cast<const char*>(fileContents.bytes)[i], 'b');
    }
}

static TestWebKitAPI::HTTPServer simpleDownloadTestServer()
{
    return { [](TestWebKitAPI::Connection connection) {
        connection.receiveHTTPRequest([connection](Vector<char>&&) {
            connection.send(makeString(
                "HTTP/1.1 200 OK\r\n"
                "ETag: test\r\n"
                "Content-Length: 5000\r\n"
                "Content-Disposition: attachment; filename=\"example.txt\"\r\n"
                "\r\n"_s, longString<5000>('a')
            ));
        });
    }};
}

static void checkFileContents(NSURL *file, const String& expectedContents)
{
    NSData *fileContents = [NSData dataWithContentsOfURL:file];
    EXPECT_EQ(fileContents.length, expectedContents.length());
    for (size_t i = 0; i < fileContents.length; i++)
        EXPECT_EQ(static_cast<const char*>(fileContents.bytes)[i], expectedContents[i]);
}

static NSURL *tempFileThatDoesNotExist()
{
    NSURL *tempDir = [NSURL fileURLWithPath:[NSTemporaryDirectory() stringByAppendingPathComponent:@"DownloadTëst"] isDirectory:YES];
    [[NSFileManager defaultManager] createDirectoryAtURL:tempDir withIntermediateDirectories:YES attributes:nil error:nil];
    NSURL *file = [tempDir URLByAppendingPathComponent:@"example.txt"];
    [[NSFileManager defaultManager] removeItemAtURL:file error:nil];
    return file;
}

static NSURL *tempPDFThatDoesNotExist()
{
    NSURL *tempDir = [NSURL fileURLWithPath:[NSTemporaryDirectory() stringByAppendingPathComponent:@"DownloadTest"] isDirectory:YES];
    [[NSFileManager defaultManager] createDirectoryAtURL:tempDir withIntermediateDirectories:YES attributes:nil error:nil];
    NSURL *file = [tempDir URLByAppendingPathComponent:@"example.pdf"];
    [[NSFileManager defaultManager] removeItemAtURL:file error:nil];
    return file;
}

static NSURL *tempUSDZThatDoesNotExist()
{
    NSURL *tempDir = [NSURL fileURLWithPath:[NSTemporaryDirectory() stringByAppendingPathComponent:@"DownloadTest"] isDirectory:YES];
    [[NSFileManager defaultManager] createDirectoryAtURL:tempDir withIntermediateDirectories:YES attributes:nil error:nil];
    NSURL *file = [tempDir URLByAppendingPathComponent:@"example.usdz"];
    [[NSFileManager defaultManager] removeItemAtURL:file error:nil];
    return file;
}

TEST(WKDownload, Resume)
{
    using namespace TestWebKitAPI;
    auto server = downloadTestServer();

    RetainPtr expectedDownloadFile = tempFileThatDoesNotExist();

    RetainPtr navigationDelegate = adoptNS([TestNavigationDelegate new]);
    navigationDelegate.get().decidePolicyForNavigationResponse = ^(WKNavigationResponse *, void (^completionHandler)(WKNavigationResponsePolicy)) {
        completionHandler(WKNavigationResponsePolicyDownload);
    };

    enum class Callback : uint8_t { Start, WriteData, DecideDestination, Cancel, Finish };
    __block Vector<Callback> callbacks;
    __block bool didCancel = false;
    __block bool didFinish = false;
    __block bool receivedData = false;
    __block RetainPtr<WKDownload> download;
    __block RetainPtr<NSData> resumeData;

    RetainPtr downloadDelegate = adoptNS([TestDownloadDelegate new]);
    RetainPtr observer = adoptNS([DownloadObserver new]);

    navigationDelegate.get().navigationResponseDidBecomeDownload = ^(WKNavigationResponse *, WKDownload *downloadFromDelegate) {
        callbacks.append(Callback::Start);
        download = downloadFromDelegate;
        downloadFromDelegate.delegate = downloadDelegate.get();
        [downloadFromDelegate.progress addObserver:observer.get() forKeyPath:@"completedUnitCount" options:NSKeyValueObservingOptionNew | NSKeyValueObservingOptionInitial context:nil];
    };

    downloadDelegate.get().decideDestinationUsingResponse = ^(WKDownload *, NSURLResponse *, NSString *suggestedFilename, void (^completionHandler)(NSURL *)) {
        callbacks.append(Callback::DecideDestination);
        EXPECT_WK_STREQ("example.txt", suggestedFilename);
        completionHandler(expectedDownloadFile.get());
    };
    observer.get().progressChangeCallback = ^(int64_t bytesWritten, int64_t totalByteCount) {
        if (bytesWritten == (didCancel ? 10000 : 5000)) {
            callbacks.append(Callback::WriteData);
            EXPECT_EQ(bytesWritten, didCancel ? 10000 : 5000);
            EXPECT_EQ(totalByteCount, 10000);
            receivedData = true;
        }
    };
    downloadDelegate.get().downloadDidFinish = ^(WKDownload *) {
        callbacks.append(Callback::Finish);
        didFinish = true;
    };

    RetainPtr webView = adoptNS([WKWebView new]);
    [webView setNavigationDelegate:navigationDelegate.get()];
    [webView loadRequest:server.request()];
    Util::run(&receivedData);
    [download cancel:^(NSData *resumeDataFromCallback) {
        callbacks.append(Callback::Cancel);
        resumeData = resumeDataFromCallback;
        didCancel = true;
    }];
    Util::run(&didCancel);

    [webView resumeDownloadFromResumeData:resumeData.get() completionHandler:^(WKDownload *downloadFromCallback) {
        callbacks.append(Callback::Start);
        download = downloadFromCallback;
        downloadFromCallback.delegate = downloadDelegate.get();
        [downloadFromCallback.progress addObserver:observer.get() forKeyPath:@"completedUnitCount" options:NSKeyValueObservingOptionNew | NSKeyValueObservingOptionInitial context:nil];
    }];
    Util::run(&didFinish);

    EXPECT_EQ(callbacks.size(), 7u);
    EXPECT_EQ(callbacks[0], Callback::Start);
    EXPECT_EQ(callbacks[1], Callback::DecideDestination);
    EXPECT_EQ(callbacks[2], Callback::WriteData);
    EXPECT_EQ(callbacks[3], Callback::Cancel);
    EXPECT_EQ(callbacks[4], Callback::Start);
    EXPECT_EQ(callbacks[5], Callback::WriteData);
    EXPECT_EQ(callbacks[6], Callback::Finish);

    // Give CFNetwork enough time to unlink the downloaded file if it would have.
    // This makes failures like https://bugs.webkit.org/show_bug.cgi?id=211786 more reliable.
    usleep(10000);
    Util::spinRunLoop(10);
    usleep(10000);

    checkResumedDownloadContents(expectedDownloadFile.get());
}

enum class ResumeWithFailClosed : bool { No, Yes };

struct ResumeTestOutcome {
    RetainPtr<NSData> resumeData;
    bool resumeFinished { false };
};

enum class ThenResume : bool { No, Yes };

// Runs a download to 5000 of 10000 bytes, cancels it for resume data, then optionally resumes.
static ResumeTestOutcome runResumeTest(ResumeWithFailClosed failClosed, ThenResume thenResume = ThenResume::Yes)
{
    using namespace TestWebKitAPI;

    auto server = downloadTestServer();
    RetainPtr expectedDownloadFile = tempFileThatDoesNotExist();

    RetainPtr preferences = adoptNS([WKWebpagePreferences new]);
    [preferences _setNetworkConnectionIntegrityPolicy:failClosed == ResumeWithFailClosed::Yes
        ? _WKWebsiteNetworkConnectionIntegrityPolicyEnabled | _WKWebsiteNetworkConnectionIntegrityPolicyFailClosedForAllHosts
        : _WKWebsiteNetworkConnectionIntegrityPolicyNone];

    RetainPtr configuration = adoptNS([WKWebViewConfiguration new]);
    [configuration setDefaultWebpagePreferences:preferences.get()];

    RetainPtr navigationDelegate = adoptNS([TestNavigationDelegate new]);
    navigationDelegate.get().decidePolicyForNavigationResponse = ^(WKNavigationResponse *, void (^completionHandler)(WKNavigationResponsePolicy)) {
        completionHandler(WKNavigationResponsePolicyDownload);
    };

    __block bool receivedData = false;
    __block bool didCancel = false;
    __block bool didResume = false;
    __block bool resumeSettled = false;
    __block bool resumeFinished = false;
    __block RetainPtr<WKDownload> download;
    __block RetainPtr<NSData> resumeData;

    RetainPtr downloadDelegate = adoptNS([TestDownloadDelegate new]);
    RetainPtr observer = adoptNS([DownloadObserver new]);

    navigationDelegate.get().navigationResponseDidBecomeDownload = ^(WKNavigationResponse *, WKDownload *downloadFromDelegate) {
        download = downloadFromDelegate;
        downloadFromDelegate.delegate = downloadDelegate.get();
        [downloadFromDelegate.progress addObserver:observer.get() forKeyPath:@"completedUnitCount" options:NSKeyValueObservingOptionNew | NSKeyValueObservingOptionInitial context:nil];
    };
    downloadDelegate.get().decideDestinationUsingResponse = ^(WKDownload *, NSURLResponse *, NSString *, void (^completionHandler)(NSURL *)) {
        completionHandler(expectedDownloadFile.get());
    };
    observer.get().progressChangeCallback = ^(int64_t bytesWritten, int64_t) {
        if (!didCancel && bytesWritten == 5000)
            receivedData = true;
    };
    downloadDelegate.get().downloadDidFinish = ^(WKDownload *) {
        if (!didResume)
            return;
        resumeFinished = true;
        resumeSettled = true;
    };
    downloadDelegate.get().didFailWithError = ^(WKDownload *, NSError *, NSData *) {
        if (didResume)
            resumeSettled = true;
    };

    RetainPtr webView = adoptNS([[WKWebView alloc] initWithFrame:CGRectZero configuration:configuration.get()]);
    [webView setNavigationDelegate:navigationDelegate.get()];
    [webView loadRequest:server.request()];
    Util::run(&receivedData);

    [download cancel:^(NSData *resumeDataFromCallback) {
        resumeData = resumeDataFromCallback;
        didCancel = true;
    }];
    Util::run(&didCancel);
    EXPECT_NOT_NULL(resumeData.get());

    if (thenResume == ThenResume::Yes) {
        didResume = true;
        [webView resumeDownloadFromResumeData:resumeData.get() completionHandler:^(WKDownload *downloadFromCallback) {
            download = downloadFromCallback;
            downloadFromCallback.delegate = downloadDelegate.get();
        }];
        Util::run(&resumeSettled);
    }

    return { resumeData, resumeFinished };
}

static RetainPtr<NSDictionary> privacyInfoInResumeData(NSData *resumeData)
{
    return dynamic_objc_cast<NSDictionary>([NSPropertyListSerialization propertyListWithData:resumeData options:NSPropertyListImmutable format:nullptr error:nullptr]);
}

TEST(WKDownload, ResumeWithoutFailClosedPolicySucceeds)
{
    auto outcome = runResumeTest(ResumeWithFailClosed::No);
    EXPECT_TRUE(outcome.resumeFinished);

    RetainPtr info = privacyInfoInResumeData(outcome.resumeData.get());
    EXPECT_NULL([info objectForKey:@"WKAdvancedPrivacyProtections"]);
    EXPECT_NULL([info objectForKey:@"WKWasPrivateRelayed"]);
    EXPECT_NULL([info objectForKey:@"WKDownloadURL"]);
}

// The restart is narrowed to downloads that actually used the privacy proxy. Nothing in this test
// environment does, so a fail-closed download is still resumed. The restarted case needs a real
// Private Relay and so cannot be covered here.
TEST(WKDownload, ResumeWithFailClosedPolicyNotRelayedSucceeds)
{
    auto outcome = runResumeTest(ResumeWithFailClosed::Yes);
    EXPECT_TRUE(outcome.resumeFinished);
}

// Resume data is a file on disk, so it can be modified. One that records protections but no URL to
// restart from has to fail cleanly rather than resume without them.
TEST(WKDownload, ResumeWithoutRecordedURLIsRefused)
{
    using namespace TestWebKitAPI;

    auto outcome = runResumeTest(ResumeWithFailClosed::Yes, ThenResume::No);
    EXPECT_NOT_NULL(outcome.resumeData.get());

    RetainPtr recorded = privacyInfoInResumeData(outcome.resumeData.get());
    EXPECT_NOT_NULL([recorded objectForKey:@"WKAdvancedPrivacyProtections"]);

    RetainPtr tamperedInfo = adoptNS([[NSMutableDictionary alloc] initWithDictionary:recorded.get()]);
    [tamperedInfo setObject:@YES forKey:@"WKWasPrivateRelayed"];
    [tamperedInfo removeObjectForKey:@"WKDownloadURL"];
    RetainPtr tamperedResumeData = [NSPropertyListSerialization dataWithPropertyList:tamperedInfo.get() format:NSPropertyListXMLFormat_v1_0 options:0 error:nullptr];
    EXPECT_NOT_NULL(tamperedResumeData.get());

    __block bool didFail = false;
    __block RetainPtr<NSError> failureError;
    RetainPtr delegate = adoptNS([TestDownloadDelegate new]);
    delegate.get().didFailWithError = ^(WKDownload *, NSError *error, NSData *) {
        failureError = error;
        didFail = true;
    };
    delegate.get().downloadDidFinish = ^(WKDownload *) {
        EXPECT_FALSE(true);
        didFail = true;
    };

    RetainPtr webView = adoptNS([WKWebView new]);
    [webView resumeDownloadFromResumeData:tamperedResumeData.get() completionHandler:^(WKDownload *download) {
        download.delegate = delegate.get();
    }];
    Util::run(&didFail);

    EXPECT_NOT_NULL(failureError.get());
    EXPECT_WK_STREQ([failureError domain], _WKLegacyErrorDomain);
    EXPECT_EQ([failureError code], kWKErrorInternal);
}

TEST(WKDownload, ResumeDataRecordsPrivacyInfo)
{
    auto outcome = runResumeTest(ResumeWithFailClosed::Yes);

    RetainPtr info = privacyInfoInResumeData(outcome.resumeData.get());
    EXPECT_NOT_NULL(info.get());
    RetainPtr protections = dynamic_objc_cast<NSNumber>([info objectForKey:@"WKAdvancedPrivacyProtections"]);
    EXPECT_NOT_NULL(protections.get());
    EXPECT_NE([protections unsignedShortValue], 0U);
    RetainPtr wasPrivateRelayed = dynamic_objc_cast<NSNumber>([info objectForKey:@"WKWasPrivateRelayed"]);
    EXPECT_NOT_NULL(wasPrivateRelayed.get());
    EXPECT_FALSE([wasPrivateRelayed boolValue]);

    // Recorded so that a download which must be restarted to apply its protections can be.
    RetainPtr url = dynamic_objc_cast<NSString>([info objectForKey:@"WKDownloadURL"]);
    EXPECT_NOT_NULL(url.get());
    EXPECT_TRUE([url hasPrefix:@"http://127.0.0.1:"]);
}

@interface DownloadTestSchemeDelegate : NSObject <WKNavigationDelegate>
@end

@implementation DownloadTestSchemeDelegate
- (void)webView:(WKWebView *)webView decidePolicyForNavigationResponse:(WKNavigationResponse *)navigationResponse decisionHandler:(void (^)(WKNavigationResponsePolicy))decisionHandler
{
    if ([navigationResponse.response.URL.absoluteString hasSuffix:@"/download"])
        decisionHandler(WKNavigationResponsePolicyDownload);
    else
        decisionHandler(WKNavigationResponsePolicyAllow);
}
@end

@interface DownloadSecurityOriginDelegate : LegacyDownloadDelegateBase
- (instancetype)initWithServerPort:(uint16_t)serverPort webView:(WKWebView *)webView;
@end

@implementation DownloadSecurityOriginDelegate {
    uint16_t _serverPort;
    WKWebView *_webView;
}

- (instancetype)initWithServerPort:(uint16_t)serverPort webView:(WKWebView *)webView
{
    if (!(self = [super init]))
        return nil;

    _serverPort = serverPort;
    _webView = webView;
    return self;
}

- (void)_downloadDidStart:(_WKDownload *)download
{
    EXPECT_TRUE([download.originatingFrame.securityOrigin.protocol isEqualToString:@"http"]);
    EXPECT_TRUE([download.originatingFrame.securityOrigin.host isEqualToString:@"127.0.0.1"]);
    EXPECT_EQ(download.originatingFrame.securityOrigin.port, _serverPort);
    EXPECT_FALSE(download.originatingFrame.mainFrame);
    EXPECT_EQ(download.originatingFrame.webView, _webView);
    [self notifyDone];
}

@end

static constexpr auto documentText = R"DOCDOCDOC(
<script>
function loaded()
{
    document.getElementById("thelink").click();
}
</script>
<body onload="loaded();">
<a id="thelink" href="download">Click me</a>
</body>
)DOCDOCDOC"_s;

TEST(_WKDownload, SubframeSecurityOrigin)
{
    RetainPtr navigationDelegate = adoptNS([[DownloadTestSchemeDelegate alloc] init]);

    RetainPtr webView = adoptNS([[WKWebView alloc] initWithFrame:NSMakeRect(0, 0, 800, 600)]);
    [webView setNavigationDelegate:navigationDelegate.get()];

    TestWebKitAPI::HTTPServer server({
        { "/page"_s, { documentText } },
        { "/download"_s, { documentText } },
    });
    RetainPtr downloadDelegate = adoptNS([[DownloadSecurityOriginDelegate alloc] initWithServerPort:server.port() webView:webView.get()]);
    [[[webView configuration] processPool] _setDownloadDelegate:downloadDelegate.get()];

    [webView loadHTMLString:[NSString stringWithFormat:@"<body><iframe src='http://127.0.0.1:%d/page'></iframe></body>", server.port()] baseURL:nil];
    [downloadDelegate waitUntilDone];
}

@interface DownloadAttributeAllowedSchemeHandler : NSObject <WKURLSchemeHandler>
@end

@implementation DownloadAttributeAllowedSchemeHandler

- (void)webView:(WKWebView *)webView startURLSchemeTask:(id<WKURLSchemeTask>)task
{
    // Same scheme and host for both, so the download attribute is not dropped as cross origin.
    NSString *html = [task.request.URL.absoluteString containsString:@"target"]
        ? @"<body>target</body>"
        : @"<a id='dl' download='name.html' href='download-attribute-allowed://host/target'>dl</a>";
    RetainPtr response = adoptNS([[NSHTTPURLResponse alloc] initWithURL:task.request.URL statusCode:200 HTTPVersion:@"HTTP/1.1" headerFields:@{ @"Content-Type": @"text/html" }]);
    [task didReceiveResponse:response.get()];
    [task didReceiveData:[html dataUsingEncoding:NSUTF8StringEncoding]];
    [task didFinish];
}

- (void)webView:(WKWebView *)webView stopURLSchemeTask:(id<WKURLSchemeTask>)task
{
}

@end

@interface DownloadAttributeNewerNavigationSchemeHandler : NSObject <WKURLSchemeHandler>
// The second load is held so that a decision arriving then finds it provisional, with no document yet.
@property (nonatomic, strong) id<WKURLSchemeTask> pendingSecondTask;
- (void)finishPendingSecondTask;
@end

@implementation DownloadAttributeNewerNavigationSchemeHandler

- (void)respondToTask:(id<WKURLSchemeTask>)task withHTML:(NSString *)html
{
    RetainPtr response = adoptNS([[NSHTTPURLResponse alloc] initWithURL:task.request.URL statusCode:200 HTTPVersion:@"HTTP/1.1" headerFields:@{ @"Content-Type": @"text/html" }]);
    [task didReceiveResponse:response.get()];
    [task didReceiveData:[html dataUsingEncoding:NSUTF8StringEncoding]];
    [task didFinish];
}

- (void)webView:(WKWebView *)webView startURLSchemeTask:(id<WKURLSchemeTask>)task
{
    // One scheme and host throughout, so the download attribute is not dropped as cross origin.
    if ([task.request.URL.path isEqualToString:@"/main"]) {
        [self respondToTask:task withHTML:@"<a id='dl' download='downloadFilename' href='download-attribute-identity://host/downloadTarget'>dl</a>"];
        return;
    }

    self.pendingSecondTask = task;
}

- (void)finishPendingSecondTask
{
    [self respondToTask:self.pendingSecondTask withHTML:@"<script>document.title = 'scriptRan'</script><body>second</body>"];
    self.pendingSecondTask = nil;
}

- (void)webView:(WKWebView *)webView stopURLSchemeTask:(id<WKURLSchemeTask>)task
{
}

@end

namespace TestWebKitAPI {

static void checkCallbackRecord(TestDownloadDelegate *delegate, Vector<DownloadCallback> expectedCallbacks)
{
    auto actualCallbacks = delegate.takeCallbackRecord;
    EXPECT_EQ(actualCallbacks.size(), expectedCallbacks.size());
    for (size_t i = 0; i < std::min(actualCallbacks.size(), expectedCallbacks.size()); i++)
        EXPECT_EQ(actualCallbacks[i], expectedCallbacks[i]);
}

#if PLATFORM(MAC)
static void expectHardQuarantine(NSURL *url, bool expected)
{
    auto file = std::unique_ptr<_qtn_file, QuarantineFileDeleter>(qtn_file_alloc());
    if (!file) {
        ASSERT_NOT_REACHED();
        return;
    }

    auto error = qtn_file_init_with_path(file.get(), url.fileSystemRepresentation);
    if (error) {
        ASSERT_NOT_REACHED();
        return;
    }

    uint32_t flags = qtn_file_get_flags(file.get());
    EXPECT_EQ(!!(flags & QTN_FLAG_HARD), expected);
}
#else
static void expectHardQuarantine(NSURL *, bool) { }
#endif

TEST(WKDownload, FinishSuccessfully)
{
    auto server = simpleDownloadTestServer();
    RetainPtr expectedDownloadFile = tempFileThatDoesNotExist();
    RetainPtr delegate = adoptNS([TestDownloadDelegate new]);
    RetainPtr webView = adoptNS([WKWebView new]);
    [webView setNavigationDelegate:delegate.get()];

    delegate.get().navigationResponseDidBecomeDownload = ^(WKWebView *, WKNavigationResponse *, WKDownload *download) {
        download.delegate = delegate.get();
        delegate.get().decideDestinationUsingResponse = ^(WKDownload *download, NSURLResponse *, NSString *, void (^completionHandler)(NSURL *)) {
            EXPECT_NULL(download.progress.fileURL);
            completionHandler(expectedDownloadFile.get());
            EXPECT_NOT_NULL(download.progress.fileURL);
            EXPECT_WK_STREQ(download.progress.fileURL.absoluteString, expectedDownloadFile.get().absoluteString);
        };
    };
    [webView loadRequest:server.request()];
    [delegate waitForDownloadDidFinish];

    checkFileContents(expectedDownloadFile.get(), longString<5000>('a'));
    expectHardQuarantine(expectedDownloadFile.get(), false);

    checkCallbackRecord(delegate.get(), {
        DownloadCallback::NavigationAction,
        DownloadCallback::NavigationResponse,
        DownloadCallback::NavigationResponseBecameDownload,
        DownloadCallback::DecideDestination,
#if HAVE(MODERN_DOWNLOADPROGRESS)
        DownloadCallback::DecidePlaceholderPolicy,
#endif
        DownloadCallback::DidFinish
    });
}

static void resumeAndFinishDownload(NSData *resumeData, NSURL *destination)
{
    __block RetainPtr<WKDownload> retainedDownload;
    @autoreleasepool {
        checkFileContents(destination, longString<5000>('a'));

        RetainPtr delegate = adoptNS([TestDownloadDelegate new]);
        RetainPtr webView = adoptNS([WKWebView new]);

        [webView resumeDownloadFromResumeData:resumeData completionHandler:^(WKDownload *download) {
            retainedDownload = download;
            EXPECT_NULL(download.delegate);
        }];
        while (!retainedDownload)
            Util::spinRunLoop();
        
        __block bool downloadedSecond5k = false;
        EXPECT_NULL(retainedDownload.get().delegate);
        retainedDownload.get().delegate = delegate.get();
        delegate.get().decideDestinationUsingResponse = ^(WKDownload *, NSURLResponse *, NSString *, void (^completionHandler)(NSURL *)) {
            ASSERT_NOT_REACHED();
        };

        RetainPtr observer = adoptNS([DownloadObserver new]);
        observer.get().progressChangeCallback = ^(int64_t bytesWritten, int64_t totalByteCount) {
            if (bytesWritten == 10000) {
                EXPECT_EQ(totalByteCount, 10000);
                downloadedSecond5k = true;
            }
        };
        [retainedDownload.get().progress addObserver:observer.get() forKeyPath:@"completedUnitCount" options:NSKeyValueObservingOptionNew | NSKeyValueObservingOptionInitial context:nil];

        __block bool didFinish = false;
        delegate.get().downloadDidFinish = ^(WKDownload *download) {
            EXPECT_EQ(retainedDownload.get(), download);
            EXPECT_TRUE(downloadedSecond5k);
            didFinish = true;
        };

        Util::run(&didFinish);

        [retainedDownload.get().progress removeObserver:observer.get() forKeyPath:@"completedUnitCount" context:nil];

        checkResumedDownloadContents(destination);
        checkCallbackRecord(delegate.get(), {
            DownloadCallback::DidFinish
        });
        EXPECT_EQ(retainedDownload.get().webView, webView.get());
        EXPECT_NOT_NULL(retainedDownload.get().webView);
    }
    EXPECT_NOT_NULL(retainedDownload.get());
    EXPECT_NULL(retainedDownload.get().webView);
}

static void waitForFirst5k(RetainPtr<WKDownload>& download)
{
    __block bool downloadedFirst5k = false;
    
    RetainPtr observer = adoptNS([DownloadObserver new]);
    observer.get().progressChangeCallback = ^(int64_t bytesWritten, int64_t totalByteCount) {
        if (bytesWritten == 5000) {
            EXPECT_EQ(totalByteCount, 10000);
            downloadedFirst5k = true;
        }
    };
    while (!download)
        Util::spinRunLoop();
    [download.get().progress addObserver:observer.get() forKeyPath:@"completedUnitCount" options:NSKeyValueObservingOptionNew | NSKeyValueObservingOptionInitial context:nil];
    Util::run(&downloadedFirst5k);
    [download.get().progress removeObserver:observer.get() forKeyPath:@"completedUnitCount" context:nil];
}

TEST(WKDownload, CancelAndResume)
{
    auto server = downloadTestServer();
    RetainPtr expectedDownloadFile = tempFileThatDoesNotExist();
    RetainPtr delegate = adoptNS([TestDownloadDelegate new]);
    RetainPtr webView = adoptNS([WKWebView new]);
    [webView setNavigationDelegate:delegate.get()];

    __block RetainPtr<WKDownload> retainedDownload;
    delegate.get().navigationResponseDidBecomeDownload = ^(WKWebView *, WKNavigationResponse *, WKDownload *download) {
        retainedDownload = download;
        download.delegate = delegate.get();
        delegate.get().decideDestinationUsingResponse = ^(WKDownload *, NSURLResponse *, NSString *, void (^completionHandler)(NSURL *)) {
            completionHandler(expectedDownloadFile.get());
        };
    };

    [webView loadRequest:server.request()];
    waitForFirst5k(retainedDownload);
    expectHardQuarantine(expectedDownloadFile.get(), true);

    __block RetainPtr<NSData> retainedResumeData;
    [retainedDownload cancel:^(NSData *resumeData) {
        retainedResumeData = resumeData;
    }];

    while (!retainedResumeData)
        Util::spinRunLoop();
    resumeAndFinishDownload(retainedResumeData.get(), expectedDownloadFile.get());
    expectHardQuarantine(expectedDownloadFile.get(), false);
    checkCallbackRecord(delegate.get(), {
        DownloadCallback::NavigationAction,
        DownloadCallback::NavigationResponse,
        DownloadCallback::NavigationResponseBecameDownload,
        DownloadCallback::DecideDestination,
#if HAVE(MODERN_DOWNLOADPROGRESS)
        DownloadCallback::DecidePlaceholderPolicy,
#endif
    });
}

TEST(WKDownload, FailAndResume)
{
    RetainPtr delegate = adoptNS([TestDownloadDelegate new]);
    RetainPtr<WKDownload> retainedDownload;
    auto server = downloadTestServer(IncludeETag::Yes, [&] (TestWebKitAPI::Connection connection) {
        waitForFirst5k(retainedDownload);
        connection.terminate();
    });
    RetainPtr expectedDownloadFile = tempFileThatDoesNotExist();
    RetainPtr webView = adoptNS([WKWebView new]);
    [webView setNavigationDelegate:delegate.get()];

    RetainPtr<NSData> retainedResumeData;
    delegate.get().navigationResponseDidBecomeDownload = makeBlockPtr([&](WKWebView *, WKNavigationResponse *, WKDownload *download) {
        retainedDownload = download;
        download.delegate = delegate.get();
        delegate.get().decideDestinationUsingResponse = ^(WKDownload *, NSURLResponse *, NSString *, void (^completionHandler)(NSURL *)) {
            completionHandler(expectedDownloadFile.get());
        };
        delegate.get().didFailWithError = ^(WKDownload *download, NSError *error, NSData *resumeData) {
            EXPECT_EQ(download, retainedDownload.get());
            EXPECT_WK_STREQ(error.domain, NSURLErrorDomain);
            EXPECT_EQ(error.code, NSURLErrorNetworkConnectionLost);
            retainedResumeData = resumeData;
        };
    }).get();

    [webView loadRequest:server.request()];

    while (!retainedResumeData)
        Util::spinRunLoop();
    resumeAndFinishDownload(retainedResumeData.get(), expectedDownloadFile.get());
    checkCallbackRecord(delegate.get(), {
        DownloadCallback::NavigationAction,
        DownloadCallback::NavigationResponse,
        DownloadCallback::NavigationResponseBecameDownload,
        DownloadCallback::DecideDestination,
#if HAVE(MODERN_DOWNLOADPROGRESS)
        DownloadCallback::DecidePlaceholderPolicy,
#endif
        DownloadCallback::DidFailWithError,
    });
}

TEST(WKDownload, CancelNoResumeData)
{
    auto server = downloadTestServer(IncludeETag::No);
    RetainPtr expectedDownloadFile = tempFileThatDoesNotExist();
    RetainPtr delegate = adoptNS([TestDownloadDelegate new]);
    RetainPtr webView = adoptNS([WKWebView new]);
    [webView setNavigationDelegate:delegate.get()];

    __block RetainPtr<WKDownload> retainedDownload;
    delegate.get().navigationResponseDidBecomeDownload = ^(WKWebView *, WKNavigationResponse *, WKDownload *download) {
        retainedDownload = download;
        download.delegate = delegate.get();
        delegate.get().decideDestinationUsingResponse = ^(WKDownload *, NSURLResponse *, NSString *, void (^completionHandler)(NSURL *)) {
            completionHandler(expectedDownloadFile.get());
        };
    };
    [webView loadRequest:server.request()];
    waitForFirst5k(retainedDownload);

    __block bool done = false;
    [retainedDownload cancel:^(NSData *resumeData) {
        EXPECT_NULL(resumeData);
        done = true;
    }];
    Util::run(&done);
    checkFileContents(expectedDownloadFile.get(), longString<5000>('a'));
    checkCallbackRecord(delegate.get(), {
        DownloadCallback::NavigationAction,
        DownloadCallback::NavigationResponse,
        DownloadCallback::NavigationResponseBecameDownload,
        DownloadCallback::DecideDestination,
#if HAVE(MODERN_DOWNLOADPROGRESS)
        DownloadCallback::DecidePlaceholderPolicy,
#endif
    });
}

TEST(WKDownload, FailNoResumeData)
{
    RetainPtr delegate = adoptNS([TestDownloadDelegate new]);
    RetainPtr<WKDownload> retainedDownload;
    auto server = downloadTestServer(IncludeETag::No, [&] (TestWebKitAPI::Connection connection) {
        waitForFirst5k(retainedDownload);
        connection.terminate();
    });
    RetainPtr expectedDownloadFile = tempFileThatDoesNotExist();
    RetainPtr webView = adoptNS([WKWebView new]);
    [webView setNavigationDelegate:delegate.get()];

    bool done = false;
    delegate.get().navigationResponseDidBecomeDownload = makeBlockPtr([&](WKWebView *, WKNavigationResponse *, WKDownload *download) {
        retainedDownload = download;
        download.delegate = delegate.get();
        delegate.get().decideDestinationUsingResponse = ^(WKDownload *, NSURLResponse *, NSString *, void (^completionHandler)(NSURL *)) {
            completionHandler(expectedDownloadFile.get());
        };
        delegate.get().didFailWithError = makeBlockPtr([&](WKDownload *, NSError *error, NSData *resumeData) {
            EXPECT_WK_STREQ(error.domain, NSURLErrorDomain);
            EXPECT_EQ(error.code, NSURLErrorNetworkConnectionLost);
            EXPECT_NULL(resumeData);
            done = true;
        }).get();
    }).get();
    [webView loadRequest:server.request()];
    Util::run(&done);
    checkFileContents(expectedDownloadFile.get(), longString<5000>('a'));
    checkCallbackRecord(delegate.get(), {
        DownloadCallback::NavigationAction,
        DownloadCallback::NavigationResponse,
        DownloadCallback::NavigationResponseBecameDownload,
        DownloadCallback::DecideDestination,
#if HAVE(MODERN_DOWNLOADPROGRESS)
        DownloadCallback::DecidePlaceholderPolicy,
#endif
        DownloadCallback::DidFailWithError
    });
}

// FIXME: Make this work in CFNetwork.
#if HAVE(CFNET_RESPONSE_CALLBACK_WITH_NO_CONTENT)

TEST(WKDownload, ResumeAfterZeroBytesReceived)
{
    std::optional<TestWebKitAPI::Connection> serverConnection;
    HTTPServer server([connectionCount = 0, &serverConnection](TestWebKitAPI::Connection connection) mutable {
        switch (++connectionCount) {
        case 1:
            serverConnection = connection;
            connection.receiveHTTPRequest([=](Vector<char>&&) {
                connection.send(
                    "HTTP/1.1 200 OK\r\n"
                    "ETag: test\r\n"
                    "Content-Disposition: attachment; filename=\"example.txt\"\r\n"
                    "\r\n"
                );
            });
            break;
        case 2:
            connection.receiveHTTPRequest([=](Vector<char>&& request) {
                EXPECT_TRUE(strnstr(request.data(), "Range: bytes=5000-\r\n", request.size()));
                connection.send(makeString(
                    "HTTP/1.1 200 OK\r\n"
                    "ETag: test\r\n"
                    "Content-Length: 100\r\n"
                    "\r\n"_s, longString<100>('x')
                ));
            });
            break;
        default:
            ASSERT_NOT_REACHED();
        }
    });

    RetainPtr expectedDownloadFile = tempFileThatDoesNotExist();
    RetainPtr delegate = adoptNS([TestDownloadDelegate new]);
    RetainPtr webView = adoptNS([WKWebView new]);
    webView.navigationDelegate = delegate.get();

    delegate.get().navigationResponseDidBecomeDownload = ^(WKWebView *, WKNavigationResponse *, WKDownload *download) {
        download.delegate = delegate.get();
    };
    delegate.get().decideDestinationUsingResponse = [&](WKDownload *, NSURLResponse *, NSString *, void (^completionHandler)(NSURL *)) {
        completionHandler(expectedDownloadFile.get());
        serverConnection->terminate();
    };
    __block RetainPtr<NSData> retainedResumeData;
    delegate.get().didFailWithError = ^(WKDownload *, NSError *error, NSData *resumeData) {
        EXPECT_WK_STREQ(error.domain, NSURLErrorDomain);
        EXPECT_EQ(error.code, NSURLErrorNetworkConnectionLost);
        retainedResumeData = resumeData;
    };
    __block bool downloadFinished = false;
    delegate.get().downloadDidFinish = ^(WKDownload *) {
        downloadFinished = true;
    };

    [webView loadRequest:server.request()];
    while (!retainedResumeData)
        Util::spinRunLoop();

    EXPECT_FALSE([[NSFileManager defaultManager] fileExistsAtPath:expectedDownloadFile.get().path]);
    EXPECT_FALSE(downloadFinished);
    [webView resumeDownloadFromResumeData:retainedResumeData.get() completionHandler:^(WKDownload *download) {
        download.delegate = delegate.get();
    }];
    Util::run(&downloadFinished);
    checkFileContents(expectedDownloadFile.get(), longString<100>('x'));

    checkCallbackRecord(delegate.get(), {
        DownloadCallback::NavigationAction,
        DownloadCallback::NavigationResponse,
        DownloadCallback::NavigationResponseBecameDownload,
        DownloadCallback::DecideDestination,
        DownloadCallback::DidFailWithError,
        DownloadCallback::DidFinish
    });
}

#endif

void testResumeAfterMutatingDisk(NSURLRequest *serverRequest, NSURL *expectedDownloadFile, void(^mutateFile)(void))
{
    RetainPtr delegate = adoptNS([TestDownloadDelegate new]);
    RetainPtr webView = adoptNS([WKWebView new]);
    [webView setNavigationDelegate:delegate.get()];

    __block RetainPtr<WKDownload> retainedDownload;
    delegate.get().navigationResponseDidBecomeDownload = ^(WKWebView *, WKNavigationResponse *, WKDownload *download) {
        retainedDownload = download;
        download.delegate = delegate.get();
        delegate.get().decideDestinationUsingResponse = ^(WKDownload *download, NSURLResponse *, NSString *, void (^completionHandler)(NSURL *)) {
            completionHandler(expectedDownloadFile);
        };
    };

    [webView loadRequest:serverRequest];
    waitForFirst5k(retainedDownload);

    __block RetainPtr<NSData> retainedResumeData;
    [retainedDownload cancel:^(NSData *resumeData) {
        retainedResumeData = resumeData;
    }];

    while (!retainedResumeData)
        Util::spinRunLoop();

    checkFileContents(expectedDownloadFile, longString<5000>('a'));

    mutateFile();

    __block bool didFinish = false;
    [webView resumeDownloadFromResumeData:retainedResumeData.get() completionHandler:^(WKDownload *download) {
        download.delegate = delegate.get();
        delegate.get().downloadDidFinish = ^(WKDownload *) {
            didFinish = true;
        };
    }];
    Util::run(&didFinish);
    checkCallbackRecord(delegate.get(), {
        DownloadCallback::NavigationAction,
        DownloadCallback::NavigationResponse,
        DownloadCallback::NavigationResponseBecameDownload,
        DownloadCallback::DecideDestination,
#if HAVE(MODERN_DOWNLOADPROGRESS)
        DownloadCallback::DecidePlaceholderPolicy,
#endif
        DownloadCallback::DidFinish
    });
}

TEST(WKDownload, ResumeWithoutInitialDataOnDisk)
{
    HTTPServer server([connectionCount = 0](TestWebKitAPI::Connection connection) mutable {
        switch (++connectionCount) {
        case 1:
            connection.receiveHTTPRequest([=](Vector<char>&&) {
                connection.send(makeString(
                    "HTTP/1.1 200 OK\r\n"
                    "ETag: test\r\n"
                    "Content-Length: 10000\r\n"
                    "Content-Disposition: attachment; filename=\"example.txt\"\r\n"
                    "\r\n"_s,
                    longString<5000>('a')
                ));
            });
            break;
        case 2:
            connection.receiveHTTPRequest([=](Vector<char>&& request) {
                EXPECT_FALSE(contains(request.span(), "Range"_span));
                connection.send(makeString(
                    "HTTP/1.1 200 OK\r\n"
                    "ETag: test\r\n"
                    "Content-Length: 10000\r\n"
                    "\r\n"_s,
                    longString<10000>('x')
                ));
            });
            break;
        default:
            ASSERT_NOT_REACHED();
        }
    });

    RetainPtr expectedDownloadFile = tempFileThatDoesNotExist();
    testResumeAfterMutatingDisk(server.request(), expectedDownloadFile.get(), ^{
        NSError *error = nil;
        [[NSFileManager defaultManager] removeItemAtURL:expectedDownloadFile.get() error:&error];
        EXPECT_NULL(error);
    });

    checkFileContents(expectedDownloadFile.get(), longString<10000>('x'));
}

TEST(WKDownload, ResumeWithExtraInitialDataOnDisk)
{
    HTTPServer server([connectionCount = 0](TestWebKitAPI::Connection connection) mutable {
        switch (++connectionCount) {
        case 1:
            connection.receiveHTTPRequest([=](Vector<char>&&) {
                connection.send(makeString(
                    "HTTP/1.1 200 OK\r\n"
                    "ETag: test\r\n"
                    "Content-Length: 10000\r\n"
                    "Content-Disposition: attachment; filename=\"example.txt\"\r\n"
                    "\r\n"_s,
                    longString<5000>('a')
                ));
            });
            break;
        case 2:
            connection.receiveHTTPRequest([=](Vector<char>&& request) {
                EXPECT_TRUE(contains(request.span(), "Range: bytes=5000-\r\n"_span));
                connection.send(makeString(
                    "HTTP/1.1 206 Partial Content\r\n"
                    "ETag: test\r\n"
                    "Content-Range: bytes 5000-9999/10000\r\n"
                    "Content-Length: 5000\r\n"
                    "\r\n"_s,
                    longString<10000>('d')
                ));
            });
            break;
        default:
            ASSERT_NOT_REACHED();
        }
    });

    RetainPtr expectedDownloadFile = tempFileThatDoesNotExist();
    testResumeAfterMutatingDisk(server.request(), expectedDownloadFile.get(), ^{
        NSError *error = nil;
        [[NSFileManager defaultManager] removeItemAtURL:expectedDownloadFile.get() error:&error];
        EXPECT_NULL(error);
        EXPECT_TRUE([[makeString(longString<3000>('b'), longString<2000>('c')).createNSString() dataUsingEncoding:NSUTF8StringEncoding] writeToURL:expectedDownloadFile.get() atomically:YES]);
    });

    checkFileContents(expectedDownloadFile.get(), makeString(longString<3000>('b'), longString<2000>('c'), longString<5000>('d')));
}

TEST(WKDownload, ResumeWithInvalidResumeData)
{
    RetainPtr expectedDownloadFile = tempFileThatDoesNotExist();
    EXPECT_TRUE([[@"initial data on disk" dataUsingEncoding:NSUTF8StringEncoding] writeToURL:expectedDownloadFile.get() atomically:YES]);
    RetainPtr webView = adoptNS([WKWebView new]);
    bool caughtException = false;
    @try {
        [webView resumeDownloadFromResumeData:[@"invalid resume data" dataUsingEncoding:NSUTF8StringEncoding] completionHandler:^(WKDownload *download) {
            ASSERT_NOT_REACHED();
        }];
    } @catch (NSException *e) {
        EXPECT_WK_STREQ(e.name, NSInvalidArgumentException);
        caughtException = true;
    }
    EXPECT_TRUE(caughtException);
}

TEST(WKDownload, ResumeCantReconnect)
{
    auto server = downloadTestServer();
    RetainPtr expectedDownloadFile = tempFileThatDoesNotExist();
    RetainPtr delegate = adoptNS([TestDownloadDelegate new]);
    RetainPtr webView = adoptNS([WKWebView new]);
    [webView setNavigationDelegate:delegate.get()];

    __block RetainPtr<WKDownload> retainedDownload;
    delegate.get().navigationResponseDidBecomeDownload = ^(WKWebView *, WKNavigationResponse *, WKDownload *download) {
        retainedDownload = download;
        download.delegate = delegate.get();
        delegate.get().decideDestinationUsingResponse = ^(WKDownload *, NSURLResponse *, NSString *, void (^completionHandler)(NSURL *)) {
            completionHandler(expectedDownloadFile.get());
        };
    };
    [webView loadRequest:server.request()];
    waitForFirst5k(retainedDownload);

    checkFileContents(expectedDownloadFile.get(), longString<5000>('a'));

    __block RetainPtr<NSData> retainedResumeData;
    [retainedDownload cancel:^(NSData *resumeData) {
        retainedResumeData = resumeData;
    }];
    while (!retainedResumeData)
        Util::spinRunLoop();

    server.cancel();

    retainedDownload = nil;
    [webView resumeDownloadFromResumeData:retainedResumeData.get() completionHandler:^(WKDownload *download) {
        retainedDownload = download;
        EXPECT_NULL(download.delegate);
    }];
    while (!retainedDownload)
        Util::spinRunLoop();

    retainedDownload.get().delegate = delegate.get();
    __block bool done = false;
    delegate.get().didFailWithError = ^(WKDownload *, NSError *error, NSData *resumeData) {
        EXPECT_WK_STREQ(error.domain, NSURLErrorDomain);
        EXPECT_EQ(error.code, NSURLErrorCannotConnectToHost);
        EXPECT_NOT_NULL(resumeData);
        done = true;
    };
    Util::run(&done);
    checkCallbackRecord(delegate.get(), {
        DownloadCallback::NavigationAction,
        DownloadCallback::NavigationResponse,
        DownloadCallback::NavigationResponseBecameDownload,
        DownloadCallback::DecideDestination,
#if HAVE(MODERN_DOWNLOADPROGRESS)
        DownloadCallback::DecidePlaceholderPolicy,
#endif
        DownloadCallback::DidFailWithError
    });
}

TEST(WKDownload, UnknownContentLength)
{
    HTTPServer server([](Connection connection) {
        connection.receiveHTTPRequest([=](Vector<char>&&) {
            connection.send(makeString("HTTP/1.1 200 OK\r\n\r\n"_s, longString<5000>('a')));
        });
    });
    RetainPtr expectedDownloadFile = tempFileThatDoesNotExist();
    RetainPtr delegate = adoptNS([TestDownloadDelegate new]);
    RetainPtr webView = adoptNS([WKWebView new]);
    [webView setNavigationDelegate:delegate.get()];

    __block bool done = false;
    RetainPtr observer = adoptNS([DownloadObserver new]);
    observer.get().progressChangeCallback = ^(int64_t bytesWritten, int64_t totalByteCount) {
        EXPECT_EQ(totalByteCount, -1);
        if (bytesWritten == 5000)
            done = true;
    };

    __block RetainPtr<WKDownload> retainedDownload;
    delegate.get().navigationResponseDidBecomeDownload = ^(WKWebView *, WKNavigationResponse *, WKDownload *download) {
        download.delegate = delegate.get();
        retainedDownload = download;
        delegate.get().decideDestinationUsingResponse = ^(WKDownload *, NSURLResponse *, NSString *, void (^completionHandler)(NSURL *)) {
            completionHandler(expectedDownloadFile.get());
        };
        [download.progress addObserver:observer.get() forKeyPath:@"completedUnitCount" options:NSKeyValueObservingOptionNew | NSKeyValueObservingOptionInitial context:nil];
    };
    [webView loadRequest:server.request()];
    Util::run(&done);
    [retainedDownload.get().progress removeObserver:observer.get() forKeyPath:@"completedUnitCount" context:nil];
    checkFileContents(expectedDownloadFile.get(), longString<5000>('a'));

    checkCallbackRecord(delegate.get(), {
        DownloadCallback::NavigationAction,
        DownloadCallback::NavigationResponse,
        DownloadCallback::NavigationResponseBecameDownload,
        DownloadCallback::DecideDestination,
#if HAVE(MODERN_DOWNLOADPROGRESS)
        DownloadCallback::DecidePlaceholderPolicy,
#endif
    });
}

TEST(WKDownload, InvalidArguments)
{
    RetainPtr webView = adoptNS([WKWebView new]);
    __block bool caughtException = false;
    auto server = downloadTestServer();
    RetainPtr delegate = adoptNS([TestDownloadDelegate new]);
    [webView startDownloadUsingRequest:server.request() completionHandler:^(WKDownload *download) {
        download.delegate = delegate.get();
        delegate.get().decideDestinationUsingResponse = ^(WKDownload *, NSURLResponse *, NSString *, void (^completionHandler)(NSURL *)) {
            @try {
                completionHandler([NSURL URLWithString:@"https://webkit.org/"]);
            } @catch (NSException *e) {
                EXPECT_WK_STREQ(e.name, NSInvalidArgumentException);
                caughtException = true;
            }
        };
    }];
    Util::run(&caughtException);
    checkCallbackRecord(delegate.get(), {
        DownloadCallback::DecideDestination,
#if HAVE(MODERN_DOWNLOADPROGRESS)
        DownloadCallback::DecidePlaceholderPolicy,
#endif
    });
}

static HTTPServer redirectServer()
{
    return {{
        { "/"_s, { 301, {{ "Location"_s, "/redirectTarget"_s }, { "Custom-Name"_s, "Custom-Value"_s }} } },
        { "/redirectTarget"_s, { "hi"_s } },
    }};
}

TEST(WKDownload, RedirectAllow)
{
    auto server = redirectServer();
    RetainPtr expectedDownloadFile = tempFileThatDoesNotExist();
    RetainPtr delegate = adoptNS([TestDownloadDelegate new]);
    RetainPtr webView = adoptNS([WKWebView new]);
    [webView setNavigationDelegate:delegate.get()];

    RetainPtr serverRequest = adoptNS([server.request() mutableCopy]);
    [serverRequest setHTTPBody:[@"body" dataUsingEncoding:NSUTF8StringEncoding]];

    __block bool finishedDownload = false;
    [webView startDownloadUsingRequest:serverRequest.get() completionHandler:^(WKDownload *download) {
        download.delegate = delegate.get();
        delegate.get().willPerformHTTPRedirection = ^(WKDownload *, NSHTTPURLResponse *response, NSURLRequest *request, void (^completionHandler)(WKDownloadRedirectPolicy)) {
            EXPECT_NULL(request.HTTPBody); // FIXME: We probably want to make this non-null.
            EXPECT_WK_STREQ(response.URL.absoluteString, [serverRequest URL].absoluteString);
            EXPECT_EQ(response.statusCode, 301);
            EXPECT_WK_STREQ(response.allHeaderFields[@"Custom-Name"], "Custom-Value");
            EXPECT_WK_STREQ(request.URL.absoluteString, [[serverRequest URL] URLByAppendingPathComponent:@"redirectTarget"].absoluteString);
            completionHandler(WKDownloadRedirectPolicyAllow);
        };
        delegate.get().decideDestinationUsingResponse = ^(WKDownload *download, NSURLResponse *response, NSString *suggestedFilename, void (^completionHandler)(NSURL *)) {
            EXPECT_WK_STREQ(suggestedFilename, "redirectTarget.txt");
            EXPECT_WK_STREQ(response.URL.path, "/redirectTarget");
            EXPECT_WK_STREQ(download.originalRequest.URL.path, "/");
            EXPECT_WK_STREQ(download.originalRequest.URL.absoluteString, [serverRequest URL].absoluteString);
            completionHandler(expectedDownloadFile.get());
        };
        delegate.get().downloadDidFinish = ^(WKDownload *) {
            finishedDownload = true;
        };
    }];
    Util::run(&finishedDownload);

    checkFileContents(expectedDownloadFile.get(), "hi"_s);
    
    EXPECT_EQ(server.totalRequests(), 2u);

    checkCallbackRecord(delegate.get(), {
        DownloadCallback::WillRedirect,
        DownloadCallback::DecideDestination,
#if HAVE(MODERN_DOWNLOADPROGRESS)
        DownloadCallback::DecidePlaceholderPolicy,
#endif
        DownloadCallback::DidFinish
    });
}

TEST(WKDownload, RedirectCancel)
{
    auto server = redirectServer();
    RetainPtr serverRequest = server.request();
    RetainPtr delegate = adoptNS([TestDownloadDelegate new]);
    RetainPtr webView = adoptNS([WKWebView new]);
    [webView setNavigationDelegate:delegate.get()];

    __block bool cancelled = false;
    [webView startDownloadUsingRequest:server.request() completionHandler:^(WKDownload *download) {
        download.delegate = delegate.get();
        delegate.get().willPerformHTTPRedirection = ^(WKDownload *, NSHTTPURLResponse *response, NSURLRequest *request, void (^completionHandler)(WKDownloadRedirectPolicy)) {
            EXPECT_WK_STREQ(response.URL.absoluteString, serverRequest.get().URL.absoluteString);
            EXPECT_EQ(response.statusCode, 301);
            EXPECT_WK_STREQ(response.allHeaderFields[@"Custom-Name"], "Custom-Value");
            EXPECT_WK_STREQ(request.URL.absoluteString, [serverRequest.get().URL URLByAppendingPathComponent:@"redirectTarget"].absoluteString);
            completionHandler(WKDownloadRedirectPolicyCancel);
        };
        delegate.get().didFailWithError = ^(WKDownload *, NSError *error, NSData *resumeData) {
            EXPECT_NULL(resumeData);
            EXPECT_WK_STREQ(error.domain, NSURLErrorDomain);
            EXPECT_EQ(error.code, NSURLErrorCancelled);
            cancelled = true;
        };
    }];
    Util::run(&cancelled);
    checkCallbackRecord(delegate.get(), {
        DownloadCallback::WillRedirect,
        DownloadCallback::DidFailWithError
    });
    EXPECT_EQ(server.totalRequests(), 1u);
}

TEST(WKDownload, DownloadRequestFailure)
{
    HTTPServer server([] (Connection connection) {
        connection.terminate();
    });
    RetainPtr serverRequest = server.request();
    RetainPtr delegate = adoptNS([TestDownloadDelegate new]);
    RetainPtr webView = adoptNS([WKWebView new]);
    [webView setNavigationDelegate:delegate.get()];

    __block bool failed = false;
    [webView startDownloadUsingRequest:serverRequest.get() completionHandler:^(WKDownload *download) {
        download.delegate = delegate.get();
        delegate.get().didFailWithError = ^(WKDownload *download, NSError *error, NSData *resumeData) {
            EXPECT_WK_STREQ(error.domain, NSURLErrorDomain);
            EXPECT_EQ(error.code, NSURLErrorNetworkConnectionLost);
            failed = true;
        };
    }];
    Util::run(&failed);

    checkCallbackRecord(delegate.get(), {
        DownloadCallback::DidFailWithError,
    });

    failed = false;
    [webView startDownloadUsingRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"ftp:///"]] completionHandler:^(WKDownload *download) {
        download.delegate = delegate.get();
        delegate.get().didFailWithError = ^(WKDownload *download, NSError *error, NSData *resumeData) {
            EXPECT_WK_STREQ(error.domain, WebKitErrorDomain);
            EXPECT_EQ(error.code, 101);
            failed = true;
        };
    }];
    Util::run(&failed);

    checkCallbackRecord(delegate.get(), {
        DownloadCallback::DidFailWithError,
    });
}

TEST(WKDownload, DownloadRequest404)
{
    HTTPServer server({
        { "/"_s, { 404, { }, "http body"_s } }
    });
    RetainPtr expectedDownloadFile = tempFileThatDoesNotExist();
    RetainPtr delegate = adoptNS([TestDownloadDelegate new]);
    RetainPtr webView = adoptNS([WKWebView new]);
    [webView setNavigationDelegate:delegate.get()];

    __block bool didFinish = false;
    [webView startDownloadUsingRequest:server.request() completionHandler:^(WKDownload *download) {
        download.delegate = delegate.get();
        delegate.get().decideDestinationUsingResponse = ^(WKDownload *, NSURLResponse *, NSString *, void (^completionHandler)(NSURL *)) {
            completionHandler(expectedDownloadFile.get());
        };
        delegate.get().downloadDidFinish = ^(WKDownload *download) {
            didFinish = true;
        };
    }];
    Util::run(&didFinish);

    checkFileContents(expectedDownloadFile.get(), "http body"_s);

    checkCallbackRecord(delegate.get(), {
        DownloadCallback::DecideDestination,
#if HAVE(MODERN_DOWNLOADPROGRESS)
        DownloadCallback::DecidePlaceholderPolicy,
#endif
        DownloadCallback::DidFinish,
    });
}

#if HAVE(MODERN_DOWNLOADPROGRESS)
TEST(WKDownload, DecidePlaceholderPolicy)
{
    HTTPServer server({
        { "/"_s, { 404, { }, "http body"_s } }
    });
    RetainPtr expectedDownloadFile = tempFileThatDoesNotExist();
    RetainPtr delegate = adoptNS([TestDownloadDelegate new]);
    RetainPtr webView = adoptNS([WKWebView new]);
    [webView setNavigationDelegate:delegate.get()];

    __block bool didFinish = false;
    [webView startDownloadUsingRequest:server.request() completionHandler:^(WKDownload *download) {
        download.delegate = delegate.get();
        delegate.get().decideDestinationUsingResponse = ^(WKDownload *, NSURLResponse *, NSString *, void (^completionHandler)(NSURL *)) {
            completionHandler(expectedDownloadFile.get());
        };
        delegate.get().downloadDidFinish = ^(WKDownload *download) {
            didFinish = true;
        };
    }];
    Util::run(&didFinish);

    checkFileContents(expectedDownloadFile.get(), "http body"_s);

    checkCallbackRecord(delegate.get(), {
        DownloadCallback::DecideDestination,
        DownloadCallback::DecidePlaceholderPolicy,
        DownloadCallback::DidFinish,
    });
}

TEST(WKDownload, PlaceholderPolicyEnable)
{
    HTTPServer server({
        { "/"_s, { 404, { }, "http body"_s } }
    });
    RetainPtr expectedDownloadFile = tempFileThatDoesNotExist();
    RetainPtr delegate = adoptNS([TestDownloadDelegate new]);
    RetainPtr webView = adoptNS([WKWebView new]);
    [webView setNavigationDelegate:delegate.get()];

    __block bool didFinish = false;
    [webView startDownloadUsingRequest:server.request() completionHandler:^(WKDownload *download) {
        download.delegate = delegate.get();
        delegate.get().decideDestinationUsingResponse = ^(WKDownload *, NSURLResponse *, NSString *, void (^completionHandler)(NSURL *)) {
            completionHandler(expectedDownloadFile.get());
        };
        delegate.get().decidePlaceholderPolicy = ^(WKDownload *, void (^completionHandler)(WKDownloadPlaceholderPolicy, NSURL *)) {
            completionHandler(WKDownloadPlaceholderPolicyEnable, nil);
        };
        delegate.get().downloadDidFinish = ^(WKDownload *download) {
            didFinish = true;
        };
    }];
    Util::run(&didFinish);

    checkFileContents(expectedDownloadFile.get(), "http body"_s);

    checkCallbackRecord(delegate.get(), {
        DownloadCallback::DecideDestination,
        DownloadCallback::DecidePlaceholderPolicy,
#if !PLATFORM(IOS_SIMULATOR)
        DownloadCallback::DidReceivePlaceholderURL,
        DownloadCallback::DidReceiveFinalURL,
#endif
        DownloadCallback::DidFinish,
    });
}

TEST(WKDownload, PlaceholderPolicyDisable)
{
    HTTPServer server({
        { "/"_s, { 404, { }, "http body"_s } }
    });
    RetainPtr expectedDownloadFile = tempFileThatDoesNotExist();
    RetainPtr delegate = adoptNS([TestDownloadDelegate new]);
    RetainPtr webView = adoptNS([WKWebView new]);
    [webView setNavigationDelegate:delegate.get()];

    // manually create a placeholder file
    NSURL *tempDir = [NSURL fileURLWithPath:[NSTemporaryDirectory() stringByAppendingPathComponent:@"DownloadTëst"] isDirectory:YES];
    [[NSFileManager defaultManager] createDirectoryAtURL:tempDir withIntermediateDirectories:YES attributes:nil error:nil];
    NSURL *placeholderFile = [tempDir URLByAppendingPathComponent:@"placeholder.txt"];
    [[NSFileManager defaultManager] removeItemAtURL:placeholderFile error:nil];

    __block bool didFinish = false;
    [webView startDownloadUsingRequest:server.request() completionHandler:^(WKDownload *download) {
        download.delegate = delegate.get();
        delegate.get().decideDestinationUsingResponse = ^(WKDownload *, NSURLResponse *, NSString *, void (^completionHandler)(NSURL *)) {
            completionHandler(expectedDownloadFile.get());
        };
        delegate.get().decidePlaceholderPolicy = ^(WKDownload *, void (^completionHandler)(WKDownloadPlaceholderPolicy, NSURL *)) {
            completionHandler(WKDownloadPlaceholderPolicyDisable, placeholderFile);
        };
        delegate.get().downloadDidFinish = ^(WKDownload *download) {
            didFinish = true;
        };
    }];
    Util::run(&didFinish);

    checkFileContents(expectedDownloadFile.get(), "http body"_s);
    // The placeholder file is deleted once the file is succesfully downloaded.
    EXPECT_FALSE([[NSFileManager defaultManager] fileExistsAtPath:[placeholderFile path]]);

    checkCallbackRecord(delegate.get(), {
        DownloadCallback::DecideDestination,
        DownloadCallback::DecidePlaceholderPolicy,
        DownloadCallback::DidFinish,
    });
}

TEST(WKDownload, PlaceholderPolicyDisableWithNonExistentPlaceholderURL)
{
    HTTPServer server({
        { "/"_s, { 404, { }, "http body"_s } }
    });
    RetainPtr expectedDownloadFile = tempFileThatDoesNotExist();
    RetainPtr delegate = adoptNS([TestDownloadDelegate new]);
    RetainPtr webView = adoptNS([WKWebView new]);
    [webView setNavigationDelegate:delegate.get()];

    // Pass a non-existent file URL as the placeholder. This should not cause
    // an assertion failure when creating bookmark data for the URL.
    NSURL *nonExistentPlaceholder = [NSURL fileURLWithPath:[NSTemporaryDirectory() stringByAppendingPathComponent:@"NonExistentPlaceholder.txt"]];
    [[NSFileManager defaultManager] removeItemAtURL:nonExistentPlaceholder error:nil];

    __block bool didFinish = false;
    [webView startDownloadUsingRequest:server.request() completionHandler:^(WKDownload *download) {
        download.delegate = delegate.get();
        delegate.get().decideDestinationUsingResponse = ^(WKDownload *, NSURLResponse *, NSString *, void (^completionHandler)(NSURL *)) {
            completionHandler(expectedDownloadFile.get());
        };
        delegate.get().decidePlaceholderPolicy = ^(WKDownload *, void (^completionHandler)(WKDownloadPlaceholderPolicy, NSURL *)) {
            completionHandler(WKDownloadPlaceholderPolicyDisable, nonExistentPlaceholder);
        };
        delegate.get().downloadDidFinish = ^(WKDownload *download) {
            didFinish = true;
        };
    }];
    Util::run(&didFinish);

    checkFileContents(expectedDownloadFile.get(), "http body"_s);

    checkCallbackRecord(delegate.get(), {
        DownloadCallback::DecideDestination,
        DownloadCallback::DecidePlaceholderPolicy,
        DownloadCallback::DidFinish,
    });
}
#endif

TEST(WKDownload, NetworkProcessCrash)
{
    auto server = downloadTestServer();
    RetainPtr expectedDownloadFile = tempFileThatDoesNotExist();
    RetainPtr delegate = adoptNS([TestDownloadDelegate new]);
    RetainPtr webView = adoptNS([WKWebView new]);
    [webView setNavigationDelegate:delegate.get()];

    __block RetainPtr<WKDownload> retainedDownload;
    delegate.get().navigationResponseDidBecomeDownload = ^(WKWebView *, WKNavigationResponse *, WKDownload *download) {
        retainedDownload = download;
        download.delegate = delegate.get();
        delegate.get().decideDestinationUsingResponse = ^(WKDownload *, NSURLResponse *, NSString *, void (^completionHandler)(NSURL *)) {
            completionHandler(expectedDownloadFile.get());
        };
    };
    [webView loadRequest:server.request()];
    waitForFirst5k(retainedDownload);
    
    __block bool terminated = false;
    delegate.get().didFailWithError = ^(WKDownload *, NSError *error, NSData *) {
        EXPECT_WK_STREQ(error.domain, NSURLErrorDomain);
        EXPECT_EQ(error.code, NSURLErrorNetworkConnectionLost);
        terminated = true;
    };
    [[webView configuration].websiteDataStore _terminateNetworkProcess];
    Util::run(&terminated);
    checkCallbackRecord(delegate.get(), {
        DownloadCallback::NavigationAction,
        DownloadCallback::NavigationResponse,
        DownloadCallback::NavigationResponseBecameDownload,
        DownloadCallback::DecideDestination,
#if HAVE(MODERN_DOWNLOADPROGRESS)
        DownloadCallback::DecidePlaceholderPolicy,
#endif
        DownloadCallback::DidFailWithError
    });
}

TEST(WKDownload, SuggestedFilenameFromHost)
{
    HTTPServer server({
        { "/"_s, { "download content"_s } }
    });
    RetainPtr expectedDownloadFile = tempFileThatDoesNotExist();
    RetainPtr delegate = adoptNS([TestDownloadDelegate new]);
    RetainPtr webView = adoptNS([WKWebView new]);
    [webView setNavigationDelegate:delegate.get()];

    delegate.get().navigationResponseDidBecomeDownload = ^(WKWebView *, WKNavigationResponse *, WKDownload *download) {
        download.delegate = delegate.get();
        delegate.get().decideDestinationUsingResponse = ^(WKDownload *, NSURLResponse *response, NSString *suggestedFilename, void (^completionHandler)(NSURL *)) {
            EXPECT_WK_STREQ(suggestedFilename, "127.0.0.1.txt");
            EXPECT_WK_STREQ(response.suggestedFilename, "127.0.0.1.txt");
            completionHandler(expectedDownloadFile.get());
        };
    };
    [webView loadRequest:server.request()];
    [delegate waitForDownloadDidFinish];

    checkFileContents(expectedDownloadFile.get(), "download content"_s);
    checkCallbackRecord(delegate.get(), {
        DownloadCallback::NavigationAction,
        DownloadCallback::NavigationResponse,
        DownloadCallback::NavigationResponseBecameDownload,
        DownloadCallback::DecideDestination,
#if HAVE(MODERN_DOWNLOADPROGRESS)
        DownloadCallback::DecidePlaceholderPolicy,
#endif
        DownloadCallback::DidFinish
    });
}

TEST(WKDownload, RequestHTTPBody)
{
    auto server = downloadTestServer();
    RetainPtr webView = adoptNS([WKWebView new]);
    __block bool done = false;
    RetainPtr request = adoptNS([server.request() mutableCopy]);
    [request setHTTPBody:[@"body" dataUsingEncoding:NSUTF8StringEncoding]];
    [webView startDownloadUsingRequest:request.get() completionHandler:^(WKDownload *download) {
        EXPECT_NULL(download.originalRequest.HTTPBody); // FIXME: We probably want to make this non-null.
        done = true;
    }];
    Util::run(&done);
}

TEST(WKDownload, PathMustExist)
{
    NSURL *tempDir = [NSURL fileURLWithPath:[NSTemporaryDirectory() stringByAppendingPathComponent:@"DownloadTest"] isDirectory:YES];
    [[NSFileManager defaultManager] removeItemAtURL:tempDir error:nil];
    NSURL *expectedDownloadFile = [tempDir URLByAppendingPathComponent:@"example.txt"];

    auto server = downloadTestServer();
    RetainPtr delegate = adoptNS([TestDownloadDelegate new]);
    RetainPtr webView = adoptNS([WKWebView new]);
    [webView setNavigationDelegate:delegate.get()];

    __block bool failed = false;
    delegate.get().navigationResponseDidBecomeDownload = ^(WKWebView *, WKNavigationResponse *, WKDownload *download) {
        download.delegate = delegate.get();
        delegate.get().decideDestinationUsingResponse = ^(WKDownload *, NSURLResponse *, NSString *, void (^completionHandler)(NSURL *)) {
            completionHandler(expectedDownloadFile);
        };
        delegate.get().didFailWithError = ^(WKDownload *, NSError *error, NSData *) {
            EXPECT_WK_STREQ(error.domain, NSURLErrorDomain);
            EXPECT_EQ(error.code, NSURLErrorCancelled);
            failed = true;
        };
    };
    [webView loadRequest:server.request()];
    Util::run(&failed);
    checkCallbackRecord(delegate.get(), {
        DownloadCallback::NavigationAction,
        DownloadCallback::NavigationResponse,
        DownloadCallback::NavigationResponseBecameDownload,
        DownloadCallback::DecideDestination,
#if HAVE(MODERN_DOWNLOADPROGRESS)
        DownloadCallback::DecidePlaceholderPolicy,
#endif
        DownloadCallback::DidFailWithError
    });
}

TEST(WKDownload, FileMustNotExist)
{
    auto server = downloadTestServer();
    RetainPtr expectedDownloadFile = tempFileThatDoesNotExist();
    __block RetainPtr retainedDelegate = adoptNS([TestDownloadDelegate new]);
    RetainPtr webView = adoptNS([WKWebView new]);
    [webView setNavigationDelegate:retainedDelegate.get()];

    EXPECT_TRUE([[@"initial data on disk" dataUsingEncoding:NSUTF8StringEncoding] writeToURL:expectedDownloadFile.get() atomically:YES]);

    __block bool failed = false;
    retainedDelegate.get().navigationResponseDidBecomeDownload = ^(WKWebView *, WKNavigationResponse *, WKDownload *download) {
        download.delegate = retainedDelegate.get();
        retainedDelegate.get().decideDestinationUsingResponse = ^(WKDownload *download, NSURLResponse *, NSString *, void (^completionHandler)(NSURL *)) {

            retainedDelegate = adoptNS([TestDownloadDelegate new]);
            download.delegate = retainedDelegate.get();

            retainedDelegate.get().didFailWithError = ^(WKDownload *, NSError *error, NSData *) {
                EXPECT_WK_STREQ(error.domain, NSURLErrorDomain);
                EXPECT_EQ(error.code, NSURLErrorCancelled);
                failed = true;
            };

            completionHandler(expectedDownloadFile.get());
        };
    };
    [webView loadRequest:server.request()];
    Util::run(&failed);

    checkCallbackRecord(retainedDelegate.get(), {
#if HAVE(MODERN_DOWNLOADPROGRESS)
        DownloadCallback::DecidePlaceholderPolicy,
#endif
        DownloadCallback::DidFailWithError,
    });
}

TEST(WKDownload, DestinationNullString)
{
    auto server = downloadTestServer();
    RetainPtr delegate = adoptNS([TestDownloadDelegate new]);
    RetainPtr webView = adoptNS([WKWebView new]);
    [webView setNavigationDelegate:delegate.get()];

    __block bool failed = false;
    delegate.get().navigationResponseDidBecomeDownload = ^(WKWebView *, WKNavigationResponse *, WKDownload *download) {
        download.delegate = delegate.get();
        delegate.get().decideDestinationUsingResponse = ^(WKDownload *, NSURLResponse *, NSString *, void (^completionHandler)(NSURL *)) {
            completionHandler(nil);
        };
        delegate.get().didFailWithError = ^(WKDownload *, NSError *error, NSData *) {
            EXPECT_WK_STREQ(error.domain, NSURLErrorDomain);
            EXPECT_EQ(error.code, NSURLErrorCancelled);
            failed = true;
        };
    };
    [webView loadRequest:server.request()];
    Util::run(&failed);
    checkCallbackRecord(delegate.get(), {
        DownloadCallback::NavigationAction,
        DownloadCallback::NavigationResponse,
        DownloadCallback::NavigationResponseBecameDownload,
        DownloadCallback::DecideDestination,
#if HAVE(MODERN_DOWNLOADPROGRESS)
        DownloadCallback::DecidePlaceholderPolicy,
#endif
        DownloadCallback::DidFailWithError
    });
}

TEST(WKDownload, ChallengeSuccess)
{
    HTTPServer server({{ "/"_s, { "download content"_s }}}, HTTPServer::Protocol::Https);
    RetainPtr delegate = adoptNS([TestDownloadDelegate new]);
    RetainPtr webView = adoptNS([WKWebView new]);
    RetainPtr expectedDownloadFile = tempFileThatDoesNotExist();
    __block bool finished = false;
    delegate.get().downloadDidFinish = ^(WKDownload *download) {
        finished = true;
    };
    __block bool receivedChallenge = false;
    delegate.get().didReceiveAuthenticationChallenge = ^(WKDownload *, NSURLAuthenticationChallenge *challenge, void (^completionHandler)(NSURLSessionAuthChallengeDisposition, NSURLCredential *)) {
        EXPECT_WK_STREQ(challenge.protectionSpace.authenticationMethod, NSURLAuthenticationMethodServerTrust);
        completionHandler(NSURLSessionAuthChallengeUseCredential, [NSURLCredential credentialForTrust:challenge.protectionSpace.serverTrust]);
        receivedChallenge = true;
    };
    delegate.get().decideDestinationUsingResponse = ^(WKDownload *, NSURLResponse *, NSString *, void (^completionHandler)(NSURL *)) {
        completionHandler(expectedDownloadFile.get());
    };
    [webView startDownloadUsingRequest:server.request() completionHandler:^(WKDownload *download) {
        download.delegate = delegate.get();
    }];
    Util::run(&finished);
    EXPECT_TRUE(receivedChallenge);
    checkFileContents(expectedDownloadFile.get(), "download content"_s);
    checkCallbackRecord(delegate.get(), {
        DownloadCallback::AuthenticationChallenge,
        DownloadCallback::DecideDestination,
#if HAVE(MODERN_DOWNLOADPROGRESS)
        DownloadCallback::DecidePlaceholderPolicy,
#endif
        DownloadCallback::DidFinish
    });
}

TEST(WKDownload, ChallengeFailure)
{
    HTTPServer server({ }, HTTPServer::Protocol::Https);
    RetainPtr delegate = adoptNS([TestDownloadDelegate new]);
    RetainPtr webView = adoptNS([WKWebView new]);
    __block bool failed = false;
    delegate.get().didFailWithError = ^(WKDownload *download, NSError *error, NSData *resumeData) {
        EXPECT_WK_STREQ(error.domain, NSURLErrorDomain);
        EXPECT_EQ(error.code, NSURLErrorCancelled);
        failed = true;
    };
    __block bool receivedChallenge = false;
    delegate.get().didReceiveAuthenticationChallenge = ^(WKDownload *, NSURLAuthenticationChallenge *challenge, void (^completionHandler)(NSURLSessionAuthChallengeDisposition, NSURLCredential *)) {
        EXPECT_WK_STREQ(challenge.protectionSpace.authenticationMethod, NSURLAuthenticationMethodServerTrust);
        completionHandler(NSURLSessionAuthChallengeCancelAuthenticationChallenge, nil);
        receivedChallenge = true;
    };
    [webView startDownloadUsingRequest:server.request() completionHandler:^(WKDownload *download) {
        download.delegate = delegate.get();
    }];
    Util::run(&failed);
    EXPECT_TRUE(receivedChallenge);
    checkCallbackRecord(delegate.get(), {
        DownloadCallback::AuthenticationChallenge,
        DownloadCallback::DidFailWithError
    });
}

static RetainPtr<WKWebView> webViewWithoutSafeBrowsing()
{
    RetainPtr configuration = adoptNS([WKWebViewConfiguration new]);
    [configuration preferences].fraudulentWebsiteWarningEnabled = NO;
    return adoptNS([[WKWebView alloc] initWithFrame:CGRectZero configuration:configuration.get()]);
}

void blobTest(bool downloadFromNavigationAction, std::initializer_list<DownloadCallback> expectedCallbacks)
{
    NSString *html = @"<script>"
    "function downloadBlob() {"
    "    var a = document.createElement('a');"
    "    var b = new Blob([1,2,3]);"
    "    a.href = URL.createObjectURL(b);"
    "    a.download = 'downloadFilename';"
    "    a.click();"
    "}"
    "</script><body onload='downloadBlob()'></body>";
    RetainPtr expectedDownloadFile = tempFileThatDoesNotExist();
    RetainPtr webView = webViewWithoutSafeBrowsing();
    [webView loadHTMLString:html baseURL:nil];
    RetainPtr delegate = adoptNS([TestDownloadDelegate new]);
    [webView setNavigationDelegate:delegate.get()];
    delegate.get().decidePolicyForNavigationAction = ^(WKNavigationAction *action, void (^completionHandler)(WKNavigationActionPolicy)) {
        if ([action.request.URL.absoluteString isEqualToString:@"about:blank"])
            EXPECT_FALSE(action.shouldPerformDownload);
        else {
            EXPECT_WK_STREQ(action.request.URL.scheme, "blob");
            EXPECT_TRUE(action.shouldPerformDownload);
            if (downloadFromNavigationAction) {
                completionHandler(WKNavigationActionPolicyDownload);
                return;
            }
        }
        completionHandler(WKNavigationActionPolicyAllow);
    };
    delegate.get().navigationActionDidBecomeDownload = ^(WKWebView *, WKNavigationAction *action, WKDownload *download) {
        EXPECT_WK_STREQ(action.request.URL.scheme, "blob");
        EXPECT_WK_STREQ(download.originalRequest.URL.scheme, "blob");
        download.delegate = delegate.get();
    };
    delegate.get().navigationResponseDidBecomeDownload = ^(WKWebView *, WKNavigationResponse *response, WKDownload *download) {
        EXPECT_WK_STREQ(response.response.URL.scheme, "blob");
        EXPECT_WK_STREQ(download.originalRequest.URL.scheme, "blob");
        download.delegate = delegate.get();
    };
    delegate.get().decideDestinationUsingResponse = ^(WKDownload *, NSURLResponse *response, NSString *suggestedFilename, void (^completionHandler)(NSURL *)) {
        EXPECT_WK_STREQ(response.URL.scheme, "blob");
        EXPECT_WK_STREQ(suggestedFilename, "downloadFilename");
        completionHandler(expectedDownloadFile.get());
    };
    __block bool done = false;
    delegate.get().downloadDidFinish = ^(WKDownload *) {
        done = true;
    };
    Util::run(&done);

    checkFileContents(expectedDownloadFile.get(), "123"_s);
    checkCallbackRecord(delegate.get(), expectedCallbacks);
}

TEST(WKDownload, BlobResponse)
{
    blobTest(false, {
        DownloadCallback::NavigationAction,
        DownloadCallback::NavigationAction,
        DownloadCallback::NavigationResponse,
        DownloadCallback::NavigationResponseBecameDownload,
        DownloadCallback::DecideDestination,
#if HAVE(MODERN_DOWNLOADPROGRESS)
        DownloadCallback::DecidePlaceholderPolicy,
#endif
        DownloadCallback::DidFinish
    });

    blobTest(true, {
        DownloadCallback::NavigationAction,
        DownloadCallback::NavigationAction,
        DownloadCallback::NavigationActionBecameDownload,
        DownloadCallback::DecideDestination,
#if HAVE(MODERN_DOWNLOADPROGRESS)
        DownloadCallback::DecidePlaceholderPolicy,
#endif
        DownloadCallback::DidFinish
    });
}

// A download attribute link the client answers Use for is an ordinary navigation, so the navigation
// identifier the UI process assigned still has to reach the document loader. Without it the UI process
// cannot match the load to its API::Navigation and the client sees a null WKNavigation.
TEST(WKDownload, DownloadAttributeAllowedByClientIsANavigation)
{
    RetainPtr configuration = adoptNS([WKWebViewConfiguration new]);
    RetainPtr schemeHandler = adoptNS([DownloadAttributeAllowedSchemeHandler new]);
    [configuration setURLSchemeHandler:schemeHandler.get() forURLScheme:@"download-attribute-allowed"];
    RetainPtr webView = adoptNS([[WKWebView alloc] initWithFrame:NSMakeRect(0, 0, 800, 600) configuration:configuration.get()]);

    RetainPtr delegate = adoptNS([TestNavigationDelegate new]);
    [webView setNavigationDelegate:delegate.get()];

    __block bool sawDownloadAttributeAction = false;
    delegate.get().decidePolicyForNavigationAction = ^(WKNavigationAction *action, void (^completionHandler)(WKNavigationActionPolicy)) {
        if (action.shouldPerformDownload)
            sawDownloadAttributeAction = true;
        completionHandler(WKNavigationActionPolicyAllow);
    };
    delegate.get().decidePolicyForNavigationResponse = ^(WKNavigationResponse *, void (^completionHandler)(WKNavigationResponsePolicy)) {
        completionHandler(WKNavigationResponsePolicyAllow);
    };

    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"download-attribute-allowed://host/main"]]];
    [delegate waitForDidFinishNavigation];

    __block RetainPtr<WKNavigation> startedNavigation;
    __block RetainPtr<WKNavigation> finishedNavigation;
    __block bool done = false;
    delegate.get().didStartProvisionalNavigation = ^(WKWebView *, WKNavigation *navigation) {
        startedNavigation = navigation;
    };
    delegate.get().didFinishNavigation = ^(WKWebView *, WKNavigation *navigation) {
        finishedNavigation = navigation;
        done = true;
    };

    [webView evaluateJavaScript:@"document.getElementById('dl').click()" completionHandler:nil];
    Util::run(&done);

    EXPECT_TRUE(sawDownloadAttributeAction);
    EXPECT_NOT_NULL(startedNavigation.get());
    EXPECT_NOT_NULL(finishedNavigation.get());
    EXPECT_EQ(startedNavigation.get(), finishedNavigation.get());
}

TEST(WKDownload, DownloadAttributeSurvivesLaterNavigation)
{
    // A link with a download attribute does not navigate:
    // https://html.spec.whatwg.org/multipage/links.html#downloading-hyperlinks runs its fetch in
    // parallel with the navigable. So navigating the frame afterwards must not cancel the download.
    //
    // The navigation delegate here does not answer the download decision when it is asked; it holds it
    // until a later navigation has come through. That is what a real browser's asynchronous delegate
    // does. A delegate that answers immediately never leaves the decision outstanding long enough to be
    // cancelled, which is why WebKitTestRunner, and so any layout test, cannot cover this.
    NSString *html = @"<script>"
    "function downloadThenNavigate() {"
    "    var a = document.createElement('a');"
    "    var b = new Blob([1,2,3]);"
    "    a.href = URL.createObjectURL(b);"
    "    a.download = 'downloadFilename';"
    "    a.click();"
    "    location.href = 'about:blank';"
    "}"
    "</script><body onload='downloadThenNavigate()'></body>";

    RetainPtr expectedDownloadFile = tempFileThatDoesNotExist();
    RetainPtr webView = adoptNS([WKWebView new]);
    RetainPtr delegate = adoptNS([TestDownloadDelegate new]);
    [webView setNavigationDelegate:delegate.get()];

    __block RetainPtr<id> heldDownloadDecision;
    __block bool answeredDownloadAfterNavigation = false;
    delegate.get().decidePolicyForNavigationAction = ^(WKNavigationAction *action, void (^completionHandler)(WKNavigationActionPolicy)) {
        if (action.shouldPerformDownload) {
            EXPECT_WK_STREQ(action.request.URL.scheme, "blob");
            heldDownloadDecision = adoptNS([completionHandler copy]);
            return;
        }

        completionHandler(WKNavigationActionPolicyAllow);

        if (heldDownloadDecision && !answeredDownloadAfterNavigation) {
            answeredDownloadAfterNavigation = true;
            ((void (^)(WKNavigationActionPolicy))heldDownloadDecision.get())(WKNavigationActionPolicyDownload);
        }
    };
    delegate.get().navigationActionDidBecomeDownload = ^(WKWebView *, WKNavigationAction *, WKDownload *download) {
        download.delegate = delegate.get();
    };
    delegate.get().decideDestinationUsingResponse = ^(WKDownload *, NSURLResponse *, NSString *suggestedFilename, void (^completionHandler)(NSURL *)) {
        EXPECT_WK_STREQ(suggestedFilename, "downloadFilename");
        completionHandler(expectedDownloadFile.get());
    };
    __block bool done = false;
    delegate.get().downloadDidFinish = ^(WKDownload *) {
        done = true;
    };

    [webView loadHTMLString:html baseURL:[NSURL URLWithString:@"https://webkit.org/"]];
    Util::run(&done);

    EXPECT_TRUE(answeredDownloadAfterNavigation);
    checkFileContents(expectedDownloadFile.get(), "123"_s);
}

// A download attribute link the client answers Use for is an ordinary navigation, and the policy check that
// DocumentLoader::willSendRequest() makes for a server redirect in it reuses the same triggering action,
// download attribute and all. Unlike the check for the activation itself, that one belongs to a load in
// progress - its DocumentLoader awaits the answer - so cancelling the load has to cancel it. A check that
// survived is answered on a stopped, frame-detached DocumentLoader, and answering it Download starts a
// download of the redirect target for a navigation that is already gone.
TEST(WKDownload, DownloadAttributeRedirectCheckIsCancelledWithItsNavigation)
{
    TestWebKitAPI::HTTPServer server({
        { "/main"_s, { "<a id='dl' download='downloadFilename' href='/redirecting'>download</a>"_s } },
        { "/redirecting"_s, { 301, { { "Location"_s, "/redirected"_s } } } },
        { "/redirected"_s, { "redirected"_s } },
    });

    RetainPtr webView = adoptNS([TestWKWebView new]);
    RetainPtr delegate = adoptNS([TestNavigationDelegate new]);
    RetainPtr downloadDelegate = adoptNS([TestDownloadDelegate new]);
    [webView setNavigationDelegate:delegate.get()];

    __block RetainPtr<id> heldRedirectDecision;
    __block bool sawRedirectCheck = false;
    delegate.get().decidePolicyForNavigationAction = ^(WKNavigationAction *action, void (^completionHandler)(WKNavigationActionPolicy)) {
        if ([action.request.URL.path isEqualToString:@"/redirected"]) {
            EXPECT_TRUE(action.shouldPerformDownload);
            heldRedirectDecision = adoptNS([completionHandler copy]);
            sawRedirectCheck = true;
            return;
        }
        completionHandler(WKNavigationActionPolicyAllow);
    };

    // Reached only by a download the web process really started: the response is the network process having
    // fetched the redirect target.
    __block bool startedDownloadOfRedirectTarget = false;
    delegate.get().navigationActionDidBecomeDownload = ^(WKNavigationAction *, WKDownload *download) {
        download.delegate = downloadDelegate.get();
    };
    downloadDelegate.get().decideDestinationUsingResponse = ^(WKDownload *, NSURLResponse *, NSString *, void (^completionHandler)(NSURL *)) {
        startedDownloadOfRedirectTarget = true;
        completionHandler(nil);
    };

    [webView loadRequest:server.request("/main"_s)];
    [delegate waitForDidFinishNavigation];

    [webView evaluateJavaScript:@"document.getElementById('dl').click()" completionHandler:nil];
    Util::run(&sawRedirectCheck);

    // Cancel the navigation the link started while its document stays current, so nothing but the
    // cancellation can answer the outstanding redirect check. The script round trip that follows is
    // answered by the web process only once it has handled the cancellation.
    [webView stopLoading];
    EXPECT_WK_STREQ([webView stringByEvaluatingJavaScript:@"'cancelled'"], "cancelled");

    auto requestCountBeforeAnsweringRedirectCheck = server.totalRequests();
    ((void (^)(WKNavigationActionPolicy))heldRedirectDecision.get())(WKNavigationActionPolicyDownload);

    // Give a download that answering the cancelled check may have started the time to fetch the redirect
    // target, then round trip through the server, which any request it made has reached by the time a later
    // load finishes.
    Util::runFor(&startedDownloadOfRedirectTarget, 0.5_s);
    [webView loadRequest:server.request("/main"_s)];
    [delegate waitForDidFinishNavigation];

    EXPECT_FALSE(startedDownloadOfRedirectTarget);
    EXPECT_EQ(server.totalRequests(), requestCountBeforeAnsweringRedirectCheck + 1);
}

// The website policies in that decision belong to the download too. Applying them to the newer navigation
// disables content JavaScript in a document the client allowed it for.
TEST(WKDownload, DownloadAttributeDecisionDoesNotApplyPoliciesToNewerNavigation)
{
    RetainPtr configuration = adoptNS([WKWebViewConfiguration new]);
    RetainPtr schemeHandler = adoptNS([DownloadAttributeNewerNavigationSchemeHandler new]);
    [configuration setURLSchemeHandler:schemeHandler.get() forURLScheme:@"download-attribute-identity"];
    RetainPtr webView = adoptNS([[TestWKWebView alloc] initWithFrame:NSMakeRect(0, 0, 800, 600) configuration:configuration.get()]);

    RetainPtr delegate = adoptNS([TestNavigationDelegate new]);
    [webView setNavigationDelegate:delegate.get()];

    __block RetainPtr<id> heldDownloadDecision;
    __block RetainPtr<id> heldSecondNavigationDecision;
    __block bool sawDownloadCheck = false;
    __block bool sawSecondNavigationCheck = false;
    delegate.get().decidePolicyForNavigationActionWithPreferences = ^(WKNavigationAction *action, WKWebpagePreferences *preferences, void (^completionHandler)(WKNavigationActionPolicy, WKWebpagePreferences *)) {
        if (action.shouldPerformDownload) {
            heldDownloadDecision = adoptNS([completionHandler copy]);
            sawDownloadCheck = true;
            return;
        }
        if ([action.request.URL.path isEqualToString:@"/second"]) {
            heldSecondNavigationDecision = adoptNS([completionHandler copy]);
            sawSecondNavigationCheck = true;
            return;
        }
        completionHandler(WKNavigationActionPolicyAllow, preferences);
    };

    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"download-attribute-identity://host/main"]]];
    [delegate waitForDidFinishNavigation];

    [webView evaluateJavaScript:@"document.getElementById('dl').click()" completionHandler:nil];
    Util::run(&sawDownloadCheck);

    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"download-attribute-identity://host/second"]]];
    Util::run(&sawSecondNavigationCheck);

    // Answered first, and with content JavaScript allowed, so that the download's decision below is the
    // last word on the policies of a load that is still provisional and has not created its document yet.
    ((void (^)(WKNavigationActionPolicy, WKWebpagePreferences *))heldSecondNavigationDecision.get())(WKNavigationActionPolicyAllow, adoptNS([WKWebpagePreferences new]).get());
    while (!schemeHandler.get().pendingSecondTask)
        Util::spinRunLoop();

    RetainPtr downloadPreferences = adoptNS([WKWebpagePreferences new]);
    [downloadPreferences setAllowsContentJavaScript:NO];
    ((void (^)(WKNavigationActionPolicy, WKWebpagePreferences *))heldDownloadDecision.get())(WKNavigationActionPolicyAllow, downloadPreferences.get());
    EXPECT_WK_STREQ([webView stringByEvaluatingJavaScript:@"'answered'"], "answered");

    __block bool done = false;
    delegate.get().didFinishNavigation = ^(WKWebView *, WKNavigation *) {
        done = true;
    };
    [schemeHandler.get() finishPendingSecondTask];
    Util::run(&done);

    EXPECT_WK_STREQ([webView URL].path, "/second");
    EXPECT_WK_STREQ([webView stringByEvaluatingJavaScript:@"document.title"], "scriptRan");
}

TEST(WKDownload, BlobResponseNoFilename)
{
    NSString *html = @"<script>"
    "function downloadBlob() {"
    "    var a = document.createElement('a');"
    "    var b = new Blob([1,2,3]);"
    "    a.href = URL.createObjectURL(b);"
    "    a.click();"
    "}"
    "</script><body onload='downloadBlob()'></body>";
    RetainPtr webView = webViewWithoutSafeBrowsing();
    [webView loadHTMLString:html baseURL:[NSURL URLWithString:@"https://webkit.org/"]];
    RetainPtr delegate = adoptNS([TestDownloadDelegate new]);
    [webView setNavigationDelegate:delegate.get()];
    delegate.get().decidePolicyForNavigationAction = ^(WKNavigationAction *action, void (^completionHandler)(WKNavigationActionPolicy)) {
        EXPECT_FALSE(action.shouldPerformDownload);
        completionHandler(WKNavigationActionPolicyAllow);
    };
    delegate.get().navigationResponseDidBecomeDownload = ^(WKWebView *, WKNavigationResponse *response, WKDownload *download) {
        EXPECT_WK_STREQ(response.response.URL.scheme, "blob");
        EXPECT_WK_STREQ(response._frame.securityOrigin.host, "webkit.org");
        download.delegate = delegate.get();
    };
    __block bool done = false;
    delegate.get().decideDestinationUsingResponse = ^(WKDownload *, NSURLResponse *response, NSString *suggestedFilename, void (^completionHandler)(NSURL *)) {
        EXPECT_WK_STREQ(response.URL.scheme, "blob");
        EXPECT_WK_STREQ(suggestedFilename, "Unknown");
        completionHandler(nil);
        done = true;
    };
    Util::run(&done);
    checkCallbackRecord(delegate.get(), {
        DownloadCallback::NavigationAction,
        DownloadCallback::NavigationAction,
        DownloadCallback::NavigationResponse,
        DownloadCallback::NavigationResponseBecameDownload,
        DownloadCallback::DecideDestination,
#if HAVE(MODERN_DOWNLOADPROGRESS)
        DownloadCallback::DecidePlaceholderPolicy,
#endif
    });
}

TEST(WKDownload, BlobDownload)
{
    NSString *html = @"<html><script>"
    "function createBlob() {"
    "    var b = new Blob([1,2,3]);"
    "    return URL.createObjectURL(b);"
    "}"
    "</script></html>";
    auto *script = @"createBlob()";
    RetainPtr expectedDownloadFile = tempFileThatDoesNotExist();

    RetainPtr webView = adoptNS([TestWKWebView new]);

    RetainPtr delegate = adoptNS([TestDownloadDelegate new]);

    [webView loadHTMLString:html baseURL:[NSURL URLWithString:@"https://webkit.org/"]];
    [webView _test_waitForDidFinishNavigation];

    [webView setNavigationDelegate:delegate.get()];

    __block bool doneEvaluatingJavaScript = false;
    __block RetainPtr<NSURL> blobURL;
    [webView evaluateJavaScript:script completionHandler:^(id value, NSError *error) {
        EXPECT_NULL(error);
        EXPECT_WK_STREQ(@"", [error.userInfo objectForKey:_WKJavaScriptExceptionMessageErrorKey]);
        EXPECT_WK_STREQ(@"", error.domain);
        EXPECT_EQ(0, error.code);

        EXPECT_TRUE([value isKindOfClass:[NSString class]]);
        EXPECT_NOT_NULL(value);
        blobURL = adoptNS([[NSURL alloc] initWithString:value]);
        doneEvaluatingJavaScript = true;
    }];
    Util::run(&doneEvaluatingJavaScript);

    __block bool done = false;
    delegate.get().decideDestinationUsingResponse = ^(WKDownload *, NSURLResponse *response, NSString *suggestedFilename, void (^completionHandler)(NSURL *)) {
        EXPECT_WK_STREQ(response.URL.scheme, "blob");
        EXPECT_WK_STREQ(suggestedFilename, "Unknown");
        completionHandler(expectedDownloadFile.get());
    };

    __block WKDownload *blobDownload = nil;
    [webView startDownloadUsingRequest:[NSURLRequest requestWithURL:blobURL.get()] completionHandler:^(WKDownload *download) {
        blobDownload = download;
        download.delegate = delegate.get();
        delegate.get().downloadDidFinish = ^(WKDownload *download) {
            done = download == blobDownload;
        };
    }];
    Util::run(&done);
    checkFileContents(expectedDownloadFile.get(), "123"_s);
}

TEST(WKDownload, SubframeOriginator)
{
    constexpr auto grandchildFrameHTML = "<script>"
    "function downloadBlob() {"
    "    var a = document.createElement('a');"
    "    var b = new Blob([1,2,3]);"
    "    a.href = URL.createObjectURL(b);"
    "    a.click();"
    "}"
    "</script><body onload='downloadBlob()'></body>"_s;
    HTTPServer grandchildFrameServer({
        { "/"_s, { grandchildFrameHTML } }
    });
    HTTPServer childFrameServer({
        { "/"_s, { [NSString stringWithFormat:@"<iframe src='http://127.0.0.1:%d/'></iframe>", grandchildFrameServer.port()] } }
    });
    RetainPtr grandchildFrameServerRequest = grandchildFrameServer.request();
    RetainPtr childFrameServerRequest = childFrameServer.request();
    uint16_t grandchildFrameServerPort = grandchildFrameServer.port();

    NSString *mainHTML = [NSString stringWithFormat:@"<iframe src='http://127.0.0.1:%d/'></iframe>", childFrameServer.port()];

    RetainPtr webView = webViewWithoutSafeBrowsing();
    [webView loadHTMLString:mainHTML baseURL:[NSURL URLWithString:@"http://webkit.org/"]];

    RetainPtr delegate = adoptNS([TestDownloadDelegate new]);
    [webView setNavigationDelegate:delegate.get()];
    delegate.get().decidePolicyForNavigationResponse = ^(WKNavigationResponse *response, void (^completionHandler)(WKNavigationResponsePolicy)) {
        if ([response.response.URL.absoluteString isEqualToString:@"http://webkit.org/"]
            || [response.response.URL.absoluteString isEqualToString:childFrameServerRequest.get().URL.absoluteString]
            || [response.response.URL.absoluteString isEqualToString:grandchildFrameServerRequest.get().URL.absoluteString])
            completionHandler(WKNavigationResponsePolicyAllow);
        else
            completionHandler(WKNavigationResponsePolicyDownload);
    };
    delegate.get().navigationResponseDidBecomeDownload = ^(WKWebView *, WKNavigationResponse *response, WKDownload *download) {
        EXPECT_WK_STREQ(response.response.URL.scheme, "blob");
        EXPECT_WK_STREQ(response._frame.securityOrigin.host, "127.0.0.1");
        EXPECT_EQ(response._frame.securityOrigin.port, grandchildFrameServerPort);
        download.delegate = delegate.get();
    };
    __block bool done = false;
    delegate.get().decideDestinationUsingResponse = ^(WKDownload *, NSURLResponse *response, NSString *suggestedFilename, void (^completionHandler)(NSURL *)) {
        EXPECT_WK_STREQ(response.URL.scheme, "blob");
        EXPECT_WK_STREQ(suggestedFilename, "Unknown");
        completionHandler(nil);
        done = true;
    };
    Util::run(&done);
    checkCallbackRecord(delegate.get(), {
        DownloadCallback::NavigationAction,
        DownloadCallback::NavigationAction,
        DownloadCallback::NavigationResponse,
        DownloadCallback::NavigationAction,
        DownloadCallback::NavigationResponse,
        DownloadCallback::NavigationAction,
        DownloadCallback::NavigationResponse,
        DownloadCallback::NavigationResponseBecameDownload,
        DownloadCallback::DecideDestination,
#if HAVE(MODERN_DOWNLOADPROGRESS)
        DownloadCallback::DecidePlaceholderPolicy,
#endif
    });
}


static TestWebKitAPI::HTTPServer simplePDFTestServer()
{
    return { [](TestWebKitAPI::Connection connection) {
        connection.receiveHTTPRequest([connection](Vector<char>&&) {
            connection.send(makeString(
                "HTTP/1.1 200 OK\r\n"
                "content-type: application/pdf\r\n"
                "Content-Length: 5000\r\n"
                "\r\n"_s, longString<5000>('a')
            ));
        });
    } };
}

TEST(WKDownload, LockdownModePDF)
{
    RetainPtr webViewConfiguration = adoptNS([WKWebViewConfiguration new]);
    webViewConfiguration.get().defaultWebpagePreferences.lockdownModeEnabled = YES;
    RetainPtr webView = adoptNS([[WKWebView alloc] initWithFrame:NSMakeRect(0, 0, 800, 600) configuration:webViewConfiguration.get()]);
    RetainPtr delegate = adoptNS([TestDownloadDelegate new]);
    [webView setNavigationDelegate:delegate.get()];
    auto server = simplePDFTestServer();
    RetainPtr expectedDownloadFile = tempPDFThatDoesNotExist();

    delegate.get().decidePolicyForNavigationResponse = ^(WKNavigationResponse *, void (^completionHandler)(WKNavigationResponsePolicy)) {
        completionHandler(WKNavigationResponsePolicyAllow);
    };

    delegate.get().navigationResponseDidBecomeDownload = ^(WKWebView *, WKNavigationResponse *, WKDownload *download) {
        download.delegate = delegate.get();
        delegate.get().decideDestinationUsingResponse = ^(WKDownload *download, NSURLResponse *, NSString *, void (^completionHandler)(NSURL *)) {
            EXPECT_NULL(download.progress.fileURL);
            completionHandler(expectedDownloadFile.get());
            EXPECT_NOT_NULL(download.progress.fileURL);
            EXPECT_WK_STREQ(download.progress.fileURL.absoluteString, expectedDownloadFile.get().absoluteString);
        };
    };

    [webView loadRequest:server.request()];
    [delegate waitForDownloadDidFinish];

    checkFileContents(expectedDownloadFile.get(), longString<5000>('a'));

    checkCallbackRecord(delegate.get(), {
        DownloadCallback::NavigationAction,
        DownloadCallback::NavigationResponse,
        DownloadCallback::NavigationResponseBecameDownload,
        DownloadCallback::DecideDestination,
#if HAVE(MODERN_DOWNLOADPROGRESS)
        DownloadCallback::DecidePlaceholderPolicy,
#endif
        DownloadCallback::DidFinish
    });
}

static TestWebKitAPI::HTTPServer simpleUSDZTestServer()
{
    return { [](TestWebKitAPI::Connection connection) {
        connection.receiveHTTPRequest([connection](Vector<char>&&) {
            connection.send(makeString(
                "HTTP/1.1 200 OK\r\n"
                "content-type: model/vnd.usdz+zip\r\n"
                "Content-Length: 5000\r\n"
                "\r\n"_s, longString<5000>('a')
            ));
        });
    } };
}

TEST(WKDownload, LockdownModeUSDZ)
{
    RetainPtr webViewConfiguration = adoptNS([WKWebViewConfiguration new]);
    webViewConfiguration.get().defaultWebpagePreferences.lockdownModeEnabled = YES;
    RetainPtr webView = adoptNS([[WKWebView alloc] initWithFrame:NSMakeRect(0, 0, 800, 600) configuration:webViewConfiguration.get()]);
    RetainPtr delegate = adoptNS([TestDownloadDelegate new]);
    [webView setNavigationDelegate:delegate.get()];
    auto server = simpleUSDZTestServer();
    RetainPtr expectedDownloadFile = tempUSDZThatDoesNotExist();

    delegate.get().navigationResponseDidBecomeDownload = ^(WKWebView *, WKNavigationResponse *, WKDownload *download) {
        download.delegate = delegate.get();
        delegate.get().decideDestinationUsingResponse = ^(WKDownload *download, NSURLResponse *, NSString *, void (^completionHandler)(NSURL *)) {
            EXPECT_NULL(download.progress.fileURL);
            completionHandler(expectedDownloadFile.get());
            EXPECT_NOT_NULL(download.progress.fileURL);
            EXPECT_WK_STREQ(download.progress.fileURL.absoluteString, expectedDownloadFile.get().absoluteString);
        };
    };

    [webView loadRequest:server.request()];
    [delegate waitForDownloadDidFinish];

    checkFileContents(expectedDownloadFile.get(), longString<5000>('a'));

    checkCallbackRecord(delegate.get(), {
        DownloadCallback::NavigationAction,
        DownloadCallback::NavigationResponse,
        DownloadCallback::NavigationResponseBecameDownload,
        DownloadCallback::DecideDestination,
#if HAVE(MODERN_DOWNLOADPROGRESS)
        DownloadCallback::DecidePlaceholderPolicy,
#endif
        DownloadCallback::DidFinish
    });
}

TEST(WKDownload, DecideAfterRedirect)
{
    HTTPServer server { {
        { "/"_s, { 301, { { "Location"_s, "/redirectTarget"_s } } } },
        { "/redirectTarget"_s, { "hi"_s } },
    } };
    RetainPtr request = server.request();
    RetainPtr redirectedRequest = server.request("/redirectTarget"_s);
    RetainPtr webView = adoptNS([WKWebView new]);
    RetainPtr navigationDelegate = adoptNS([TestNavigationDelegate new]);
    RetainPtr downloadDelegate = adoptNS([TestDownloadDelegate new]);
    RetainPtr expectedDownloadFile = tempFileThatDoesNotExist();

    downloadDelegate.get().decideDestinationUsingResponse = ^(WKDownload *, NSURLResponse *, NSString *, void (^completionHandler)(NSURL *)) {
        completionHandler(expectedDownloadFile.get());
    };

    __block bool receivedInitialNavigationAction { false };
    navigationDelegate.get().decidePolicyForNavigationAction = ^(WKNavigationAction *action, void (^completionHandler)(WKNavigationActionPolicy)) {
        if ([action.request.URL isEqual:request.get().URL]) {
            receivedInitialNavigationAction = true;
            return completionHandler(WKNavigationActionPolicyAllow);
        }
        return completionHandler(WKNavigationActionPolicyDownload);
    };
    navigationDelegate.get().navigationActionDidBecomeDownload = ^(WKNavigationAction *action, WKDownload *download) {
        EXPECT_WK_STREQ(action.request.URL.absoluteString, redirectedRequest.get().URL.absoluteString);
        download.delegate = downloadDelegate.get();
    };
    [webView setNavigationDelegate:navigationDelegate.get()];
    [webView loadRequest:request.get()];
    [downloadDelegate waitForDownloadDidFinish];
    checkFileContents(expectedDownloadFile.get(), "hi"_s);
    EXPECT_TRUE(receivedInitialNavigationAction);
}

TEST(WKDownload, DecideAfterRedirectLegacyDownloadSPI)
{
    HTTPServer server { {
        { "/"_s, { 301, { { "Location"_s, "/redirectTarget"_s } } } },
        { "/redirectTarget"_s, { "hi"_s } },
    } };
    RetainPtr request = server.request();
    RetainPtr redirectedRequest = server.request("/redirectTarget"_s);
    RetainPtr webView = adoptNS([WKWebView new]);
    RetainPtr navigationDelegate = adoptNS([TestNavigationDelegate new]);
    RetainPtr expectedDownloadFile = tempFileThatDoesNotExist();

    RetainPtr downloadDelegate = adoptNS([TestLegacyDownloadDelegate new]);
    downloadDelegate.get().decideDestinationWithSuggestedFilename = ^(_WKDownload *, NSString *suggestedFilename, void (^completionHandler)(BOOL, NSString *)) {
        completionHandler(YES, expectedDownloadFile.get().path);
    };
    downloadDelegate.get().didReceiveResponse = ^(_WKDownload *, NSURLResponse *response) {
        EXPECT_WK_STREQ(response.URL.absoluteString, redirectedRequest.get().URL.absoluteString);
    };
    __block bool didFinishDownload { false };
    downloadDelegate.get().downloadDidFinish = ^(_WKDownload *) {
        didFinishDownload = true;
    };

    __block bool receivedInitialNavigationAction { false };
    navigationDelegate.get().decidePolicyForNavigationAction = ^(WKNavigationAction *action, void (^completionHandler)(WKNavigationActionPolicy)) {
        if ([action.request.URL isEqual:request.get().URL]) {
            receivedInitialNavigationAction = true;
            return completionHandler(WKNavigationActionPolicyAllow);
        }
        return completionHandler(WKNavigationActionPolicyDownload);
    };
    webView.get().configuration.processPool._downloadDelegate = downloadDelegate.get();
    [webView setNavigationDelegate:navigationDelegate.get()];
    [webView loadRequest:request.get()];
    Util::run(&didFinishDownload);
    checkFileContents(expectedDownloadFile.get(), "hi"_s);
    EXPECT_TRUE(receivedInitialNavigationAction);
}

TEST(WKDownload, OriginatingFrameAndUserGesture)
{
    HTTPServer server { {
        { "/example"_s, { "<a id='link' href='https://example.com/download'>test</a><iframe src='https://webkit.org/webkit'></iframe>"_s } },
        { "/webkit"_s, { "<a id='link' href='https://example.com/download'>test</a>"_s } },
        { "/download"_s, { "hi"_s } }
    }, HTTPServer::Protocol::HttpsProxy };

    RetainPtr configuration = server.httpsProxyConfiguration();
    RetainPtr webView = adoptNS([[WKWebView alloc] initWithFrame:CGRectZero configuration:configuration.get()]);
    RetainPtr navigationDelegate = adoptNS([TestNavigationDelegate new]);
    [navigationDelegate allowAnyTLSCertificate];
    [webView setNavigationDelegate:navigationDelegate.get()];
    NSURLRequest *request = [NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/example"]];
    [webView loadRequest:request];
    [navigationDelegate waitForDidFinishNavigation];

    __block RetainPtr<WKFrameInfo> mainFrame;
    __block RetainPtr<WKFrameInfo> childFrame;
    [webView _frames:^(_WKFrameTreeNode *main) {
        mainFrame = main.info;
        childFrame = main.childFrames.firstObject.info;
    }];
    while (!childFrame)
        Util::spinRunLoop();

    __block bool checkedDownload { false };
    __block BOOL userGesture { YES };
    __block RetainPtr<WKFrameInfo> originatingFrame { mainFrame };

    navigationDelegate.get().navigationActionDidBecomeDownload = ^(WKNavigationAction *, WKDownload *download) {
        EXPECT_EQ(download.isUserInitiated, userGesture);
        EXPECT_WK_STREQ(download.originatingFrame.securityOrigin.host, originatingFrame.get().securityOrigin.host);
        checkedDownload = true;
    };
    navigationDelegate.get().decidePolicyForNavigationAction = ^(WKNavigationAction *, void (^completionHandler)(WKNavigationActionPolicy)) {
        completionHandler(WKNavigationActionPolicyDownload);
    };

    void(^check)(void) = ^{
        checkedDownload = false;
        [webView _evaluateJavaScript:@"document.getElementById('link').click()" withSourceURL:nil inFrame:originatingFrame.get() inContentWorld:WKContentWorld.pageWorld withUserGesture:userGesture completionHandler:nil];
        Util::run(&checkedDownload);
    };

    check();
    userGesture = NO;
    check();
    originatingFrame = childFrame;
    check();
    userGesture = YES;
    check();

    RetainPtr emptyWebView = adoptNS([[WKWebView alloc] initWithFrame:CGRectZero configuration:configuration.get()]);
    checkedDownload = false;
    [emptyWebView startDownloadUsingRequest:request completionHandler:^(WKDownload *download) {
        EXPECT_NOT_NULL(download.originatingFrame.securityOrigin);
        EXPECT_WK_STREQ(download.originatingFrame.securityOrigin.host, "");
        EXPECT_NOT_NULL(download.originatingFrame.request);
        EXPECT_WK_STREQ(download.originatingFrame.request.URL.absoluteString, "about:blank");
        EXPECT_TRUE(download.originatingFrame.isMainFrame);
        EXPECT_TRUE(download.isUserInitiated);
        checkedDownload = true;
    }];
    Util::run(&checkedDownload);
}

TEST(WKDownload, OriginatingFrameTopOrigin)
{
    HTTPServer server { {
        { "/example"_s, { "<a id='link' href='https://example.com/download'>test</a><iframe src='https://webkit.org/webkit'></iframe>"_s } },
        { "/webkit"_s, { "<a id='link' href='https://example.com/download'>test</a>"_s } },
        { "/download"_s, { "hi"_s } }
    }, HTTPServer::Protocol::HttpsProxy };

    RetainPtr configuration = server.httpsProxyConfiguration();
    RetainPtr webView = adoptNS([[WKWebView alloc] initWithFrame:CGRectZero configuration:configuration.get()]);
    RetainPtr navigationDelegate = adoptNS([TestNavigationDelegate new]);
    [navigationDelegate allowAnyTLSCertificate];
    [webView setNavigationDelegate:navigationDelegate.get()];
    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/example"]]];
    [navigationDelegate waitForDidFinishNavigation];

    __block RetainPtr<WKFrameInfo> mainFrame;
    __block RetainPtr<WKFrameInfo> childFrame;
    [webView _frames:^(_WKFrameTreeNode *main) {
        mainFrame = main.info;
        childFrame = main.childFrames.firstObject.info;
    }];
    ASSERT_TRUE(Util::waitFor(^{
        return !!childFrame;
    })) << "The frame tree didn't include the cross-site iframe";

    EXPECT_WK_STREQ([mainFrame topOrigin].host, "example.com");
    EXPECT_WK_STREQ([childFrame topOrigin].host, "example.com");
    EXPECT_WK_STREQ([childFrame securityOrigin].host, "webkit.org");

    __block bool checkedDownload { false };
    __block RetainPtr<WKFrameInfo> originatingFrame { childFrame };

    navigationDelegate.get().decidePolicyForNavigationAction = ^(WKNavigationAction *action, void (^completionHandler)(WKNavigationActionPolicy)) {
        EXPECT_WK_STREQ(action.sourceFrame.topOrigin.host, "example.com");
        completionHandler(WKNavigationActionPolicyDownload);
    };
    navigationDelegate.get().navigationActionDidBecomeDownload = ^(WKNavigationAction *, WKDownload *download) {
        EXPECT_WK_STREQ(download.originatingFrame.topOrigin.host, "example.com");
        EXPECT_WK_STREQ(download.originatingFrame.securityOrigin.host, originatingFrame.get().securityOrigin.host);
        checkedDownload = true;
    };

    void (^check)(const char*) = ^(const char* frameDescription) {
        checkedDownload = false;
        [webView _evaluateJavaScript:@"document.getElementById('link').click()" withSourceURL:nil inFrame:originatingFrame.get() inContentWorld:WKContentWorld.pageWorld withUserGesture:YES completionHandler:nil];
        EXPECT_TRUE(Util::waitFor(^{
            return checkedDownload;
        })) << "Clicking the link in the " << frameDescription << " didn't start a download";
    };

    check("cross-site iframe");
    originatingFrame = mainFrame;
    check("main frame");
}

TEST(WKDownload, OriginatingFrameTopOriginDoesNotChangeWhenThePageNavigates)
{
    HTTPServer server { {
        { "/example"_s, { "<a id='link' href='https://example.com/download'>test</a>"_s } },
        { "/webkit"_s, { "hello"_s } },
        { "/download"_s, { "hi"_s } }
    }, HTTPServer::Protocol::HttpsProxy };

    RetainPtr configuration = server.httpsProxyConfiguration();
    RetainPtr webView = adoptNS([[WKWebView alloc] initWithFrame:CGRectZero configuration:configuration.get()]);
    RetainPtr navigationDelegate = adoptNS([TestNavigationDelegate new]);
    [navigationDelegate allowAnyTLSCertificate];
    [webView setNavigationDelegate:navigationDelegate.get()];
    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/example"]]];
    [navigationDelegate waitForDidFinishNavigation];

    __block RetainPtr<WKFrameInfo> sourceFrame;
    __block RetainPtr<WKDownload> download;
    __block bool didBecomeDownload { false };
    navigationDelegate.get().decidePolicyForNavigationAction = ^(WKNavigationAction *action, void (^completionHandler)(WKNavigationActionPolicy)) {
        if ([action.request.URL.path isEqualToString:@"/download"]) {
            sourceFrame = action.sourceFrame;
            return completionHandler(WKNavigationActionPolicyDownload);
        }
        completionHandler(WKNavigationActionPolicyAllow);
    };
    navigationDelegate.get().navigationActionDidBecomeDownload = ^(WKNavigationAction *, WKDownload *newDownload) {
        download = newDownload;
        didBecomeDownload = true;
    };

    [webView evaluateJavaScript:@"document.getElementById('link').click()" completionHandler:nil];
    Util::run(&didBecomeDownload);

    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://webkit.org/webkit"]]];
    [navigationDelegate waitForDidFinishNavigation];
    EXPECT_WK_STREQ([webView URL].host, "webkit.org");

    EXPECT_WK_STREQ([sourceFrame topOrigin].host, "example.com");
    EXPECT_WK_STREQ([download originatingFrame].topOrigin.host, "example.com");
}

TEST(WKDownload, TopOriginOfNewWindowSourceFrame)
{
    HTTPServer server { {
        { "/example"_s, { "<iframe src='https://webkit.org/webkit'></iframe>"_s } },
        { "/webkit"_s, { "<a id='link' target='_blank' href='https://example.com/other'>test</a>"_s } },
        { "/other"_s, { "other"_s } }
    }, HTTPServer::Protocol::HttpsProxy };

    RetainPtr configuration = server.httpsProxyConfiguration();
    RetainPtr webView = adoptNS([[WKWebView alloc] initWithFrame:CGRectZero configuration:configuration.get()]);
    RetainPtr navigationDelegate = adoptNS([TestNavigationDelegate new]);
    [navigationDelegate allowAnyTLSCertificate];
    [webView setNavigationDelegate:navigationDelegate.get()];
    RetainPtr uiDelegate = adoptNS([TestUIDelegate new]);
    [webView setUIDelegate:uiDelegate.get()];
    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/example"]]];
    [navigationDelegate waitForDidFinishNavigation];

    __block RetainPtr<WKFrameInfo> childFrame;
    [webView _frames:^(_WKFrameTreeNode *main) {
        childFrame = main.childFrames.firstObject.info;
    }];
    while (!childFrame)
        Util::spinRunLoop();

    __block bool checkedNewWindowRequest { false };
    uiDelegate.get().createWebViewWithConfiguration = ^WKWebView *(WKWebViewConfiguration *, WKNavigationAction *action, WKWindowFeatures *) {
        EXPECT_WK_STREQ(action.sourceFrame.securityOrigin.host, "webkit.org");
        EXPECT_WK_STREQ(action.sourceFrame.topOrigin.host, "example.com");
        checkedNewWindowRequest = true;
        return nil;
    };

    [webView _evaluateJavaScript:@"document.getElementById('link').click()" withSourceURL:nil inFrame:childFrame.get() inContentWorld:WKContentWorld.pageWorld withUserGesture:YES completionHandler:nil];
    Util::run(&checkedNewWindowRequest);
}

TEST(WKDownload, TopOriginOfNoopenerWindowSourceFrame)
{
    HTTPServer server { {
        { "/example"_s, { "<iframe src='https://webkit.org/webkit'></iframe>"_s } },
        { "/webkit"_s, { "<a id='link' target='_blank' rel='noopener' href='https://apple.com/other'>test</a>"_s } },
        { "/other"_s, { "other"_s } }
    }, HTTPServer::Protocol::HttpsProxy };

    RetainPtr configuration = server.httpsProxyConfiguration();
    RetainPtr webView = adoptNS([[WKWebView alloc] initWithFrame:CGRectZero configuration:configuration.get()]);
    RetainPtr navigationDelegate = adoptNS([TestNavigationDelegate new]);
    [navigationDelegate allowAnyTLSCertificate];
    [webView setNavigationDelegate:navigationDelegate.get()];
    RetainPtr uiDelegate = adoptNS([TestUIDelegate new]);
    [webView setUIDelegate:uiDelegate.get()];
    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/example"]]];
    [navigationDelegate waitForDidFinishNavigation];

    __block RetainPtr<WKFrameInfo> childFrame;
    [webView _frames:^(_WKFrameTreeNode *main) {
        childFrame = main.childFrames.firstObject.info;
    }];
    while (!childFrame)
        Util::spinRunLoop();

    __block RetainPtr<WKWebView> openedWebView;
    __block RetainPtr<WKFrameInfo> openedWebViewSourceFrame;
    RetainPtr openedNavigationDelegate = adoptNS([TestNavigationDelegate new]);
    [openedNavigationDelegate allowAnyTLSCertificate];
    openedNavigationDelegate.get().decidePolicyForNavigationAction = ^(WKNavigationAction *action, void (^completionHandler)(WKNavigationActionPolicy)) {
        if ([action.request.URL.path isEqualToString:@"/other"])
            openedWebViewSourceFrame = action.sourceFrame;
        completionHandler(WKNavigationActionPolicyAllow);
    };
    uiDelegate.get().createWebViewWithConfiguration = ^WKWebView *(WKWebViewConfiguration *configuration, WKNavigationAction *, WKWindowFeatures *) {
        openedWebView = adoptNS([[WKWebView alloc] initWithFrame:CGRectZero configuration:configuration]);
        [openedWebView setNavigationDelegate:openedNavigationDelegate.get()];
        return openedWebView.get();
    };

    [webView _evaluateJavaScript:@"document.getElementById('link').click()" withSourceURL:nil inFrame:childFrame.get() inContentWorld:WKContentWorld.pageWorld withUserGesture:YES completionHandler:nil];
    while (!openedWebViewSourceFrame)
        Util::spinRunLoop();

    EXPECT_WK_STREQ([openedWebViewSourceFrame securityOrigin].host, "webkit.org");
    EXPECT_WK_STREQ([openedWebViewSourceFrame topOrigin].host, "example.com");
}

TEST(WKDownload, DestinationFileAlreadyExists)
{
    HTTPServer server { { { "/"_s, { "hi"_s } } } };
    RetainPtr webView = adoptNS([WKWebView new]);
    RetainPtr navigationDelegate = adoptNS([TestNavigationDelegate new]);
    RetainPtr downloadDelegate = adoptNS([TestDownloadDelegate new]);
    RetainPtr expectedDownloadFile = tempFileThatDoesNotExist();
    [[NSData data] writeToURL:expectedDownloadFile.get() atomically:YES];

    __block bool failed { false };
    downloadDelegate.get().didFailWithError = ^(WKDownload *download, NSError *error, NSData *resumeData) {
        EXPECT_WK_STREQ(error.domain, NSURLErrorDomain);
        EXPECT_EQ(error.code, NSURLErrorCancelled);
        failed = true;
    };
    downloadDelegate.get().decideDestinationUsingResponse = ^(WKDownload *, NSURLResponse *, NSString *, void (^completionHandler)(NSURL *)) {
        completionHandler(expectedDownloadFile.get());
    };
    navigationDelegate.get().decidePolicyForNavigationAction = ^(WKNavigationAction *action, void (^completionHandler)(WKNavigationActionPolicy)) {
        completionHandler(WKNavigationActionPolicyDownload);
    };
    navigationDelegate.get().navigationActionDidBecomeDownload = ^(WKNavigationAction *action, WKDownload *download) {
        download.delegate = downloadDelegate.get();
    };
    [webView setNavigationDelegate:navigationDelegate.get()];
    [webView loadRequest:server.request()];
    Util::run(&failed);
}

static void frameInfoShouldBeEqual(WKFrameInfo *a, WKFrameInfo *b)
{
    EXPECT_EQ(a.isMainFrame, b.isMainFrame);
    EXPECT_WK_STREQ(a.request.URL.absoluteString, b.request.URL.absoluteString);
    EXPECT_WK_STREQ(a.securityOrigin.protocol, b.securityOrigin.protocol);
    EXPECT_WK_STREQ(a.securityOrigin.host, b.securityOrigin.host);
    EXPECT_EQ(a.securityOrigin.port, b.securityOrigin.port);
    EXPECT_EQ(a.webView, b.webView);
}

TEST(WKDownload, OriginatingFrameWhenConvertingNavigationInNewWindow)
{
    HTTPServer server { {
        { "/example"_s, { "hi"_s } },
        { "/download"_s, { "hi"_s } }
    }, HTTPServer::Protocol::HttpsProxy };

    RetainPtr configuration = server.httpsProxyConfiguration();
    RetainPtr webView = adoptNS([[TestWKWebView alloc] initWithFrame:CGRectZero configuration:configuration.get()]);
    RetainPtr navigationDelegate = adoptNS([TestNavigationDelegate new]);
    [navigationDelegate allowAnyTLSCertificate];
    [webView setNavigationDelegate:navigationDelegate.get()];
    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/example"]]];
    [navigationDelegate waitForDidFinishNavigation];

    RetainPtr<WKFrameInfo> openerMainFrame = [webView mainFrame].info;

    RetainPtr uiDelegate = adoptNS([TestUIDelegate new]);
    [webView setUIDelegate:uiDelegate.get()];
    __block RetainPtr<WKWebView> openedWebView;
    uiDelegate.get().createWebViewWithConfiguration = ^WKWebView *(WKWebViewConfiguration *configuration, WKNavigationAction *, WKWindowFeatures *) {
        openedWebView = adoptNS([[WKWebView alloc] initWithFrame:CGRectZero configuration:configuration]);
        [openedWebView setNavigationDelegate:navigationDelegate.get()];
        return openedWebView.get();
    };

    auto frameInfoShouldBeEqual = ^(WKFrameInfo *a, WKFrameInfo *b) {
        EXPECT_EQ(a.isMainFrame, b.isMainFrame);
        EXPECT_WK_STREQ(a.request.URL.absoluteString, b.request.URL.absoluteString);
        EXPECT_WK_STREQ(a.securityOrigin.protocol, b.securityOrigin.protocol);
        EXPECT_WK_STREQ(a.securityOrigin.host, b.securityOrigin.host);
        EXPECT_EQ(a.securityOrigin.port, b.securityOrigin.port);
        EXPECT_EQ(a.webView, b.webView);
    };

    __block bool checkedDownload { false };

    auto tryOpenerInitiatedDownloads = ^{
        checkedDownload = false;
        [webView evaluateJavaScript:@"a = document.createElement('a'); a.href = 'https://webkit.org/download'; a.target = '_blank'; document.body.appendChild(a); a.click()" completionHandler:nil];
        Util::run(&checkedDownload);

        checkedDownload = false;
        [webView evaluateJavaScript:@"w = window.open('https://webkit.org/download')" completionHandler:nil];
        Util::run(&checkedDownload);

        checkedDownload = false;
        [webView evaluateJavaScript:@"w.location.href = 'https://apple.com/download'" completionHandler:nil];
        Util::run(&checkedDownload);
    };

    navigationDelegate.get().decidePolicyForNavigationAction = ^(WKNavigationAction *action, void (^completionHandler)(WKNavigationActionPolicy)) {
        frameInfoShouldBeEqual(action.sourceFrame, openerMainFrame.get());
        completionHandler(WKNavigationActionPolicyAllow);
    };
    navigationDelegate.get().decidePolicyForNavigationResponse = ^(WKNavigationResponse *response, void (^completionHandler)(WKNavigationResponsePolicy)) {
        frameInfoShouldBeEqual(response._navigationInitiatingFrame, openerMainFrame.get());
        completionHandler(WKNavigationResponsePolicyDownload);
    };
    navigationDelegate.get().navigationResponseDidBecomeDownload = ^(WKNavigationResponse *response, WKDownload *download) {
        frameInfoShouldBeEqual(response._navigationInitiatingFrame, openerMainFrame.get());
        frameInfoShouldBeEqual(download.originatingFrame, openerMainFrame.get());

        checkedDownload = true;
    };
    tryOpenerInitiatedDownloads();

    navigationDelegate.get().decidePolicyForNavigationAction = ^(WKNavigationAction *action, void (^completionHandler)(WKNavigationActionPolicy)) {
        frameInfoShouldBeEqual(action.sourceFrame, openerMainFrame.get());
        completionHandler(WKNavigationActionPolicyDownload);
    };
    navigationDelegate.get().navigationActionDidBecomeDownload = ^(WKNavigationAction *action, WKDownload *download) {
        frameInfoShouldBeEqual(action.sourceFrame, openerMainFrame.get());
        frameInfoShouldBeEqual(download.originatingFrame, openerMainFrame.get());
        checkedDownload = true;
    };
    tryOpenerInitiatedDownloads();
}

TEST(WKDownload, OriginatingFrameWhenNavigatingToNewDomainWithRedirect)
{
    TestWebKitAPI::HTTPServer server({
        { "/original_page"_s, { "hi"_s } },
        { "/redirect"_s, { 301, { { "Location"_s, "/redirectTarget"_s } } } },
        { "/redirectTarget"_s, { "hi"_s } },
    }, HTTPServer::Protocol::HttpsProxy);

    RetainPtr configuration = server.httpsProxyConfiguration();
    RetainPtr webView = adoptNS([[TestWKWebView alloc] initWithFrame:CGRectZero configuration:configuration.get()]);
    RetainPtr navigationDelegate = adoptNS([TestNavigationDelegate new]);
    [navigationDelegate allowAnyTLSCertificate];
    [webView setNavigationDelegate:navigationDelegate.get()];
    auto request = [NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/original_page"]];
    [webView loadRequest:request];
    [navigationDelegate waitForDidFinishNavigation];

    RetainPtr<WKFrameInfo> mainFrame = [webView mainFrame].info;
    __block bool checkedDownload = false;
    navigationDelegate.get().decidePolicyForNavigationAction = ^(WKNavigationAction *action, void (^completionHandler)(WKNavigationActionPolicy)) {
        frameInfoShouldBeEqual(action.sourceFrame, mainFrame.get());
        EXPECT_EQ(action.sourceFrame, action.targetFrame);
        completionHandler(WKNavigationActionPolicyAllow);
    };
    navigationDelegate.get().decidePolicyForNavigationResponse = ^(WKNavigationResponse *response, void (^handler)(WKNavigationResponsePolicy)) {
        frameInfoShouldBeEqual(response._navigationInitiatingFrame, mainFrame.get());
        handler(WKNavigationResponsePolicyDownload);
    };
    navigationDelegate.get().navigationResponseDidBecomeDownload = ^(WKNavigationResponse *response, WKDownload *download) {
        frameInfoShouldBeEqual(response._navigationInitiatingFrame, mainFrame.get());
        frameInfoShouldBeEqual(download.originatingFrame, mainFrame.get());
        checkedDownload = true;
    };

    [webView evaluateJavaScript:@"window.location.href = 'https://webkit.org/redirect'" completionHandler:nil];
    TestWebKitAPI::Util::run(&checkedDownload);
}

TEST(WKDownload, OriginatingFrameHostWhenDownloadComesFromGoBackNavigation)
{
    HTTPServer server({
        { "/firstSite"_s, { "firstSite"_s } },
        { "/secondSite"_s, { "secondSite"_s } }
    }, HTTPServer::Protocol::HttpsProxy);

    RetainPtr configuration = server.httpsProxyConfiguration();
    RetainPtr webView = adoptNS([[TestWKWebView alloc] initWithFrame:CGRectMake(0, 0, 300, 300) configuration:configuration.get()]);

    RetainPtr navigationDelegate = adoptNS([TestNavigationDelegate new]);
    [navigationDelegate allowAnyTLSCertificate];
    [webView setNavigationDelegate:navigationDelegate.get()];

    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://firstSite.com/firstSite"]]];
    [navigationDelegate waitForDidFinishNavigation];

    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://secondSite.com/secondSite"]]];
    [navigationDelegate waitForDidFinishNavigation];

    RetainPtr downloadDelegate = adoptNS([TestDownloadDelegate new]);
    [downloadDelegate allowAnyTLSCertificate];

    RetainPtr expectedDownloadFile = tempFileThatDoesNotExist();
    __block bool downloadDestinationDecided = false;

    downloadDelegate.get().decideDestinationUsingResponse = ^(WKDownload *download, NSURLResponse *, NSString *, void (^completionHandler)(NSURL *)) {
        EXPECT_STREQ(download.originatingFrame.securityOrigin.host.UTF8String, "");

        downloadDestinationDecided = true;
        completionHandler(expectedDownloadFile.get());
    };

    navigationDelegate.get().decidePolicyForNavigationAction = ^(WKNavigationAction *, void (^completionHandler)(WKNavigationActionPolicy)) {
        completionHandler(WKNavigationActionPolicyDownload);
    };

    navigationDelegate.get().decidePolicyForNavigationResponse = ^(WKNavigationResponse *, void (^completionHandler)(WKNavigationResponsePolicy)) {
        completionHandler(WKNavigationResponsePolicyDownload);
    };

    navigationDelegate.get().navigationActionDidBecomeDownload = ^(WKNavigationAction *, WKDownload *download) {
        download.delegate = downloadDelegate.get();
    };

    navigationDelegate.get().navigationResponseDidBecomeDownload = ^(WKNavigationResponse *, WKDownload *download) {
        download.delegate = downloadDelegate.get();
    };

    [webView goBack];
    Util::run(&downloadDestinationDecided);
}

TEST(WKDownload, OriginatingFrameHostWhenDownloadComesFromClientInputNavigation)
{
    HTTPServer server({
        { "/firstSite"_s, { "firstSite"_s } },
        { "/secondSite"_s, { "secondSite"_s } },
        { "/thirdSite"_s, { "thirdSite"_s } }
    }, HTTPServer::Protocol::HttpsProxy);

    RetainPtr configuration = server.httpsProxyConfiguration();
    RetainPtr webView = adoptNS([[TestWKWebView alloc] initWithFrame:CGRectMake(0, 0, 300, 300) configuration:configuration.get()]);

    RetainPtr navigationDelegate = adoptNS([TestNavigationDelegate new]);
    [navigationDelegate allowAnyTLSCertificate];
    [webView setNavigationDelegate:navigationDelegate.get()];

    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://firstSite.com/firstSite"]]];
    [navigationDelegate waitForDidFinishNavigation];

    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://secondSite.com/secondSite"]]];
    [navigationDelegate waitForDidFinishNavigation];

    RetainPtr downloadDelegate = adoptNS([TestDownloadDelegate new]);
    [downloadDelegate allowAnyTLSCertificate];

    __block bool downloadDestinationDecided = false;

    downloadDelegate.get().decideDestinationUsingResponse = ^(WKDownload *download, NSURLResponse *, NSString *, void (^completionHandler)(NSURL *)) {
        EXPECT_STREQ(download.originatingFrame.securityOrigin.host.UTF8String, "");

        downloadDestinationDecided = true;
        completionHandler(tempFileThatDoesNotExist());
    };

    navigationDelegate.get().decidePolicyForNavigationAction = ^(WKNavigationAction *, void (^completionHandler)(WKNavigationActionPolicy)) {
        completionHandler(WKNavigationActionPolicyDownload);
    };

    navigationDelegate.get().decidePolicyForNavigationResponse = ^(WKNavigationResponse *, void (^completionHandler)(WKNavigationResponsePolicy)) {
        completionHandler(WKNavigationResponsePolicyDownload);
    };

    navigationDelegate.get().navigationActionDidBecomeDownload = ^(WKNavigationAction *, WKDownload *download) {
        download.delegate = downloadDelegate.get();
    };

    navigationDelegate.get().navigationResponseDidBecomeDownload = ^(WKNavigationResponse *, WKDownload *download) {
        download.delegate = downloadDelegate.get();
    };

    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://thirdSite.com/thirdSite"]]];
    Util::run(&downloadDestinationDecided);
}

// rdar://147183354
TEST(WKDownload, SuggestedFilenameCorrectedByContentType)
{
    using namespace TestWebKitAPI;

    HTTPServer server([](Connection connection) {
        connection.receiveHTTPRequest([connection](Vector<char>&&) {
            connection.send(makeString(
                "HTTP/1.1 200 OK\r\n"
                "Content-Type: video/mp4\r\n"
                "Content-Length: 5000\r\n"
                "\r\n"_s, longString<5000>('a')
            ));
        });
    });

    RetainPtr navigationDelegate = adoptNS([TestNavigationDelegate new]);
    RetainPtr downloadDelegate = adoptNS([TestDownloadDelegate new]);

    __block bool downloadDestinationDecided = false;
    __block RetainPtr<NSString> receivedSuggestedFilename;

    navigationDelegate.get().decidePolicyForNavigationResponse = ^(WKNavigationResponse *, void (^completionHandler)(WKNavigationResponsePolicy)) {
        completionHandler(WKNavigationResponsePolicyDownload);
    };

    navigationDelegate.get().navigationResponseDidBecomeDownload = ^(WKNavigationResponse *, WKDownload *download) {
        download.delegate = downloadDelegate.get();
    };

    downloadDelegate.get().decideDestinationUsingResponse = ^(WKDownload *, NSURLResponse *, NSString *suggestedFilename, void (^completionHandler)(NSURL *)) {
        receivedSuggestedFilename = suggestedFilename;
        downloadDestinationDecided = true;
        completionHandler(nil);
    };

    auto requestURL = makeString("http://127.0.0.1:"_s, server.port(), "/video.gif"_s);
    RetainPtr webView = adoptNS([WKWebView new]);
    [webView setNavigationDelegate:navigationDelegate.get()];
    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:requestURL.createNSString().get()]]];
    Util::run(&downloadDestinationDecided);

    EXPECT_WK_STREQ("video.mp4", receivedSuggestedFilename.get());
}

static void runScriptNavigationToDataURLAndWaitForDownload(NSString *dataURL)
{
    RetainPtr webView = adoptNS([TestWKWebView new]);
    [webView synchronouslyLoadHTMLString:@"<body>test</body>" baseURL:[NSURL URLWithString:@"https://webkit.org/"]];

    RetainPtr navigationDelegate = adoptNS([TestNavigationDelegate new]);
    [webView setNavigationDelegate:navigationDelegate.get()];

    __block bool didBecomeDownload = false;
    navigationDelegate.get().decidePolicyForNavigationResponse = ^(WKNavigationResponse *, void (^completionHandler)(WKNavigationResponsePolicy)) {
        completionHandler(WKNavigationResponsePolicyDownload);
    };
    navigationDelegate.get().navigationResponseDidBecomeDownload = ^(WKNavigationResponse *, WKDownload *download) {
        [download cancel:nil];
        didBecomeDownload = true;
    };

    [webView evaluateJavaScript:[NSString stringWithFormat:@"location.href = '%@'", dataURL] completionHandler:nil];
    Util::run(&didBecomeDownload);
}

TEST(WKDownload, ScriptNavigationToDataURLBecomesDownload)
{
    runScriptNavigationToDataURLAndWaitForDownload(@"data:application/octet-stream;base64,aGVsbG8=");
    runScriptNavigationToDataURLAndWaitForDownload(@"data:application/vnd.apple.pkpass;base64,aGVsbG8=");
    runScriptNavigationToDataURLAndWaitForDownload(@"data:text/calendar;base64,aGVsbG8=");
}

#if PLATFORM(MAC)
TEST(WKDownload, CrossSiteTargetBlankDownloadDoesNotCrashNetworkProcess)
{
    HTTPServer server({
        { "/opener"_s, { "<a id='dl' href='https://s3.amazonaws.com/file.txt' target='_blank' rel='noreferrer' style='display:block;width:100%;height:100%'>Full logs</a>"_s } },
        { "/file.txt"_s, { { { "Content-Type"_s, "text/plain"_s } }, "download content"_s } },
    }, HTTPServer::Protocol::HttpsProxy);

    RetainPtr configuration = server.httpsProxyConfiguration();

    RetainPtr navigationDelegate = adoptNS([TestNavigationDelegate new]);
    [navigationDelegate allowAnyTLSCertificate];
    RetainPtr webView = adoptNS([[TestWKWebView alloc] initWithFrame:CGRectMake(0, 0, 400, 400) configuration:configuration.get()]);
    webView.get().navigationDelegate = navigationDelegate.get();

    RetainPtr downloadDelegate = adoptNS([TestDownloadDelegate new]);
    __block bool done = false;
    __block bool downloadStarted = false;
    __block bool processCrashed = false;

    downloadDelegate.get().decideDestinationUsingResponse = ^(WKDownload *, NSURLResponse *, NSString *, void (^completionHandler)(NSURL *)) {
        downloadStarted = true;
        done = true;
        completionHandler(nil);
    };
    downloadDelegate.get().didFailWithError = ^(WKDownload *, NSError *, NSData *) {
        // A clean download failure is not a network process crash.
        downloadStarted = true;
        done = true;
    };

    // Safari answers an option-click on a link with WKNavigationActionPolicyDownload.
    navigationDelegate.get().decidePolicyForNavigationAction = ^(WKNavigationAction *action, void (^completionHandler)(WKNavigationActionPolicy)) {
        if ([action.request.URL.host isEqualToString:@"s3.amazonaws.com"])
            completionHandler(WKNavigationActionPolicyDownload);
        else
            completionHandler(WKNavigationActionPolicyAllow);
    };
    navigationDelegate.get().navigationActionDidBecomeDownload = ^(WKNavigationAction *, WKDownload *download) {
        download.delegate = downloadDelegate.get();
    };
    navigationDelegate.get().webContentProcessDidTerminate = ^(WKWebView *, _WKProcessTerminationReason) {
        processCrashed = true;
        done = true;
    };

    RetainPtr uiDelegate = adoptNS([TestUIDelegate new]);
    __block RetainPtr<TestWKWebView> openedWebView;
    uiDelegate.get().createWebViewWithConfiguration = ^WKWebView *(WKWebViewConfiguration *configuration, WKNavigationAction *, WKWindowFeatures *) {
        openedWebView = adoptNS([[TestWKWebView alloc] initWithFrame:CGRectZero configuration:configuration]);
        openedWebView.get().navigationDelegate = navigationDelegate.get();
        return openedWebView.get();
    };
    webView.get().UIDelegate = uiDelegate.get();

    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://ews-build.webkit.org/opener"]]];
    [navigationDelegate waitForDidFinishNavigation];

    [webView clickOnElementID:@"dl"];

    Util::run(&done);
    EXPECT_TRUE(downloadStarted);
    EXPECT_FALSE(processCrashed);
}
#endif // PLATFORM(MAC)

TEST(WKDownload, DownloadJoinedToStreamingPrefetch)
{
    static constexpr auto main =
        "<script type='speculationrules'>{\"prefetch\":[{\"source\":\"list\",\"urls\":[\"/report.txt\"]}]}</script>"
        "<a id='dl' href='/report.txt'>download</a>"_s;

    std::optional<Connection> prefetchConnection;
    bool prefetchHeadersSent = false;
    bool downloadRequestReceived = false;
    HTTPServer server(HTTPServer::UseCoroutines::Yes, [&](Connection connection) -> ConnectionTask {
        while (true) {
            auto request = co_await connection.awaitableReceiveHTTPRequest();
            auto path = HTTPServer::parsePath(request);
            if (path == "/report.txt"_s) {
                if (contains(request.span(), "Sec-Purpose: prefetch"_span)) {
                    co_await connection.awaitableSend(
                        "HTTP/1.1 200 OK\r\n"
                        "Content-Type: text/plain\r\n"
                        "Content-Disposition: attachment; filename=\"report.txt\"\r\n"
                        "Transfer-Encoding: chunked\r\n"
                        "Connection: close\r\n\r\n"
                        "5\r\nPART1\r\n"_s);
                    prefetchConnection = connection;
                    prefetchHeadersSent = true;
                    co_return;
                }
                downloadRequestReceived = true;
                co_await connection.awaitableSend(HTTPResponse({
                    { "Content-Type"_s, "text/plain"_s },
                    { "Content-Disposition"_s, "attachment; filename=\"report.txt\""_s },
                }, "PART1PART2"_s).serialize());
                continue;
            }
            co_await connection.awaitableSend(HTTPResponse(main).serialize());
        }
    }, HTTPServer::Protocol::Https);

    RetainPtr webView = adoptNS([[TestWKWebView alloc] initWithFrame:CGRectMake(0, 0, 320, 500)]);
    RetainPtr navigationDelegate = adoptNS([TestNavigationDelegate new]);
    [navigationDelegate allowAnyTLSCertificate];
    [webView setNavigationDelegate:navigationDelegate.get()];

    [webView loadRequest:server.request()];
    [navigationDelegate waitForDidFinishNavigation];
    while (!prefetchHeadersSent)
        Util::spinRunLoop();
    Util::runFor(0.1_s);

    RetainPtr downloadDelegate = adoptNS([TestDownloadDelegate new]);
    [downloadDelegate allowAnyTLSCertificate];
    RetainPtr destinationURL = [NSURL fileURLWithPath:[NSTemporaryDirectory() stringByAppendingPathComponent:[NSString stringWithFormat:@"DownloadJoinedToStreamingPrefetch-%@.txt", NSUUID.UUID.UUIDString]]];
    __block bool policyCalled = false;
    __block bool becameDownload = false;
    __block bool destinationCalled = false;
    __block bool downloadFinished = false;
    __block bool downloadFailed = false;

    navigationDelegate.get().decidePolicyForNavigationResponse = ^(WKNavigationResponse *navigationResponse, void (^completionHandler)(WKNavigationResponsePolicy)) {
        if ([navigationResponse.response.URL.path isEqualToString:@"/report.txt"]) {
            policyCalled = true;
            completionHandler(WKNavigationResponsePolicyDownload);
            return;
        }
        completionHandler(WKNavigationResponsePolicyAllow);
    };
    navigationDelegate.get().navigationResponseDidBecomeDownload = ^(WKNavigationResponse *, WKDownload *download) {
        becameDownload = true;
        download.delegate = downloadDelegate.get();
    };
    downloadDelegate.get().decideDestinationUsingResponse = ^(WKDownload *, NSURLResponse *, NSString *, void (^completionHandler)(NSURL *)) {
        destinationCalled = true;
        completionHandler(destinationURL.get());
    };
    downloadDelegate.get().downloadDidFinish = ^(WKDownload *) {
        downloadFinished = true;
    };
    downloadDelegate.get().didFailWithError = ^(WKDownload *, NSError *, NSData *) {
        downloadFailed = true;
    };

    [webView evaluateJavaScript:@"document.getElementById('dl').click()" completionHandler:nil];
    EXPECT_TRUE(Util::runFor(&downloadFinished, 3_s));
    EXPECT_TRUE(policyCalled);
    EXPECT_TRUE(becameDownload);
    EXPECT_TRUE(downloadRequestReceived);
    EXPECT_TRUE(destinationCalled);
    EXPECT_FALSE(downloadFailed);
    if (downloadFinished) {
        RetainPtr data = [NSData dataWithContentsOfURL:destinationURL.get()];
        RetainPtr contents = adoptNS([[NSString alloc] initWithData:data.get() encoding:NSUTF8StringEncoding]);
        EXPECT_WK_STREQ(@"PART1PART2", contents.get());
    }
    [NSFileManager.defaultManager removeItemAtURL:destinationURL.get() error:nil];
}

}
