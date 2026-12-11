/*
 * Copyright (C) 2022-2026 Apple Inc. All rights reserved.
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
#import "FrameTreeChecks.h"
#import "Helpers/DeprecatedGlobalValues.h"
#import "Helpers/PlatformUtilities.h"
#import "Helpers/TestNotificationProvider.h"
#import "Helpers/Utilities.h"
#import "Helpers/cocoa/DragAndDropSimulator.h"
#import "Helpers/cocoa/FindInPageUtilities.h"
#import "Helpers/cocoa/HTTPServer.h"
#import "Helpers/cocoa/HTTPServer/TestCertificates.h"
#import "Helpers/cocoa/NSItemProviderAdditions.h"
#import "Helpers/cocoa/PDFTestHelpers.h"
#import "Helpers/cocoa/PrintingTestUtilities.h"
#import "Helpers/cocoa/ProcessTerminationTestUtilities.h"
#import "Helpers/cocoa/SiteIsolationTestUtilities.h"
#import "Helpers/cocoa/TestCocoa.h"
#import "Helpers/cocoa/TestDownloadDelegate.h"
#import "Helpers/cocoa/TestNavigationDelegate.h"
#import "Helpers/cocoa/TestPDFDocument.h"
#import "Helpers/cocoa/TestScriptMessageHandler.h"
#import "Helpers/cocoa/TestUIDelegate.h"
#import "Helpers/cocoa/TestWKWebView.h"
#import "Helpers/cocoa/UserMediaCaptureUIDelegate.h"
#import "Helpers/cocoa/WKWebViewConfigurationExtras.h"
#import "InstanceMethodSwizzler.h"
#import "TestInputDelegate.h"
#import "TestURLSchemeHandler.h"
#import "WKPrinting.h"
#import "WKWebViewFindStringFindDelegate.h"
#import <ImageIO/ImageIO.h>
#import <UniformTypeIdentifiers/UniformTypeIdentifiers.h>
#import <WebCore/IntRect.h>
#import <WebCore/SQLiteDatabase.h>
#import <WebCore/SQLiteStatement.h>
#import <WebKit/WKBackForwardListPrivate.h>
#import <WebKit/WKContentWorldPrivate.h>
#import <WebKit/WKFrameInfoPrivate.h>
#import <WebKit/WKMediaKeySystemPermissionCallback.h>
#import <WebKit/WKNavigationActionPrivate.h>
#import <WebKit/WKNavigationDelegatePrivate.h>
#import <WebKit/WKNavigationPrivate.h>
#import <WebKit/WKNavigationPrivateForTesting.h>
#import <WebKit/WKNavigationResponsePrivate.h>
#import <WebKit/WKPage.h>
#import <WebKit/WKPreferencesPrivate.h>
#import <WebKit/WKProcessPoolPrivate.h>
#import <WebKit/WKURLSchemeTaskPrivate.h>
#import <WebKit/WKUserContentControllerPrivate.h>
#import <WebKit/WKWebViewConfigurationPrivate.h>
#import <WebKit/WKWebViewPrivate.h>
#import <WebKit/WKWebViewPrivateForTesting.h>
#import <WebKit/WKWebpagePreferencesPrivate.h>
#import <WebKit/WKWebsiteDataRecordPrivate.h>
#import <WebKit/WKWebsiteDataStorePrivate.h>
#import <WebKit/_WKArchiveConfiguration.h>
#import <WebKit/_WKAutomationSession.h>
#import <WebKit/_WKAutomationSessionConfiguration.h>
#import <WebKit/_WKAutomationSessionDelegate.h>
#import <WebKit/_WKAutomationSessionPrivateForTesting.h>
#import <WebKit/_WKContentWorldConfiguration.h>
#import <WebKit/_WKDiagnosticLoggingDelegate.h>
#import <WebKit/_WKFeature.h>
#import <WebKit/_WKFrameTreeNode.h>
#import <WebKit/_WKJSHandle.h>
#import <WebKit/_WKProcessPoolConfiguration.h>
#import <WebKit/_WKSessionState.h>
#import <WebKit/_WKTextManipulationConfiguration.h>
#import <WebKit/_WKTextManipulationDelegate.h>
#import <WebKit/_WKTextManipulationItem.h>
#import <WebKit/_WKTextManipulationToken.h>
#import <WebKit/_WKUserInitiatedAction.h>
#import <WebKit/_WKUserStyleSheet.h>
#import <WebKit/_WKWebsiteDataStoreConfiguration.h>
#import <wtf/BlockPtr.h>
#import <wtf/HashSet.h>
#import <wtf/RunLoop.h>
#import <wtf/StdLibExtras.h>
#import <wtf/cocoa/TypeCastsCocoa.h>
#import <wtf/text/MakeString.h>
#if PLATFORM(MAC)
#import "Helpers/mac/LocalEventMonitorSwizzler.h"
#endif
#if PLATFORM(IOS_FAMILY)
#import "UIKitSPIForTesting.h"
#import <CoreLocation/CLLocation.h>
#import <MobileCoreServices/MobileCoreServices.h>
#import <WebCore/DOMPasteAccess.h>
#import <WebCore/FrameIdentifier.h>
#import <WebKit/_WKActivatedElementInfo.h>
#import <WebKit/_WKGeolocationCoreLocationProvider.h>
#import <WebKit/_WKGeolocationPosition.h>

@interface WKContentView ()
- (BOOL)hasSelectablePositionAtPoint:(CGPoint)point;
@end

@interface SiteIsolationCoreLocationProvider : NSObject<_WKGeolocationCoreLocationProvider>
@property (nonatomic) double latitude;
@end

@implementation SiteIsolationCoreLocationProvider {
    __unsafe_unretained id<_WKGeolocationCoreLocationListener> _listener;
}

- (instancetype)init
{
    if (!(self = [super init]))
        return nil;
    // TestWKWebViewForGeolocation uses these same coordinates (Cupertino's latitude)
    _latitude = 37.3348;
    return self;
}

- (void)setListener:(id<_WKGeolocationCoreLocationListener>)listener
{
    _listener = listener;
}

- (void)requestGeolocationAuthorization
{
    [_listener geolocationAuthorizationGranted];
}

- (void)start
{
    RetainPtr location = adoptNS([[CLLocation alloc] initWithLatitude:_latitude longitude:-122.009]);
    [_listener positionChanged:[_WKGeolocationPosition positionWithLocation:location.get()]];
}

- (void)stop
{
}

- (void)setEnableHighAccuracy:(BOOL)flag
{
}

- (void)resetGeolocation
{
    [_listener resetGeolocation];
}
@end

@interface SiteIsolationGeolocationUIDelegate : NSObject<WKUIDelegatePrivate>
@property (nonatomic, readonly) NSString *alertMessage;
@end

@implementation SiteIsolationGeolocationUIDelegate
- (void)webView:(WKWebView *)webView runJavaScriptAlertPanelWithMessage:(NSString *)message initiatedByFrame:(WKFrameInfo *)frame completionHandler:(void (^)(void))completionHandler
{
    _alertMessage = message;
    completionHandler();
}

- (void)_webView:(WKWebView *)webView requestGeolocationAuthorizationForURL:(NSURL *)url frame:(WKFrameInfo *)frame decisionHandler:(void (^)(BOOL))decisionHandler
{
    decisionHandler(YES);
}
@end
#endif
#if PLATFORM(MAC)
#import "Helpers/mac/AppKitSPI.h"
#import <pal/spi/mac/NSApplicationSPI.h>
#import <pal/spi/mac/NSSpellCheckerSPI.h>

@interface NSApplication ()
- (void)_setKeyWindow:(NSWindow *)newKeyWindow;
@end
#endif
#if ENABLE(IMAGE_ANALYSIS)
#import "Helpers/cocoa/ImageAnalysisTestingUtilities.h"
#import <pal/spi/cocoa/VisionKitCoreSPI.h>
#import <pal/cocoa/VisionKitCoreSoftLink.h>
#endif

@interface WKWebView ()
- (WKPageRef)_pageForTesting;
@end
#if PLATFORM(MAC)
@interface NSMenu ()
- (id)_menuImpl;
@end
#endif
#if ENABLE(IMAGE_ANALYSIS)
static unsigned gDidProcessRequestCount = 0;

static void processRequestWithResults(id, SEL, VKImageAnalyzerRequest *, void (^)(double progress), void (^completion)(VKImageAnalysis *, NSError *))
{
    gDidProcessRequestCount++;
    completion(TestWebKitAPI::createImageAnalysisWithSimpleFixedResults().get(), nil);
}

static VKImageAnalyzerRequest *makeFakeRequest(id, SEL, CGImageRef image, VKImageOrientation orientation, VKAnalysisTypes requestTypes)
{
    return TestWebKitAPI::createRequest(image, orientation, requestTypes).leakRef();
}

template <typename FunctionType>
std::pair<std::unique_ptr<InstanceMethodSwizzler>, std::unique_ptr<InstanceMethodSwizzler>> makeImageAnalysisRequestSwizzler(FunctionType function)
{
    return std::pair {
        makeUnique<InstanceMethodSwizzler>(PAL::getVKImageAnalyzerClassSingleton(), @selector(processRequest:progressHandler:completionHandler:), reinterpret_cast<IMP>(function)),
        makeUnique<InstanceMethodSwizzler>(PAL::getVKImageAnalyzerRequestClassSingleton(), @selector(initWithCGImage:orientation:requestType:), reinterpret_cast<IMP>(makeFakeRequest))
    };
}

@interface TestWKWebViewImageAnalysisTests : TestWKWebView
- (void)waitForImageAnalysisRequests:(unsigned)numberOfRequests;
@end

@implementation TestWKWebViewImageAnalysisTests

- (void)waitForImageAnalysisRequests:(unsigned)numberOfRequests
{
    TestWebKitAPI::Util::waitForConditionWithLogging([&] {
        return gDidProcessRequestCount == numberOfRequests;
    }, 3, @"Timed out waiting for %u image analysis requests to complete, got %u", numberOfRequests, gDidProcessRequestCount);

    [self waitForNextPresentationUpdate];
    EXPECT_EQ(gDidProcessRequestCount, numberOfRequests);
}

@end
#endif
#if PLATFORM(MAC)
namespace TestWebKitAPI {

TEST(SiteIsolation, PropagateMouseEventsToSubframe)
{
    auto mainframeHTML = "<script>"
    "    window.eventTypes = [];"
    "    window.addEventListener('message', function(event) {"
    "        window.eventTypes.push(event.data);"
    "    });"
    "</script>"
    "<iframe src='https://domain2.com/subframe'></iframe>"_s;

    auto subframeHTML = "<script>"
    "    addEventListener('mousemove', (event) => { window.parent.postMessage('mousemove', '*') });"
    "    addEventListener('mousedown', (event) => { window.parent.postMessage('mousedown,' + event.pageX + ',' + event.pageY, '*') });"
    "    addEventListener('mouseup', (event) => { window.parent.postMessage('mouseup,' + event.pageX + ',' + event.pageY, '*') });"
    "    alert('iframe loaded');"
    "</script>"_s;

    HTTPServer server({
        { "/mainframe"_s, { mainframeHTML } },
        { "/subframe"_s, { subframeHTML } }
    }, HTTPServer::Protocol::HttpsProxy);
    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegate(server, CGRectMake(0, 0, 800, 600));
    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://domain1.com/mainframe"]]];
    EXPECT_WK_STREQ("iframe loaded", [webView _test_waitForAlert]);

    CGPoint eventLocationInWindow = [webView convertPoint:CGPointMake(50, 50) toView:nil];
    [webView mouseEnterAtPoint:eventLocationInWindow];
    [webView mouseMoveToPoint:eventLocationInWindow withFlags:0];
    [webView mouseDownAtPoint:eventLocationInWindow simulatePressure:NO];
    [webView mouseUpAtPoint:eventLocationInWindow];

    NSArray<NSString *> *eventTypes = [webView objectByEvaluatingJavaScript:@"window.eventTypes"];
    while (eventTypes.count != 3u)
        eventTypes = [webView objectByEvaluatingJavaScript:@"window.eventTypes"];
    EXPECT_WK_STREQ("mousemove", eventTypes[0]);
    EXPECT_WK_STREQ("mousedown,40,40", eventTypes[1]);
    EXPECT_WK_STREQ("mouseup,40,40", eventTypes[2]);
}

TEST(SiteIsolation, MouseCaptureOutsideSubframeDuringDrag)
{
    auto mainframeHTML = "<script>"
    "    window.eventTypes = [];"
    "    window.addEventListener('message', function(event) {"
    "        window.eventTypes.push(event.data);"
    "    });"
    "</script>"
    "<iframe src='https://domain2.com/subframe' style='position: absolute; left: 0; top: 0; width: 100px; height: 100px; border: none;'></iframe>"_s;

    auto subframeHTML = "<script>"
    "    addEventListener('mousedown', (event) => { window.parent.postMessage('mousedown', '*') });"
    "    addEventListener('mousemove', (event) => { window.parent.postMessage('mousemove', '*') });"
    "    addEventListener('mouseup', (event) => { window.parent.postMessage('mouseup', '*') });"
    "    alert('iframe loaded');"
    "</script>"_s;

    HTTPServer server({
        { "/mainframe"_s, { mainframeHTML } },
        { "/subframe"_s, { subframeHTML } }
    }, HTTPServer::Protocol::HttpsProxy);
    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegate(server, CGRectMake(0, 0, 800, 600));
    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://domain1.com/mainframe"]]];
    EXPECT_WK_STREQ("iframe loaded", [webView _test_waitForAlert]);

    // Press down inside the 100x100 subframe, then drag to and release at a point well
    // outside its bounds (in the main frame's own area). Without mouse capture spanning the
    // RemoteFrame boundary, the main frame re-hit-tests on every move and stops forwarding
    // events to the subframe's process as soon as the point leaves its on-screen rect, so the
    // subframe would never see the mousemove/mouseup below.
    CGPoint insideSubframe = [webView convertPoint:CGPointMake(50, 50) toView:nil];
    CGPoint outsideSubframe = [webView convertPoint:CGPointMake(400, 400) toView:nil];
    [webView mouseDownAtPoint:insideSubframe simulatePressure:NO];
    [webView mouseDragToPoint:outsideSubframe];
    [webView mouseUpAtPoint:outsideSubframe];
    [webView waitForPendingMouseEvents];

    NSArray<NSString *> *eventTypes = [webView objectByEvaluatingJavaScript:@"window.eventTypes"];
    while (eventTypes.count != 3u)
        eventTypes = [webView objectByEvaluatingJavaScript:@"window.eventTypes"];
    EXPECT_WK_STREQ("mousedown", eventTypes[0]);
    EXPECT_WK_STREQ("mousemove", eventTypes[1]);
    EXPECT_WK_STREQ("mouseup", eventTypes[2]);
}

TEST(SiteIsolation, RunOpenPanel)
{
    HTTPServer server({
        { "/mainframe"_s, { "<iframe src='https://b.com/subframe'></iframe>"_s } },
        { "/subframe"_s, { "<!DOCTYPE html><input style='width: 100vw; height: 100vh;' type='file'>"_s } }
    }, HTTPServer::Protocol::HttpsProxy);
    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegate(server, CGRectMake(0, 0, 800, 600));
    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://a.com/mainframe"]]];
    [navigationDelegate waitForDidFinishNavigation];

    RetainPtr uiDelegate = adoptNS([TestUIDelegate new]);
    [webView setUIDelegate:uiDelegate.get()];
    __block bool fileSelected = false;
    [uiDelegate setRunOpenPanelWithParameters:^(WKWebView *, WKOpenPanelParameters *, WKFrameInfo *, void (^completionHandler)(NSArray<NSURL *> *)) {
        fileSelected = true;
        completionHandler(@[ [NSURL fileURLWithPath:[NSTemporaryDirectory() stringByAppendingPathComponent:@"test"]] ]);
    }];

    CGPoint eventLocationInWindow = [webView convertPoint:CGPointMake(100, 100) toView:nil];
    [webView mouseDownAtPoint:eventLocationInWindow simulatePressure:NO];
    [webView mouseUpAtPoint:eventLocationInWindow];
    [webView waitForPendingMouseEvents];
    Util::run(&fileSelected);

    NSString *js = @"function f() { try { return document.getElementsByTagName('input')[0].files[0].name } catch (e) { return 'exception: ' + e; } }; f()";
    while (![[webView objectByEvaluatingJavaScript:js inFrame:[webView firstChildFrame]] isEqualToString:@"test"])
        Util::spinRunLoop();
}

TEST(SiteIsolation, CancelOpenPanel)
{
    auto subframeHTML = "<!DOCTYPE html><input style='width: 100vw; height: 100vh;' id='file' type='file'>"
        "<script>"
        "document.getElementById('file').addEventListener('cancel', () => { alert('cancel'); });"
        "</script>"_s;
    HTTPServer server({
        { "/mainframe"_s, { "<iframe src='https://b.com/subframe'></iframe>"_s } },
        { "/subframe"_s, { subframeHTML } }
    }, HTTPServer::Protocol::HttpsProxy);
    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegate(server, CGRectMake(0, 0, 800, 600));
    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://a.com/mainframe"]]];
    [navigationDelegate waitForDidFinishNavigation];

    RetainPtr uiDelegate = adoptNS([TestUIDelegate new]);
    [webView setUIDelegate:uiDelegate.get()];
    [uiDelegate setRunOpenPanelWithParameters:^(WKWebView *, WKOpenPanelParameters *, WKFrameInfo *, void (^completionHandler)(NSArray<NSURL *> *)) {
        completionHandler(nil);
    }];

    CGPoint eventLocationInWindow = [webView convertPoint:CGPointMake(100, 100) toView:nil];
    [webView mouseDownAtPoint:eventLocationInWindow simulatePressure:NO];
    [webView mouseUpAtPoint:eventLocationInWindow];
    EXPECT_WK_STREQ([uiDelegate waitForAlert], "cancel");
}

} // namespace TestWebKitAPI

#if PLATFORM(MAC)
namespace TestWebKitAPI {

TEST(SiteIsolation, OpenPanelTranscodedImageReachesCrossOriginIframe)
{
    HTTPServer server({
        { "/mainframe"_s, { "<iframe src='https://b.com/subframe'></iframe>"_s } },
        { "/subframe"_s, { "<!DOCTYPE html><input type='file' accept='image/jpeg'>"_s } }
    }, HTTPServer::Protocol::HttpsProxy);
    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegate(server);
    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://a.com/mainframe"]]];
    [navigationDelegate waitForDidFinishNavigation];

    RetainPtr uiDelegate = adoptNS([TestUIDelegate new]);
    [webView setUIDelegate:uiDelegate.get()];
    [uiDelegate setRunOpenPanelWithParameters:^(WKWebView *, WKOpenPanelParameters *, WKFrameInfo *, void (^completionHandler)(NSArray<NSURL *> *)) {
        completionHandler(@[ [NSBundle.test_resourcesBundle URLForResource:@"sunset-in-cupertino-400px" withExtension:@"gif"] ]);
    }];

    RetainPtr childFrame = [webView firstChildFrame];
    [webView objectByEvaluatingJavaScriptWithUserGesture:@"document.querySelector('input').showPicker()" inFrame:childFrame.get()];

    // The input only accepts JPEG, so the GIF is transcoded, and the result must reach the iframe's process.
    EXPECT_TRUE(Util::waitFor([&] {
        return [[webView objectByEvaluatingJavaScript:@"document.querySelector('input').files[0]?.type ?? ''" inFrame:childFrame.get()] isEqualToString:@"image/jpeg"];
    }));
}

} // namespace TestWebKitAPI
#endif

namespace TestWebKitAPI {

TEST(SiteIsolation, DragEvents)
{
    auto mainframeHTML = "<script>"
    "    window.events = [];"
    "    addEventListener('message', function(event) {"
    "        window.events.push(event.data);"
    "    });"
    "</script>"
    "<iframe width='300' height='300' src='https://domain2.com/subframe'></iframe>"_s;

    auto subframeHTML = "<body>"
    "<div id='draggable' draggable='true' style='width: 100px; height: 100px; background-color: blue;'></div>"
    "<script>"
    "    draggable.addEventListener('dragstart', (event) => { window.parent.postMessage('dragstart', '*') });"
    "    draggable.addEventListener('dragend', (event) => { window.parent.postMessage('dragend', '*') });"
    "    draggable.addEventListener('dragenter', (event) => { window.parent.postMessage('dragenter:' + event.clientX + ',' + event.clientY, '*') });"
    "    draggable.addEventListener('dragleave', (event) => { window.parent.postMessage('dragleave', '*') });"
    "    addEventListener('dragover', (event) => { window.parent.postMessage('dragover:' + event.clientX + ',' + event.clientY, '*') });"
    "</script>"
    "</body>"_s;

    HTTPServer server({
        { "/mainframe"_s, { mainframeHTML } },
        { "/subframe"_s, { subframeHTML } }
    }, HTTPServer::Protocol::HttpsProxy);

    RetainPtr navigationDelegate = adoptNS([TestNavigationDelegate new]);
    [navigationDelegate allowAnyTLSCertificate];
    auto configuration = server.httpsProxyConfiguration();
    enableSiteIsolation(configuration);
    RetainPtr simulator = adoptNS([[DragAndDropSimulator alloc] initWithWebViewFrame:NSMakeRect(0, 0, 400, 400) configuration:configuration]);
    RetainPtr webView = [simulator webView];
    webView.get().navigationDelegate = navigationDelegate.get();

    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://domain1.com/mainframe"]]];
    [navigationDelegate waitForDidFinishNavigation];

    [simulator runFrom:CGPointMake(50, 50) to:CGPointMake(150, 150)];

    NSArray<NSString *> *events = [webView objectByEvaluatingJavaScript:@"window.events"];
    EXPECT_GT(events.count, 4U);

    bool foundDragLeave = false;
    for (NSString *event in events) {
        if ([event hasPrefix:@"dragleave"]) {
            foundDragLeave = true;
            break;
        }
    }
    EXPECT_WK_STREQ("dragstart", events[0]);
    EXPECT_TRUE(foundDragLeave);
    EXPECT_WK_STREQ("dragend", events[events.count - 1]);

    NSString *dragenterEvent = events[1];
    EXPECT_TRUE([dragenterEvent hasPrefix:@"dragenter:"]);
    NSString *dragenterCoords = [dragenterEvent substringFromIndex:[@"dragenter:" length]];
    NSArray *dragenterComponents = [dragenterCoords componentsSeparatedByString:@","];
    if (dragenterComponents.count == 2) {
        int x = [dragenterComponents[0] intValue];
        int y = [dragenterComponents[1] intValue];
        EXPECT_TRUE(x >= 65 && x <= 75) << "Expected dragenter x coordinate around 71, got " << x;
        EXPECT_TRUE(y >= 65 && y <= 75) << "Expected dragenter y coordinate around 71, got " << y;
    }

    NSString *lastDragOverEvent = nil;
    for (NSString *event in events) {
        if ([event hasPrefix:@"dragover:"])
            lastDragOverEvent = event;
    }
    EXPECT_NOT_NULL(lastDragOverEvent);
    if (lastDragOverEvent) {
        NSString *dragoverCoords = [lastDragOverEvent substringFromIndex:[@"dragover:" length]];
        NSArray *dragoverComponents = [dragoverCoords componentsSeparatedByString:@","];
        if (dragoverComponents.count == 2) {
            int x = [dragoverComponents[0] intValue];
            int y = [dragoverComponents[1] intValue];
            EXPECT_TRUE(x >= 135 && x <= 145) << "Expected final dragover x coordinate around 140, got " << x;
            EXPECT_TRUE(y >= 135 && y <= 145) << "Expected final dragover y coordinate around 140, got " << y;
        }
    }
}

TEST(SiteIsolation, FrameMetrics)
{
    auto mainframeHTML = "<iframe width='300' height='300' src='https://domain2.com/subframe'></iframe>"_s;

    auto subframeHTML = "<body>"
    "<div>"
    "Lots and lots of content in this div. Let's just keep going and going and going. Lazy brown foxes, etc etc etc.Lots and lots of content in this div. Let's just keep going and going and going. Lazy brown foxes, etc etc etc.Lots and lots of content in this div. Let's just keep going and going and going. Lazy brown foxes, etc etc etc.Lots and lots of content in this div. Let's just keep going and going and going. Lazy brown foxes, etc etc etc.Lots and lots of content in this div. Let's just keep going and going and going. Lazy brown foxes, etc etc etc.Lots and lots of content in this div. Let's just keep going and going and going. Lazy brown foxes, etc etc etc.Lots and lots of content in this div. Let's just keep going and going and going. Lazy brown foxes, etc etc etc.Lots and lots of content in this div. Let's just keep going and going and going. Lazy brown foxes, etc etc etc.Lots and lots of content in this div. Let's just keep going and going and going. Lazy brown foxes, etc etc etc.Lots and lots of content in this div. Let's just keep going and going and going. Lazy brown foxes, etc etc etc.Lots and lots of content in this div. Let's just keep going and going and going. Lazy brown foxes, etc etc etc.Lots and lots of content in this div. Let's just keep going and going and going. Lazy brown foxes, etc etc etc.Lots and lots of content in this div. Let's just keep going and going and going. Lazy brown foxes, etc etc etc.Lots and lots of content in this div. Let's just keep going and going and going. Lazy brown foxes, etc etc etc.Lots and lots of content in this div. Let's just keep going and going and going. Lazy brown foxes, etc etc etc.Lots and lots of content in this div. Let's just keep going and going and going. Lazy brown foxes, etc etc etc.Lots and lots of content in this div. Let's just keep going and going and going. Lazy brown foxes, etc etc etc.Lots and lots of content in this div. Let's just keep going and going and going. Lazy brown foxes, etc etc etc."
    "</div>"
    "</body>"_s;

    HTTPServer server({
        { "/mainframe"_s, { mainframeHTML } },
        { "/subframe"_s, { subframeHTML } }
    }, HTTPServer::Protocol::HttpsProxy);

    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegate(server, CGRectMake(0, 0, 800, 600));
    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://domain1.com/mainframe"]]];
    [navigationDelegate waitForDidFinishNavigation];

    RetainPtr frame = [webView mainFrame];
    WKFrameInfo *info = frame.get().info;

    EXPECT_EQ(info._isScrollable, NO);
    EXPECT_EQ(info._contentSize.width, 800);
    EXPECT_EQ(info._contentSize.height, 600);
    EXPECT_TRUE(CGSizeEqualToSize(info._contentSize, info._visibleContentSize));
    EXPECT_TRUE(CGSizeEqualToSize(info._contentSize, info._visibleContentSizeExcludingScrollbars));

    frame = frame.get().childFrames.firstObject;
    info = frame.get().info;

    EXPECT_EQ(info._isScrollable, YES);
    EXPECT_EQ(info._visibleContentSize.width, 300);
    EXPECT_EQ(info._visibleContentSize.height, 300);
    EXPECT_EQ(info._visibleContentSize.height, info._visibleContentSizeExcludingScrollbars.height);
    EXPECT_EQ(info._visibleContentSizeExcludingScrollbars.width, info._contentSize.width);
    EXPECT_TRUE(info._visibleContentSizeExcludingScrollbars.width < info._visibleContentSize.width);
}

} // namespace TestWebKitAPI
#endif
#if ENABLE(DRAG_SUPPORT) && !PLATFORM(MACCATALYST)
namespace TestWebKitAPI {

TEST(SiteIsolation, DragAndDropWithoutNavigation)
{
    auto mainframeHTML = "<!DOCTYPE html>"
    "<html>"
    "    <head>"
    "        <meta charset='utf8'>"
    "        <meta name='viewport' content='width=device-width, initial-scale=1, user-scalable=no'>"
    "        <style>"
    "            body {"
    "                width: 100%;"
    "                height: 100%;"
    "                margin: 0;"
    "                background-color: antiquewhite;"
    "            }"
    "        </style>"
    "    </head>"
    "    <body>"
    "        <iframe src='https://domain2.com/subframe' style='width: 600px; height: 600px;'></iframe>"
    "    </body>"
    "</html>"_s;

    auto subframeHTML = "<!DOCTYPE html>"
    "<html>"
    "    <head>"
    "    <meta charset='utf8'>"
    "    <meta name='viewport' content='width=device-width, initial-scale=1' />"
    "    <style>"
    "        body {"
    "            margin: 0;"
    "        }"
    "       #draggable {"
    "           background-color: cyan;"
    "           width: 200px;"
    "           height: 200px;"
    "           border: 1px black dotted;"
    "       }"
    "       #dropzone {"
    "           background-color: pink;"
    "           width: 200px;"
    "           height: 200px;"
    "           border: 1px black dotted;"
    "       }"
    "    </style>"
    "    </head>"
    "    <body>"
    "       <div draggable='true' id='draggable'>Hello World</div>"
    "       <div id='dropzone'></div>"
    "    <script>"
    "        window.dropCount = 0;"
    "        const draggable = document.getElementById('draggable');"
    "        draggable.addEventListener('dragstart', function(e) {"
    "               e.dataTransfer.setData('text/plain', 'hello world');"
    "           });"
    "       const dropzone = document.getElementById('dropzone');"
    "       dropzone.addEventListener('dragenter', e => e.preventDefault());"
    "       dropzone.addEventListener('dragover', e => e.preventDefault());"
    "       dropzone.addEventListener('drop', function(e) {"
    "           e.preventDefault();"
    "           const data = e.dataTransfer.getData('text/plain');"
    "           window.dropCount = 1;"
    "       });"
    "    </script>"
    "    </body>"
    "</html>"_s;

    HTTPServer server({
        { "/mainframe"_s, { { { "Content-Type"_s, "text/html "_s } }, mainframeHTML } },
        { "/subframe"_s, { { { "Content-Type"_s, "text/html "_s } }, subframeHTML } },
    }, HTTPServer::Protocol::HttpsProxy);

    RetainPtr navigationDelegate = adoptNS([TestNavigationDelegate new]);
    [navigationDelegate allowAnyTLSCertificate];
    RetainPtr configuration = server.httpsProxyConfiguration();
    enableSiteIsolation(configuration.get());
    RetainPtr simulator = adoptNS([[DragAndDropSimulator alloc] initWithWebViewFrame:NSMakeRect(0, 0, 800, 600) configuration:configuration.get()]);

    RetainPtr webView = [simulator webView];
    [webView setNavigationDelegate:navigationDelegate.get()];

    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://domain1.com/mainframe"]]];
    [navigationDelegate waitForDidFinishNavigation];
    [webView waitForNextPresentationUpdate];
    [simulator runFrom:CGPointMake(72, 92) to:CGPointMake(86, 274)];

    __block bool didDecideNavigationPolicy = false;
    [navigationDelegate setDecidePolicyForNavigationAction:^(WKNavigationAction *action, void (^decisionHandler)(WKNavigationActionPolicy)) {
        decisionHandler(WKNavigationActionPolicyAllow);
        didDecideNavigationPolicy = true;
    }];

    __block bool done = false;
    __block int windowDropCount = 0;
    [webView evaluateJavaScript:@"window.dropCount" inFrame:[webView firstChildFrame] completionHandler:^(id resultValue, NSError *error) {
        EXPECT_NULL(error);
        done = true;
        windowDropCount = [resultValue intValue];
    }];

    TestWebKitAPI::Util::run(&done);
    EXPECT_FALSE(didDecideNavigationPolicy);
    EXPECT_EQ(windowDropCount, 1);
}

TEST(SiteIsolation, DragSecurityOriginCheck)
{
    auto runDragFromSubframeToMainFrame = [&](ASCIILiteral subframeDomain, bool siteIsolationEnabled, ASCIILiteral expectedEvents) {
        auto mainframeHTML = makeString("<!DOCTYPE html>"
        "<meta name='viewport' content='width=device-width, initial-scale=1'>"
        "<body style='margin: 0'>"
        "<div id='dropzone' style='width: 400px; height: 100px; background-color: pink'></div>"
        "<iframe src='https://"_s, subframeDomain, "/subframe' style='width: 400px; height: 200px; border: 0; display: block'></iframe>"
        "<script>"
        "    window.events = [];"
        "    function addEvent(type) { if (!window.events.includes(type)) window.events.push(type) }"
        "    dropzone.addEventListener('dragenter', e => { e.preventDefault(); addEvent('dragenter') });"
        "    dropzone.addEventListener('dragover', e => { e.preventDefault(); addEvent('dragover') });"
        "    dropzone.addEventListener('dragleave', e => addEvent('dragleave'));"
        "    dropzone.addEventListener('drop', e => { e.preventDefault(); addEvent('drop') });"
        "</script>"
        "</body>"_s);

        auto subframeHTML = "<!DOCTYPE html>"
        "<body style='margin: 0'>"
        "<div id='draggable' draggable='true' style='width: 100px; height: 100px; background-color: blue'></div>"
        "<script>"
        "    draggable.addEventListener('dragstart', e => e.dataTransfer.setData('text/plain', 'hello'));"
        "</script>"
        "</body>"_s;

        HTTPServer server({
            { "/mainframe"_s, { mainframeHTML } },
            { "/subframe"_s, { subframeHTML } },
        }, HTTPServer::Protocol::HttpsProxy);

        RetainPtr navigationDelegate = adoptNS([TestNavigationDelegate new]);
        [navigationDelegate allowAnyTLSCertificate];
        RetainPtr configuration = server.httpsProxyConfiguration();
        if (siteIsolationEnabled)
            enableSiteIsolation(configuration.get());
        RetainPtr simulator = adoptNS([[DragAndDropSimulator alloc] initWithWebViewFrame:NSMakeRect(0, 0, 400, 400) configuration:configuration.get()]);
        RetainPtr webView = [simulator webView];
        [webView setNavigationDelegate:navigationDelegate.get()];

        [webView loadURL:[NSURL URLWithString:@"https://domain1.com/mainframe"]];
        [navigationDelegate waitForDidFinishNavigation];
        [webView waitForNextPresentationUpdate];

        [simulator runFrom:CGPointMake(50, 150) to:CGPointMake(200, 50)];

        EXPECT_WK_STREQ(expectedEvents.characters(), [webView stringByEvaluatingJavaScript:@"window.events.join(',')"]);
    };

    runDragFromSubframeToMainFrame("domain2.com"_s, true, ""_s);
    runDragFromSubframeToMainFrame("domain2.com"_s, false, ""_s);
    runDragFromSubframeToMainFrame("domain1.com"_s, true, "dragenter,dragover,drop"_s);
    runDragFromSubframeToMainFrame("domain1.com"_s, false, "dragenter,dragover,drop"_s);
}

} // namespace TestWebKitAPI
#endif
#if ENABLE(DRAG_SUPPORT) && PLATFORM(MAC)
namespace TestWebKitAPI {

TEST(SiteIsolation, DropInSameSiteGrandchildOfOffsetRemoteFrame)
{
    // a.com embeds b.com, which embeds a.com. The drag starts in the main frame and the drop
    // happens in the grandchild, so the drop point is transformed into b.com's coordinates
    // and then into the grandchild's coordinates.
    auto mainframeHTML = "<!DOCTYPE html>"
    "<body style='margin: 0'>"
    "<div id='draggable' draggable='true' style='width: 100px; height: 100px; background-color: pink'>Apples</div>"
    "<iframe src='https://b.com/child' style='position: absolute; left: 50px; top: 200px; width: 400px; height: 350px; border: 0'></iframe>"
    "<script>"
    "window.addEventListener('message', e => { window.grandchildLoaded = e.data == 'grandchild loaded' });"
    "</script>"
    "</body>"_s;

    auto childHTML = "<!DOCTYPE html>"
    "<body style='margin: 0'>"
    "<iframe src='https://a.com/grandchild' style='position: absolute; left: 30px; top: 40px; width: 300px; height: 250px; border: 0'></iframe>"
    "</body>"_s;

    auto grandchildHTML = "<!DOCTYPE html>"
    "<body style='margin: 0'>"
    "<div id='dropzone' style='width: 250px; height: 150px; background-color: green'>Drop here</div>"
    "<script>"
    "window.events = [];"
    "const dropzone = document.getElementById('dropzone');"
    "dropzone.addEventListener('dragenter', e => { e.preventDefault(); window.events.push('dragenter') });"
    "dropzone.addEventListener('dragover', e => { e.preventDefault(); if (window.events.at(-1) != 'dragover') window.events.push('dragover') });"
    "dropzone.addEventListener('dragleave', e => window.events.push('dragleave'));"
    "dropzone.addEventListener('drop', e => { e.preventDefault(); window.events.push(`drop:${e.clientX},${e.clientY}`) });"
    "top.postMessage('grandchild loaded', '*');"
    "</script>"
    "</body>"_s;

    HTTPServer server({
        { "/mainframe"_s, { mainframeHTML } },
        { "/child"_s, { childHTML } },
        { "/grandchild"_s, { grandchildHTML } },
    }, HTTPServer::Protocol::HttpsProxy);

    RetainPtr navigationDelegate = adoptNS([TestNavigationDelegate new]);
    [navigationDelegate allowAnyTLSCertificate];
    RetainPtr configuration = server.httpsProxyConfiguration();
    enableSiteIsolation(configuration.get());
    RetainPtr simulator = adoptNS([[DragAndDropSimulator alloc] initWithWebViewFrame:NSMakeRect(0, 0, 800, 600) configuration:configuration.get()]);

    RetainPtr webView = [simulator webView];
    [webView setNavigationDelegate:navigationDelegate.get()];
    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://a.com/mainframe"]]];
    [navigationDelegate waitForDidFinishNavigation];
    while (![[webView objectByEvaluatingJavaScript:@"!!window.grandchildLoaded"] boolValue])
        Util::spinRunLoop();
    [webView waitForNextPresentationUpdate];

    // (150, 300) in the main frame is (100, 100) in b.com and (70, 60) in the grandchild.
    [simulator runFrom:CGPointMake(50, 50) to:CGPointMake(150, 300)];

    __block bool done = false;
    __block RetainPtr<WKFrameInfo> grandchildFrame;
    [webView _frames:^(_WKFrameTreeNode *mainFrame) {
        grandchildFrame = mainFrame.childFrames.firstObject.childFrames.firstObject.info;
        done = true;
    }];
    Util::run(&done);

    EXPECT_WK_STREQ([webView objectByEvaluatingJavaScript:@"window.events.join(',')" inFrame:grandchildFrame.get()], "dragenter,dragover,drop:70,60");
}

} // namespace TestWebKitAPI
#endif
#if PLATFORM(MAC)
namespace TestWebKitAPI {

static void checkValidationMessageAnchorInCrossOriginIframe(const String& mainframeHTML, const String& subframeHTML, void (^prepareBeforeSubmit)(TestWKWebView *, WKFrameInfo *) = nil)
{
    HTTPServer server({
        { "/control"_s, { "<body style='margin: 0'><input id='input' style='position: absolute; left: 120px; top: 130px;' required></body>"_s } },
        { "/mainframe"_s, { mainframeHTML } },
        { "/subframe"_s, { subframeHTML } }
    }, HTTPServer::Protocol::HttpsProxy);
    RetainPtr configuration = server.httpsProxyConfiguration();
    enableSiteIsolation(configuration);
    RetainPtr webView = adoptNS([[TestWKWebView alloc] initWithFrame:NSMakeRect(0, 0, 800, 600) configuration:configuration.get()]);
    RetainPtr navigationDelegate = adoptNS([TestNavigationDelegate new]);
    [navigationDelegate allowAnyTLSCertificate];
    webView.get().navigationDelegate = navigationDelegate.get();

    auto validationBubbleAnchorRect = [webView] -> NSRect {
        NSDictionary *contents = [webView _contentsOfUserInterfaceItem:@"validationBubble"][@"validationBubble"];
        NSDictionary *anchorRect = contents[@"anchorRect"];
        if (!anchorRect)
            return NSZeroRect;
        return NSMakeRect([anchorRect[@"x"] doubleValue], [anchorRect[@"y"] doubleValue], [anchorRect[@"width"] doubleValue], [anchorRect[@"height"] doubleValue]);
    };

    // The bare <input required> in /control has no enclosing <form>, so reportValidity() is called
    // directly on the input; in /subframe (and the equivalent main-frame markup below) the input is
    // wrapped in a <form> so the same call can be made from either the form or the input.
    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://domain1.com/control"]]];
    [navigationDelegate waitForDidFinishNavigation];
    [webView objectByEvaluatingJavaScript:@"input.reportValidity()"];
    [webView waitForNextPresentationUpdate];
    NSRect controlRect = validationBubbleAnchorRect();
    EXPECT_FALSE(NSIsEmptyRect(controlRect));

    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://domain1.com/mainframe"]]];
    [navigationDelegate waitForDidFinishNavigation];
    RetainPtr childFrameInfo = [webView firstChildFrame];

    if (prepareBeforeSubmit)
        prepareBeforeSubmit(webView.get(), childFrameInfo.get());

    // form.reportValidity() (like Element::focus()) is a no-op for cross-origin non-main-frame
    // iframes without a user gesture; retry until the validation bubble lands (bounded, so a
    // regression fails the assertion below rather than hanging). If the message were mis-routed
    // to the main frame's process, this would spin until the timeout with an empty rect.
    NSRect rect = NSZeroRect;
    EXPECT_TRUE(Util::waitFor([&] {
        [webView objectByEvaluatingJavaScriptWithUserGesture:@"form.reportValidity()" inFrame:childFrameInfo.get()];
        [webView waitForNextPresentationUpdate];
        rect = validationBubbleAnchorRect();
        return !NSIsEmptyRect(rect);
    }, 500));

    EXPECT_NEAR(rect.origin.x, controlRect.origin.x, 2);
    EXPECT_NEAR(rect.origin.y, controlRect.origin.y, 2);
}

static ASCIILiteral defaultCrossOriginIframeRequiredInputHTML = "<body style='margin: 0'><form id='form'><input id='input' style='position: absolute; left: 20px; top: 30px;' required></form></body>"_s;

static ASCIILiteral tallCrossOriginIframeRequiredInputHTML = "<body style='margin: 0; min-height: 1000px'><form id='form'><input id='input' style='position: absolute; left: 20px; top: 530px;' required></form></body>"_s;

TEST(SiteIsolation, ValidationMessageAnchorInCrossOriginIframe)
{
    checkValidationMessageAnchorInCrossOriginIframe(
        "<body style='margin: 0'><iframe id='iframe' style='margin: 100px; width: 400px; height: 300px; border: none;' src='https://domain2.com/subframe'></iframe></body>"_s,
        defaultCrossOriginIframeRequiredInputHTML
    );
}

TEST(SiteIsolation, ValidationMessageAnchorInCrossOriginIframeWithScrolledMainFrame)
{
    checkValidationMessageAnchorInCrossOriginIframe(
        "<body style='margin: 0; height: 2000px'><iframe id='iframe' style='display: block; margin-left: 100px; margin-top: 500px; width: 400px; height: 300px; border: none;' src='https://domain2.com/subframe'></iframe></body>"_s,
        defaultCrossOriginIframeRequiredInputHTML,
        ^(TestWKWebView *webView, WKFrameInfo *) {
            [webView objectByEvaluatingJavaScript:@"window.scrollTo(0, 400)"];
            EXPECT_TRUE(Util::waitFor([&] {
                return [[webView objectByEvaluatingJavaScript:@"window.scrollY"] intValue] == 400;
            }));
            [webView waitForNextPresentationUpdate];
        }
    );
}

TEST(SiteIsolation, ValidationMessageAnchorInScrolledCrossOriginIframe)
{
    checkValidationMessageAnchorInCrossOriginIframe(
        "<body style='margin: 0'><iframe id='iframe' style='margin: 100px; width: 400px; height: 300px; border: none;' src='https://domain2.com/subframe'></iframe></body>"_s,
        tallCrossOriginIframeRequiredInputHTML,
        ^(TestWKWebView *webView, WKFrameInfo *childFrameInfo) {
            [webView objectByEvaluatingJavaScript:@"window.scrollTo(0, 500)" inFrame:childFrameInfo];
            EXPECT_TRUE(Util::waitFor([&] {
                return [[webView objectByEvaluatingJavaScript:@"window.scrollY" inFrame:childFrameInfo] intValue] == 500;
            }));
            [webView waitForNextPresentationUpdate];
        }
    );
}

TEST(SiteIsolation, ValidationMessageAnchorInScrolledCrossOriginIframeWithScrolledMainFrame)
{
    checkValidationMessageAnchorInCrossOriginIframe(
        "<body style='margin: 0; height: 2000px'><iframe id='iframe' style='display: block; margin-left: 100px; margin-top: 500px; width: 400px; height: 300px; border: none;' src='https://domain2.com/subframe'></iframe></body>"_s,
        tallCrossOriginIframeRequiredInputHTML,
        ^(TestWKWebView *webView, WKFrameInfo *childFrameInfo) {
            [webView objectByEvaluatingJavaScript:@"window.scrollTo(0, 400)"];
            EXPECT_TRUE(Util::waitFor([&] {
                return [[webView objectByEvaluatingJavaScript:@"window.scrollY"] intValue] == 400;
            }));
            [webView waitForNextPresentationUpdate];

            [webView objectByEvaluatingJavaScript:@"window.scrollTo(0, 500)" inFrame:childFrameInfo];
            EXPECT_TRUE(Util::waitFor([&] {
                return [[webView objectByEvaluatingJavaScript:@"window.scrollY" inFrame:childFrameInfo] intValue] == 500;
            }));
            [webView waitForNextPresentationUpdate];
        }
    );
}

} // namespace TestWebKitAPI
#endif

namespace TestWebKitAPI {

TEST(SiteIsolation, ConvertRectToMainFrameCoordinatesInCrossOriginIframe)
{
    HTTPServer server({
        { "/mainframe"_s, { "<body style='margin: 0'><iframe id='iframe' style='margin: 100px; width: 400px; height: 300px; border: none;' src='https://domain2.com/subframe'></iframe></body>"_s } },
        { "/subframe"_s, { "<body style='margin: 0; min-height: 1000px'></body>"_s } }
    }, HTTPServer::Protocol::HttpsProxy);
    RetainPtr configuration = server.httpsProxyConfiguration();
    enableSiteIsolation(configuration);
    RetainPtr webView = adoptNS([[TestWKWebView alloc] initWithFrame:CGRectMake(0, 0, 800, 600) configuration:configuration.get()]);
    RetainPtr navigationDelegate = adoptNS([TestNavigationDelegate new]);
    [navigationDelegate allowAnyTLSCertificate];
    webView.get().navigationDelegate = navigationDelegate.get();

    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://domain1.com/mainframe"]]];
    [navigationDelegate waitForDidFinishNavigation];
    RetainPtr childFrameInfo = [webView firstChildFrame];

    RetainPtr worldConfiguration = adoptNS([_WKContentWorldConfiguration new]);
    worldConfiguration.get().allowAutofill = YES;
    RetainPtr autofillWorld = [WKContentWorld _worldWithConfiguration:worldConfiguration.get()];

    EXPECT_WK_STREQ("undefined", [webView objectByEvaluatingJavaScript:@"typeof window.convertRectToMainFrameCoordinates" inFrame:childFrameInfo.get()]);
    EXPECT_WK_STREQ("undefined", [webView objectByEvaluatingJavaScript:@"typeof window.convertRectToMainFrameCoordinates" inFrame:childFrameInfo.get() inContentWorld:WKContentWorld.defaultClientWorld]);
    EXPECT_WK_STREQ("function", [webView objectByEvaluatingJavaScript:@"typeof window.convertRectToMainFrameCoordinates" inFrame:childFrameInfo.get() inContentWorld:autofillWorld.get()]);

    auto convertRect = [&] {
        NSArray *result = [webView objectByEvaluatingJavaScript:@"(() => { let r = window.convertRectToMainFrameCoordinates({ x: 20, y: 530, width: 10, height: 15 }); return [r.x, r.y, r.width, r.height]; })()" inFrame:childFrameInfo.get() inContentWorld:autofillWorld.get()];
        EXPECT_EQ(result.count, 4u);
        return CGRectMake([result[0] doubleValue], [result[1] doubleValue], [result[2] doubleValue], [result[3] doubleValue]);
    };

    // Unscrolled, the rect is offset only by the iframe's position in the main frame.
    // The iframe's position is synced asynchronously from the main frame's process after layout.
    CGRect rect;
    EXPECT_TRUE(Util::waitFor([&] {
        rect = convertRect();
        return rect.origin.x == 120;
    }));
    EXPECT_EQ(rect.origin.x, 120);
    EXPECT_EQ(rect.origin.y, 630);
    EXPECT_EQ(rect.size.width, 10);
    EXPECT_EQ(rect.size.height, 15);

    // Scrolling the iframe moves its contents up relative to the main frame.
    [webView objectByEvaluatingJavaScript:@"window.scrollTo(0, 500)" inFrame:childFrameInfo.get()];
    EXPECT_TRUE(Util::waitFor([&] {
        return [[webView objectByEvaluatingJavaScript:@"window.scrollY" inFrame:childFrameInfo.get()] intValue] == 500;
    }));
    [webView waitForNextPresentationUpdate];

    rect = convertRect();
    EXPECT_EQ(rect.origin.x, 120);
    EXPECT_EQ(rect.origin.y, 130);
    EXPECT_EQ(rect.size.width, 10);
    EXPECT_EQ(rect.size.height, 15);
}

TEST(SiteIsolation, ConvertRectToMainFrameCoordinatesInCrossOriginIframeWithPageZoom)
{
    HTTPServer server({
        { "/mainframe"_s, { "<body style='margin: 0'><iframe id='iframe' style='margin: 100px; width: 400px; height: 300px; border: none;' src='https://domain2.com/subframe'></iframe></body>"_s } },
        { "/subframe"_s, { "<body style='margin: 0; min-height: 1000px'></body>"_s } }
    }, HTTPServer::Protocol::HttpsProxy);
    RetainPtr configuration = server.httpsProxyConfiguration();
    enableSiteIsolation(configuration);
    RetainPtr webView = adoptNS([[TestWKWebView alloc] initWithFrame:CGRectMake(0, 0, 800, 600) configuration:configuration.get()]);
    RetainPtr navigationDelegate = adoptNS([TestNavigationDelegate new]);
    [navigationDelegate allowAnyTLSCertificate];
    webView.get().navigationDelegate = navigationDelegate.get();

    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://domain1.com/mainframe"]]];
    [navigationDelegate waitForDidFinishNavigation];
    RetainPtr childFrameInfo = [webView firstChildFrame];

    RetainPtr worldConfiguration = adoptNS([_WKContentWorldConfiguration new]);
    worldConfiguration.get().allowAutofill = YES;
    RetainPtr autofillWorld = [WKContentWorld _worldWithConfiguration:worldConfiguration.get()];

    auto convertRect = [&] {
        NSArray *result = [webView objectByEvaluatingJavaScript:@"(() => { let r = window.convertRectToMainFrameCoordinates({ x: 20, y: 30, width: 10, height: 15 }); return [r.x, r.y, r.width, r.height]; })()" inFrame:childFrameInfo.get() inContentWorld:autofillWorld.get()];
        EXPECT_EQ(result.count, 4u);
        return CGRectMake([result[0] doubleValue], [result[1] doubleValue], [result[2] doubleValue], [result[3] doubleValue]);
    };

    CGRect rect;
    EXPECT_TRUE(Util::waitFor([&] {
        rect = convertRect();
        return rect.origin.x == 120;
    }));
    EXPECT_EQ(rect.origin.x, 120);
    EXPECT_EQ(rect.origin.y, 130);
    EXPECT_EQ(rect.size.width, 10);
    EXPECT_EQ(rect.size.height, 15);

    // Zooming the page scales both the position and the size of the rect.
    webView.get().pageZoom = 2;
    EXPECT_TRUE(Util::waitFor([&] {
        rect = convertRect();
        return rect.origin.x != 120;
    }));
    [webView waitForNextPresentationUpdate];

    rect = convertRect();
    EXPECT_EQ(rect.origin.x, 240);
    EXPECT_EQ(rect.origin.y, 260);
    EXPECT_EQ(rect.size.width, 20);
    EXPECT_EQ(rect.size.height, 30);
}

static CGRect convertRectToMainFrameCoordinatesInFrame(TestWKWebView *webView, WKFrameInfo *frameInfo, CGRect rect)
{
    RetainPtr worldConfiguration = adoptNS([_WKContentWorldConfiguration new]);
    worldConfiguration.get().allowAutofill = YES;
    RetainPtr autofillWorld = [WKContentWorld _worldWithConfiguration:worldConfiguration];

    RetainPtr script = adoptNS([[NSString alloc] initWithFormat:@"(() => { let r = window.convertRectToMainFrameCoordinates({ x: %g, y: %g, width: %g, height: %g }); return [r.x, r.y, r.width, r.height]; })()", rect.origin.x, rect.origin.y, rect.size.width, rect.size.height]);
    RetainPtr<NSArray> result = [webView objectByEvaluatingJavaScript:script inFrame:frameInfo inContentWorld:autofillWorld];
    EXPECT_EQ([result count], 4u);
    if ([result count] != 4u)
        return CGRectZero;
    return CGRectMake([[result objectAtIndex:0] doubleValue], [[result objectAtIndex:1] doubleValue], [[result objectAtIndex:2] doubleValue], [[result objectAtIndex:3] doubleValue]);
}

} // namespace TestWebKitAPI

#if PLATFORM(MAC)
namespace TestWebKitAPI {

static void runConvertRectToMainFrameCoordinatesWithPageScaleTest(bool unifiedMacZoomEnabled, bool crossOrigin)
{
    auto subframeURL = crossOrigin ? "https://domain2.com/subframe"_s : "https://domain1.com/subframe"_s;
    HTTPServer server({
        { "/mainframe"_s, { makeString("<body style='margin: 0'><iframe id='iframe' style='margin: 100px; width: 400px; height: 300px; border: none;' src='"_s, subframeURL, "'></iframe></body>"_s) } },
        { "/subframe"_s, { "<body style='margin: 0; min-height: 1000px'></body>"_s } }
    }, HTTPServer::Protocol::HttpsProxy);
    RetainPtr configuration = server.httpsProxyConfiguration();
    if (!unifiedMacZoomEnabled)
        setFeatureEnabled(configuration.get(), @"UnifiedMacZoomEnabled", false);
    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegate(configuration, CGRectMake(0, 0, 800, 600));

    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://domain1.com/mainframe"]]];
    [navigationDelegate waitForDidFinishNavigation];
    RetainPtr childFrameInfo = [webView firstChildFrame];

    CGRect rect;
    EXPECT_TRUE(Util::waitFor([&] {
        rect = convertRectToMainFrameCoordinatesInFrame(webView.get(), childFrameInfo.get(), CGRectMake(20, 30, 10, 15));
        return rect.origin.x == 120;
    }));
    EXPECT_EQ(rect.origin.x, 120);
    EXPECT_EQ(rect.origin.y, 130);
    EXPECT_EQ(rect.size.width, 10);
    EXPECT_EQ(rect.size.height, 15);

    [webView _setPageScale:2 withOrigin:CGPointZero];
    EXPECT_TRUE(Util::waitFor([&] {
        rect = convertRectToMainFrameCoordinatesInFrame(webView.get(), childFrameInfo.get(), CGRectMake(20, 30, 10, 15));
        return rect.origin.x != 120;
    }));
    [webView waitForNextPresentationUpdate];

    rect = convertRectToMainFrameCoordinatesInFrame(webView.get(), childFrameInfo.get(), CGRectMake(20, 30, 10, 15));
    EXPECT_NEAR(rect.origin.x, 240, 0.5);
    EXPECT_NEAR(rect.origin.y, 260, 0.5);
    EXPECT_NEAR(rect.size.width, 20, 0.5);
    EXPECT_NEAR(rect.size.height, 30, 0.5);
}

TEST(SiteIsolation, ConvertRectToMainFrameCoordinatesInCrossOriginIframeWithPageScale)
{
    runConvertRectToMainFrameCoordinatesWithPageScaleTest(true, true);
}

TEST(SiteIsolation, ConvertRectToMainFrameCoordinatesInCrossOriginIframeWithPageScaleAndUnifiedMacZoomDisabled)
{
    runConvertRectToMainFrameCoordinatesWithPageScaleTest(false, true);
}

TEST(SiteIsolation, ConvertRectToMainFrameCoordinatesInSameOriginIframeWithPageScale)
{
    runConvertRectToMainFrameCoordinatesWithPageScaleTest(true, false);
}

TEST(SiteIsolation, ConvertRectToMainFrameCoordinatesInSameOriginIframeWithPageScaleAndUnifiedMacZoomDisabled)
{
    runConvertRectToMainFrameCoordinatesWithPageScaleTest(false, false);
}

} // namespace TestWebKitAPI
#endif

namespace TestWebKitAPI {

static void runConvertRectToMainFrameCoordinatesInNestedZoomedIframeTest(bool crossOrigin, bool sharedProcessEnabled)
{
    auto middleFrameURL = crossOrigin ? "https://domain2.com/middleframe"_s : "https://domain1.com/middleframe"_s;
    auto innerFrameURL = crossOrigin ? "https://domain3.com/innerframe"_s : "https://domain1.com/innerframe"_s;
    HTTPServer server({
        { "/mainframe"_s, { makeString("<body style='margin: 0'><iframe style='position: absolute; left: 50px; top: 60px; width: 300px; height: 200px; border: none; zoom: 2' src='"_s, middleFrameURL, "'></iframe></body>"_s) } },
        { "/middleframe"_s, { makeString("<body style='margin: 0'><iframe style='position: absolute; left: 10px; top: 20px; width: 100px; height: 80px; border: none' src='"_s, innerFrameURL, "'></iframe></body>"_s) } },
        { "/innerframe"_s, { "<body style='margin: 0; min-height: 1000px'></body>"_s } }
    }, HTTPServer::Protocol::HttpsProxy);
    RetainPtr configuration = server.httpsProxyConfiguration();
    if (!sharedProcessEnabled)
        setFeatureEnabled(configuration.get(), @"SiteIsolationSharedProcessEnabled", false);
    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegate(configuration, CGRectMake(0, 0, 800, 600));

    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://domain1.com/mainframe"]]];
    [navigationDelegate waitForDidFinishNavigation];

    RetainPtr<WKFrameInfo> innerFrameInfo = [webView mainFrame].childFrames.firstObject.childFrames.firstObject.info;
    ASSERT_NOT_NULL(innerFrameInfo.get());

    CGRect rect;
    EXPECT_TRUE(Util::waitFor([&] {
        rect = convertRectToMainFrameCoordinatesInFrame(webView.get(), innerFrameInfo.get(), CGRectMake(5, 7, 10, 15));
        return rect.origin.x == 130 && rect.origin.y == 174;
    }));
    [webView waitForNextPresentationUpdate];

    // (15, 27) in the middle frame, doubled by the owner's zoom, plus the owner at (100, 120).
    rect = convertRectToMainFrameCoordinatesInFrame(webView.get(), innerFrameInfo.get(), CGRectMake(5, 7, 10, 15));
    EXPECT_EQ(rect.origin.x, 130);
    EXPECT_EQ(rect.origin.y, 174);
    EXPECT_EQ(rect.size.width, 20);
    EXPECT_EQ(rect.size.height, 30);
}

TEST(SiteIsolation, ConvertRectToMainFrameCoordinatesInNestedCrossOriginZoomedIframe)
{
    runConvertRectToMainFrameCoordinatesInNestedZoomedIframeTest(true, false);
}

TEST(SiteIsolation, ConvertRectToMainFrameCoordinatesInNestedCrossOriginZoomedIframeInSharedProcess)
{
    runConvertRectToMainFrameCoordinatesInNestedZoomedIframeTest(true, true);
}

TEST(SiteIsolation, ConvertRectToMainFrameCoordinatesInNestedSameOriginZoomedIframe)
{
    runConvertRectToMainFrameCoordinatesInNestedZoomedIframeTest(false, true);
}

static RetainPtr<WKFrameInfo> waitForChildFrameInfo(TestWKWebView *webView, NSString *host)
{
    RetainPtr<WKFrameInfo> result;
    EXPECT_TRUE(Util::waitFor([&] {
        for (_WKFrameTreeNode *child in [[webView mainFrame] childFrames]) {
            if ([child.info.securityOrigin.host isEqualToString:host]) {
                result = child.info;
                return true;
            }
        }
        return false;
    }));
    return result;
}

TEST(SiteIsolation, ConvertRectToMainFrameCoordinatesInNewProcessAfterScrolling)
{
    HTTPServer server({
        { "/mainframe"_s, { "<body style='margin: 0; min-height: 3000px'><iframe style='position: absolute; left: 0; top: 0; width: 100px; height: 100px; border: none' src='https://domain2.com/subframe'></iframe></body>"_s } },
        { "/subframe"_s, { "<body style='margin: 0; min-height: 1000px'></body>"_s } }
    }, HTTPServer::Protocol::HttpsProxy);
    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegateWithoutSharedProcess(server, CGRectMake(0, 0, 800, 600));
    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://domain1.com/mainframe"]]];
    [navigationDelegate waitForDidFinishNavigation];

    [webView objectByEvaluatingJavaScript:@"window.scrollTo(0, 200)"];
    EXPECT_TRUE(Util::waitFor([&] {
        return [[webView objectByEvaluatingJavaScript:@"window.scrollY"] intValue] == 200;
    }));
    [webView waitForNextPresentationUpdate];

    [webView objectByEvaluatingJavaScript:@"var iframe = document.createElement('iframe'); iframe.style = 'position: absolute; left: 60px; top: 420px; width: 100px; height: 80px; border: none'; iframe.src = 'https://domain3.com/subframe'; document.body.appendChild(iframe); 1;"];
    RetainPtr info = waitForChildFrameInfo(webView.get(), @"domain3.com");

    CGRect rect = CGRectZero;
    EXPECT_TRUE(Util::waitFor([&] {
        rect = convertRectToMainFrameCoordinatesInFrame(webView.get(), info.get(), CGRectMake(5, 7, 10, 15));
        return rect.origin.x == 65;
    }));
    [webView waitForNextPresentationUpdate];

    rect = convertRectToMainFrameCoordinatesInFrame(webView.get(), info.get(), CGRectMake(5, 7, 10, 15));
    EXPECT_EQ(rect.origin.x, 65);
#if PLATFORM(IOS_FAMILY)
    // Main frame view coordinates are contents coordinates under native delegated scrolling.
    EXPECT_EQ(rect.origin.y, 427);
#else
    EXPECT_EQ(rect.origin.y, 227);
#endif
}

TEST(SiteIsolation, SetFocusedFrame)
{
    auto mainframeHTML = "<iframe id='iframe' src='https://domain2.com/subframe'></iframe>"_s;
    HTTPServer server({
        { "/mainframe"_s, { mainframeHTML } },
        { "/subframe"_s, { ""_s } }
    }, HTTPServer::Protocol::HttpsProxy);
    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegate(server, CGRectMake(0, 0, 800, 600));
    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://domain1.com/mainframe"]]];
    [navigationDelegate waitForDidFinishNavigation];
    EXPECT_FALSE([webView mainFrame].info._isFocused);
    EXPECT_FALSE([webView firstChildFrame]._isFocused);

    [webView evaluateJavaScript:@"document.getElementById('iframe').focus()" completionHandler:nil];
    while ([webView mainFrame].info._isFocused || ![webView firstChildFrame]._isFocused)
        Util::spinRunLoop();

    [webView evaluateJavaScript:@"window.focus()" completionHandler:nil];
    while (![webView mainFrame].info._isFocused || [webView firstChildFrame]._isFocused)
        Util::spinRunLoop();
}

TEST(SiteIsolation, FocusOpenedWindow)
{
    auto openerHTML = "<script>"
    "    let w = window.open('https://domain2.com/opened');"
    "</script>"_s;
    HTTPServer server({
        { "/example"_s, { openerHTML } },
        { "/opened"_s, { ""_s } }
    }, HTTPServer::Protocol::HttpsProxy);
    auto [opener, opened] = openerAndOpenedViews(server);
    EXPECT_FALSE([[[opener.webView mainFrame] info] _isFocused]);
    EXPECT_FALSE([[[opened.webView mainFrame] info] _isFocused]);

    [opener.webView.get() evaluateJavaScript:@"w.focus()" completionHandler:nil];
    while (![[[opened.webView mainFrame] info] _isFocused])
        Util::spinRunLoop();
    EXPECT_FALSE([[[opener.webView mainFrame] info] _isFocused]);
}

} // namespace TestWebKitAPI

#if PLATFORM(MAC)
namespace TestWebKitAPI {

TEST(SiteIsolation, OpenedWindowFocusDelegates)
{
    auto openerHTML = "<script>"
        "    let w = window.open('https://domain2.com/opened');"
        "</script>"_s;
    HTTPServer server({
        { "/example"_s, { openerHTML } },
        { "/opened"_s, { ""_s } }
    }, HTTPServer::Protocol::HttpsProxy);
    auto [opener, opened] = openerAndOpenedViews(server);

    __block bool calledFocusWebView = false;
    [opened.uiDelegate setFocusWebView:^(WKWebView *viewToFocus) {
        calledFocusWebView = true;
    }];

    __block bool calledUnfocusWebView = false;
    [opened.uiDelegate setUnfocusWebView:^(WKWebView *viewToFocus) {
        calledUnfocusWebView = true;
    }];

    [opener.webView.get() evaluateJavaScript:@"w.focus()" completionHandler:nil];
    Util::run(&calledFocusWebView);

    [opener.webView objectByEvaluatingJavaScript:@"w.blur()"];
    EXPECT_FALSE(calledUnfocusWebView);
}

TEST(SiteIsolation, CrossOriginSubframeCannotFocusTopWindow)
{
    HTTPServer server({
        { "/mainframe"_s, { "<iframe src='https://domain2.com/subframe'></iframe>"_s } },
        { "/subframe"_s, { ""_s } }
    }, HTTPServer::Protocol::HttpsProxy);
    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegate(server, CGRectMake(0, 0, 800, 600));

    __block bool focusCalled = false;
    RetainPtr uiDelegate = adoptNS([TestUIDelegate new]);
    [uiDelegate setFocusWebView:^(WKWebView *) {
        focusCalled = true;
    }];
    webView.get().UIDelegate = uiDelegate.get();

    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://domain1.com/mainframe"]]];
    [navigationDelegate waitForDidFinishNavigation];

    [webView objectByEvaluatingJavaScript:@"top.focus()" inFrame:[webView firstChildFrame]];
    EXPECT_FALSE(focusCalled);

    [webView objectByEvaluatingJavaScriptWithUserGesture:@"top.focus()" inFrame:[webView firstChildFrame]];
    EXPECT_FALSE(focusCalled);
}

TEST(SiteIsolation, CrossOriginSubframeFocusingTopMovesFocusWithoutRaisingWindow)
{
    HTTPServer server({
        { "/mainframe"_s, { "<iframe src='https://domain2.com/subframe'></iframe>"_s } },
        { "/subframe"_s, { "<body><input id='input'></body>"_s } }
    }, HTTPServer::Protocol::HttpsProxy);
    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegate(server, CGRectMake(0, 0, 800, 600));

    __block bool focusCalled = false;
    RetainPtr uiDelegate = adoptNS([TestUIDelegate new]);
    [uiDelegate setFocusWebView:^(WKWebView *) {
        focusCalled = true;
    }];
    webView.get().UIDelegate = uiDelegate.get();

    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://domain1.com/mainframe"]]];
    [navigationDelegate waitForDidFinishNavigation];

    [webView waitForNextPresentationUpdate];
    [webView focus];

    RetainPtr childFrame = [webView firstChildFrame];
    [webView objectByEvaluatingJavaScriptWithUserGesture:@"document.getElementById('input').focus()" inFrame:childFrame.get()];
    ASSERT_TRUE(Util::waitFor([&] {
        return [[webView firstChildFrame] _isFocused] && ![[[webView mainFrame] info] _isFocused];
    }));

    [webView objectByEvaluatingJavaScript:@"top.focus()" inFrame:childFrame.get()];
    EXPECT_TRUE(Util::waitFor([&] {
        return [[[webView mainFrame] info] _isFocused];
    }));
    EXPECT_FALSE(focusCalled);
}

static RetainPtr<id> resultOfAsyncScriptForWindowClientFocusTest(TestWKWebView *webView, NSString *script, WKFrameInfo *frame)
{
    __block RetainPtr<id> result;
    __block RetainPtr<NSError> error;
    __block bool done = false;
    [webView callAsyncJavaScript:script arguments:nil inFrame:frame inContentWorld:WKContentWorld.pageWorld completionHandler:^(id value, NSError *callError) {
        result = value;
        error = callError;
        done = true;
    }];
    Util::run(&done);
    EXPECT_FALSE(!!error) << [error description].UTF8String;
    return result;
}

TEST(SiteIsolation, ServiceWorkerWindowClientFocusedWhenCrossSiteFrameDescendantIsFocused)
{
    HTTPServer server({
        { "/example"_s, { "<!DOCTYPE html><iframe src='https://webkit.org/webkit'></iframe><input id='mainInput'>"_s } },
        { "/webkit"_s, { "<!DOCTYPE html><iframe src='https://example.com/grandchild'></iframe>"_s } },
        { "/grandchild"_s, { "<!DOCTYPE html><input>"_s } },
        { "/sw.js"_s, { { { "Content-Type"_s, "application/javascript"_s } },
            "self.addEventListener('message', async event => {"
            "    const windows = await self.clients.matchAll({ type: 'window', includeUncontrolled: true });"
            "    event.source.postMessage(windows.map(client => client.focused).join(','));"
            "});"_s } },
    }, HTTPServer::Protocol::HttpsProxy);
    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegate(server, CGRectMake(0, 0, 800, 600));

    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/example"]]];
    [navigationDelegate waitForDidFinishNavigation];
    [webView waitForNextPresentationUpdate];
    [webView focus];

    RetainPtr<WKFrameInfo> middleFrame = [webView mainFrame].childFrames.firstObject.info;
    RetainPtr<WKFrameInfo> grandchildFrame = [webView mainFrame].childFrames.firstObject.childFrames.firstObject.info;
    ASSERT_NOT_NULL(middleFrame.get());
    ASSERT_NOT_NULL(grandchildFrame.get());

    resultOfAsyncScriptForWindowClientFocusTest(webView.get(), @"await navigator.serviceWorker.register('/sw.js'); await navigator.serviceWorker.ready; return true;", middleFrame.get());

    NSString *queryWindowClients = @"const registration = await navigator.serviceWorker.ready;"
        "return await new Promise(resolve => {"
        "    navigator.serviceWorker.onmessage = event => resolve(event.data);"
        "    registration.active.postMessage('query');"
        "});";
    auto waitForFocusedStates = [&](NSString *expected) {
        RetainPtr<id> focusedStates;
        Util::waitFor([&] {
            focusedStates = resultOfAsyncScriptForWindowClientFocusTest(webView.get(), queryWindowClients, middleFrame.get());
            return [focusedStates isEqual:expected];
        }, 20);
        EXPECT_WK_STREQ(expected, focusedStates.get());
    };
    waitForFocusedStates(@"false");

    // Focus moves into a frame in another process; the frame containing it is focused from the service worker's point of view too.
    [webView objectByEvaluatingJavaScriptWithUserGesture:@"document.querySelector('input').focus()" inFrame:grandchildFrame.get()];
    EXPECT_TRUE(Util::waitFor([&] {
        return [[webView objectByEvaluatingJavaScript:@"document.hasFocus()" inFrame:middleFrame.get()] boolValue];
    }, 50));
    waitForFocusedStates(@"true");

    // Focus moves out of that frame to the main frame, in the other process again; the frame containing it is no longer focused.
    [webView objectByEvaluatingJavaScriptWithUserGesture:@"document.getElementById('mainInput').focus()"];
    EXPECT_TRUE(Util::waitFor([&] {
        return ![[webView objectByEvaluatingJavaScript:@"document.hasFocus()" inFrame:middleFrame.get()] boolValue];
    }, 50));
    waitForFocusedStates(@"false");
}

TEST(SiteIsolation, CrossOriginSubframeCannotBlurTopWindow)
{
    HTTPServer server({
        { "/mainframe"_s, { "<iframe src='https://domain2.com/subframe'></iframe>"_s } },
        { "/subframe"_s, { ""_s } }
    }, HTTPServer::Protocol::HttpsProxy);
    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegate(server, CGRectMake(0, 0, 800, 600));

    __block bool unfocusCalled = false;
    RetainPtr uiDelegate = adoptNS([TestUIDelegate new]);
    [uiDelegate setUnfocusWebView:^(WKWebView *) {
        unfocusCalled = true;
    }];
    webView.get().UIDelegate = uiDelegate.get();

    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://domain1.com/mainframe"]]];
    [navigationDelegate waitForDidFinishNavigation];

    [webView objectByEvaluatingJavaScript:@"top.blur()" inFrame:[webView firstChildFrame]];
    EXPECT_FALSE(unfocusCalled);
}

} // namespace TestWebKitAPI
#endif
#if PLATFORM(MAC)
namespace TestWebKitAPI {

TEST(SiteIsolation, TopContentInsetAfterCrossSiteNavigation)
{
    HTTPServer server({
        { "/source"_s, { "<script> location.href = 'https://webkit.org/destination'; </script>"_s } },
        { "/destination"_s, { ""_s } }
    }, HTTPServer::Protocol::HttpsProxy);
    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegate(server);
    [webView _setTopContentInset:10];
    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/source"]]];
    [navigationDelegate waitForDidFinishNavigation];
    [navigationDelegate waitForDidFinishNavigation];
    EXPECT_EQ(-10, [[webView objectByEvaluatingJavaScript:@"window.innerHeight"] intValue]);
}

} // namespace TestWebKitAPI
#endif

namespace TestWebKitAPI {

TEST(SiteIsolation, CoordinateTransformation)
{
    HTTPServer server({
        { "/example"_s, { "<br><iframe id='wk' src='https://webkit.org/iframe'></iframe>"_s } },
        { "/iframe"_s, { "hi"_s } }
    }, HTTPServer::Protocol::HttpsProxy);

    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegate(server);

    auto convertRect = [](TestWKWebView *webView, CGRect rect) {
        __block CGRect result;
        __block bool done { false };
        [webView _convertRect:rect fromFrame:[webView firstChildFrame] toMainFrameCoordinates:^(CGRect transformedRect, NSError *error) {
            EXPECT_NULL(error);
            result = transformedRect;
            done = true;
        }];
        Util::run(&done);
        return result;
    };

    constexpr auto expectedTransformedY = 38;
    {
        [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/example"]]];
        [navigationDelegate waitForDidFinishNavigation];
        auto transformedRect = convertRect(webView.get(), { { 11, 10 }, { 9, 8 } });
        EXPECT_EQ(transformedRect.origin.x, 21);
        EXPECT_EQ(transformedRect.origin.y, expectedTransformedY);
        EXPECT_EQ(transformedRect.size.height, 8);
        EXPECT_EQ(transformedRect.size.width, 9);
    }

    {
        [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://webkit.org/example"]]];
        [navigationDelegate waitForDidFinishNavigation];
        auto transformedRect = convertRect(webView.get(), { { 11, 10 }, { 9, 8 } });
        EXPECT_EQ(transformedRect.origin.x, 21);
        EXPECT_EQ(transformedRect.origin.y, expectedTransformedY);
        EXPECT_EQ(transformedRect.size.height, 8);
        EXPECT_EQ(transformedRect.size.width, 9);
    }

    RetainPtr frameInfoOfRemovedFrame = [webView firstChildFrame];
    __block bool removedIframe { false };
    [webView evaluateJavaScript:@"var frame = document.getElementById('wk');frame.parentNode.removeChild(frame)" completionHandler:^(id, NSError *error) {
        removedIframe = true;
    }];
    Util::run(&removedIframe);
    __block bool done { false };
    [webView _convertRect:CGRect { { 11, 10 }, { 9, 8 } } fromFrame:frameInfoOfRemovedFrame.get() toMainFrameCoordinates:^(CGRect, NSError *error) {
        EXPECT_NOT_NULL(error);
        done = true;
    }];
    Util::run(&done);
}

TEST(SiteIsolation, Events)
{
    auto eventListeners = "<script>"
    "addEventListener('resize', ()=>{ alert('resize') });"
    "addEventListener('load', ()=>{ alert('load') });"
    "addEventListener('beforeunload', ()=>{ alert('beforeunload') });"
    "addEventListener('unload', ()=>{ alert('unload') });"
    "addEventListener('pageswap', ()=>{ alert('pageswap') });"
    "addEventListener('pageshow', ()=>{ alert('pageshow') });"
    "addEventListener('pagehide', ()=>{ alert('pagehide') });"
    "addEventListener('pagereveal', ()=>{ alert('pagereveal') });"
    "addEventListener('focus', ()=>{ alert('focus') });"
    "addEventListener('blur', ()=>{ alert('blur') });"
    "</script>"_s;

    HTTPServer server({
        { "/example"_s, { makeString(eventListeners, "<br><iframe id='wk' src='https://webkit.org/iframe'></iframe>"_s) } },
        { "/iframe"_s, { eventListeners } }
    }, HTTPServer::Protocol::HttpsProxy);

    __block bool receivedResize = false;
    __block RetainPtr<NSMutableArray<NSString *>> webkitMessages = adoptNS([NSMutableArray new]);
    __block RetainPtr<NSMutableArray<NSString *>> exampleMessages = adoptNS([NSMutableArray new]);
    __block RetainPtr<NSMutableArray<NSString *>> appleMessages = adoptNS([NSMutableArray new]);
    RetainPtr delegate = adoptNS([TestUIDelegate new]);
    delegate.get().runJavaScriptAlertPanelWithMessage = ^(WKWebView *, NSString *message, WKFrameInfo *frame, void (^completionHandler)(void)) {
        NSString *host = frame.securityOrigin.host;
        if ([host isEqualToString:@"apple.com"])
            [appleMessages addObject:message];
        else if ([host isEqualToString:@"webkit.org"])
            [webkitMessages addObject:message];
        else if ([host isEqualToString:@"example.com"])
            [exampleMessages addObject:message];
        else
            EXPECT_FALSE(true);
        completionHandler();
        if ([message isEqualToString:@"resize"] && [host isEqualToString:@"webkit.org"])
            receivedResize = true;
    };

    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegate(server);
    webView.get().UIDelegate = delegate.get();
    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/example"]]];
    [navigationDelegate waitForDidFinishNavigation];
    EXPECT_TRUE(Util::waitFor(^{
        return [webkitMessages containsObject:@"pagereveal"];
    }));
    [webView evaluateJavaScript:@"wk.height = 75" completionHandler:nil];
    Util::run(&receivedResize);
    [webView evaluateJavaScript:@"window.location = 'https://apple.com/iframe'" inFrame:[webView firstChildFrame] completionHandler:nil];
    EXPECT_TRUE(Util::waitFor(^{
        return [appleMessages containsObject:@"pagereveal"] && [webkitMessages containsObject:@"pageswap"];
    }));
    Util::runFor(Seconds(0.1));

    NSArray *expectedExampleMessages = @[
        @"pagereveal",
        @"load",
        @"pageshow",
    ];
    if (![exampleMessages isEqualToArray:expectedExampleMessages]) {
        SAFE_WTFLOGALWAYS("Actual example messages: %@", exampleMessages.get());
        EXPECT_TRUE(false);
    }

    NSArray *expectedWebKitMessages = @[
        @"load",
        @"pageshow",
        @"pagereveal",
        @"resize",
        @"pageswap",
    ];
    if (![webkitMessages isEqualToArray:expectedWebKitMessages]) {
        SAFE_WTFLOGALWAYS("Actual webkit messages: %@", webkitMessages.get());
        EXPECT_TRUE(false);
    }

    NSArray *expectedAppleMessages = @[
        @"load",
        @"pageshow",
        @"pagereveal",
    ];
    if (![appleMessages isEqualToArray:expectedAppleMessages]) {
        SAFE_WTFLOGALWAYS("Actual apple messages: %@", appleMessages.get());
        EXPECT_TRUE(false);
    }
}

} // namespace TestWebKitAPI

#if ENABLE(DRAG_SUPPORT) && PLATFORM(IOS_FAMILY) && !PLATFORM(MACCATALYST)
namespace TestWebKitAPI {

TEST(SiteIsolation, DragAndDrop)
{
    HTTPServer server({
        { "/example"_s, { "<iframe src='https://webkit.org/iframe'></iframe>"_s } },
        { "/iframe"_s, { [NSData dataWithContentsOfURL:[NSBundle.test_resourcesBundle URLForResource:@"link-and-target-div" withExtension:@"html"]] } }
    }, HTTPServer::Protocol::HttpsProxy);

    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegate(server, CGRectMake(0, 0, 800, 600));
    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/example"]]];
    [navigationDelegate waitForDidFinishNavigation];

    RetainPtr simulator = adoptNS([[DragAndDropSimulator alloc] initWithWebView:webView.get()]);
    [simulator runFrom:CGPointMake(100, 50) to:CGPointMake(100, 300)];

    NSArray *registeredTypes = [[simulator sourceItemProviders].firstObject registeredTypeIdentifiers];
    EXPECT_WK_STREQ(UTTypeURL.identifier, [registeredTypes firstObject]);
}

TEST(SiteIsolation, DropTextOnContentEditableInCrossOriginSubframe)
{
    HTTPServer server({
        { "/mainframe"_s, { "<meta name='viewport' content='width=device-width, initial-scale=1'><body style='margin: 0'><iframe style='position: absolute; left: 100px; top: 100px; width: 300px; height: 200px; border: none;' src='https://domain2.com/subframe'></iframe></body>"_s } },
        { "/subframe"_s, { "<body style='margin: 0'><div id='editor' contenteditable style='width: 300px; height: 100px;'></div></body>"_s } }
    }, HTTPServer::Protocol::HttpsProxy);

    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegate(server, CGRectMake(0, 0, 400, 400));
    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://domain1.com/mainframe"]]];
    [navigationDelegate waitForDidFinishNavigation];
    [webView waitForNextPresentationUpdate];

    RetainPtr itemProvider = adoptNS([[NSItemProvider alloc] init]);
    [itemProvider registerObject:@"Hello" visibility:NSItemProviderRepresentationVisibilityAll];
    RetainPtr simulator = adoptNS([[DragAndDropSimulator alloc] initWithWebView:webView.get()]);
    [simulator setExternalItemProviders:@[ itemProvider.get() ]];
    [simulator runFrom:CGPointMake(250, 150) to:CGPointMake(250, 150)];

    EXPECT_WK_STREQ("Hello", [webView stringByEvaluatingJavaScript:@"editor.textContent" inFrame:[webView firstChildFrame]]);
}

static void checkDropPreviewForImagePlaceholderInIframe(ASCIILiteral iframeOrigin)
{
    HTTPServer server({
        { "/mainframe"_s, { makeString("<meta name='viewport' content='width=device-width, initial-scale=1'><body style='margin: 0'><iframe style='position: absolute; left: 100px; top: 150px; width: 300px; height: 300px; border: none;' src='"_s, iframeOrigin, "/subframe'></iframe></body>"_s) } },
        { "/subframe"_s, { "<body style='margin: 0'></body>"_s } }
    }, HTTPServer::Protocol::HttpsProxy);

    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegate(server, CGRectMake(0, 0, 500, 500));
    [webView _setEditable:YES];
    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://domain1.com/mainframe"]]];
    [navigationDelegate waitForDidFinishNavigation];
    [webView waitForNextPresentationUpdate];

    // Dropping an image with a preferred presentation size into an editable web view inserts a placeholder
    // for it, and the drop preview is retargeted to the placeholder.
    RetainPtr imageData = [NSData dataWithContentsOfURL:[NSBundle.test_resourcesBundle URLForResource:@"400x400-green" withExtension:@"png"]];
    RetainPtr item = adoptNS([[NSItemProvider alloc] init]);
    [item registerDataRepresentationForTypeIdentifier:UTTypePNG.identifier withData:imageData.get() loadingDelay:0.5];
    [item setPreferredPresentationSize:CGSizeMake(100, 100)];
    [item setSuggestedName:@"green"];

    RetainPtr simulator = adoptNS([[DragAndDropSimulator alloc] initWithWebView:webView.get()]);
    // Don't use DropAnimationShouldFinishBeforeHandlingDrop: it ends the drop animation after a round trip
    // to the main frame's process, which can be before the placeholders' bounds arrive from the iframe's process.
    [simulator setExternalItemProviders:@[ item.get() ]];
    [simulator runFrom:CGPointMake(150, 200) to:CGPointMake(150, 200)];

    RetainPtr childFrame = [webView firstChildFrame];
    EXPECT_EQ(1, [[webView objectByEvaluatingJavaScript:@"document.querySelectorAll('img').length" inFrame:childFrame.get()] intValue]);
    // The whole web view is editable, so a placeholder inserted in the wrong frame could end up in the main frame.
    EXPECT_EQ(0, [[webView objectByEvaluatingJavaScript:@"document.querySelectorAll('img').length"] intValue]);

    ASSERT_EQ(1U, [simulator delayedDropPreviews].count);
    id delayedPreview = [simulator delayedDropPreviews].firstObject;
    ASSERT_TRUE([delayedPreview isKindOfClass:UITargetedDragPreview.class]);

    // The iframe is at (100, 150) in the main frame, which isn't scrolled or zoomed, so the image's bounds in
    // the content view are its bounds in the iframe offset by that.
    RetainPtr<NSArray> imageRectInIframe = [webView objectByEvaluatingJavaScript:@"(() => { const rect = document.querySelector('img').getBoundingClientRect(); return [rect.x, rect.y, rect.width, rect.height]; })()" inFrame:childFrame.get()];
    auto imageRectInContentView = CGRectMake(100 + [[imageRectInIframe objectAtIndex:0] doubleValue], 150 + [[imageRectInIframe objectAtIndex:1] doubleValue], [[imageRectInIframe objectAtIndex:2] doubleValue], [[imageRectInIframe objectAtIndex:3] doubleValue]);
    EXPECT_FALSE(CGRectIsEmpty(imageRectInContentView));

    UIDragPreviewTarget *target = [(UITargetedDragPreview *)delayedPreview target];
    EXPECT_EQ(target.container, (UIView *)[webView textInputContentView]);
    EXPECT_NEAR(target.center.x, CGRectGetMidX(imageRectInContentView), 1);
    EXPECT_NEAR(target.center.y, CGRectGetMidY(imageRectInContentView), 1);
}

TEST(SiteIsolation, DropPreviewForImagePlaceholderInSameSiteIframe)
{
    checkDropPreviewForImagePlaceholderInIframe("https://domain1.com"_s);
}

TEST(SiteIsolation, DropPreviewForImagePlaceholderInCrossOriginIframe)
{
    checkDropPreviewForImagePlaceholderInIframe("https://domain2.com"_s);
}

} // namespace TestWebKitAPI
#endif

namespace TestWebKitAPI {

static auto advanceFocusAcrossFramesMainFrame = R"FOCUSRESOURCE(
<script>

function sendResult(msg) {
    window.webkit.messageHandlers.testHandler.postMessage(msg);
}

function postResult(event) {
    sendResult(event.data)
}

addEventListener('message', postResult, false);

</script>
<div id="div1" tabindex="1">Main 1</div><br>
<div id="div2" tabindex="2">Main 2</div><br>
<iframe id="iframe1" src="https://webkit.org/iframe"></iframe><br>
<script>
document.body.addEventListener("focus", (event) => {
    sendResult('main - focus body', '*');
});
document.getElementById("div1").addEventListener("focus", (event) => {
    sendResult('main - focus div1', '*');
});
document.getElementById("div2").addEventListener("focus", (event) => {
    sendResult('main - focus div2', '*');
});
document.getElementById("iframe1").addEventListener("focus", (event) => {
    sendResult('main - focus iframe element', '*');
});
</script>
)FOCUSRESOURCE"_s;

static auto advanceFocusAcrossFramesChildFrame = R"FOCUSRESOURCE(
<div id="div1" tabindex="1">Child 1</div><br>
<div id="div2" tabindex="2">Child 2</div><br>
<div id="log">Initial logging</div>
<script>
document.body.addEventListener("focus", (event) => {
    parent.postMessage('iframe - focus body', '*');
});
document.getElementById("div1").addEventListener("focus", (event) => {
    parent.postMessage('iframe - focus div1', '*');
});
document.getElementById("div2").addEventListener("focus", (event) => {
    parent.postMessage('iframe - focus div2', '*');
});
</script>
)FOCUSRESOURCE"_s;

TEST(SiteIsolation, AdvanceFocusAcrossFrames)
{
    HTTPServer server({
        { "/example"_s, { advanceFocusAcrossFramesMainFrame } },
        { "/iframe"_s, { advanceFocusAcrossFramesChildFrame } }
    }, HTTPServer::Protocol::HttpsProxy);

    auto webViewAndDelegates = makeSiteIsolatedWebViewAndDelegates(server);
    auto webView = WTF::move(webViewAndDelegates.webView);
    auto messageHandler = WTF::move(webViewAndDelegates.messageHandler);
    auto navigationDelegate = WTF::move(webViewAndDelegates.navigationDelegate);
    auto uiDelegate = WTF::move(webViewAndDelegates.uiDelegate);

    __block RetainPtr<NSString> mostRecentMessage;
    __block bool messageReceived = false;
    [messageHandler setDidReceiveScriptMessage:^(NSString *message) {
        mostRecentMessage = message;
        messageReceived = true;
    }];

    uiDelegate.get().takeFocus = ^(WKWebView *, _WKFocusDirection) {
        mostRecentMessage = @"Chrome focus taken";
        messageReceived = true;
    };

    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/example"]]];
    [navigationDelegate waitForDidFinishNavigation];

    [[webView window] makeKeyWindow];
#if PLATFORM(MAC)
    [NSApp _setKeyWindow:[webView window]];
    [[webView window] makeFirstResponder:webView.get()];
#else
    [webView becomeFirstResponder];
#endif
    [webView waitForNextPresentationUpdate];

    NSArray *expectedMessages = @[
        @"main - focus div1",
        @"main - focus div2",
        @"iframe - focus div1",
        @"iframe - focus div2",
        @"Chrome focus taken"
    ];
    size_t currentExpected = 0;

    [webView typeCharacter:'\t'];
    Util::run(&messageReceived);
    EXPECT_TRUE([mostRecentMessage isEqualToString:expectedMessages[currentExpected++]]);
    messageReceived = false;

    [webView typeCharacter:'\t'];
    Util::run(&messageReceived);
    EXPECT_TRUE([mostRecentMessage isEqualToString:expectedMessages[currentExpected++]]);

    messageReceived = false;
    [webView typeCharacter:'\t'];
    Util::run(&messageReceived);
    EXPECT_TRUE([mostRecentMessage isEqualToString:expectedMessages[currentExpected++]]);

    messageReceived = false;
    [webView typeCharacter:'\t'];
    Util::run(&messageReceived);
    EXPECT_TRUE([mostRecentMessage isEqualToString:expectedMessages[currentExpected++]]);

    messageReceived = false;
    [webView typeCharacter:'\t'];
    Util::run(&messageReceived);
    EXPECT_TRUE([mostRecentMessage isEqualToString:expectedMessages[currentExpected++]]);
}

TEST(SiteIsolation, HitTesting)
{
    auto text = "Lorem ipsum dolor sit amet, consectetur adipisicing elit, sed do eiusmod tempor incididunt ut labore et dolore magna aliqua. Ut enim ad minim veniam, quis nostrud exercitation ullamco laboris nisi ut aliquip ex ea commodo consequat. Duis aute irure dolor in reprehenderit in voluptate velit esse cillum dolore eu fugiat nulla pariatur. Excepteur sint occaecat cupidatat non proident, sunt in culpa qui officia deserunt mollit anim id est laborum "_s;

    HTTPServer server({
        { "/example"_s, { makeString(
            "<meta name='viewport' content='width=device-width,initial-scale=1'>"
            "<iframe id=iframeid1 src='https://webkit.org/webkitframe'></iframe>"
            "<iframe id=iframeid2 src='/exampleframe'></iframe>"
            "<div id=mainframediv>"_s, text, text, "</div>"_s
        ) } },
        { "/webkitframe"_s, { makeString("<div id=webkitiframediv>"_s, text, text, "</div>"_s) } },
        { "/exampleframe"_s, { makeString("<div id=exampleiframediv>"_s, text, text, "</div>"_s) } },
    }, HTTPServer::Protocol::HttpsProxy);

    auto hitTestResult = [](RetainPtr<WKWebView> webView, CGPoint point, WKFrameInfo *coordinateFrame = nil) -> RetainPtr<_WKJSHandle> {
        __block bool done { false };
        __block RetainPtr<_WKJSHandle> result;
        [webView _hitTestAtPoint:point inFrameCoordinateSpace:coordinateFrame inContentWorld:WKContentWorld.pageWorld completionHandler:^(_WKJSHandle *node, NSError *error) {
            done = true;
            EXPECT_NE(!node, !error);
            result = node;
        }];
        Util::run(&done);
        return result;
    };

    auto hitNodePrototypeAndParentElement = [&](RetainPtr<TestWKWebView> webView, CGPoint point, WKFrameInfo *coordinateFrame = nil) -> NSString * {
        auto node = hitTestResult(webView, point, coordinateFrame);
        EXPECT_EQ([node world], WKContentWorld.pageWorld);
        if (!node)
            return @"(error)";
        return [webView objectByCallingAsyncFunction:@"return Object.getPrototypeOf(n).toString() + ' ' + n.id + ', child of ' + n.parentElement?.id" withArguments:@{ @"n" : node.get() } inFrame:node.get().frame inContentWorld:WKContentWorld.pageWorld];
    };

    auto runTest = [&](bool withSiteIsolation) {
        RetainPtr configuration = server.httpsProxyConfiguration();
        if (withSiteIsolation)
            enableSiteIsolation(configuration.get());

        constexpr size_t widthWiderThanTwoIframes { 650 };
        constexpr size_t heightShorterThanHitTestCoordinates { 100 };
        RetainPtr webView = adoptNS([[TestWKWebView alloc] initWithFrame:CGRectMake(0, 0, widthWiderThanTwoIframes, heightShorterThanHitTestCoordinates) configuration:configuration.get()]);
#if PLATFORM(MAC)
        // on iOS this is a race condition because iOS proactively launches the web content process,
        // which sometimes makes a main frame before the hit test request and sometimes does not.
        EXPECT_FALSE(hitTestResult(webView, CGPointMake(100, 100)));
#endif

        [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/example"]]];
        [webView _test_waitForDidFinishNavigationWhileIgnoringSSLErrors];

        auto hitTestPointInMainFrame = [=](size_t x, size_t y, const char* expected) {
            EXPECT_WK_STREQ(hitNodePrototypeAndParentElement(webView, CGPointMake(x, y)), expected);
        };
        hitTestPointInMainFrame(40, 40, "[object Text] undefined, child of webkitiframediv");
        hitTestPointInMainFrame(340, 40, "[object Text] undefined, child of exampleiframediv");
        hitTestPointInMainFrame(40, 240, "[object Text] undefined, child of mainframediv");
        hitTestPointInMainFrame(300, 240, "[object Text] undefined, child of mainframediv");
        hitTestPointInMainFrame(340, 300, "[object Text] undefined, child of mainframediv");

        RetainPtr iframe = [webView firstChildFrame];
        auto hitTestPointInIFrame = [=](size_t x, size_t y, const char* expected) {
            EXPECT_WK_STREQ(hitNodePrototypeAndParentElement(webView, CGPointMake(x, y), iframe.get()), expected);
        };
        hitTestPointInIFrame(10, 10, "[object Text] undefined, child of webkitiframediv");
        hitTestPointInIFrame(260, 160, "[object HTMLDivElement] webkitiframediv, child of ");
        hitTestPointInIFrame(300, 220, "[object HTMLHtmlElement] , child of undefined");
    };
    runTest(true);
    runTest(false);
}

TEST(SiteIsolation, HitTestingInContentWorld)
{
    auto text = "Lorem ipsum dolor sit amet, consectetur adipisicing elit, sed do eiusmod tempor incididunt ut labore et dolore magna aliqua. Ut enim ad minim veniam, quis nostrud exercitation ullamco laboris nisi ut aliquip ex ea commodo consequat. Duis aute irure dolor in reprehenderit in voluptate velit esse cillum dolore eu fugiat nulla pariatur. Excepteur sint occaecat cupidatat non proident, sunt in culpa qui officia deserunt mollit anim id est laborum "_s;

    HTTPServer server({
        { "/example"_s, { makeString(
            "<meta name='viewport' content='width=device-width,initial-scale=1'>"
            "<div id=mainframediv>"_s, text, text, "</div>"_s
        ) } },
    }, HTTPServer::Protocol::HttpsProxy);

    RetainPtr<WKContentWorld> contentWorld = [WKContentWorld worldWithName:@"HitTestingContentWorld"];
    EXPECT_NE(contentWorld.get(), WKContentWorld.pageWorld);

    auto hitTestResult = [&](RetainPtr<WKWebView> webView, CGPoint point) -> RetainPtr<_WKJSHandle> {
        __block bool done { false };
        __block RetainPtr<_WKJSHandle> result;
        [webView _hitTestAtPoint:point inFrameCoordinateSpace:nil inContentWorld:contentWorld.get() completionHandler:^(_WKJSHandle *node, NSError *error) {
            done = true;
            EXPECT_NE(!node, !error);
            result = node;
        }];
        Util::run(&done);
        return result;
    };

    auto runTest = [&](bool withSiteIsolation) {
        RetainPtr configuration = server.httpsProxyConfiguration();
        if (withSiteIsolation)
            enableSiteIsolation(configuration.get());

        constexpr size_t widthWiderThanTwoIframes { 650 };
        constexpr size_t heightShorterThanHitTestCoordinates { 100 };
        RetainPtr webView = adoptNS([[TestWKWebView alloc] initWithFrame:CGRectMake(0, 0, widthWiderThanTwoIframes, heightShorterThanHitTestCoordinates) configuration:configuration.get()]);

        [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/example"]]];
        [webView _test_waitForDidFinishNavigationWhileIgnoringSSLErrors];

        auto node = hitTestResult(webView, CGPointMake(40, 40));
        EXPECT_NOT_NULL(node.get());
        if (!node)
            return;

        // The handle is associated with the content world it was requested for, not the page world.
        EXPECT_EQ([node world], contentWorld.get());

        // The handle can be used to reference the hit node when calling JavaScript in that same content world.
        NSString *result = [webView objectByCallingAsyncFunction:@"return Object.getPrototypeOf(n).toString() + ', child of ' + n.parentElement?.id" withArguments:@{ @"n" : node.get() } inFrame:node.get().frame inContentWorld:contentWorld.get()];
        EXPECT_WK_STREQ(result, "[object Text], child of mainframediv");
    };
    runTest(true);
    runTest(false);
}

TEST(SiteIsolation, HitTestingInScrolledCrossOriginIframe)
{
    auto runTest = [](int iframeTop) {
        HTTPServer server({
            { "/example"_s, { makeString(
                "<body style='margin: 0; height: 2000px'><iframe style='position: absolute; left: 10px; top: "_s, iframeTop,
                "px; width: 200px; height: 200px; border: none' src='https://webkit.org/iframe'></iframe></body>"_s) } },
            { "/iframe"_s, { "<body style='margin: 0'>"
                "<div id=first style='height: 200px'></div>"
                "<div id=second style='height: 200px'></div>"
                "<div id=third style='height: 200px'></div>"
                "</body>"_s } },
        }, HTTPServer::Protocol::HttpsProxy);

        RetainPtr configuration = server.httpsProxyConfiguration();
        enableSiteIsolation(configuration.get());

        RetainPtr webView = adoptNS([[TestWKWebView alloc] initWithFrame:CGRectMake(0, 0, 400, 400) configuration:configuration.get()]);
        [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/example"]]];
        [webView _test_waitForDidFinishNavigationWhileIgnoringSSLErrors];

        auto hitElementID = [&] {
            __block bool done { false };
            __block RetainPtr<_WKJSHandle> node;
            [webView _hitTestAtPoint:CGPointMake(110, iframeTop + 100) inFrameCoordinateSpace:nil inContentWorld:WKContentWorld.pageWorld completionHandler:^(_WKJSHandle *result, NSError *) {
                node = result;
                done = true;
            }];
            Util::run(&done);
            if (!node)
                return RetainPtr<NSString> { @"(none)" };
            return RetainPtr<NSString> { [webView objectByCallingAsyncFunction:@"return n.id" withArguments:@{ @"n" : node.get() } inFrame:node.get().frame inContentWorld:WKContentWorld.pageWorld] };
        };

        RetainPtr childFrame = [webView firstChildFrame];
        EXPECT_TRUE(Util::waitFor([&] {
            return [hitElementID() isEqualToString:@"first"];
        })) << "iframeTop=" << iframeTop;

        // Ensure that hit testing in scrolled cross-origin frames still works even after enabling FrameViewportInfo update throttling.
        for (auto [scrollY, expectedID] : { std::pair { 200, @"second" }, std::pair { 400, @"third" } }) {
            RetainPtr script = [NSString stringWithFormat:@"window.scrollTo(0, %d)", scrollY];
            [webView objectByEvaluatingJavaScript:script.get() inFrame:childFrame.get()];
            EXPECT_TRUE(Util::waitFor([&] {
                return [[webView objectByEvaluatingJavaScript:@"window.scrollY" inFrame:childFrame.get()] intValue] == scrollY;
            }));
            [webView waitForNextPresentationUpdate];

            EXPECT_TRUE(Util::waitFor([&] {
                return [hitElementID() isEqualToString:expectedID];
            })) << "iframeTop=" << iframeTop << " scrollY=" << scrollY;
        }
    };

    for (int iframeTop : { 20, 600 })
        runTest(iframeTop);
}

} // namespace TestWebKitAPI

#if ENABLE(DRAG_SUPPORT) && PLATFORM(MAC)
namespace TestWebKitAPI {

static bool waitForDragEnd(TestWKWebView *webView, WKFrameInfo *frame)
{
    return Util::waitFor([&] {
        return [[webView objectByEvaluatingJavaScript:@"window.events.some(event => event.startsWith('dragend:'))" inFrame:frame] boolValue];
    });
}

TEST(SiteIsolation, DragSourceEndedAtCoordinateTransformation)
{
    static constexpr ASCIILiteral mainframeHTML = "<script>"
    "    window.events = [];"
    "    addEventListener('message', function(event) {"
    "        window.events.push(event.data);"
    "    });"
    "</script>"
    "<iframe width='300' height='300' style='position: absolute; top: 200px; left: 200px; border: 2px solid red;' src='https://domain2.com/subframe'></iframe>"_s;

    static constexpr ASCIILiteral subframeHTML = "<body style='margin: 0; padding: 0; width: 100%; height: 100vh; background-color: lightblue;'>"
    "<div id='draggable' draggable='true' style='width: 100px; height: 100px; background-color: blue; position: absolute; top: 50px; left: 50px;'>Drag me</div>"
    "<script>"
    "    const draggable = document.getElementById('draggable');"
    "    draggable.addEventListener('dragstart', (event) => {"
    "        parent.postMessage('dragstart:' + event.clientX + ',' + event.clientY, '*');"
    "    });"
    "    draggable.addEventListener('dragend', (event) => {"
    "        parent.postMessage('dragend:' + event.clientX + ',' + event.clientY, '*');"
    "    });"
    "</script>"
    "</body>"_s;

    HTTPServer server({
        { "/mainframe"_s, { mainframeHTML } },
        { "/subframe"_s, { subframeHTML } }
    }, HTTPServer::Protocol::HttpsProxy);

    RetainPtr navigationDelegate = adoptNS([TestNavigationDelegate new]);
    [navigationDelegate allowAnyTLSCertificate];
    RetainPtr configuration = server.httpsProxyConfiguration();
    enableSiteIsolation(configuration);
    RetainPtr simulator = adoptNS([[DragAndDropSimulator alloc] initWithWebViewFrame:NSMakeRect(0, 0, 600, 600) configuration:configuration.get()]);
    RetainPtr webView = [simulator webView];
    [webView setNavigationDelegate:navigationDelegate.get()];

    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://domain1.com/mainframe"]]];
    [navigationDelegate waitForDidFinishNavigation];
    [webView waitForNextPresentationUpdate];
    [simulator runFrom:CGPointMake(300, 300) to:CGPointMake(350, 350)];

    EXPECT_TRUE(waitForDragEnd(webView.get(), nil));
    RetainPtr<NSArray<NSString *>> events = [webView objectByEvaluatingJavaScript:@"window.events"];
    EXPECT_GT([events count], 0U);

    bool foundDragStart = false;
    bool foundDragEnd = false;
    NSString *dragEndEvent = nil;

    for (NSString *event in events.get()) {
        if ([event hasPrefix:@"dragstart:"]) {
            foundDragStart = true;
        } else if ([event hasPrefix:@"dragend:"]) {
            foundDragEnd = true;
            dragEndEvent = event;
        }
    }

    EXPECT_TRUE(foundDragStart) << "Should have received dragstart event in remote frame";
    EXPECT_TRUE(foundDragEnd) << "Should have received dragend event in remote frame";

    if (dragEndEvent) {
        RetainPtr coords = [dragEndEvent substringFromIndex:[@"dragend:" length]];
        RetainPtr components = [coords componentsSeparatedByString:@","];
        if ([components count] == 2) {
            int x = [components[0] intValue];
            int y = [components[1] intValue];
            EXPECT_TRUE(x >= 144 && x <= 154) << "Expected dragend x coordinate around 148, got " << x;
            EXPECT_TRUE(y >= 144 && y <= 154) << "Expected dragend y coordinate around 148, got " << y;
        }
    }
}

} // namespace TestWebKitAPI

#if ENABLE(IPC_TESTING_API)
namespace TestWebKitAPI {

// When a web process's hit test for a drag, an immediate action or a dictionary lookup reaches a frame hosted by another
// process, it replies with that frame and the point in its coordinates, and the UI process re-sends the request there.
// A web process controls that reply, so the UI process must only follow it to a frame inside the part of this page it
// hosts. Each test below answers with the frame the request was sent to; following that would loop.

static RetainPtr<WKWebViewConfiguration> redispatchToItselfConfiguration(const HTTPServer& server)
{
    RetainPtr configuration = server.httpsProxyConfiguration();
    enableSiteIsolation(configuration.get());
    setFeatureEnabled(configuration.get(), @"IPCTestingAPIEnabled", true);
    setFeatureEnabled(configuration.get(), @"IgnoreInvalidMessageWhenIPCTestingAPIEnabled", true);
    return configuration;
}

static void loadForRedispatchToItself(TestWKWebView *webView, TestNavigationDelegate *navigationDelegate)
{
    [navigationDelegate allowAnyTLSCertificate];
    [webView setNavigationDelegate:navigationDelegate];
    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/mainframe"]]];
    [navigationDelegate waitForDidFinishNavigation];
    [webView waitForNextPresentationUpdate];
}

// Counts the requests with the given message name that the main frame's process receives, and answers the first few as if
// the hit test had found the main frame itself, hosted by another process. Stopping after a few keeps a UI process that
// follows every answer from looping forever. In the reply arguments, `remote` stands for the encoded
// RemoteUserInputEventData.
static void countRequestsAndForgeRedispatchToItself(TestWKWebView *webView, NSString *messageName, NSString *replyArguments)
{
    [webView objectByEvaluatingJavaScript:[NSString stringWithFormat:@"(() => {"
        "    window.redispatchToItselfCounts = window.redispatchToItselfCounts ?? { };"
        "    window.redispatchToItselfCounts['%1$@'] = 0;"
        "    const requestName = IPC.messages['%1$@'].name;"
        "    const replyName = IPC.messages['%1$@Reply'].name;"
        "    const remote = ["
        "        { type: 'FrameID', value: [BigInt(IPC.frameID[0])] },"
        "        { type: 'double', value: 10 },"
        "        { type: 'double', value: 10 },"
        "    ];"
        "    IPC.addIncomingMessageListener('UI', message => {"
        "        if (message.name !== requestName || message.listenerID === undefined)"
        "            return;"
        "        if (++window.redispatchToItselfCounts['%1$@'] > 3)"
        "            return;"
        "        IPC.sendMessage('UI', message.listenerID, replyName, %2$@);"
        "    });"
        "})(); true", messageName, replyArguments]];
}

static int redispatchToItselfRequestCount(TestWKWebView *webView, NSString *messageName)
{
    return [[webView objectByEvaluatingJavaScript:[NSString stringWithFormat:@"window.redispatchToItselfCounts['%@']", messageName]] intValue];
}

static RetainPtr<NSString> takeInvalidMessageStringAfterRedispatchToItself(TestWKWebView *webView)
{
    return [webView stringByEvaluatingJavaScript:@"(() => {"
        "const reply = IPC.sendSyncMessage('UI', 0, IPC.messages.WebProcessProxy_TakeInvalidMessageStringForTesting.name, 1000, []);"
        "return reply?.arguments?.[0]?.value ?? '';"
        "})()"];
}

static constexpr auto draggableMainFrameWithCrossOriginIframe = "<body style='margin: 0'><div draggable='true' style='width: 100px; height: 100px; background-color: blue;'>Drag me</div>"
    "<iframe src='https://webkit.org/iframe' style='position: absolute; left: 300px; top: 300px; width: 200px; height: 200px; border: none'></iframe></body>"_s;

TEST(SiteIsolation, DragEndedRedispatchToTheSourceFrameIsRejected)
{
    HTTPServer server({
        { "/mainframe"_s, { draggableMainFrameWithCrossOriginIframe } },
        { "/iframe"_s, { "<body>subframe text</body>"_s } }
    }, HTTPServer::Protocol::HttpsProxy);

    RetainPtr simulator = adoptNS([[DragAndDropSimulator alloc] initWithWebViewFrame:NSMakeRect(0, 0, 600, 600) configuration:redispatchToItselfConfiguration(server).get()]);
    RetainPtr webView = [simulator webView];
    RetainPtr navigationDelegate = adoptNS([TestNavigationDelegate new]);
    loadForRedispatchToItself(webView.get(), navigationDelegate.get());

    // std::optional<RemoteUserInputEventData>.
    countRequestsAndForgeRedispatchToItself(webView.get(), @"WebPage_DragEnded", @"[{ type: 'bool', value: 1 }, ...remote]");
    [simulator runFrom:CGPointMake(50, 50) to:CGPointMake(150, 150)];

    EXPECT_TRUE(Util::waitFor([&] {
        return redispatchToItselfRequestCount(webView.get(), @"WebPage_DragEnded") >= 1;
    }));
    Util::runFor(0.5_s);
    EXPECT_EQ(1, redispatchToItselfRequestCount(webView.get(), @"WebPage_DragEnded"));
    EXPECT_TRUE([takeInvalidMessageStringAfterRedispatchToItself(webView.get()) containsString:@"Message check failed"]);
}

TEST(SiteIsolation, DictionaryLookupRedispatchToTheSourceFrameIsRejected)
{
    HTTPServer server({
        { "/mainframe"_s, { mainFrameTextWithCrossOriginIframe } },
        { "/iframe"_s, { "<body>subframe text</body>"_s } }
    }, HTTPServer::Protocol::HttpsProxy);

    RetainPtr webView = adoptNS([[TestWKWebView alloc] initWithFrame:NSMakeRect(0, 0, 800, 600) configuration:redispatchToItselfConfiguration(server).get()]);
    RetainPtr navigationDelegate = adoptNS([TestNavigationDelegate new]);
    loadForRedispatchToItself(webView.get(), navigationDelegate.get());

    // std::optional<RemoteUserInputEventData>.
    countRequestsAndForgeRedispatchToItself(webView.get(), @"WebPage_PerformDictionaryLookupAtLocation", @"[{ type: 'bool', value: 1 }, ...remote]");
    [webView _performDictionaryLookupAtLocationForTesting:CGPointMake(10, 10)];

    EXPECT_TRUE(Util::waitFor([&] {
        return redispatchToItselfRequestCount(webView.get(), @"WebPage_PerformDictionaryLookupAtLocation") >= 1;
    }));
    Util::runFor(0.5_s);
    EXPECT_EQ(1, redispatchToItselfRequestCount(webView.get(), @"WebPage_PerformDictionaryLookupAtLocation"));
    EXPECT_TRUE([takeInvalidMessageStringAfterRedispatchToItself(webView.get()) containsString:@"Message check failed"]);
}

} // namespace TestWebKitAPI
#endif

namespace TestWebKitAPI {

TEST(SiteIsolation, DragSourceEndedAtCoordinateTransformationNested)
{
    static constexpr ASCIILiteral mainframeHTML =
    "<iframe width='500' height='500' style='position: absolute; top: 50px; left: 50px; border: 2px solid red;' src='https://domain2.com/subframe'></iframe>"_s;

    static constexpr ASCIILiteral subframeHTML = "<script>"
    "    window.events = [];"
    "    addEventListener('message', function(event) {"
    "        window.events.push(event.data);"
    "    });"
    "</script>"
    "<iframe width='500' height='500' style='position: absolute; top: 50px; left: 50px; border: 2px solid blue;' src='https://domain3.com/nestedSubframe'></iframe>"_s;

    static constexpr ASCIILiteral nestedSubframeHTML = "<body style='margin: 0; padding: 0; width: 100%; height: 100vh; background-color: lightblue;'>"
    "<div id='draggable' draggable='true' style='width: 100px; height: 100px; background-color: yellow; position: absolute; top: 50px; left: 50px;'>Drag me</div>"
    "<script>"
    "    const draggable = document.getElementById('draggable');"
    "    draggable.addEventListener('dragstart', (event) => {"
    "        parent.postMessage('dragstart:' + event.clientX + ',' + event.clientY, '*');"
    "    });"
    "    draggable.addEventListener('dragend', (event) => {"
    "        parent.postMessage('dragend:' + event.clientX + ',' + event.clientY, '*');"
    "    });"
    "</script>"
    "</body>"_s;

    HTTPServer server({
        { "/mainframe"_s, { mainframeHTML } },
        { "/subframe"_s, { subframeHTML } },
        { "/nestedSubframe"_s, { nestedSubframeHTML } },
    }, HTTPServer::Protocol::HttpsProxy);

    RetainPtr navigationDelegate = adoptNS([TestNavigationDelegate new]);
    [navigationDelegate allowAnyTLSCertificate];
    RetainPtr configuration = server.httpsProxyConfiguration();
    enableSiteIsolation(configuration);
    RetainPtr simulator = adoptNS([[DragAndDropSimulator alloc] initWithWebViewFrame:NSMakeRect(0, 0, 800, 800) configuration:configuration.get()]);
    RetainPtr webView = [simulator webView];
    [webView setNavigationDelegate:navigationDelegate.get()];

    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://domain1.com/mainframe"]]];
    [navigationDelegate waitForDidFinishNavigation];
    [webView waitForNextPresentationUpdate];
    [simulator runFrom:CGPointMake(204, 204) to:CGPointMake(300, 300)];

    EXPECT_TRUE(waitForDragEnd(webView.get(), [webView firstChildFrame]));
    RetainPtr<NSArray<NSString *>> events = [webView objectByEvaluatingJavaScript:@"window.events" inFrame:[webView firstChildFrame]];
    EXPECT_GT([events count], 0U);

    bool foundDragStart = false;
    bool foundDragEnd = false;
    NSString *dragEndEvent = nil;

    for (NSString *event in events.get()) {
        if ([event hasPrefix:@"dragstart:"]) {
            foundDragStart = true;
        } else if ([event hasPrefix:@"dragend:"]) {
            foundDragEnd = true;
            dragEndEvent = event;
        }
    }

    EXPECT_TRUE(foundDragStart) << "Should have received dragstart event in remote frame";
    EXPECT_TRUE(foundDragEnd) << "Should have received dragend event in remote frame";

    if (dragEndEvent) {
        RetainPtr coords = [dragEndEvent substringFromIndex:[@"dragend:" length]];
        RetainPtr components = [coords componentsSeparatedByString:@","];
        if ([components count] == 2) {
            int x = [components[0] intValue];
            int y = [components[1] intValue];
            EXPECT_TRUE(x >= 190 && x <= 200) << "Expected dragend x coordinate around 196, got " << x;
            EXPECT_TRUE(y >= 190 && y <= 200) << "Expected dragend y coordinate around 196, got " << y;
        }
    }
}

TEST(SiteIsolation, DragSourceEndedOutsideRemoteFrame)
{
    static constexpr ASCIILiteral mainframeHTML = "<script>"
    "    window.events = [];"
    "    addEventListener('message', function(event) {"
    "        window.events.push(event.data);"
    "    });"
    "</script>"
    "<iframe width='300' height='300' style='position: absolute; top: 200px; left: 200px; border: 2px solid red;' src='https://domain2.com/subframe'></iframe>"_s;

    static constexpr ASCIILiteral subframeHTML = "<body style='margin: 0; padding: 0; width: 100%; height: 100vh; background-color: lightblue;'>"
    "<div id='draggable' draggable='true' style='width: 100px; height: 100px; background-color: blue; position: absolute; top: 50px; left: 50px;'>Drag me</div>"
    "<script>"
    "    const draggable = document.getElementById('draggable');"
    "    draggable.addEventListener('dragstart', (event) => {"
    "        parent.postMessage('dragstart', '*');"
    "    });"
    "    draggable.addEventListener('dragend', (event) => {"
    "        parent.postMessage('dragend:' + event.clientX + ',' + event.clientY, '*');"
    "    });"
    "</script>"
    "</body>"_s;

    HTTPServer server({
        { "/mainframe"_s, { mainframeHTML } },
        { "/subframe"_s, { subframeHTML } }
    }, HTTPServer::Protocol::HttpsProxy);

    RetainPtr navigationDelegate = adoptNS([TestNavigationDelegate new]);
    [navigationDelegate allowAnyTLSCertificate];
    RetainPtr configuration = server.httpsProxyConfiguration();
    enableSiteIsolation(configuration);
    RetainPtr simulator = adoptNS([[DragAndDropSimulator alloc] initWithWebViewFrame:NSMakeRect(0, 0, 600, 600) configuration:configuration.get()]);
    RetainPtr webView = [simulator webView];
    [webView setNavigationDelegate:navigationDelegate.get()];

    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://domain1.com/mainframe"]]];
    [navigationDelegate waitForDidFinishNavigation];
    [webView waitForNextPresentationUpdate];

    // Drop in the main frame, outside the iframe, twice. The main frame's process handles the end of the
    // drag, so the iframe's process has to be told separately to dispatch dragend and reset its drag state.
    RetainPtr<NSArray<NSString *>> events;
    for (unsigned i = 0; i < 2; ++i) {
        [simulator runFrom:CGPointMake(300, 300) to:CGPointMake(100, 100)];
        bool receivedDragEnd = Util::waitFor([&] {
            events = [webView objectByEvaluatingJavaScript:@"window.events"];
            return [events count] >= 2 * (i + 1);
        });
        if (!receivedDragEnd)
            break;
    }

    ASSERT_EQ(4U, [events count]);
    for (unsigned i = 0; i < 2; ++i) {
        EXPECT_WK_STREQ("dragstart", [events objectAtIndex:2 * i]);
        NSString *dragEndEvent = [events objectAtIndex:2 * i + 1];
        EXPECT_TRUE([dragEndEvent hasPrefix:@"dragend:"]) << [dragEndEvent UTF8String];
        RetainPtr components = [[dragEndEvent substringFromIndex:[@"dragend:" length]] componentsSeparatedByString:@","];
        if ([components count] == 2) {
            // (100, 100) in the main frame is (-102, -102) in the iframe, which is offset by 200px plus its 2px border.
            int x = [components.get()[0] intValue];
            int y = [components.get()[1] intValue];
            EXPECT_TRUE(x >= -107 && x <= -97) << "Expected dragend x coordinate around -102, got " << x;
            EXPECT_TRUE(y >= -107 && y <= -97) << "Expected dragend y coordinate around -102, got " << y;
        }
    }
}

TEST(SiteIsolation, DragImageLocation)
{
    static constexpr ASCIILiteral mainframeHTML = "<iframe width='300' height='300' style='position: absolute; top: 200px; left: 200px; border: 2px solid red;' src='https://domain2.com/subframe'></iframe>"_s;

    static constexpr ASCIILiteral subframeHTML = "<body style='margin: 0; padding: 0; width: 100%; height: 100vh; background-color: lightblue;'>"
    "<div id='draggable' draggable='true' style='width: 100px; height: 100px; background-color: blue; position: absolute; top: 50px; left: 50px;'>Drag me</div>"
    "<script>"
    "    const draggable = document.getElementById('draggable');"
    "    draggable.addEventListener('dragstart', (event) => {"
    "        e.dataTransfer.setData('text/plain', this.textContent);"
    "    });"
    "</script>"
    "</body>"_s;

    HTTPServer server({
        { "/mainframe"_s, { mainframeHTML } },
        { "/subframe"_s, { subframeHTML } }
    }, HTTPServer::Protocol::HttpsProxy);

    RetainPtr navigationDelegate = adoptNS([TestNavigationDelegate new]);
    [navigationDelegate allowAnyTLSCertificate];
    RetainPtr configuration = server.httpsProxyConfiguration();
    enableSiteIsolation(configuration.get());
    RetainPtr simulator = adoptNS([[DragAndDropSimulator alloc] initWithWebViewFrame:NSMakeRect(0, 0, 600, 600) configuration:configuration.get()]);
    RetainPtr webView = [simulator webView];
    [webView setNavigationDelegate:navigationDelegate.get()];

    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://domain1.com/mainframe"]]];
    [navigationDelegate waitForDidFinishNavigation];
    [webView waitForNextPresentationUpdate];
    [simulator runFrom:CGPointMake(300, 300) to:CGPointMake(350, 350)];

    EXPECT_EQ([simulator initialDragImageLocationInView], NSMakePoint(252, 252));
}

TEST(SiteIsolation, MouseClickAfterIncompleteDragging)
{
    static constexpr ASCIILiteral mainframeHTML = "<body><iframe id='testFrame' width='300' height='300' style='position: absolute; top: 100px; left: 100px;' src='https://domain2.com/subframe'></iframe></body>"_s;

    static constexpr ASCIILiteral subframeHTML = "<body style='margin: 0; padding: 20px;'>"
    "<div id='draggable' draggable='true' style='width: 100px; height: 100px; background-color: blue;'></div>"
    "<script>"
    "    let clickCount = 0;"
    "    document.addEventListener('click', () => {"
    "        clickCount++;"
    "    });"
    "</script>"
    "</body>"_s;

    HTTPServer server({
        { "/mainframe"_s, { mainframeHTML } },
        { "/subframe"_s, { subframeHTML } }
    }, HTTPServer::Protocol::HttpsProxy);

    RetainPtr navigationDelegate = adoptNS([TestNavigationDelegate new]);
    [navigationDelegate allowAnyTLSCertificate];
    RetainPtr configuration = server.httpsProxyConfiguration();
    enableSiteIsolation(configuration.get());
    RetainPtr simulator = adoptNS([[DragAndDropSimulator alloc] initWithWebViewFrame:NSMakeRect(0, 0, 600, 600) configuration:configuration.get()]);
    RetainPtr webView = [simulator webView];
    [webView setNavigationDelegate:navigationDelegate.get()];

    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://domain1.com/mainframe"]]];
    [navigationDelegate waitForDidFinishNavigation];
    [webView waitForNextPresentationUpdate];

    // To simulate drag without finishing via mouse up, don't use simulator's runTo function.
    [webView mouseDownAtPoint:NSMakePoint(170, 430) simulatePressure:NO];
    [webView setEventTimestampOffset:0.25];
    [webView mouseDragToPoint:NSMakePoint(200, 450)];
    [webView waitForPendingMouseEvents];

    // Wait for drag states to update and settle.
    [webView waitForNextPresentationUpdate];

    [webView sendClickAtPoint:NSMakePoint(250, 350)];
    [webView waitForPendingMouseEvents];
    [webView waitForNextPresentationUpdate];

    [webView waitForNextPresentationUpdate];
    RetainPtr clickCount = [webView objectByEvaluatingJavaScript:@"clickCount" inFrame:[webView firstChildFrame]];

    EXPECT_EQ([clickCount intValue], 1);
}

static constexpr auto mainFrameWithOffsetCrossOriginSubframe = "<body style='margin: 0'><iframe style='position: absolute; left: 100px; top: 100px; width: 300px; height: 200px; border: none;' src='https://domain2.com/subframe'></iframe></body>"_s;

TEST(SiteIsolation, DropFileOnFileInputInCrossOriginSubframe)
{
    HTTPServer server({
        { "/mainframe"_s, { mainFrameWithOffsetCrossOriginSubframe } },
        { "/subframe"_s, { "<body style='margin: 0'><input type='file' style='width: 300px; height: 200px;'></body>"_s } }
    }, HTTPServer::Protocol::HttpsProxy);

    RetainPtr navigationDelegate = adoptNS([TestNavigationDelegate new]);
    [navigationDelegate allowAnyTLSCertificate];
    RetainPtr configuration = server.httpsProxyConfiguration();
    enableSiteIsolation(configuration.get());
    RetainPtr simulator = adoptNS([[DragAndDropSimulator alloc] initWithWebViewFrame:NSMakeRect(0, 0, 400, 400) configuration:configuration.get()]);
    RetainPtr webView = [simulator webView];
    [webView setNavigationDelegate:navigationDelegate.get()];
    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://domain1.com/mainframe"]]];
    [navigationDelegate waitForDidFinishNavigation];
    [webView waitForNextPresentationUpdate];

    [simulator writeFiles:@[ [NSBundle.test_resourcesBundle URLForResource:@"apple" withExtension:@"gif"] ]];
    [simulator runFrom:CGPointMake(250, 150) to:CGPointMake(250, 150)];

    EXPECT_WK_STREQ("apple.gif", [webView stringByEvaluatingJavaScript:@"Array.from(document.querySelector('input').files, (file) => file.name).join()" inFrame:[webView firstChildFrame]]);
}

TEST(SiteIsolation, DropTextOnContentEditableInCrossOriginSubframe)
{
    HTTPServer server({
        { "/mainframe"_s, { mainFrameWithOffsetCrossOriginSubframe } },
        { "/subframe"_s, { "<body style='margin: 0'><div id='editor' contenteditable style='width: 300px; height: 100px;'></div></body>"_s } }
    }, HTTPServer::Protocol::HttpsProxy);

    RetainPtr navigationDelegate = adoptNS([TestNavigationDelegate new]);
    [navigationDelegate allowAnyTLSCertificate];
    RetainPtr configuration = server.httpsProxyConfiguration();
    enableSiteIsolation(configuration.get());
    RetainPtr simulator = adoptNS([[DragAndDropSimulator alloc] initWithWebViewFrame:NSMakeRect(0, 0, 400, 400) configuration:configuration.get()]);
    RetainPtr webView = [simulator webView];
    [webView setNavigationDelegate:navigationDelegate.get()];
    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://domain1.com/mainframe"]]];
    [navigationDelegate waitForDidFinishNavigation];
    [webView waitForNextPresentationUpdate];

    RetainPtr pasteboard = [NSPasteboard pasteboardWithUniqueName];
    [pasteboard writeObjects:@[ @"Hello" ]];
    [simulator setExternalDragPasteboard:pasteboard];
    [simulator runFrom:CGPointMake(250, 150) to:CGPointMake(250, 150)];

    EXPECT_WK_STREQ("Hello", [webView stringByEvaluatingJavaScript:@"editor.textContent" inFrame:[webView firstChildFrame]]);
}

TEST(SiteIsolation, DragOverStateInfo)
{
    static constexpr ASCIILiteral mainframeHTML = "<body>"
    "<div draggable='true' id='item1'>Item 1</div>"
    "<iframe id='testFrame' width='300' height='300' src='https://domain2.com/subframe'></iframe>"
    "<script>"
    "   window.dragStarted = false;"
    "   let dragElement = document.getElementById('item1');"
    "   dragElement.addEventListener('dragstart', function(e) {"
    "       window.dragStarted = true;"
    "       e.dataTransfer.setData('text/plain', this.textContent);"
    "   });"
    "</script>"
    "</body>"_s;

    static constexpr ASCIILiteral subframeHTML = "<body style='margin: 0; padding: 20px;'>"
    "<div id='iframe-dropzone' style='width: 100px; height: 100px; background-color: blue;'></div>"
    "<script>"
    "   let dragOverData = '';"
    "   const dropzone = document.getElementById('iframe-dropzone');"
    "   dropzone.addEventListener('dragenter', function(e) {"
    "       e.preventDefault();"
    "   });"
    "   dropzone.addEventListener('dragover', function(e) {"
    "       e.preventDefault();"
    "       const data = e.dataTransfer.getData('text/plain');"
    "       dragOverData = data;"
    "   });"
    "   dropzone.addEventListener('drop', function(e) {"
    "       e.preventDefault();"
    "   });"
    "</script>"
    "</body>"_s;

    HTTPServer server({
        { "/mainframe"_s, { mainframeHTML } },
        { "/subframe"_s, { subframeHTML } }
    }, HTTPServer::Protocol::HttpsProxy);

    RetainPtr navigationDelegate = adoptNS([TestNavigationDelegate new]);
    [navigationDelegate allowAnyTLSCertificate];
    RetainPtr configuration = server.httpsProxyConfiguration();
    enableSiteIsolation(configuration.get());
    RetainPtr simulator = adoptNS([[DragAndDropSimulator alloc] initWithWebViewFrame:NSMakeRect(0, 0, 600, 600) configuration:configuration.get()]);
    RetainPtr webView = [simulator webView];
    [webView setNavigationDelegate:navigationDelegate.get()];

    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://domain1.com/mainframe"]]];
    [navigationDelegate waitForDidFinishNavigation];
    [webView waitForNextPresentationUpdate];

    [simulator runFrom:CGPointMake(300, 17) to:CGPointMake(78, 96)];

    [webView waitForNextPresentationUpdate];

    bool dragStarted = [webView objectByEvaluatingJavaScript:@"window.dragStarted"];

    __block NSString *dragOverData;
    __block bool done = false;

    [webView evaluateJavaScript:@"dragOverData" inFrame:[webView firstChildFrame] completionHandler:^(id resultValue, NSError *error) {
        EXPECT_NULL(error);
        done = true;
        dragOverData = resultValue;
    }];

    TestWebKitAPI::Util::run(&done);

    EXPECT_WK_STREQ(dragOverData, "");
    EXPECT_TRUE(dragStarted);
}

TEST(SiteIsolation, DragOverDataTransferTypesInCrossOriginSubframe)
{
    static constexpr ASCIILiteral mainframeHTML = "<body style='margin: 0'>"
    "<iframe width='400' height='400' style='border: none;' src='https://domain2.com/subframe'></iframe>"
    "</body>"_s;

    static constexpr ASCIILiteral subframeHTML = "<body style='margin: 0; width: 100%; height: 100vh;'>"
    "<script>"
    "    window.dragOverTypes = [];"
    "    window.didDrop = false;"
    "    document.addEventListener('dragover', (e) => {"
    "        window.dragOverTypes = Array.from(e.dataTransfer.types);"
    "        if (window.dragOverTypes.includes('Files'))"
    "            e.preventDefault();"
    "    });"
    "    document.addEventListener('drop', (e) => {"
    "        e.preventDefault();"
    "        window.didDrop = true;"
    "    });"
    "</script>"
    "</body>"_s;

    HTTPServer server({
        { "/mainframe"_s, { mainframeHTML } },
        { "/subframe"_s, { subframeHTML } }
    }, HTTPServer::Protocol::HttpsProxy);

    RetainPtr navigationDelegate = adoptNS([TestNavigationDelegate new]);
    [navigationDelegate allowAnyTLSCertificate];

    RetainPtr configuration = server.httpsProxyConfiguration();
    enableSiteIsolation(configuration.get());

    RetainPtr simulator = adoptNS([[DragAndDropSimulator alloc] initWithWebViewFrame:NSMakeRect(0, 0, 400, 400) configuration:configuration.get()]);
    RetainPtr webView = [simulator webView];
    [webView setNavigationDelegate:navigationDelegate.get()];

    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://domain1.com/mainframe"]]];
    [navigationDelegate waitForDidFinishNavigation];
    [webView waitForNextPresentationUpdate];

    [simulator writeFiles:@[ [NSBundle.test_resourcesBundle URLForResource:@"apple" withExtension:@"gif"] ]];
    [simulator runFrom:CGPointMake(200, 200) to:CGPointMake(200, 200)];

    RetainPtr childFrame = [webView firstChildFrame];
    EXPECT_TRUE([[webView objectByEvaluatingJavaScript:@"dragOverTypes.includes('Files')" inFrame:childFrame.get()] boolValue]);
    EXPECT_TRUE([[webView objectByEvaluatingJavaScript:@"didDrop" inFrame:childFrame.get()] boolValue]);
}

TEST(SiteIsolation, DropExternalFileInCrossOriginSubframe)
{
    static constexpr ASCIILiteral mainframeHTML = "<body style='margin: 0'>"
    "<iframe width='400' height='400' style='border: none;' src='https://domain2.com/subframe'></iframe>"
    "</body>"_s;

    static constexpr ASCIILiteral subframeHTML = "<body style='margin: 0; width: 100%; height: 100vh;'>"
    "<script>"
    "    window.dropFileName = '';"
    "    document.addEventListener('dragover', (e) => e.preventDefault());"
    "    document.addEventListener('drop', (e) => {"
    "        e.preventDefault();"
    "        window.dropFileName = e.dataTransfer.files[0].name;"
    "    });"
    "</script>"
    "</body>"_s;

    HTTPServer server({
        { "/mainframe"_s, { mainframeHTML } },
        { "/subframe"_s, { subframeHTML } }
    }, HTTPServer::Protocol::HttpsProxy);

    RetainPtr navigationDelegate = adoptNS([TestNavigationDelegate new]);
    [navigationDelegate allowAnyTLSCertificate];

    RetainPtr configuration = server.httpsProxyConfiguration();
    enableSiteIsolation(configuration.get());

    RetainPtr simulator = adoptNS([[DragAndDropSimulator alloc] initWithWebViewFrame:NSMakeRect(0, 0, 400, 400) configuration:configuration.get()]);
    RetainPtr webView = [simulator webView];
    [webView setNavigationDelegate:navigationDelegate.get()];

    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://domain1.com/mainframe"]]];
    [navigationDelegate waitForDidFinishNavigation];
    [webView waitForNextPresentationUpdate];

    RetainPtr fileURL = [NSBundle.test_resourcesBundle URLForResource:@"apple" withExtension:@"gif"];
    [simulator writeFiles:@[ fileURL.get() ]];
    [simulator runFrom:CGPointMake(200, 200) to:CGPointMake(200, 200)];

    __block RetainPtr<NSString> dropFileName;
    __block bool done = false;
    [webView evaluateJavaScript:@"window.dropFileName" inFrame:[webView firstChildFrame] completionHandler:^(id result, NSError *error) {
        dropFileName = result;
        done = true;
    }];
    TestWebKitAPI::Util::run(&done);

    EXPECT_WK_STREQ(dropFileName.get(), "apple.gif");
}

TEST(SiteIsolation, SubmitFormWithFileDroppedInCrossOriginSubframe)
{
    static constexpr ASCIILiteral mainframeHTML = "<body style='margin: 0'>"
    "<iframe width='400' height='400' style='border: none;' src='https://domain2.com/subframe'></iframe>"
    "</body>"_s;

    static constexpr ASCIILiteral subframeHTML = "<body style='margin: 0; width: 100%; height: 100vh;'>"
    "<form method='post' enctype='multipart/form-data' action='/upload'><input type='file' name='file'></form>"
    "<script>"
    "    document.addEventListener('dragover', (e) => e.preventDefault());"
    "    document.addEventListener('drop', (e) => {"
    "        e.preventDefault();"
    "        document.querySelector('input').files = e.dataTransfer.files;"
    "        document.forms[0].submit();"
    "    });"
    "</script>"
    "</body>"_s;

    HTTPServer server(HTTPServer::UseCoroutines::Yes, [&](Connection connection) -> ConnectionTask {
        while (true) {
            auto request = co_await connection.awaitableReceiveHTTPRequest();
            auto path = HTTPServer::parsePath(request);
            if (path == "/mainframe"_s || path == "/subframe"_s) {
                auto html = path == "/mainframe"_s ? mainframeHTML : subframeHTML;
                co_await connection.awaitableSend(HTTPResponse({ { "Content-Type"_s, "text/html"_s } }, html).serialize());
                continue;
            }
            if (path == "/upload"_s) {
                auto result = contains(request.span(), "filename=\"apple.gif\""_span) ? "uploaded"_s : "uploaded-without-file"_s;
                auto html = makeString("<script>window.webkit.messageHandlers.testHandler.postMessage('"_s, result, "')</script>"_s);
                co_await connection.awaitableSend(HTTPResponse({ { "Content-Type"_s, "text/html"_s } }, html).serialize());
                continue;
            }
            EXPECT_FALSE(true);
        }
    }, HTTPServer::Protocol::HttpsProxy);

    RetainPtr navigationDelegate = adoptNS([TestNavigationDelegate new]);
    [navigationDelegate allowAnyTLSCertificate];

    RetainPtr configuration = server.httpsProxyConfiguration();
    enableSiteIsolation(configuration.get());

    __block bool uploadReplied = false;
    __block bool uploadHadFile = false;
    RetainPtr messageHandler = adoptNS([TestMessageHandler new]);
    [messageHandler addMessage:@"uploaded" withHandler:^{
        uploadHadFile = true;
        uploadReplied = true;
    }];
    [messageHandler addMessage:@"uploaded-without-file" withHandler:^{
        uploadReplied = true;
    }];
    [[configuration userContentController] addScriptMessageHandler:messageHandler.get() name:@"testHandler"];

    RetainPtr simulator = adoptNS([[DragAndDropSimulator alloc] initWithWebViewFrame:NSMakeRect(0, 0, 400, 400) configuration:configuration.get()]);
    RetainPtr webView = [simulator webView];
    [webView setNavigationDelegate:navigationDelegate.get()];

    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://domain1.com/mainframe"]]];
    [navigationDelegate waitForDidFinishNavigation];
    [webView waitForNextPresentationUpdate];
    pid_t subframePID = [webView firstChildFrame]._processIdentifier;

    [simulator writeFiles:@[ [NSBundle.test_resourcesBundle URLForResource:@"apple" withExtension:@"gif"] ]];
    [simulator runFrom:CGPointMake(200, 200) to:CGPointMake(200, 200)];

    EXPECT_TRUE(Util::runFor(&uploadReplied, 10_s));
    EXPECT_TRUE(uploadHadFile);
    EXPECT_EQ([webView firstChildFrame]._processIdentifier, subframePID);
}

} // namespace TestWebKitAPI
#endif
#if PLATFORM(MAC)
namespace TestWebKitAPI {

NSPoint testColorPickerPopoverLocation(const String& mainPageSource, const String& iframeSource)
{
    HTTPServer server({
        { "/mainframe"_s, { mainPageSource } },
        { "/iframe"_s, { iframeSource } }
    }, HTTPServer::Protocol::HttpsProxy);

    __block bool done = false;
    __block RetainPtr<NSView> popoverPositioningView;

    InstanceMethodSwizzler swizzler {
        NSPopover.class,
        @selector(showRelativeToRect:ofView:preferredEdge:),
        imp_implementationWithBlock(^(id, NSRect, NSView *positioningView, NSRectEdge) {
            popoverPositioningView = positioningView;
            done = true;
        })
    };

    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegate(server, CGRectMake(0, 0, 800, 600));
    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/mainframe"]]];
    EXPECT_WK_STREQ([webView _test_waitForAlert], "loaded");
    [webView waitForNextPresentationUpdate];

    [webView sendClickAtPoint:NSMakePoint(200, 400)];

    Util::run(&done);

    return [popoverPositioningView convertRect:[popoverPositioningView bounds] toView:webView.get()].origin;
}

TEST(SiteIsolation, ColorInputPickerLocationInCrossSiteIframe)
{
    auto mainPageSource =
        "<iframe id=iframe style='margin: 100px; width: 400px; height: 300px;' src='https://webkit.org/iframe' onload='load()'></iframe>"_s
        "<script>function load() { alert('loaded'); }</script>"_s;

    auto iframeSource =
        "<!DOCTYPE html>"_s
        "<input style='margin: 50px; appearance: none; width: 50px; height: 50px;' type='color'>"_s;

    auto pickerLocation = testColorPickerPopoverLocation(mainPageSource, iframeSource);
    EXPECT_EQ(pickerLocation, NSMakePoint(168, 168));
}

TEST(SiteIsolation, ColorInputPickerLocationInScrolledCrossSiteIframe)
{
    auto mainPageSource =
        "<iframe id=iframe style='margin: 100px; width: 400px; height: 300px;' src='https://webkit.org/iframe' onload='load()'></iframe>"_s
        "<script>function load() { alert('loaded'); }</script>"_s;

    auto iframeSource =
        "<!DOCTYPE html>"_s
        "<div style='height: 1000px'></div>"_s
        "<input style='margin: 50px; appearance: none; width: 50px; height: 50px;' type='color'>"_s
        "<div style='height: 1000px'></div>"_s
        "<script>onload = () => window.scroll(0, 1000);</script>"_s;

    auto pickerLocation = testColorPickerPopoverLocation(mainPageSource, iframeSource);
    EXPECT_EQ(pickerLocation, NSMakePoint(168, 168));
}

TEST(SiteIsolation, ColorInputPickerLocationInDelayLoadedCrossSiteIframe)
{
    auto mainPageSource =
        "<div style='height: 1000px'></div>"_s
        "<iframe id=iframe style='margin: 100px; width: 400px; height: 300px;'></iframe>"_s
        "<div style='height: 1000px'></div>"_s
        "<script>"_s
        "  window.scroll(0, 1000);"_s
        "  requestAnimationFrame(() => {"_s
        "    requestAnimationFrame(() => {"_s
        "      requestAnimationFrame(() => {"_s
        "        iframe.onload = () => alert('loaded');"_s
        "        iframe.src = 'https://webkit.org/iframe';"_s
        "      });"_s
        "    });"_s
        "  });"_s
        "</script>"_s;

    auto iframeSource =
        "<!DOCTYPE html>"_s
        "<input style='margin: 50px; appearance: none; width: 50px; height: 50px;' type='color'>"_s;

    auto pickerLocation = testColorPickerPopoverLocation(mainPageSource, iframeSource);
    EXPECT_EQ(pickerLocation, NSMakePoint(168, 168));
}

static CGRect dataListSuggestionsElementRectAfterClicking(HTTPServer& server, NSPoint clickLocation)
{
    __block CGRect dataListSuggestionsElementRect = CGRectNull;
    __block bool didRequestDataListSuggestionsDropdownRect = false;

    InstanceMethodSwizzler dropdownRectSwizzler {
        NSClassFromString(@"WKDataListSuggestionsController"),
        NSSelectorFromString(@"dropdownRectForElementRect:"),
        imp_implementationWithBlock(^NSRect(id, const WebCore::IntRect& elementRect) {
            dataListSuggestionsElementRect = CGRectMake(elementRect.x(), elementRect.y(), elementRect.width(), elementRect.height());
            didRequestDataListSuggestionsDropdownRect = true;
            return NSZeroRect;
        })
    };

    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegate(server, CGRectMake(0, 0, 800, 600));
    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/mainframe"]]];
    EXPECT_WK_STREQ([webView _test_waitForAlert], "loaded");
    [webView waitForNextPresentationUpdate];

    [webView sendClickAtPoint:clickLocation];
    Util::run(&didRequestDataListSuggestionsDropdownRect);

    return dataListSuggestionsElementRect;
}

TEST(SiteIsolation, DataListSuggestionsElementRectInCrossOriginIframe)
{
    HTTPServer server({
        { "/mainframe"_s, { "<body style='margin: 0'>"
            "<iframe style='display: block; margin: 100px; width: 400px; height: 300px; border: none;' src='https://domain2.com/iframe'></iframe>"
            "</body>"_s } },
        { "/iframe"_s, { "<!DOCTYPE html>"
            "<body style='margin: 0' onload='alert(\"loaded\")'>"
            "<input list='fruits' style='display: block; margin: 50px; width: 100px; height: 50px; border: none; padding: 0;'>"
            "<datalist id='fruits'>"
            "<option>Apple</option>"
            "<option>Orange</option>"
            "</datalist>"
            "</body>"_s } }
    }, HTTPServer::Protocol::HttpsProxy);

    auto elementRect = dataListSuggestionsElementRectAfterClicking(server, NSMakePoint(200, 425));
    EXPECT_EQ(elementRect, CGRectMake(150, 150, 100, 50));
}

TEST(SiteIsolation, DataListSuggestionsElementRectInNestedCrossOriginIframes)
{
    HTTPServer server({
        { "/mainframe"_s, { "<body style='margin: 0'>"
            "<iframe style='display: block; margin: 100px; width: 400px; height: 300px; border: none;' src='https://domain2.com/middle'></iframe>"
            "</body>"_s } },
        { "/middle"_s, { "<!DOCTYPE html>"
            "<body style='margin: 0'>"
            "<iframe style='display: block; margin: 50px; width: 200px; height: 150px; border: none;' src='https://domain3.com/inner'></iframe>"
            "</body>"_s } },
        { "/inner"_s, { "<!DOCTYPE html>"
            "<body style='margin: 0' onload='alert(\"loaded\")'>"
            "<input list='fruits' style='display: block; margin: 25px; width: 100px; height: 50px; border: none; padding: 0;'>"
            "<datalist id='fruits'>"
            "<option>Apple</option>"
            "<option>Orange</option>"
            "</datalist>"
            "</body>"_s } }
    }, HTTPServer::Protocol::HttpsProxy);

    // Two nested frame offsets: 100 + 50 + 25.
    auto elementRect = dataListSuggestionsElementRectAfterClicking(server, NSMakePoint(225, 400));
    EXPECT_EQ(elementRect, CGRectMake(175, 175, 100, 50));
}

TEST(SiteIsolation, SelectElementPopupAfterFocusChangesDuringTracking)
{
    auto mainframeHTML = "<body style='margin:0'>"
        "<select id='sel' style='width:200px;height:30px;'>"
        "<option value='a'>Alpha</option>"
        "<option value='b'>Bravo</option>"
        "<option value='c'>Charlie</option>"
        "</select>"
        "<iframe id='iframe' style='display:block;width:100%;height:500px;border:none;' src='https://domain2.com/subframe'></iframe>"
        "</body>"_s;
    auto subframeHTML = "<body style='margin:0'><script>alert('iframe loaded');</script></body>"_s;

    HTTPServer server({
        { "/mainframe"_s, { mainframeHTML } },
        { "/subframe"_s, { subframeHTML } }
    }, HTTPServer::Protocol::HttpsProxy);
    RetainPtr configuration = server.httpsProxyConfiguration();
    setFeatureEnabled(configuration.get(), @"SelectShowPickerEnabled", true);
    auto [webViewBinding, navigationDelegate] = siteIsolatedViewAndDelegate(configuration, CGRectMake(0, 0, 800, 600));
    RetainPtr webView = webViewBinding;

    // Replace AppKit's modal popUpMenu: tracking with a synchronous poke at the
    // backing NSPopUpButtonCell. WebPopupMenuProxyMac::showPopupMenu reads
    // [m_popup indexOfSelectedItem] after this returns to compute the
    // value-change IPC payload. The cell is normally the NSMenu's delegate;
    // fall back to a menu item's target in case AppKit's wiring changes.
    RetainPtr menuProto = adoptNS([NSMenu new]);
    InstanceMethodSwizzler popUpSwizzler {
        [[menuProto _menuImpl] class],
        NSSelectorFromString(@"popUpMenu:atLocation:width:forView:withSelectedItem:withFont:withFlags:withOptions:"),
        imp_implementationWithBlock(^(id, NSMenu *menu, NSPoint, CGFloat, NSView *, NSInteger, NSFont *, NSUInteger, NSDictionary *) {
            id delegate = [menu delegate];
            NSPopUpButtonCell *popupCell = [delegate isKindOfClass:[NSPopUpButtonCell class]] ? (NSPopUpButtonCell *)delegate : nil;
            if (!popupCell) {
                for (NSMenuItem *item in [menu itemArray]) {
                    if ([item.target isKindOfClass:[NSPopUpButtonCell class]]) {
                        popupCell = (NSPopUpButtonCell *)item.target;
                        break;
                    }
                }
            }
            [popupCell selectItemAtIndex:2];
        })
    };

    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://domain1.com/mainframe"]]];
    EXPECT_WK_STREQ("iframe loaded", [webView _test_waitForAlert]);

    // Park focus in the remote iframe so that focusedOrMainFrame() resolves to
    // the iframe's process when valueChangedForPopupMenu fires — that's the
    // bug condition under the old code.
    [webView evaluateJavaScript:@"document.getElementById('iframe').focus()" completionHandler:nil];
    while ([webView mainFrame].info._isFocused || ![webView firstChildFrame]._isFocused)
        Util::spinRunLoop();

    // showPicker() opens the popup without focusing the <select>, so focus
    // remains in the iframe through to the IPC.
    [webView objectByEvaluatingJavaScriptWithUserGesture:@"document.getElementById('sel').showPicker()"];

    EXPECT_TRUE(Util::waitFor([&] {
        return [[webView objectByEvaluatingJavaScript:@"document.getElementById('sel').value"] isEqualToString:@"c"];
    }));
}

// In every test below, the <select> ends up at (150, 150) with size 100x30 in main frame view coordinates.
static NSRect selectPopupMenuRectInCrossSiteIframe(ASCIILiteral mainframeHTML, ASCIILiteral subframeHTML, int mainFrameScrollY = 0, int subframeScrollY = 0)
{
    HTTPServer server({
        { "/mainframe"_s, { mainframeHTML } },
        { "/subframe"_s, { subframeHTML } }
    }, HTTPServer::Protocol::HttpsProxy);

    auto [webViewBinding, navigationDelegate] = siteIsolatedViewAndDelegate(server, CGRectMake(0, 0, 800, 600));
    RetainPtr webView = webViewBinding;

    // WebPopupMenuProxyMac anchors the menu to a temporary subview of the web view whose frame is the rect
    // it received from the web process. Record that rect instead of running AppKit's modal menu tracking.
    __block bool done = false;
    __block NSRect popupRect = NSZeroRect;
    RetainPtr menuProto = adoptNS([NSMenu new]);
    InstanceMethodSwizzler popUpSwizzler {
        [[menuProto _menuImpl] class],
        NSSelectorFromString(@"popUpMenu:atLocation:width:forView:withSelectedItem:withFont:withFlags:withOptions:"),
        imp_implementationWithBlock(^(id, NSMenu *, NSPoint, CGFloat, NSView *view, NSInteger, NSFont *, NSUInteger, NSDictionary *) {
            popupRect = view.frame;
            done = true;
        })
    };

    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://domain1.com/mainframe"]]];
    [navigationDelegate waitForDidFinishNavigation];

    if (mainFrameScrollY)
        scrollFrameAndWait(webView.get(), nil, mainFrameScrollY);
    if (subframeScrollY)
        scrollFrameAndWait(webView.get(), [webView firstChildFrame], subframeScrollY);
    [webView waitForNextPresentationUpdate];

    // Click the center of the <select>. Window coordinates have a bottom-left origin.
    [webView sendClickAtPoint:NSMakePoint(200, 600 - 165)];
    Util::run(&done);

    return popupRect;
}

static constexpr ASCIILiteral selectPopupMenuMainframeHTML =
    "<body style='margin: 0'>"
    "<iframe style='display: block; margin: 100px; width: 400px; height: 300px; border: none;' src='https://domain2.com/subframe'></iframe>"
    "</body>"_s;

static constexpr ASCIILiteral selectPopupMenuTallMainframeHTML =
    "<body style='margin: 0; height: 2000px'>"
    "<iframe style='display: block; margin-left: 100px; margin-top: 500px; width: 400px; height: 300px; border: none;' src='https://domain2.com/subframe'></iframe>"
    "</body>"_s;

static constexpr ASCIILiteral selectPopupMenuSubframeHTML =
    "<body style='margin: 0'>"
    "<select style='appearance: none; position: absolute; left: 50px; top: 50px; width: 100px; height: 30px; margin: 0; padding: 0; border: none; box-sizing: border-box;'>"
    "<option>Alpha</option>"
    "<option>Bravo</option>"
    "</select>"
    "</body>"_s;

static constexpr ASCIILiteral selectPopupMenuTallSubframeHTML =
    "<body style='margin: 0; height: 2000px'>"
    "<select style='appearance: none; position: absolute; left: 50px; top: 550px; width: 100px; height: 30px; margin: 0; padding: 0; border: none; box-sizing: border-box;'>"
    "<option>Alpha</option>"
    "<option>Bravo</option>"
    "</select>"
    "</body>"_s;

TEST(SiteIsolation, SelectPopupMenuLocationInCrossSiteIframe)
{
    auto rect = selectPopupMenuRectInCrossSiteIframe(selectPopupMenuMainframeHTML, selectPopupMenuSubframeHTML);
    EXPECT_EQ(rect, NSMakeRect(150, 150, 100, 30));
}

TEST(SiteIsolation, SelectPopupMenuLocationInScrolledCrossSiteIframe)
{
    auto rect = selectPopupMenuRectInCrossSiteIframe(selectPopupMenuMainframeHTML, selectPopupMenuTallSubframeHTML, 0, 500);
    EXPECT_EQ(rect, NSMakeRect(150, 150, 100, 30));
}

TEST(SiteIsolation, SelectPopupMenuLocationInCrossSiteIframeWithScrolledMainFrame)
{
    auto rect = selectPopupMenuRectInCrossSiteIframe(selectPopupMenuTallMainframeHTML, selectPopupMenuSubframeHTML, 400, 0);
    EXPECT_EQ(rect, NSMakeRect(150, 150, 100, 30));
}

TEST(SiteIsolation, SelectPopupMenuLocationInScrolledCrossSiteIframeWithScrolledMainFrame)
{
    auto rect = selectPopupMenuRectInCrossSiteIframe(selectPopupMenuTallMainframeHTML, selectPopupMenuTallSubframeHTML, 400, 500);
    EXPECT_EQ(rect, NSMakeRect(150, 150, 100, 30));
}

const ASCIILiteral contextMenuLocationTestMainPage =
    "<body style='margin: 0'>"_s
    "  <iframe style='margin: 100px; width: 300px; height: 300px;' src='https://webkit.org/iframe'></iframe>"_s
    "</body>"_s;

const ASCIILiteral contextMenuLocationTestScrolledMainPage =
    "<body style='margin: 0'>"_s
    "  <div style='height: 1000px'></div>"_s
    "  <iframe style='margin: 100px; width: 300px; height: 300px;' src='https://webkit.org/iframe'></iframe>"_s
    "  <div style='height: 1000px'></div>"_s
    "</body>"_s;

const ASCIILiteral contextMenuLocationTestIframePage =
    "<p style='font-size: 100px'>Iframe</p>"_s
    "<script>onload = alert('loaded');</script>"_s;

const ASCIILiteral contextMenuLocationTestScrolledIframePage =
    "<div style='height: 1000px'></div>"_s
    "<p style='font-size: 100px'>Iframe</p>"_s
    "<div style='height: 1000px'></div>"_s
    "<script>onload = alert('loaded');</script>"_s;

static void testContextMenuLocationInCrossSiteIframe(ASCIILiteral mainframeHTML, ASCIILiteral iframeHTML, int mainFrameScrollY = 0, int iframeScrollY = 0)
{
    // Invariant: subframe is at (100, 100) of the main frame, with size (300, 300)
    HTTPServer server({
        { "/mainframe"_s, { mainframeHTML } },
        { "/iframe"_s, { iframeHTML } }
    }, HTTPServer::Protocol::HttpsProxy);

    auto [webViewBinding, navigationDelegate] = siteIsolatedViewAndDelegate(server, CGRectMake(0, 0, 800, 600));
    RetainPtr webView = webViewBinding;

    __block bool done = false;
    __block NSPoint contextMenuActualLocation = NSZeroPoint;
    InstanceMethodSwizzler popUpSwizzler {
        NSMenu.class,
        NSSelectorFromString(@"_popUpContextMenu:withEvent:forView:"),
        imp_implementationWithBlock(^(id, NSMenu *, NSEvent *event, NSView *) {
            contextMenuActualLocation = [event locationInWindow];
            done = true;
        })
    };

    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://domain1.com/mainframe"]]];
    EXPECT_WK_STREQ("loaded", [webView _test_waitForAlert]);

    if (mainFrameScrollY)
        scrollFrameAndWait(webView, nil, mainFrameScrollY);
    if (iframeScrollY)
        scrollFrameAndWait(webView, [webView firstChildFrame], iframeScrollY);
    [webView waitForNextPresentationUpdate];

    // Right click on point (200, 200) in the main frame's view (Y flipped for window coordinate)
    // This should be the "Iframe" text inside the iframe.
    auto contextMenuExpectedLocation = NSMakePoint(200, 600 - 200);
    [webView rightClickAtPoint:contextMenuExpectedLocation];
    Util::run(&done);

    // Context menu should be shown where the right click is.
    EXPECT_EQ(contextMenuActualLocation, contextMenuExpectedLocation);
}

TEST(SiteIsolation, ContextMenuLocationInCrossSiteIframe)
{
    testContextMenuLocationInCrossSiteIframe(contextMenuLocationTestMainPage, contextMenuLocationTestIframePage);
}

TEST(SiteIsolation, ContextMenuLocationInScrolledCrossSiteIframe)
{
    testContextMenuLocationInCrossSiteIframe(contextMenuLocationTestMainPage, contextMenuLocationTestScrolledIframePage, 0, 1000);
}

TEST(SiteIsolation, ContextMenuLocationInCrossSiteIframeWithScrolledMainPage)
{
    testContextMenuLocationInCrossSiteIframe(contextMenuLocationTestScrolledMainPage, contextMenuLocationTestIframePage, 1000, 0);
}

TEST(SiteIsolation, ContextMenuLocationInScrolledCrossSiteIframeWithScrolledMainPage)
{
    testContextMenuLocationInCrossSiteIframe(contextMenuLocationTestScrolledMainPage, contextMenuLocationTestScrolledIframePage, 1000, 1000);
}

} // namespace TestWebKitAPI
#endif
#if PLATFORM(IOS_FAMILY)
namespace TestWebKitAPI {

TEST(SiteIsolation, SelectMultiplePickerLocationInCrossOriginIframe)
{
    HTTPServer server({
        { "/mainframe"_s, { "<body style='margin: 0'><iframe style='margin: 100px; width: 400px; height: 300px; border: none;' src='https://webkit.org/iframe'></iframe></body>"_s } },
        { "/iframe"_s, { "<!DOCTYPE html><body style='margin: 0'><select multiple style='margin: 50px; width: 100px; height: 50px; appearance: none; border: none; padding: 0;'><option>A</option><option>B</option></select></body>"_s } }
    }, HTTPServer::Protocol::HttpsProxy);

    __block bool pickerPresented = false;

    InstanceMethodSwizzler swizzler {
        UIViewController.class,
        @selector(presentViewController:animated:completion:),
        imp_implementationWithBlock(^(UIViewController *, UIViewController *, BOOL, id) {
            pickerPresented = true;
        })
    };

    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegate(server, CGRectMake(0, 0, 800, 600));

    RetainPtr hostViewController = adoptNS([[UIViewController alloc] init]);
    [[webView window] setRootViewController:hostViewController.get()];
    [[hostViewController view] addSubview:webView.get()];

    RetainPtr inputDelegate = adoptNS([[TestInputDelegate alloc] init]);
    [inputDelegate setFocusStartsInputSessionPolicyHandler:[](WKWebView *, id<_WKFocusedElementInfo>) {
        return _WKFocusStartsInputSessionPolicyAllow;
    }];
    [webView _setInputDelegate:inputDelegate.get()];

    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/mainframe"]]];
    [navigationDelegate waitForDidFinishNavigation];
    [webView waitForNextPresentationUpdate];

    [webView focusInWindow];
    [webView evaluateJavaScript:@"document.querySelector('select').focus()" inFrame:[webView firstChildFrame] completionHandler:nil];

    Util::run(&pickerPresented);

    // The select element is at (50, 50) in iframe coordinates with size (100, 50).
    // The iframe is at (100, 100) in main frame coordinates (margin: 100px, border: none).
    // After conversion, the focused element's interaction rect should be (150, 150, 100, 50) in main frame coordinates.
    EXPECT_EQ([webView _focusedElementInteractionRect], CGRectMake(150, 150, 100, 50));
}

} // namespace TestWebKitAPI

@interface SiteIsolationInputSessionWebView : TestWKWebView
@property (nonatomic, readonly) BOOL hasActiveInputSession;
@end

@implementation SiteIsolationInputSessionWebView {
    BOOL _hasActiveInputSession;
}

- (BOOL)hasActiveInputSession
{
    return _hasActiveInputSession;
}

- (void)didStartFormControlInteraction
{
    _hasActiveInputSession = YES;
    [super didStartFormControlInteraction];
}

- (void)didEndFormControlInteraction
{
    _hasActiveInputSession = NO;
    [super didEndFormControlInteraction];
}

@end

namespace TestWebKitAPI {

TEST(SiteIsolation, FocusingMainFrameFieldKeepsFocusAfterCrossOriginIframeField)
{
    HTTPServer server({
        { "/mainframe"_s, { "<body style='margin: 0'><input id='mainInput'><iframe id='iframe' style='display: block; width: 300px; height: 200px; border: none;' src='https://webkit.org/iframe'></iframe></body>"_s } },
        { "/iframe"_s, { "<!DOCTYPE html><body style='margin: 0'><input id='iframeInput'></body>"_s } }
    }, HTTPServer::Protocol::HttpsProxy);

    RetainPtr configuration = server.httpsProxyConfiguration();
    enableSiteIsolation(configuration.get());

    RetainPtr navigationDelegate = adoptNS([TestNavigationDelegate new]);
    [navigationDelegate allowAnyTLSCertificate];
    RetainPtr webView = adoptNS([[SiteIsolationInputSessionWebView alloc] initWithFrame:CGRectMake(0, 0, 800, 600) configuration:configuration.get() addToWindow:YES]);
    webView.get().navigationDelegate = navigationDelegate.get();

    RetainPtr inputDelegate = adoptNS([[TestInputDelegate alloc] init]);
    [inputDelegate setFocusStartsInputSessionPolicyHandler:[](WKWebView *, id<_WKFocusedElementInfo>) {
        return _WKFocusStartsInputSessionPolicyAllow;
    }];
    [webView _setInputDelegate:inputDelegate.get()];

    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/mainframe"]]];
    [navigationDelegate waitForDidFinishNavigation];
    [webView waitForNextPresentationUpdate];
    [webView focusInWindow];

    RetainPtr childFrame = [webView firstChildFrame];

    // Focus the text field in the cross-origin iframe and wait (via the didStartFormControlInteraction
    // hook) for its input session to begin. A cross-origin frame needs a user gesture to take focus, so
    // this can't use -evaluateJavaScriptAndWaitForInputSessionToChange, which evaluates without one.
    [webView objectByEvaluatingJavaScriptWithUserGesture:@"document.getElementById('iframeInput').focus()" inFrame:childFrame.get()];
    while (![webView hasActiveInputSession])
        Util::spinRunLoop();

    // Focus the text field in the main frame.
    [webView objectByEvaluatingJavaScriptWithUserGesture:@"document.getElementById('mainInput').focus()"];

    // Once the main frame takes focus, the subframe process blurs its now-defocused field and sends an
    // ElementDidBlur that can arrive afterwards. Round-trip through the subframe process so that blur has
    // been delivered to and processed by the UI process (messages from a process are ordered) before we
    // assert. The main frame's input session must remain active -- previously the stale blur cleared it.
    [webView objectByEvaluatingJavaScript:@"0" inFrame:childFrame.get()];
    [webView waitForNextPresentationUpdate];

    EXPECT_TRUE([webView hasActiveInputSession]);
}

TEST(SiteIsolation, RefocusingCrossOriginIframeFieldStartsInputSessionAgain)
{
    HTTPServer server({
        { "/mainframe"_s, { "<body style='margin: 0'><input id='mainInput' placeholder='main'><iframe id='iframe' style='display: block; width: 300px; height: 200px; border: none;' src='https://webkit.org/iframe'></iframe></body>"_s } },
        { "/iframe"_s, { "<!DOCTYPE html><body style='margin: 0'><input id='iframeInput' placeholder='iframe'></body>"_s } }
    }, HTTPServer::Protocol::HttpsProxy);

    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegate(server, CGRectMake(0, 0, 800, 600));

    RetainPtr focusedElements = adoptNS([NSMutableArray new]);
    RetainPtr inputSessionElements = adoptNS([NSMutableArray new]);

    RetainPtr inputDelegate = adoptNS([[TestInputDelegate alloc] init]);
    [inputDelegate setFocusStartsInputSessionPolicyHandler:[&](WKWebView *, id<_WKFocusedElementInfo> info) {
        [focusedElements addObject:info.placeholder];
        // Disallowing an input session for the main frame's field is essential to reproducing the bug:
        // -_elementDidFocus bails before storing the new focused element information, so the UI process
        // keeps the iframe field's information. Refocusing the iframe field then looks like a refocus of
        // the element that is already focused and is dropped. Allowing an input session here would
        // overwrite that information, and the refocus would start a new session even without the fix.
        return [info.placeholder isEqualToString:@"main"] ? _WKFocusStartsInputSessionPolicyDisallow : _WKFocusStartsInputSessionPolicyAllow;
    }];
    [inputDelegate setWillStartInputSessionHandler:[&](WKWebView *, id<_WKFormInputSession>) {
        [inputSessionElements addObject:[focusedElements lastObject]];
    }];
    [webView _setInputDelegate:inputDelegate.get()];

    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/mainframe"]]];
    [navigationDelegate waitForDidFinishNavigation];
    [webView waitForNextPresentationUpdate];
    [webView focusInWindow];

    RetainPtr childFrame = [webView firstChildFrame];

    [webView objectByEvaluatingJavaScriptWithUserGesture:@"document.getElementById('iframeInput').focus()" inFrame:childFrame.get()];
    EXPECT_TRUE(Util::waitFor([&] {
        return [inputSessionElements count] > 0;
    }));

    auto focusCountBeforeMainFrameFocus = [focusedElements count];
    [webView objectByEvaluatingJavaScriptWithUserGesture:@"document.getElementById('mainInput').focus()"];
    EXPECT_TRUE(Util::waitFor([&] { return [focusedElements count] > focusCountBeforeMainFrameFocus; }));

    EXPECT_TRUE(Util::waitFor([&] {
        return ![[webView stringByEvaluatingJavaScript:@"document.activeElement.id" inFrame:childFrame.get()] isEqualToString:@"iframeInput"];
    }));

    auto focusCountBeforeRefocus = [focusedElements count];
    [webView objectByEvaluatingJavaScriptWithUserGesture:@"document.getElementById('iframeInput').focus()" inFrame:childFrame.get()];
    EXPECT_TRUE(Util::waitFor([&] { return [focusedElements count] > focusCountBeforeRefocus; }));
    [webView waitForNextPresentationUpdate];

    EXPECT_WK_STREQ("iframe,main,iframe", [focusedElements componentsJoinedByString:@","]);
    EXPECT_WK_STREQ("iframe,iframe", [inputSessionElements componentsJoinedByString:@","]);
}

static void testZoomToRevealFocusedElementRect(unsigned mainFrameScrollY, unsigned subframeScrollY)
{
    // The iframe and the input are offset by the scroll amounts so that they appear at the same place in the view after scrolling.
    auto mainframeHTML = makeString("<body style='margin: 0; height: 3000px;'><iframe style='position: absolute; top: "_s, 100 + mainFrameScrollY, "px; left: 100px; width: 400px; height: 300px; border: none;' src='https://webkit.org/iframe'></iframe></body>"_s);
    auto subframeHTML = makeString("<!DOCTYPE html><body style='margin: 0; height: 3000px;'>"
        "<input id='input' value='hello world' style='position: absolute; top: "_s, 50 + subframeScrollY, "px; left: 50px; width: 200px; height: 20px; border: none; padding: 0;'>"
        "</body>"_s);

    HTTPServer server({
        { "/mainframe"_s, { mainframeHTML } },
        { "/iframe"_s, { subframeHTML } }
    }, HTTPServer::Protocol::HttpsProxy);

    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegate(server, CGRectMake(0, 0, 800, 600));

    // Allow an input session to begin when the input inside the subframe is focused.
    bool didStartInputSession = false;
    RetainPtr inputDelegate = adoptNS([[TestInputDelegate alloc] init]);
    [inputDelegate setFocusStartsInputSessionPolicyHandler:[&](WKWebView *, id<_WKFocusedElementInfo>) {
        didStartInputSession = true;
        return _WKFocusStartsInputSessionPolicyAllow;
    }];
    [webView _setInputDelegate:inputDelegate.get()];

    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/mainframe"]]];
    [navigationDelegate waitForDidFinishNavigation];
    [webView objectByEvaluatingJavaScript:[NSString stringWithFormat:@"scrollTo(0, %u); true", mainFrameScrollY]];
    [webView objectByEvaluatingJavaScript:[NSString stringWithFormat:@"scrollTo(0, %u); true", subframeScrollY] inFrame:[webView firstChildFrame]];
    [webView waitForNextPresentationUpdate];
    [webView focusInWindow];

    // Focus and select the input inside the cross-origin iframe with a user gesture (Element::focus() is a
    // no-op for cross-origin non-main-frame iframes without one), then wait until the input session has
    // started and the UI process tracks the subframe as the focused frame.
    RetainPtr childFrame = [webView firstChildFrame];
    [webView objectByEvaluatingJavaScriptWithUserGesture:@"input.focus(); input.select()" inFrame:childFrame.get()];
    Util::run(&didStartInputSession);
    while (![childFrame _isFocused]) {
        Util::spinRunLoop();
        childFrame = [webView firstChildFrame];
    }

    // The input is at (50, 50) in the iframe's view, and the iframe is at (100, 100) in the main frame's
    // view, so the interaction rect is at (150, 150) plus the main frame's scroll offset in main-frame
    // document coordinates. The subframe's scroll offset must only be applied once.
    EXPECT_EQ([webView _focusedElementInteractionRect], CGRectMake(150, 150 + mainFrameScrollY, 200, 20));

    // -[WKContentView _zoomToRevealFocusedElement] reveals the selection's bounding rect intersected with
    // the focused element's interaction rect. Both are in main-frame coordinates, so the reveal rect lands
    // on the input rather than near the page origin, and stays within the interaction rect the zoom is
    // anchored to.
    CGRect revealRect = CGRectZero;
    EXPECT_TRUE(Util::waitFor([&] {
        revealRect = [webView _rectToRevealWhenZoomingToFocusedElementForTesting];
        return !CGRectIsEmpty(revealRect);
    }));

    EXPECT_GE(CGRectGetMinX(revealRect), 150);
    EXPECT_GE(CGRectGetMinY(revealRect), 150 + mainFrameScrollY);
    EXPECT_TRUE(CGRectContainsRect([webView _focusedElementInteractionRect], revealRect));
}

TEST(SiteIsolation, ZoomToRevealFocusedElementRect)
{
    testZoomToRevealFocusedElementRect(0, 0);
    testZoomToRevealFocusedElementRect(500, 0);
    testZoomToRevealFocusedElementRect(0, 500);
    testZoomToRevealFocusedElementRect(500, 500);
}

} // namespace TestWebKitAPI

#if HAVE(UICONTEXTMENU_LOCATION)
namespace TestWebKitAPI {

// UIKit anchors the menu to a hidden control whose frame is the anchor rect.
static CGRect presentedMenuAnchorRect = CGRectNull;

static CGRect menuAnchorRectAfterOpeningFilePicker(TestWKWebView *webView, NSString *script, WKFrameInfo *frame)
{
    // Wait for the frame to commit the document containing the input.
    while (![[webView objectByEvaluatingJavaScript:@"!!document.querySelector('input')" inFrame:frame] boolValue])
        Util::spinRunLoop();

    InstanceMethodSwizzler menuPresentationSwizzler { UIContextMenuInteraction.class, @selector(_presentMenuAtLocation:), imp_implementationWithBlock(^(UIContextMenuInteraction *interaction, CGPoint) {
        presentedMenuAnchorRect = interaction.view.frame;
    }) };

    presentedMenuAnchorRect = CGRectNull;
    [webView objectByEvaluatingJavaScriptWithUserGesture:script inFrame:frame];
    EXPECT_TRUE(Util::waitFor([&] {
        return !CGRectIsNull(presentedMenuAnchorRect);
    }));

    [webView _dismissFilePicker];
    return presentedMenuAnchorRect;
}

TEST(SiteIsolation, FileUploadPanelAnchorRectInCrossOriginIframe)
{
    HTTPServer server({
        { "/mainframe"_s, { "<body style='margin: 0'><iframe style='display: block; margin: 100px; width: 400px; height: 300px; border: none;' src='https://domain2.com/iframe'></iframe></body>"_s } },
        { "/iframe"_s, { "<!DOCTYPE html><body style='margin: 0'><input type='file' style='display: block; margin: 50px; width: 100px; height: 50px; border: none; padding: 0;'></body>"_s } }
    }, HTTPServer::Protocol::HttpsProxy);

    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegate(server, CGRectMake(0, 0, 800, 600));

    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/mainframe"]]];
    [navigationDelegate waitForDidFinishNavigation];
    [webView waitForNextPresentationUpdate];

    checkFrameTreesInProcesses(webView.get(), {
        { "https://example.com"_s,
            { { RemoteFrame } }
        }, { RemoteFrame,
            { { "https://domain2.com"_s } }
        },
    });

    // The input is at (50, 50) in the iframe, which is at (100, 100) in the main frame.
    EXPECT_EQ(menuAnchorRectAfterOpeningFilePicker(webView.get(), @"document.querySelector('input').showPicker()", [webView firstChildFrame]), CGRectMake(150, 150, 100, 50));
}

TEST(SiteIsolation, FileUploadPanelAnchorRectInNestedCrossOriginIframes)
{
    HTTPServer server({
        { "/mainframe"_s, { "<body style='margin: 0'><iframe style='display: block; margin: 100px; width: 400px; height: 300px; border: none;' src='https://domain2.com/middle'></iframe></body>"_s } },
        { "/middle"_s, { "<!DOCTYPE html><body style='margin: 0'><iframe style='display: block; margin: 50px; width: 200px; height: 150px; border: none;' src='https://domain3.com/inner'></iframe></body>"_s } },
        { "/inner"_s, { "<!DOCTYPE html><body style='margin: 0'><input type='file' style='display: block; margin: 25px; width: 100px; height: 50px; border: none; padding: 0;'></body>"_s } }
    }, HTTPServer::Protocol::HttpsProxy);

    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegate(server, CGRectMake(0, 0, 800, 600));

    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/mainframe"]]];
    [navigationDelegate waitForDidFinishNavigation];
    [webView waitForNextPresentationUpdate];

    while (![webView mainFrame].childFrames.firstObject.childFrames.firstObject)
        Util::spinRunLoop();

    // Two nested frame offsets: 100 + 50 + 25.
    EXPECT_EQ(menuAnchorRectAfterOpeningFilePicker(webView.get(), @"document.querySelector('input').showPicker()", [webView mainFrame].childFrames.firstObject.childFrames.firstObject.info), CGRectMake(175, 175, 100, 50));
}

TEST(SiteIsolation, FileUploadPanelAnchorRectWithScrolledMainFrame)
{
    HTTPServer server({
        { "/mainframe"_s, { "<body style='margin: 0; height: 2000px'><iframe style='display: block; margin-left: 100px; margin-top: 500px; width: 400px; height: 300px; border: none;' src='https://domain2.com/iframe'></iframe></body>"_s } },
        { "/iframe"_s, { "<!DOCTYPE html><body style='margin: 0'><input type='file' style='display: block; margin: 50px; width: 100px; height: 50px; border: none; padding: 0;'></body>"_s } }
    }, HTTPServer::Protocol::HttpsProxy);

    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegate(server, CGRectMake(0, 0, 800, 600));

    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/mainframe"]]];
    [navigationDelegate waitForDidFinishNavigation];
    [webView waitForNextPresentationUpdate];

    [webView objectByEvaluatingJavaScript:@"window.scrollTo(0, 400)"];
    while ([[webView objectByEvaluatingJavaScript:@"window.scrollY"] intValue] != 400)
        Util::spinRunLoop();

    // The main frame's scroll offset must not shift the anchor.
    EXPECT_EQ(menuAnchorRectAfterOpeningFilePicker(webView.get(), @"document.querySelector('input').showPicker()", [webView firstChildFrame]), CGRectMake(150, 550, 100, 50));
}

TEST(SiteIsolation, FileUploadPanelAnchorRectInMainFrameIsNotOffset)
{
    HTTPServer server({
        { "/mainframe"_s, { "<body style='margin: 0'><input type='file' style='display: block; margin: 60px; width: 100px; height: 50px; border: none; padding: 0;'></body>"_s } }
    }, HTTPServer::Protocol::HttpsProxy);

    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegate(server, CGRectMake(0, 0, 800, 600));

    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/mainframe"]]];
    [navigationDelegate waitForDidFinishNavigation];
    [webView waitForNextPresentationUpdate];

    // A spurious conversion would move the anchor off the element.
    EXPECT_EQ(menuAnchorRectAfterOpeningFilePicker(webView.get(), @"document.querySelector('input').showPicker()", nil), CGRectMake(60, 60, 100, 50));
}

TEST(SiteIsolation, FileUploadPanelAnchorRectForHiddenInputInCrossOriginIframe)
{
    HTTPServer server({
        { "/mainframe"_s, { "<body style='margin: 0'><iframe style='display: block; margin: 100px; width: 400px; height: 300px; border: none;' src='https://domain2.com/iframe'></iframe></body>"_s } },
        { "/iframe"_s, { "<!DOCTYPE html><body style='margin: 0'><input type='file' style='display: none'></body>"_s } }
    }, HTTPServer::Protocol::HttpsProxy);

    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegate(server, CGRectMake(0, 0, 800, 600));

    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/mainframe"]]];
    [navigationDelegate waitForDidFinishNavigation];
    [webView waitForNextPresentationUpdate];

    // No box, so the menu opens anchored to nothing rather than being cancelled.
    CGRect anchorRect = menuAnchorRectAfterOpeningFilePicker(webView.get(), @"document.querySelector('input').click()", [webView firstChildFrame]);
    EXPECT_FALSE(CGRectIsNull(anchorRect));
    EXPECT_TRUE(CGRectIsEmpty(anchorRect));
}

} // namespace TestWebKitAPI
#endif

namespace TestWebKitAPI {

TEST(SiteIsolation, PositionInformationForImageInCrossOriginIframe)
{
    HTTPServer server({
        { "/mainframe"_s, { "<body style='margin: 0'><iframe style='display: block; margin: 100px; width: 400px; height: 300px; border: none;' src='https://webkit.org/iframe'></iframe></body>"_s } },
        { "/iframe"_s, { "<!DOCTYPE html><body style='margin: 0'><img style='display: block; margin: 50px; width: 100px; height: 100px;' src='https://webkit.org/image.png'></body>"_s } },
        { "/image.png"_s, { [NSData dataWithContentsOfURL:[NSBundle.test_resourcesBundle URLForResource:@"large-red-square" withExtension:@"png"]] } }
    }, HTTPServer::Protocol::HttpsProxy);

    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegate(server, CGRectMake(0, 0, 800, 600));
    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/mainframe"]]];
    [navigationDelegate waitForDidFinishNavigation];
    [webView waitForNextPresentationUpdate];

    __block RetainPtr<_WKActivatedElementInfo> elementInfo;
    __block bool done = false;
    [webView _requestActivatedElementAtPosition:CGPointMake(200, 200) completionBlock:^(_WKActivatedElementInfo *info) {
        elementInfo = info;
        done = true;
    }];
    Util::run(&done);

    EXPECT_EQ(_WKActivatedElementTypeImage, [elementInfo type]);
    EXPECT_WK_STREQ(@"https://webkit.org/image.png", [elementInfo imageURL].absoluteString);

    CGRect bounds = [elementInfo boundingRect];
    EXPECT_NEAR(150, bounds.origin.x, 1);
    EXPECT_NEAR(150, bounds.origin.y, 1);
    EXPECT_NEAR(100, bounds.size.width, 1);
    EXPECT_NEAR(100, bounds.size.height, 1);
}

TEST(SiteIsolation, SynchronousPositionInformationForTextInCrossOriginIframe)
{
    HTTPServer server({
        { "/mainframe"_s, { "<body style='margin: 0'><iframe style='display: block; margin: 100px; width: 400px; height: 200px; border: none;' src='https://webkit.org/iframe'></iframe></body>"_s } },
        { "/iframe"_s, { "<!DOCTYPE html><body style='margin: 0; font: 50px/60px monospace'>Hello world</body>"_s } }
    }, HTTPServer::Protocol::HttpsProxy);

    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegate(server, CGRectMake(0, 0, 800, 600));
    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/mainframe"]]];
    [navigationDelegate waitForDidFinishNavigation];
    [webView waitForNextPresentationUpdate];

    EXPECT_TRUE([[webView wkContentView] hasSelectablePositionAtPoint:CGPointMake(140, 130)]);
}

TEST(SiteIsolation, ClearGeolocationWatchInCrossOriginIframe)
{
    HTTPServer server({
        { "/mainframe"_s, { "<script>onmessage = (event) => alert(event.data);</script><iframe allow='geolocation' src='https://webkit.org/iframe'></iframe>"_s } },
        { "/iframe"_s, { "<script>"
            "var id = navigator.geolocation.watchPosition("
            "() => { navigator.geolocation.clearWatch(id); parent.postMessage('CLEARED', '*'); },"
            "() => parent.postMessage('ERROR', '*'));"
            "</script>"_s } }
    }, HTTPServer::Protocol::HttpsProxy);

    RetainPtr coreLocationProvider = adoptNS([SiteIsolationCoreLocationProvider new]);
    RetainPtr processPool = adoptNS([WKProcessPool new]);
    processPool.get()._coreLocationProvider = coreLocationProvider.get();

    RetainPtr configuration = server.httpsProxyConfiguration();
    configuration.get().processPool = processPool.get();
    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegate(configuration, CGRectMake(0, 0, 800, 600));

    RetainPtr uiDelegate = adoptNS([SiteIsolationGeolocationUIDelegate new]);
    [webView setUIDelegate:uiDelegate.get()];

    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/mainframe"]]];

    Util::waitFor([&] {
        return !!uiDelegate.get().alertMessage;
    });
    EXPECT_WK_STREQ(uiDelegate.get().alertMessage, "CLEARED");
}

TEST(SiteIsolation, KeyboardAccessoryBarNextSkipsObscuredInputInCrossOriginIframe)
{
    HTTPServer server({
        { "/mainframe"_s, { "<body style='margin: 0'><iframe style='width: 600px; height: 500px; border: none' src='https://webkit.org/iframe'></iframe></body>"_s } },
        { "/iframe"_s, { "<body style='margin: 0'>"
            "<input id='first'><br>"
            "<div style='position: absolute; width: 500px; height: 100px; background-color: red'></div>"
            "<input id='obscured'>"
            "<input id='last' style='display: block; margin-top: 200px'>"
            "</body>"_s } },
    }, HTTPServer::Protocol::HttpsProxy);

    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegate(server, CGRectMake(0, 0, 800, 600));

    __block unsigned inputSessionCount = 0;
    RetainPtr inputDelegate = adoptNS([[TestInputDelegate alloc] init]);
    [inputDelegate setFocusStartsInputSessionPolicyHandler:[](WKWebView *, id<_WKFocusedElementInfo>) {
        return _WKFocusStartsInputSessionPolicyAllow;
    }];
    [inputDelegate setDidStartInputSessionHandler:^(WKWebView *, id<_WKFormInputSession>) {
        ++inputSessionCount;
    }];
    [webView _setInputDelegate:inputDelegate.get()];

    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/mainframe"]]];
    [navigationDelegate waitForDidFinishNavigationAndLoadInSubframe];
    [webView waitForNextPresentationUpdate];

    RetainPtr childFrame = [webView firstChildFrame];
    EXPECT_NE([webView mainFrame].info._processIdentifier, [childFrame _processIdentifier]);
    auto activeElementID = [&] {
        return [webView stringByEvaluatingJavaScript:@"document.activeElement.id" inFrame:childFrame.get()];
    };

    [webView focusInWindow];
    [webView evaluateJavaScript:@"document.getElementById('first').focus()" inFrame:childFrame.get() completionHandler:nil];
    EXPECT_TRUE(Util::waitFor(^{
        return inputSessionCount == 1;
    }));
    EXPECT_WK_STREQ("first", activeElementID());
    [webView waitForNextPresentationUpdate];

    // The overlay covers the second input, so the accessory bar moves focus past it.
    [webView keyboardAccessoryBarNext];
    EXPECT_TRUE(Util::waitFor([&] {
        return ![activeElementID() isEqualToString:@"first"];
    }));
    EXPECT_WK_STREQ("last", activeElementID());
}

TEST(SiteIsolation, ResetGeolocationPermissionInCrossOriginIframe)
{
    HTTPServer server({
        { "/mainframe"_s, { "<script>onmessage = (event) => alert(event.data);</script><iframe allow='geolocation' src='https://webkit.org/iframe'></iframe>"_s } },
        { "/iframe"_s, { "<script>"
            "navigator.geolocation.watchPosition("
            "(position) => parent.postMessage('position ' + position.coords.latitude, '*'),"
            "(error) => parent.postMessage('error ' + error.code, '*'));"
            "</script>"_s } }
    }, HTTPServer::Protocol::HttpsProxy);

    RetainPtr coreLocationProvider = adoptNS([SiteIsolationCoreLocationProvider new]);
    RetainPtr processPool = adoptNS([WKProcessPool new]);
    processPool.get()._coreLocationProvider = coreLocationProvider.get();

    RetainPtr configuration = server.httpsProxyConfiguration();
    configuration.get().processPool = processPool.get();
    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegate(configuration, CGRectMake(0, 0, 800, 600));

    RetainPtr uiDelegate = adoptNS([SiteIsolationGeolocationUIDelegate new]);
    [webView setUIDelegate:uiDelegate.get()];

    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/mainframe"]]];

    EXPECT_TRUE(Util::waitFor([&] {
        return [uiDelegate.get().alertMessage isEqualToString:@"position 37.3348"];
    }));
    EXPECT_NE([webView mainFrame].info._processIdentifier, [webView firstChildFrame]._processIdentifier);

    coreLocationProvider.get().latitude = 40;
    [coreLocationProvider resetGeolocation];
    EXPECT_TRUE(Util::waitFor([&] {
        return [uiDelegate.get().alertMessage isEqualToString:@"position 40"];
    }));
}

} // namespace TestWebKitAPI
#endif
#if ENABLE(IMAGE_ANALYSIS)
namespace TestWebKitAPI {

static RetainPtr<WKWebViewConfiguration> createWebViewConfigurationWithTextRecognitionEnhancements()
{
    RetainPtr configuration = [WKWebViewConfiguration _test_configurationWithTestPlugInClassName:@"WebProcessPlugInWithInternals" configureJSCForTesting:YES];
    for (_WKFeature *feature in WKPreferences._features) {
        NSString *key = feature.key;
        if ([key isEqualToString:@"TextRecognitionInVideosEnabled"] || [key isEqualToString:@"VisualTranslationEnabled"] || [key isEqualToString:@"RemoveBackgroundEnabled"])
            [[configuration preferences] _setEnabled:YES forFeature:feature];
    }
    [configuration _setAttachmentElementEnabled:YES];
#if ENABLE(SERVICE_CONTROLS)
    [configuration _setImageControlsEnabled:YES];
#endif
    return configuration;
}

TEST(SiteIsolation, IframeImageTranslation)
{
    auto requestSwizzler = makeImageAnalysisRequestSwizzler(processRequestWithResults);

    HTTPServer server({
        { "/example"_s, { "<iframe src='https://apple.com/multiple-images.html'></iframe>"_s } },
        { "/multiple-images.html"_s, { [NSData dataWithContentsOfURL:[NSBundle.test_resourcesBundle URLForResource:@"multiple-images" withExtension:@"html"]] } },
        { "/large-red-square.png"_s, { [NSData dataWithContentsOfURL:[NSBundle.test_resourcesBundle URLForResource:@"large-red-square" withExtension:@"png"]] } },
        { "/sunset-in-cupertino-200px.png"_s, { [NSData dataWithContentsOfURL:[NSBundle.test_resourcesBundle URLForResource:@"sunset-in-cupertino-200px" withExtension:@"png"]] } },
        { "/test.jpg"_s, { [NSData dataWithContentsOfURL:[NSBundle.test_resourcesBundle URLForResource:@"test" withExtension:@"jpg"]] } },
        { "/400x400-green.png"_s, { [NSData dataWithContentsOfURL:[NSBundle.test_resourcesBundle URLForResource:@"400x400-green" withExtension:@"png"]] } },
        { "/sunset-in-cupertino-100px.tiff"_s, { [NSData dataWithContentsOfURL:[NSBundle.test_resourcesBundle URLForResource:@"sunset-in-cupertino-100px" withExtension:@"tiff"]] } }
    }, HTTPServer::Protocol::HttpsProxy);

    RetainPtr configuration = createWebViewConfigurationWithTextRecognitionEnhancements();

    RetainPtr storeConfiguration = adoptNS([[_WKWebsiteDataStoreConfiguration alloc] initNonPersistentConfiguration]);
    [storeConfiguration setHTTPSProxy:[NSURL URLWithString:[NSString stringWithFormat:@"https://127.0.0.1:%d/", server.port()]]];
    [configuration setWebsiteDataStore:adoptNS([[WKWebsiteDataStore alloc] _initWithConfiguration:storeConfiguration.get()]).get()];

    RetainPtr navigationDelegate = adoptNS([TestNavigationDelegate new]);
    [navigationDelegate allowAnyTLSCertificate];
    enableSiteIsolation(configuration.get());

    RetainPtr webView = adoptNS([[TestWKWebViewImageAnalysisTests alloc] initWithFrame:CGRectMake(0, 0, 600, 600) configuration:configuration.get()]);
    webView.get().navigationDelegate = navigationDelegate.get();

    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/example"]]];
    [navigationDelegate waitForDidFinishNavigation];

    [webView _startImageAnalysis:nil target:nil];
    [webView waitForImageAnalysisRequests:5];
    gDidProcessRequestCount = 0;
}

TEST(SiteIsolation, IframeImageTranslationIfIframeIsAddedAfterTranslationCall)
{
    auto requestSwizzler = makeImageAnalysisRequestSwizzler(processRequestWithResults);

    HTTPServer server({
        { "/example"_s, {
        "<script>"
        "    function addCrossDomainIframe() {"
        "        const iframe = document.createElement('iframe');"
        "        iframe.src = 'https://apple.com/multiple-images.html';"
        "        iframe.width = '100%';"
        "        iframe.height = '700';"
        "        iframe.style='border:none';"
        "        document.body.appendChild(iframe);"
        "    }"
        "</script>"_s } },

        { "/multiple-images.html"_s, { [NSData dataWithContentsOfURL:[NSBundle.test_resourcesBundle URLForResource:@"multiple-images" withExtension:@"html"]] } },
        { "/large-red-square.png"_s, { [NSData dataWithContentsOfURL:[NSBundle.test_resourcesBundle URLForResource:@"large-red-square" withExtension:@"png"]] } },
        { "/sunset-in-cupertino-200px.png"_s, { [NSData dataWithContentsOfURL:[NSBundle.test_resourcesBundle URLForResource:@"sunset-in-cupertino-200px" withExtension:@"png"]] } },
        { "/test.jpg"_s, { [NSData dataWithContentsOfURL:[NSBundle.test_resourcesBundle URLForResource:@"test" withExtension:@"jpg"]] } },
        { "/400x400-green.png"_s, { [NSData dataWithContentsOfURL:[NSBundle.test_resourcesBundle URLForResource:@"400x400-green" withExtension:@"png"]] } },
        { "/sunset-in-cupertino-100px.tiff"_s, { [NSData dataWithContentsOfURL:[NSBundle.test_resourcesBundle URLForResource:@"sunset-in-cupertino-100px" withExtension:@"tiff"]] } }
    }, HTTPServer::Protocol::HttpsProxy);

    RetainPtr configuration = createWebViewConfigurationWithTextRecognitionEnhancements();

    RetainPtr storeConfiguration = adoptNS([[_WKWebsiteDataStoreConfiguration alloc] initNonPersistentConfiguration]);
    [storeConfiguration setHTTPSProxy:[NSURL URLWithString:[NSString stringWithFormat:@"https://127.0.0.1:%d/", server.port()]]];
    [configuration setWebsiteDataStore:adoptNS([[WKWebsiteDataStore alloc] _initWithConfiguration:storeConfiguration.get()]).get()];

    RetainPtr navigationDelegate = adoptNS([TestNavigationDelegate new]);
    [navigationDelegate allowAnyTLSCertificate];
    enableSiteIsolation(configuration.get());

    RetainPtr webView = adoptNS([[TestWKWebViewImageAnalysisTests alloc] initWithFrame:CGRectMake(0, 0, 600, 600) configuration:configuration.get()]);
    webView.get().navigationDelegate = navigationDelegate.get();

    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/example"]]];
    [navigationDelegate waitForDidFinishNavigation];

    [webView _startImageAnalysis:nil target:nil];

    [webView evaluateJavaScript: @"addCrossDomainIframe();" completionHandler:nil];
    [webView waitForImageAnalysisRequests:5];

    NSArray<NSString *> *overlaysAsText = [webView objectByEvaluatingJavaScript:@"imageOverlaysAsText();" inFrame:[webView firstChildFrame]];
    EXPECT_EQ(overlaysAsText.count, 5U);
    for (NSString *overlayText in overlaysAsText)
        EXPECT_WK_STREQ(overlayText, @"Foo bar");

    gDidProcessRequestCount = 0;
}

} // namespace TestWebKitAPI

#if ENABLE(SERVICE_CONTROLS)
namespace TestWebKitAPI {

const ASCIILiteral imageServiceControlTestMainPage =
    "<body style='margin: 0'>"_s
    "  <iframe style='margin: 100px; width: 400px; height: 300px; border: none;' src='https://webkit.org/iframe'></iframe>"_s
    "</body>"_s;

const ASCIILiteral imageServiceControlTestScrolledMainPage =
    "<body style='margin: 0'>"_s
    "  <div style='height: 1000px'></div>"_s
    "  <iframe style='margin: 100px; width: 400px; height: 300px; border: none;' src='https://webkit.org/iframe'></iframe>"_s
    "  <div style='height: 1000px'></div>"_s
    "</body>"_s;

const ASCIILiteral imageServiceControlTestIframePage =
    "<!DOCTYPE html>"_s
    "<body style='margin: 0'>"_s
    "  <img style='margin: 50px; width: 100px; height: 100px;' src='https://webkit.org/image.png'>"_s
    "</body>"_s;

const ASCIILiteral imageServiceControlTestScrolledIframePage =
    "<!DOCTYPE html>"_s
    "<body style='margin: 0'>"_s
    "  <div style='height: 1000px'></div>"_s
    "  <img style='margin: 50px; width: 100px; height: 100px;' src='https://webkit.org/image.png'>"_s
    "  <div style='height: 1000px'></div>"_s
    "</body>"_s;

static void testImageServiceControlledImageBounds(const ASCIILiteral& mainFrameHTML, const ASCIILiteral& iframeHTML, int mainFrameScrollY = 0, int iframeScrollY = 0)
{
    HTTPServer server({
        { "/mainframe"_s, mainFrameHTML },
        { "/iframe"_s, iframeHTML },
        { "/image.png"_s, { [NSData dataWithContentsOfURL:[NSBundle.test_resourcesBundle URLForResource:@"large-red-square" withExtension:@"png"]] } }
    }, HTTPServer::Protocol::HttpsProxy);

    RetainPtr configuration = createWebViewConfigurationWithTextRecognitionEnhancements();

    RetainPtr storeConfiguration = adoptNS([[_WKWebsiteDataStoreConfiguration alloc] initNonPersistentConfiguration]);
    [storeConfiguration setHTTPSProxy:[NSURL URLWithString:[NSString stringWithFormat:@"https://127.0.0.1:%d/", server.port()]]];
    [configuration setWebsiteDataStore:adoptNS([[WKWebsiteDataStore alloc] _initWithConfiguration:storeConfiguration.get()]).get()];

    RetainPtr navigationDelegate = adoptNS([TestNavigationDelegate new]);
    [navigationDelegate allowAnyTLSCertificate];
    enableSiteIsolation(configuration.get());

    RetainPtr webView = adoptNS([[TestWKWebView alloc] initWithFrame:CGRectMake(0, 0, 800, 600) configuration:configuration.get()]);
    webView.get().navigationDelegate = navigationDelegate.get();
    [[webView window] orderFrontRegardless];

    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/mainframe"]]];
    [navigationDelegate waitForDidFinishNavigation];

    if (mainFrameScrollY)
        scrollFrameAndWait(webView, nil, mainFrameScrollY);
    if (iframeScrollY)
        scrollFrameAndWait(webView, [webView firstChildFrame], iframeScrollY);
    [webView waitForNextPresentationUpdate];

    // Capture the screen-space rect that controlledImageBounds is converted to in setupServicesMenu().
    __block bool sourceFrameSet = false;
    __block NSRect capturedSourceFrame = NSZeroRect;
    InstanceMethodSwizzler sourceFrameSwizzler {
        NSClassFromString(@"WKSharingServicePickerDelegate"),
        NSSelectorFromString(@"setSourceFrame:"),
        imp_implementationWithBlock(^(id, NSRect frame) {
            capturedSourceFrame = frame;
            sourceFrameSet = true;
        })
    };

    // getAttachmentIdentifier triggers setImageMenuEnabled(true), which causes the
    // image-controls button to appear in the shadow root.
    NSString *clickScript =
        @"const img = document.querySelector('img');"
        @"HTMLAttachmentElement.getAttachmentIdentifier(img);"
        @"let button;"
        @"do {"
        @"    await new Promise(requestAnimationFrame);"
        @"    const root = internals.shadowRoot(img);"
        @"    button = root && root.getElementById('image-controls-button');"
        @"} while (!button);"
        @"button.click();";
    [webView callAsyncJavaScript:clickScript arguments:nil inFrame:[webView firstChildFrame] inContentWorld:WKContentWorld.pageWorld completionHandler:^(id, NSError *error) {
        EXPECT_NULL(error);
    }];

    // If the picker menu pops up (machines with registered image sharing services), dismiss it
    // so we don't block in event-tracking mode.
    RetainPtr cancelMenuTimer = [NSTimer timerWithTimeInterval:0.1 repeats:YES block:^(NSTimer *) {
        if (NSMenu *menu = [webView _activeMenu])
            [menu cancelTracking];
    }];
    [NSRunLoop.mainRunLoop addTimer:cancelMenuTimer.get() forMode:NSEventTrackingRunLoopMode];

    // setSourceFrame: is called before popUpMenuPositioningItem:, so capturing it is sufficient.
    bool *sourceFrameSetPtr = &sourceFrameSet;
    EXPECT_TRUE(TestWebKitAPI::Util::waitFor([sourceFrameSetPtr] {
        return *sourceFrameSetPtr;
    }, 100));
    [cancelMenuTimer invalidate];

    // Image at (50, 50) in iframe coords + iframe at (100, 100) → (150, 150) in main frame.
    NSRect expectedInWebView = NSMakeRect(150, 150, 100, 100);
    NSRect expectedInWindow = [webView convertRect:expectedInWebView toView:nil];
    NSRect expectedOnScreen = [[webView window] convertRectToScreen:expectedInWindow];
    // Use a tolerance rather than exact equality: the coordinates round-trip through cross-process
    // ContentsToRootViewRect IPC and window→screen conversion, which can introduce sub-pixel error.
    EXPECT_NEAR(capturedSourceFrame.origin.x, expectedOnScreen.origin.x, 1);
    EXPECT_NEAR(capturedSourceFrame.origin.y, expectedOnScreen.origin.y, 1);
    EXPECT_NEAR(capturedSourceFrame.size.width, expectedOnScreen.size.width, 1);
    EXPECT_NEAR(capturedSourceFrame.size.height, expectedOnScreen.size.height, 1);
}

TEST(SiteIsolation, ImageServiceControlledImageBoundsInCrossOriginIframe)
{
    testImageServiceControlledImageBounds(imageServiceControlTestMainPage, imageServiceControlTestIframePage);
}

TEST(SiteIsolation, ImageServiceControlledImageBoundsInScrolledCrossOriginIframe)
{
    testImageServiceControlledImageBounds(imageServiceControlTestMainPage, imageServiceControlTestScrolledIframePage, 0, 1000);
}

TEST(SiteIsolation, ImageServiceControlledImageBoundsInCrossOriginIframeWithScrolledMainPage)
{
    testImageServiceControlledImageBounds(imageServiceControlTestScrolledMainPage, imageServiceControlTestIframePage, 1000, 0);
}

TEST(SiteIsolation, ImageServiceControlledImageBoundsInScrolledCrossOriginIframeWithScrolledMainPage)
{
    testImageServiceControlledImageBounds(imageServiceControlTestScrolledMainPage, imageServiceControlTestScrolledIframePage, 1000, 1000);
}

} // namespace TestWebKitAPI
#endif
#endif
#if ENABLE(DEVICE_ORIENTATION) && PLATFORM(IOS_FAMILY)
namespace TestWebKitAPI {

TEST(SiteIsolation, CrossSiteIFrameCanReceiveDeviceOrientationEvents)
{
    auto mainframeHTML = "<iframe src='https://examplesubframe.com/subframe' allow='accelerometer;gyroscope;magnetometer'></iframe>"_s;

    auto subframeHTML = "<script>"
        "    window.addEventListener('deviceorientation', function(event) {"
        "        alert('deviceOrientationEvent received');"
        "    });"
        "    "
        "    window.addEventListener('message', function(event) {"
        "        if (event.data === 'requestPermission') {"
        "            DeviceOrientationEvent.requestPermission().then(function(result) {"
        "                alert('permission granted');"
        "            }).catch(function(error) {"
        "                alert('error getting permission');"
        "            });"
        "        }"
        "    });"
        "    "
        "    "
        "    alert('iframe loaded');"
        "</script>"_s;

    HTTPServer server({
        { "/mainframe"_s, { mainframeHTML } },
        { "/subframe"_s, { subframeHTML } }
    }, HTTPServer::Protocol::HttpsProxy);

    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegate(server);

    __block bool askedClientForPermission = false;

    RetainPtr uiDelegate = adoptNS([TestUIDelegate new]);
    [uiDelegate setRequestDeviceOrientationAndMotionPermissionForOrigin:^(WKSecurityOrigin *, WKFrameInfo *, void (^completion)(WKPermissionDecision)) {
        askedClientForPermission = true;
        completion(WKPermissionDecisionGrant);
    }];
    [webView setUIDelegate:uiDelegate.get()];

    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://examplemainframe.com/mainframe"]]];
    EXPECT_WK_STREQ([uiDelegate waitForAlert], "iframe loaded");

    [webView evaluateJavaScript:@"DeviceOrientationEvent.requestPermission()" inFrame:[webView firstChildFrame] completionHandler:nil];
    TestWebKitAPI::Util::run(&askedClientForPermission);
    askedClientForPermission = false;

    [webView _simulateDeviceOrientationChangeWithAlpha:45.0 beta:90.0 gamma:180.0];
    EXPECT_WK_STREQ([uiDelegate waitForAlert], "deviceOrientationEvent received");
}

TEST(SiteIsolation, CrossSiteIFrameCanReceiveDeviceMotionEvents)
{
    auto mainframeHTML = "<iframe src='https://examplesubframe.com/subframe' allow='accelerometer;gyroscope;magnetometer'></iframe>"_s;

    auto subframeHTML = "<script>"
        "    window.addEventListener('devicemotion', function(event) {"
        "        alert('deviceMotionEvent received');"
        "    });"
        "    "
        "    window.addEventListener('message', function(event) {"
        "        if (event.data === 'requestPermission') {"
        "            DeviceMotionEvent.requestPermission().then(function(result) {"
        "                alert('permission granted');"
        "            }).catch(function(error) {"
        "                alert('error getting permission');"
        "            });"
        "        }"
        "    });"
        "    "
        "    "
        "    alert('iframe loaded');"
        "</script>"_s;

    HTTPServer server({
        { "/mainframe"_s, { mainframeHTML } },
        { "/subframe"_s, { subframeHTML } }
    }, HTTPServer::Protocol::HttpsProxy);

    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegate(server);

    __block bool askedClientForPermission = false;

    RetainPtr uiDelegate = adoptNS([TestUIDelegate new]);
    [uiDelegate setRequestDeviceOrientationAndMotionPermissionForOrigin:^(WKSecurityOrigin *, WKFrameInfo *, void (^completion)(WKPermissionDecision)) {
        askedClientForPermission = true;
        completion(WKPermissionDecisionGrant);
    }];
    [webView setUIDelegate:uiDelegate.get()];

    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://examplemainframe.com/mainframe"]]];
    EXPECT_WK_STREQ([uiDelegate waitForAlert], "iframe loaded");

    [webView evaluateJavaScript:@"DeviceMotionEvent.requestPermission()" inFrame:[webView firstChildFrame] completionHandler:nil];
    TestWebKitAPI::Util::run(&askedClientForPermission);
    askedClientForPermission = false;

    [webView _simulateDeviceMotionChangeWithXAcceleration:1.0 yAcceleration:2.0 zAcceleration:3.0 xAccelerationIncludingGravity:1.0 yAccelerationIncludingGravity:2.0 zAccelerationIncludingGravity:3.0 xRotationRate:1.0 yRotationRate:2.0 zRotationRate:3.0];
    EXPECT_WK_STREQ([uiDelegate waitForAlert], "deviceMotionEvent received");
}

} // namespace TestWebKitAPI
#endif
#if PLATFORM(MAC)
namespace TestWebKitAPI {

TEST(SiteIsolation, CrossOriginIframeWithHorizontalOverflowWillHandleHorizontalScrollEvents)
{
    auto mainHTML = "<body style='margin:0'><iframe id='frame' src='https://webkit.org/iframe' style='width:300px;height:300px;border:none'></iframe></body>"_s;
    auto iframeHTML = "<body style='margin:0;width:2000px;overflow-x:scroll'><script>onload=()=>{alert('loaded')}</script></body>"_s;

    HTTPServer server({
        { "/main"_s, { mainHTML } },
        { "/iframe"_s, { iframeHTML } }
    }, HTTPServer::Protocol::HttpsProxy);
    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegate(server, CGRectMake(0, 0, 800, 600));

    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/main"]]];
    EXPECT_WK_STREQ([webView _test_waitForAlert], "loaded");

    // Trigger a layout in the iframe's process so that
    // recomputeShortCircuitHorizontalWheelEventsState runs.
    [webView evaluateJavaScript:@"document.body.offsetHeight" inFrame:[webView firstChildFrame] completionHandler:nil];

    EXPECT_TRUE(TestWebKitAPI::Util::waitFor([&] {
        return WKPageWillHandleHorizontalScrollEvents([webView _pageForTesting]);
    }));
}

TEST(SiteIsolation, CrossOriginIframeWithoutHorizontalOverflowCanShortCircuitHorizontalScrollEvents)
{
    auto mainHTML = "<body style='margin:0'><iframe id='frame' src='https://webkit.org/iframe' style='width:300px;height:300px;border:none'></iframe></body>"_s;
    auto iframeHTML = "<body style='margin:0'><script>onload=()=>{alert('loaded')}</script></body>"_s;

    HTTPServer server({
        { "/main"_s, { mainHTML } },
        { "/iframe"_s, { iframeHTML } }
    }, HTTPServer::Protocol::HttpsProxy);
    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegate(server, CGRectMake(0, 0, 800, 600));

    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/main"]]];
    EXPECT_WK_STREQ([webView _test_waitForAlert], "loaded");

    // Trigger a layout in the iframe's process so that
    // recomputeShortCircuitHorizontalWheelEventsState runs.
    [webView evaluateJavaScript:@"document.body.offsetHeight" inFrame:[webView firstChildFrame] completionHandler:nil];

    EXPECT_TRUE(TestWebKitAPI::Util::waitFor([&] {
        return !WKPageWillHandleHorizontalScrollEvents([webView _pageForTesting]);
    }));
}

// Hosted subtree nodes are removed without the frame-scoped pruning in commitTreeStateInternal(),
// stranding active entries that then fail a MESSAGE_CHECK. See rdar://175191840.
TEST(SiteIsolation, RemoveIframeWithActiveScrollProxyNodes)
{
    auto mainHTML = "<body style='margin:0'><iframe id='frame' src='https://webkit.org/iframe' style='width:300px;height:200px;border:none'></iframe></body>"_s;

    // Overflow on html and body keeps body a composited scroller; the clipped
    // composited banners are what give it overflow scroll proxy nodes.
    auto iframeHTML = "<style>"
        "  html { margin: 0; height: 100%; overflow: hidden auto; }"
        "  body { margin: 0; height: 100%; overflow: hidden auto; position: relative; }"
        "  #content { height: 3000px; }"
        "  .clipper { position: relative; overflow: hidden; width: 200px; height: 100px; border-radius: 8px; }"
        "  .banner { position: absolute; top: 10px; width: 150px; height: 50px;"
        "            background-color: green; will-change: transform; }"
        "</style>"
        "<div id='content'>"
        "  <div class='clipper'><div class='banner'></div></div>"
        "  <div class='clipper'><div class='banner'></div></div>"
        "</div>"
        "<script>onload=()=>{ document.body.scrollTop = 400; alert('loaded') }</script>"_s;

    HTTPServer server({
        { "/main"_s, { mainHTML } },
        { "/iframe"_s, { iframeHTML } }
    }, HTTPServer::Protocol::HttpsProxy);
    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegate(server, CGRectMake(0, 0, 800, 600));

    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/main"]]];
    EXPECT_WK_STREQ([webView _test_waitForAlert], "loaded");
    [webView waitForNextPresentationUpdate];

    EXPECT_TRUE([[webView _scrollingTreeIncludingNodeIDsAsText] containsString:@"(overflow scroll proxy nodes"]);

    [webView objectByEvaluatingJavaScript:@"document.getElementById('frame').remove();1"];
    [webView waitForNextPresentationUpdate];
    [webView waitForNextPresentationUpdate];

    EXPECT_FALSE([[webView _scrollingTreeIncludingNodeIDsAsText] containsString:@"(overflow scroll proxy nodes"]);

    // The UI process surviving to round-trip this is the real assertion.
    EXPECT_WK_STREQ([webView objectByEvaluatingJavaScript:@"'alive'"], "alive");
}

} // namespace TestWebKitAPI
#endif
#if PLATFORM(IOS_FAMILY)
namespace TestWebKitAPI {

TEST(SiteIsolation, NoRedundantFocusPolicyCallbackAfterBlurAndRefocusInCrossOriginIframe)
{
    auto mainHTML = "<iframe src='https://webkit.org/iframe' style='width: 300px; height: 300px;'></iframe>"_s;
    auto iframeHTML = "<input id='input' type='text' style='width: 200px; font-size: 20px;'>"_s;

    HTTPServer server({
        { "/example"_s, { mainHTML } },
        { "/iframe"_s, { { { "Content-Type"_s, "text/html"_s } }, iframeHTML } },
    }, HTTPServer::Protocol::HttpsProxy);

    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegate(server, CGRectMake(0, 0, 320, 500));

    RetainPtr inputDelegate = adoptNS([TestInputDelegate new]);
    int focusPolicyCallCount = 0;
    bool didFocusPolicy = false;
    [inputDelegate setFocusStartsInputSessionPolicyHandler:[&](WKWebView *, id<_WKFocusedElementInfo>) {
        focusPolicyCallCount++;
        didFocusPolicy = true;
        return _WKFocusStartsInputSessionPolicyAllow;
    }];
    [webView _setInputDelegate:inputDelegate.get()];

    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/example"]]];
    [navigationDelegate waitForDidFinishNavigation];

    // Wait for the cross-origin iframe's content to load.
    EXPECT_TRUE(Util::waitFor([&] {
        auto frame = [webView firstChildFrame];
        return frame && [[webView objectByEvaluatingJavaScript:@"!!document.getElementById('input')" inFrame:frame] boolValue];
    }));

    // Focus the input in the cross-origin iframe. Use WithUserGesture because Element::focus()
    // is a no-op for cross-origin non-main-frame iframes without a user gesture.
    [webView focusInWindow];
    [webView objectByEvaluatingJavaScriptWithUserGesture:@"document.getElementById('input').focus()" inFrame:[webView firstChildFrame]];
    Util::run(&didFocusPolicy);
    EXPECT_EQ(1, focusPolicyCallCount);

    // Blur and immediately refocus the same element. The focus policy handler should not be
    // called again because the refocus of the same element should be suppressed.
    [webView objectByEvaluatingJavaScriptWithUserGesture:@"var i = document.getElementById('input'); i.blur(); i.focus();" inFrame:[webView firstChildFrame]];
    [webView waitForNextPresentationUpdate];
    [webView waitForNextPresentationUpdate];

    EXPECT_EQ(1, focusPolicyCallCount);
}

} // namespace TestWebKitAPI
#endif
#if PLATFORM(IOS_FAMILY)
namespace TestWebKitAPI {

static constexpr auto iframeContentForCrossOriginDblclickWindowListener = "<!DOCTYPE html>"
    "<html>"
    "<body style='margin: 0; padding: 0;'>"
    "<script>"
    "window.addEventListener('dblclick', function(e) {"
    "    parent.postMessage({"
    "        type: 'dblclick',"
    "        clientX: e.clientX,"
    "        clientY: e.clientY"
    "    }, '*');"
    "});"
    "requestAnimationFrame(() => parent.postMessage({ type: 'iframeReady' }, '*'));"
    "</script>"
    "</body>"
    "</html>"_s;

static constexpr auto iframeContentForCrossOriginDblclickDocumentListener = "<!DOCTYPE html>"
    "<html>"
    "<body style='margin: 0; padding: 0;'>"
    "<script>"
    "document.addEventListener('dblclick', function(e) {"
    "    parent.postMessage({"
    "        type: 'dblclick',"
    "        clientX: e.clientX,"
    "        clientY: e.clientY"
    "    }, '*');"
    "});"
    "requestAnimationFrame(() => parent.postMessage({ type: 'iframeReady' }, '*'));"
    "</script>"
    "</body>"
    "</html>"_s;

static constexpr auto mainHTMLForCrossOriginDblclick = "<!DOCTYPE html>"
    "<html>"
    "<body style='margin: 0; padding: 0;'>"
    "<iframe id='frame' src='https://webkit.org/iframe' style='width: 100px; height: 100px; position: absolute; border: none;'></iframe>"
    "<script>"
    "window.iframeReady = new Promise(resolve => {"
    "    window.addEventListener('message', function(e) {"
    "        if (e.data.type === 'iframeReady')"
    "            resolve();"
    "    });"
    "});"
    "window.dblclickReceived = new Promise(resolve => {"
    "    window.addEventListener('message', function(e) {"
    "        if (e.data.type === 'dblclick') {"
    "            window.clientX = e.data.clientX;"
    "            window.clientY = e.data.clientY;"
    "            resolve();"
    "        }"
    "    });"
    "});"
    "</script>"
    "</body>"
    "</html>"_s;

static void testDblclickInCrossOriginIFrame(TestWKWebView *webView, CGFloat tapX, CGFloat tapY, NSString *expectedX, NSString *expectedY, NSString *jsTransform = nil)
{
    [webView objectByCallingAsyncFunction:@"return await window.iframeReady;" withArguments:@{ }];
    [webView waitForNextPresentationUpdate];

    if (jsTransform) {
        __block bool done = false;
        [webView evaluateJavaScript:jsTransform completionHandler:^(id, NSError *) {
            done = true;
        }];
        Util::run(&done);
        [webView waitForNextPresentationUpdate];
    }

    [webView _simulateDoubleClickAtLocation:CGPointMake(tapX, tapY)];
    [webView objectByCallingAsyncFunction:@"return await window.dblclickReceived;" withArguments:@{ }];

    EXPECT_WK_STREQ(expectedX, [webView stringByEvaluatingJavaScript:@"window.clientX"]);
    EXPECT_WK_STREQ(expectedY, [webView stringByEvaluatingJavaScript:@"window.clientY"]);
}

TEST(SiteIsolation, DblclickWithWindowListenerInSimpleIFrameCrossOrigin)
{
    HTTPServer server({
        { "/example"_s, { mainHTMLForCrossOriginDblclick } },
        { "/iframe"_s, { iframeContentForCrossOriginDblclickWindowListener } }
    }, HTTPServer::Protocol::HttpsProxy);
    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegate(server, CGRectMake(0, 0, 800, 600));
    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/example"]]];
    [navigationDelegate waitForDidFinishNavigation];
    testDblclickInCrossOriginIFrame(webView.get(), 50, 50, @"50", @"50");
}

TEST(SiteIsolation, DblclickWithWindowListenerInRotatedIFrameCrossOrigin)
{
    HTTPServer server({
        { "/example"_s, { mainHTMLForCrossOriginDblclick } },
        { "/iframe"_s, { iframeContentForCrossOriginDblclickWindowListener } }
    }, HTTPServer::Protocol::HttpsProxy);
    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegate(server, CGRectMake(0, 0, 800, 600));
    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/example"]]];
    [navigationDelegate waitForDidFinishNavigation];
    testDblclickInCrossOriginIFrame(webView.get(), 10, 10, @"90", @"90", @"frame.style.rotate = \"180deg\";");
}

TEST(SiteIsolation, DblclickWithWindowListenerInScaledIFrameCrossOrigin)
{
    HTTPServer server({
        { "/example"_s, { mainHTMLForCrossOriginDblclick } },
        { "/iframe"_s, { iframeContentForCrossOriginDblclickWindowListener } }
    }, HTTPServer::Protocol::HttpsProxy);
    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegate(server, CGRectMake(0, 0, 800, 600));
    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/example"]]];
    [navigationDelegate waitForDidFinishNavigation];
    testDblclickInCrossOriginIFrame(webView.get(), 50, 50, @"25", @"25", @"frame.style.transformOrigin = \"top left\"; frame.style.scale = \"2\";");
}

TEST(SiteIsolation, DblclickWithDocumentListenerInSimpleIFrameCrossOrigin)
{
    HTTPServer server({
        { "/example"_s, { mainHTMLForCrossOriginDblclick } },
        { "/iframe"_s, { iframeContentForCrossOriginDblclickDocumentListener } }
    }, HTTPServer::Protocol::HttpsProxy);
    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegate(server, CGRectMake(0, 0, 800, 600));
    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/example"]]];
    [navigationDelegate waitForDidFinishNavigation];
    testDblclickInCrossOriginIFrame(webView.get(), 50, 50, @"50", @"50");
}

TEST(SiteIsolation, DblclickWithDocumentListenerInRotatedIFrameCrossOrigin)
{
    HTTPServer server({
        { "/example"_s, { mainHTMLForCrossOriginDblclick } },
        { "/iframe"_s, { iframeContentForCrossOriginDblclickDocumentListener } }
    }, HTTPServer::Protocol::HttpsProxy);
    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegate(server, CGRectMake(0, 0, 800, 600));
    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/example"]]];
    [navigationDelegate waitForDidFinishNavigation];
    testDblclickInCrossOriginIFrame(webView.get(), 10, 10, @"90", @"90", @"frame.style.rotate = \"180deg\";");
}

TEST(SiteIsolation, DblclickWithDocumentListenerInScaledIFrameCrossOrigin)
{
    HTTPServer server({
        { "/example"_s, { mainHTMLForCrossOriginDblclick } },
        { "/iframe"_s, { iframeContentForCrossOriginDblclickDocumentListener } }
    }, HTTPServer::Protocol::HttpsProxy);
    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegate(server, CGRectMake(0, 0, 800, 600));
    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/example"]]];
    [navigationDelegate waitForDidFinishNavigation];
    testDblclickInCrossOriginIFrame(webView.get(), 50, 50, @"25", @"25", @"frame.style.transformOrigin = \"top left\"; frame.style.scale = \"2\";");
}

} // namespace TestWebKitAPI
#endif
#if PLATFORM(MAC)
namespace TestWebKitAPI {

TEST(SiteIsolation, ContextMenuKeyInCrossOriginFrame)
{
    HTTPServer server({
        { "/mainframe"_s, { mainFrameTextWithCrossOriginIframe } },
        { "/iframe"_s, { "<script>addEventListener('contextmenu', event => { event.preventDefault(); window.receivedContextMenu = true; })</script>"_s } },
    }, HTTPServer::Protocol::HttpsProxy);

    auto [webView, navigationDelegate, childFrame] = webViewWithFocusedCrossOriginIframe(server);
    [webView objectByEvaluatingJavaScript:@"addEventListener('contextmenu', event => { event.preventDefault(); window.receivedContextMenu = true; }); true"];

    [webView showContextMenuForSelection:nil];

    EXPECT_TRUE(Util::waitFor([&] {
        return [[webView objectByEvaluatingJavaScript:@"!!window.receivedContextMenu" inFrame:childFrame.get()] boolValue];
    }));
    EXPECT_FALSE([[webView objectByEvaluatingJavaScript:@"!!window.receivedContextMenu"] boolValue]);
}

// Returns the client coordinates of the contextmenu event that the context menu key dispatches in the iframe, and its
// screen coordinates relative to the window's, so that they don't depend on where the window is.
static Vector<double> contextMenuKeyEventLocationInCrossOriginIframe(bool siteIsolationEnabled)
{
    HTTPServer server({
        { "/mainframe"_s, { "<body style='margin: 0'><iframe id='iframe' style='position: absolute; left: 100px; top: 150px; width: 400px; height: 300px; border: none;' src='https://webkit.org/iframe'></iframe></body>"_s } },
        { "/iframe"_s, { "<body style='margin: 0'><input id='input' style='position: absolute; left: 20px; top: 30px; width: 100px; height: 20px;'>"
            "<script>addEventListener('contextmenu', event => { event.preventDefault(); window.contextMenuEventLocation = [event.clientX, event.clientY, event.screenX, event.screenY]; })</script></body>"_s } },
    }, HTTPServer::Protocol::HttpsProxy);

    auto [webView, navigationDelegate] = siteIsolationEnabled ? siteIsolatedViewAndDelegate(server, CGRectMake(0, 0, 800, 600)) : viewAndDelegate(server, CGRectMake(0, 0, 800, 600));
    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/mainframe"]]];
    [navigationDelegate waitForDidFinishNavigation];
    [webView waitForNextPresentationUpdate];

    RetainPtr childFrame = [webView firstChildFrame];
    [webView evaluateJavaScript:@"document.getElementById('iframe').focus()" completionHandler:nil];
    while (![childFrame _isFocused]) {
        Util::spinRunLoop();
        childFrame = [webView firstChildFrame];
    }
    [webView objectByEvaluatingJavaScript:@"document.getElementById('input').focus(); true" inFrame:childFrame.get()];

    // With an element focused, the context menu key dispatches a contextmenu event near that element.
    [webView showContextMenuForSelection:nil];

    EXPECT_TRUE(Util::waitFor([&] {
        return [[webView objectByEvaluatingJavaScript:@"!!window.contextMenuEventLocation" inFrame:childFrame.get()] boolValue];
    }));

    // Read the window's screen position in the main frame, whose process is guaranteed to know it.
    RetainPtr<NSArray> windowScreenPosition = [webView objectByEvaluatingJavaScript:@"[screenX, screenY]"];
    RetainPtr<NSArray> location = [webView objectByEvaluatingJavaScript:@"window.contextMenuEventLocation" inFrame:childFrame.get()];
    if ([location count] != 4 || [windowScreenPosition count] != 2)
        return { };

    return {
        [[location objectAtIndex:0] doubleValue],
        [[location objectAtIndex:1] doubleValue],
        [[location objectAtIndex:2] doubleValue] - [[windowScreenPosition objectAtIndex:0] doubleValue],
        [[location objectAtIndex:3] doubleValue] - [[windowScreenPosition objectAtIndex:1] doubleValue],
    };
}

TEST(SiteIsolation, ContextMenuKeyEventScreenLocationInCrossOriginFrame)
{
    // Without Site Isolation, the iframe is in the main frame's process.
    auto expected = contextMenuKeyEventLocationInCrossOriginIframe(false);
    auto actual = contextMenuKeyEventLocationInCrossOriginIframe(true);
    ASSERT_EQ(4U, expected.size());
    ASSERT_EQ(4U, actual.size());

    // The event's client coordinates are in the iframe, and its screen coordinates include the iframe's position.
    EXPECT_EQ(expected[0], actual[0]);
    EXPECT_EQ(expected[1], actual[1]);
    EXPECT_EQ(expected[2], actual[2]);
    EXPECT_EQ(expected[3], actual[3]);
}

TEST(SiteIsolation, ContextMenuStartSpeakingInCrossOriginFrame)
{
    HTTPServer server({
        { "/example"_s, { "<body style='margin: 0'><iframe src='https://webkit.org/iframe' style='display: block; width: 300px; height: 150px; border: none'></iframe>main frame text <input id='input'></body>"_s } },
        { "/iframe"_s, { "<body style='margin: 0; font-size: 60px' onmousedown='event.preventDefault()'>subframe</body>"_s } },
    }, HTTPServer::Protocol::HttpsProxy);

    __block bool didSpeak = false;
    __block RetainPtr<NSString> spokenString;
    InstanceMethodSwizzler speakStringSwizzler {
        NSApplication.class,
        @selector(speakString:),
        imp_implementationWithBlock(^(id, NSString *string) {
            spokenString = string;
            didSpeak = true;
        })
    };

    auto [webView, delegate] = siteIsolatedViewAndDelegate(server, CGRectMake(0, 0, 400, 400));
    [webView loadURL:[NSURL URLWithString:@"https://example.com/example"]];
    [delegate waitForDidFinishNavigation];
    [webView stringByEvaluatingJavaScript:@"document.getElementById('input').focus()"];

    [webView rightClick:NSMakePoint(50, 350) andSelectItemMatching:^BOOL(NSMenuItem *item) {
        return [item.title isEqualToString:@"Start Speaking"];
    }];

    EXPECT_TRUE(Util::runFor(&didSpeak, 5_s));
    EXPECT_WK_STREQ("subframe", spokenString.get());
}

} // namespace TestWebKitAPI
#endif

namespace TestWebKitAPI {

TEST(SiteIsolation, UserGesture)
{
    auto mainFrameHTML = "<!doctype html>"
    "<button id='testbutton' onclick='testiframe.contentWindow.postMessage(\"hi\", \"*\")'>Click!</button><br>"
    "<iframe id='testiframe' src='https://webkit.org/iframe' allow='payment'></iframe>"_s;

    auto iframeHTML = "<script>"
    "function validRequest() {"
    "    return {"
    "          countryCode: 'US',"
    "          currencyCode: 'USD',"
    "          supportedNetworks: ['visa', 'masterCard', 'carteBancaire'],"
    "          merchantCapabilities: ['supports3DS'],"
    "          total: { label: 'Your Label', amount: '10.00' },"
    "    }"
    "}"
    "window.addEventListener('message', (event) => {"
    "    try {"
    "        new ApplePaySession(4, validRequest());"
    "        alert('did not throw');"
    "    } catch (e) { alert('threw ' + e) }"
    "}, false)"
    "</script>"_s;

    HTTPServer server({
        { "/main"_s, { mainFrameHTML } },
        { "/iframe"_s, { iframeHTML } }
    }, HTTPServer::Protocol::HttpsProxy);

    RetainPtr configuration = server.httpsProxyConfiguration();
    setFeatureEnabled(configuration.get(), @"ApplePayEnabled", true);
    auto [webView, delegate] = siteIsolatedViewAndDelegate(configuration, CGRectMake(0, 0, 800, 600));
    [webView loadURL:[NSURL URLWithString:@"https://example.com/main"]];
    [delegate waitForDidFinishNavigation];

    [webView clickOnElementID:@"testbutton"];
    EXPECT_WK_STREQ([webView _test_waitForAlert], "did not throw");
}

} // namespace TestWebKitAPI

#if PLATFORM(MAC)
@interface SiteIsolationPageScrollCounter : NSObject<WKUIDelegatePrivate>
@property (nonatomic) NSUInteger pageScrollCount;
@end

@implementation SiteIsolationPageScrollCounter
- (void)_webViewDidScroll:(WKWebView *)webView
{
    ++_pageScrollCount;
}
@end

namespace TestWebKitAPI {

TEST(SiteIsolation, CrossSiteIframeProcessesDoNotReportMainFrameScroll)
{
    HTTPServer server({
        { "/mainframe"_s, { "<body style='margin: 0; height: 5000px'>"
            "<iframe style='width: 300px; height: 200px; border: none' src='https://domain2.com/subframe'></iframe>"
            "<iframe style='width: 300px; height: 200px; border: none' src='https://domain3.com/subframe'></iframe>"
            "</body>"_s } },
        { "/subframe"_s, { "<body style='background-color: green'></body>"_s } }
    }, HTTPServer::Protocol::HttpsProxy);
    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegateWithoutSharedProcess(server, CGRectMake(0, 0, 800, 600));
    RetainPtr scrollCounter = adoptNS([SiteIsolationPageScrollCounter new]);
    webView.get().UIDelegate = scrollCounter.get();

    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://domain1.com/mainframe"]]];
    [navigationDelegate waitForDidFinishNavigation];
    [webView waitForNextPresentationUpdate];
    RetainPtr<NSArray<_WKFrameTreeNode *>> childFrames = [webView mainFrame].childFrames;
    EXPECT_EQ([childFrames count], 2u);

    auto pageScrollsForMainFrameScrollTo = [&](int y) {
        [scrollCounter setPageScrollCount:0];
        [webView objectByEvaluatingJavaScript:[NSString stringWithFormat:@"window.scrollTo(0, %d)", y]];
        EXPECT_TRUE(Util::waitFor([&] {
            return [scrollCounter pageScrollCount] > 0;
        }));

        // Wait for the next presentation update since the main frame broadcasts its scroll position
        // to remote frame processes as part of the rendering update. Then wait for each remote
        // frame process to do some request/response IPC to make sure it's processed that update.
        [webView waitForNextPresentationUpdate];
        for (_WKFrameTreeNode *childFrame in childFrames.get())
            [webView objectByEvaluatingJavaScript:@"0" inFrame:childFrame.info];

        return [scrollCounter pageScrollCount];
    };

    EXPECT_EQ(pageScrollsForMainFrameScrollTo(100), 1u);
    EXPECT_EQ(pageScrollsForMainFrameScrollTo(300), 1u);
}

} // namespace TestWebKitAPI

#if ENABLE(IPC_TESTING_API)
namespace TestWebKitAPI {

// When a web process's hit test for a mouse, wheel or modifier-flags event reaches a frame hosted by another process, it
// replies with that frame and the point in its coordinates, and the UI process re-sends the event there. A web process
// controls that reply, so the UI process must only follow it to a frame inside the part of this page it hosts.

static std::pair<RetainPtr<TestWKWebView>, RetainPtr<TestNavigationDelegate>> loadedViewForEventRedispatch(const HTTPServer& server)
{
    RetainPtr configuration = server.httpsProxyConfiguration();
    setFeatureEnabled(configuration.get(), @"IPCTestingAPIEnabled", true);
    setFeatureEnabled(configuration.get(), @"IgnoreInvalidMessageWhenIPCTestingAPIEnabled", true);
    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegate(configuration, CGRectMake(0, 0, 800, 600));
    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/mainframe"]]];
    [navigationDelegate waitForDidFinishNavigation];
    [webView waitForNextPresentationUpdate];
    return { webView, navigationDelegate };
}

// Counts the requests with the given message name that the main frame's process receives, and answers each one as if the
// event were over the main frame itself, hosted by another process. The reply arguments are a JavaScript array expression
// in which `remote` stands for the encoded RemoteUserInputEventData.
static void countEventRequestsAndForgeRedispatchToTheSourceFrame(TestWKWebView *webView, NSString *messageName, NSString *replyArguments)
{
    [webView objectByEvaluatingJavaScript:[NSString stringWithFormat:@"(() => {"
        "    window.eventRequestCounts = window.eventRequestCounts ?? { };"
        "    window.eventRequestCounts['%1$@'] = 0;"
        "    const requestName = IPC.messages['%1$@'].name;"
        "    const replyName = IPC.messages['%1$@Reply'].name;"
        "    const target = BigInt(IPC.frameID[0]);"
        "    IPC.addIncomingMessageListener('UI', message => {"
        "        if (message.name !== requestName || message.listenerID === undefined)"
        "            return;"
        "        if (++window.eventRequestCounts['%1$@'] > 3)"
        "            return;"
        "        const remote = ["
        "            { type: 'FrameID', value: [target] },"
        "            { type: 'double', value: 10 },"
        "            { type: 'double', value: 10 },"
        "        ];"
        "        IPC.sendMessage('UI', message.listenerID, replyName, %2$@);"
        "    });"
        "})(); true", messageName, replyArguments]];
}

static int eventRequestCount(TestWKWebView *webView, NSString *messageName)
{
    return [[webView objectByEvaluatingJavaScript:[NSString stringWithFormat:@"window.eventRequestCounts['%@']", messageName]] intValue];
}

// Following the forged reply would send the same event back to the same process.
static void expectEventRedispatchToTheSourceFrameIsRejected(TestWKWebView *webView, NSString *messageName)
{
    EXPECT_TRUE(Util::waitFor([&] {
        return eventRequestCount(webView, messageName) >= 1;
    }));
    Util::runFor(0.5_s);
    EXPECT_EQ(1, eventRequestCount(webView, messageName));
    RetainPtr invalidMessage = [webView stringByEvaluatingJavaScript:@"(() => {"
        "const reply = IPC.sendSyncMessage('UI', 0, IPC.messages.WebProcessProxy_TakeInvalidMessageStringForTesting.name, 1000, []);"
        "return reply?.arguments?.[0]?.value ?? '';"
        "})()"];
    EXPECT_TRUE([invalidMessage containsString:@"Message check failed"]);
}

TEST(SiteIsolation, MouseEventRedispatchToTheSourceFrameIsRejected)
{
    HTTPServer server({
        { "/mainframe"_s, { mainFrameTextWithCrossOriginIframe } },
        { "/iframe"_s, { "<body>subframe text</body>"_s } }
    }, HTTPServer::Protocol::HttpsProxy);

    auto [webView, navigationDelegate] = loadedViewForEventRedispatch(server);
    // bool handled, then std::optional<RemoteUserInputEventData>.
    countEventRequestsAndForgeRedispatchToTheSourceFrame(webView.get(), @"WebPage_MouseEvent", @"[{ type: 'bool', value: 0 }, { type: 'bool', value: 1 }, ...remote]");
    [webView mouseMoveToPoint:NSMakePoint(10, 590) withFlags:0];
    expectEventRedispatchToTheSourceFrameIsRejected(webView.get(), @"WebPage_MouseEvent");
}

TEST(SiteIsolation, WheelEventRedispatchToTheSourceFrameIsRejected)
{
    HTTPServer server({
        // A non-passive wheel listener makes the main frame's process handle the event, rather than only the UI process.
        { "/mainframe"_s, { makeString("<script>addEventListener('wheel', () => { }, { passive: false })</script>"_s, mainFrameTextWithCrossOriginIframe) } },
        { "/iframe"_s, { "<body>subframe text</body>"_s } }
    }, HTTPServer::Protocol::HttpsProxy);

    auto [webView, navigationDelegate] = loadedViewForEventRedispatch(server);
    // std::optional<ScrollingNodeID>, std::optional<WheelScrollGestureState>, bool handled, then std::optional<RemoteUserInputEventData>.
    countEventRequestsAndForgeRedispatchToTheSourceFrame(webView.get(), @"WebPage_HandleWheelEvent", @"[{ type: 'bool', value: 0 }, { type: 'bool', value: 0 }, { type: 'bool', value: 0 }, { type: 'bool', value: 1 }, ...remote]");
    [webView wheelEventAtPoint:CGPointMake(10, 590) wheelDelta:CGSizeMake(0, -10)];
    expectEventRedispatchToTheSourceFrameIsRejected(webView.get(), @"WebPage_HandleWheelEvent");
}

TEST(SiteIsolation, ModifierFlagsHitTestRedispatchToTheSourceFrameIsRejected)
{
    HTTPServer server({
        { "/mainframe"_s, { mainFrameTextWithCrossOriginIframe } },
        { "/iframe"_s, { "<body>subframe text</body>"_s } }
    }, HTTPServer::Protocol::HttpsProxy);

    auto location = NSMakePoint(10, 590);
    LocalEventMonitorSwizzler localMonitorSwizzler;
    // The flags-changed monitor takes the mouse location from the window, which a test can't move.
    InstanceMethodSwizzler mouseLocationSwizzler {
        NSWindow.class,
        @selector(mouseLocationOutsideOfEventStream),
        imp_implementationWithBlock(^{
            return location;
        })
    };

    auto [webView, navigationDelegate] = loadedViewForEventRedispatch(server);
    [webView _createFlagsChangedEventMonitorForTesting];
    // Variant<WebHitTestResultData, RemoteUserInputEventData>, then OptionSet<WebEventModifier>.
    countEventRequestsAndForgeRedispatchToTheSourceFrame(webView.get(), @"WebPage_PerformHitTestForModifierFlagsChangeOnMouseEvent", @"[{ type: 'uint8_t', value: 1 }, ...remote, { type: 'uint8_t', value: 0 }]");
    localMonitorSwizzler.sendEventToMonitor([NSEvent mouseEventWithType:NSEventTypeMouseMoved location:location modifierFlags:NSEventModifierFlagCommand timestamp:0 windowNumber:[[webView hostWindow] windowNumber] context:nil eventNumber:0 clickCount:0 pressure:0]);
    expectEventRedispatchToTheSourceFrameIsRejected(webView.get(), @"WebPage_PerformHitTestForModifierFlagsChangeOnMouseEvent");
}

} // namespace TestWebKitAPI
#endif
#if ENABLE(IPC_TESTING_API)
namespace TestWebKitAPI {

// acceptsFirstMouse asks the main frame's process, then each process that answers with a frame hosted by another
// process, in a loop that blocks the UI process. A web process controls those answers, so the UI process must only
// follow one to a frame inside the part of this page that the answering process hosts, and must kill a process that
// sends any other.

static std::pair<RetainPtr<TestWKWebView>, RetainPtr<TestNavigationDelegate>> loadedViewForAcceptsFirstMouseRedispatch(WKWebViewConfiguration *configuration, NSString *url)
{
    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegate(configuration, CGRectMake(0, 0, 800, 600));
    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:url]]];
    [navigationDelegate waitForDidFinishNavigation];
    return { webView, navigationDelegate };
}

static RetainPtr<WKWebViewConfiguration> acceptsFirstMouseRedispatchConfiguration(const HTTPServer& server)
{
    RetainPtr configuration = server.httpsProxyConfiguration();
    setFeatureEnabled(configuration.get(), @"IPCTestingAPIEnabled", true);
    return configuration;
}

// AppKit only asks a view in an inactive window whether it accepts the first mouse, and WebKit only says yes over a
// range selection. TestWKWebView's own window is always key.
static RetainPtr<NSWindow> moveToInactiveWindowWithSelection(TestWKWebView *webView)
{
    [webView objectByEvaluatingJavaScript:@"getSelection().setBaseAndExtent(document.body.firstChild, 0, document.body.firstChild, 4); true"];
    RetainPtr window = adoptNS([[NSWindow alloc] initWithContentRect:[webView frame] styleMask:NSWindowStyleMaskBorderless backing:NSBackingStoreBuffered defer:NO]);
    [[window contentView] addSubview:webView];
    [webView waitForNextPresentationUpdate];
    EXPECT_FALSE([window isKeyWindow]);
    return window;
}

static void sendAcceptsFirstMouseOverMainFrameText(TestWKWebView *webView, NSWindow *window)
{
    // The window's coordinates are flipped.
    NSPoint location = NSMakePoint(10, NSHeight([webView frame]) - 10);
    [webView acceptsFirstMouse:[NSEvent mouseEventWithType:NSEventTypeLeftMouseDown location:location modifierFlags:0 timestamp:0 windowNumber:window.windowNumber context:nil eventNumber:1 clickCount:1 pressure:1]];
}

static RetainPtr<NSString> acceptsFirstMouseFrameIdentifier(TestWKWebView *webView)
{
    return [webView stringByEvaluatingJavaScript:@"IPC.frameID[0].toString()"];
}

// Counts the RequestAcceptsFirstMouse messages the web view's main frame process receives. If a target frame is given,
// answers the first few as if the mouse were over that frame, hosted by another process. Stopping after a few keeps a
// UI process that follows every answer from looping forever.
static void countAcceptsFirstMouseRequestsAndForgeRedispatch(TestWKWebView *webView, NSString *forgedTargetFrameID = nil)
{
    // The forged answer has to arrive within the UI process's 250 ms wait, so look up the message names up front.
    [webView objectByEvaluatingJavaScript:[NSString stringWithFormat:@"window.acceptsFirstMouseRequestCount = 0;"
        "const requestName = IPC.messages.WebPage_RequestAcceptsFirstMouse.name;"
        "const answerName = IPC.messages.WebPageProxy_HandleAcceptsFirstMouse.name;"
        "IPC.addIncomingMessageListener('UI', message => {"
        "    if (message.name !== requestName)"
        "        return;"
        "    ++window.acceptsFirstMouseRequestCount;"
        "    const target = '%@';"
        "    if (!target || window.acceptsFirstMouseRequestCount > 3)"
        "        return;"
        "    IPC.sendMessage('UI', IPC.pageID, answerName, ["
        "        { type: 'uint8_t', value: 1 },"
        "        { type: 'FrameID', value: [BigInt(target)] },"
        "        { type: 'double', value: 10 },"
        "        { type: 'double', value: 10 },"
        "    ]);"
        "}); true", forgedTargetFrameID ?: @""]];
}

static int acceptsFirstMouseRequestCount(TestWKWebView *webView)
{
    return [[webView objectByEvaluatingJavaScript:@"window.acceptsFirstMouseRequestCount"] intValue];
}

TEST(SiteIsolation, AcceptsFirstMouseRedispatchToTheSourceFrameIsRejected)
{
    HTTPServer server({
        { "/mainframe"_s, { mainFrameTextWithCrossOriginIframe } },
        { "/iframe"_s, { "<body>subframe text</body>"_s } }
    }, HTTPServer::Protocol::HttpsProxy);

    auto [webView, navigationDelegate] = loadedViewForAcceptsFirstMouseRedispatch(acceptsFirstMouseRedispatchConfiguration(server).get(), @"https://example.com/mainframe");
    RetainPtr window = moveToInactiveWindowWithSelection(webView.get());
    __block bool didTerminate = false;
    navigationDelegate.get().webContentProcessDidTerminate = ^(WKWebView *, _WKProcessTerminationReason) {
        didTerminate = true;
    };

    // Following this answer would send the same request back to the same process, so the process that sent it is killed.
    countAcceptsFirstMouseRequestsAndForgeRedispatch(webView.get(), acceptsFirstMouseFrameIdentifier(webView.get()).get());
    sendAcceptsFirstMouseOverMainFrameText(webView.get(), window.get());
    EXPECT_TRUE(Util::runFor(&didTerminate, 5_s));
}

TEST(SiteIsolation, AcceptsFirstMouseRedispatchToFrameInAnotherPageIsRejected)
{
    HTTPServer server({
        { "/mainframe"_s, { mainFrameTextWithCrossOriginIframe } },
        { "/iframe"_s, { "<body>subframe text</body>"_s } },
        { "/other"_s, { "<body>another page</body>"_s } }
    }, HTTPServer::Protocol::HttpsProxy);

    RetainPtr configuration = acceptsFirstMouseRedispatchConfiguration(server);
    auto [webView, navigationDelegate] = loadedViewForAcceptsFirstMouseRedispatch(configuration.get(), @"https://example.com/mainframe");
    auto [otherWebView, otherNavigationDelegate] = loadedViewForAcceptsFirstMouseRedispatch(configuration.get(), @"https://apple.com/other");
    EXPECT_NE([webView _webProcessIdentifier], [otherWebView _webProcessIdentifier]);
    RetainPtr window = moveToInactiveWindowWithSelection(webView.get());
    __block bool didTerminate = false;
    navigationDelegate.get().webContentProcessDidTerminate = ^(WKWebView *, _WKProcessTerminationReason) {
        didTerminate = true;
    };

    // Following this answer would send the request into the other page's process, so the process that sent it is killed.
    countAcceptsFirstMouseRequestsAndForgeRedispatch(otherWebView.get());
    countAcceptsFirstMouseRequestsAndForgeRedispatch(webView.get(), acceptsFirstMouseFrameIdentifier(otherWebView.get()).get());
    sendAcceptsFirstMouseOverMainFrameText(webView.get(), window.get());
    EXPECT_TRUE(Util::runFor(&didTerminate, 5_s));
    EXPECT_EQ(0, acceptsFirstMouseRequestCount(otherWebView.get()));
}

} // namespace TestWebKitAPI
#endif
#endif
