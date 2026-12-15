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
#endif
#if PLATFORM(MAC)
#import "Helpers/mac/AppKitSPI.h"
#import <pal/spi/mac/NSApplicationSPI.h>
#import <pal/spi/mac/NSSpellCheckerSPI.h>
#endif
#if ENABLE(IMAGE_ANALYSIS)
#import "Helpers/cocoa/ImageAnalysisTestingUtilities.h"
#import <pal/spi/cocoa/VisionKitCoreSPI.h>
#import <pal/cocoa/VisionKitCoreSoftLink.h>
#endif

@interface WKWebView ()
- (void)paste:(id)sender;
@end
#if HAVE(UIFINDINTERACTION)
// Forward declare UITextSearching methods
@interface WKWebView () <UITextSearching>
- (void)didBeginTextSearchOperation;
@end
#endif
#if PLATFORM(MAC)
@interface WKWebView ()
- (void)toggleContinuousSpellChecking:(id)sender;
@end
#endif

@interface SiteIsolationTextManipulationDelegate : NSObject <_WKTextManipulationDelegate>
- (void)_webView:(WKWebView *)webView didFindTextManipulationItems:(NSArray<_WKTextManipulationItem *> *)items;
@property (nonatomic, readonly, copy) NSArray<_WKTextManipulationItem *> *items;
@end

@implementation SiteIsolationTextManipulationDelegate {
    RetainPtr<NSMutableArray> _items;
}

- (instancetype)init
{
    if (!(self = [super init]))
        return nil;
    _items = adoptNS([[NSMutableArray alloc] init]);
    return self;
}

- (void)_webView:(WKWebView *)webView didFindTextManipulationItems:(NSArray<_WKTextManipulationItem *> *)items
{
    [_items addObjectsFromArray:items];
}

- (NSArray<_WKTextManipulationItem *> *)items
{
    return _items.get();
}
@end
#if PLATFORM(MAC)
namespace TestWebKitAPI {

void siteIsolationWriteImageDataToPasteboard(NSString *type, NSData *data)
{
    [NSPasteboard.generalPasteboard declareTypes:@[type] owner:nil];
    [NSPasteboard.generalPasteboard setData:data forType:type];
}

TEST(SiteIsolation, PasteGIF)
{
    auto mainframeHTML = "<script>"
    "    window.events = [];"
    "    addEventListener('message', function(event) {"
    "        window.events.push(event.data);"
    "    });"
    "</script>"
    "<iframe width='300' height='300' src='https://domain2.com/subframe'></iframe>"_s;

    auto subframeHTML = "<body>"
    "<div id='editor' contenteditable style=\"height:100%; width: 100%;\"></div>"
    "<script>"
    "const editor = document.getElementById('editor');"
    "editor.focus();"
    "editor.addEventListener('paste', (event) => { window.parent.postMessage(event.clipboardData.files[0].name, '*'); });"
    "</script>"
    "</body>"_s;

    HTTPServer server({
        { "/mainframe"_s, { mainframeHTML } },
        { "/subframe"_s, { subframeHTML } }
    }, HTTPServer::Protocol::HttpsProxy);
    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegate(server, CGRectMake(0, 0, 800, 600));

    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://domain1.com/mainframe"]]];
    [navigationDelegate waitForDidFinishNavigation];

    CGPoint eventLocationInWindow = [webView convertPoint:CGPointMake(20, 20) toView:nil];
    [webView mouseEnterAtPoint:eventLocationInWindow];
    [webView mouseMoveToPoint:eventLocationInWindow withFlags:0];
    [webView mouseDownAtPoint:eventLocationInWindow simulatePressure:NO];
    [webView mouseUpAtPoint:eventLocationInWindow];
    [webView waitForPendingMouseEvents];

    auto *data = [NSData dataWithContentsOfFile:[NSBundle.test_resourcesBundle pathForResource:@"sunset-in-cupertino-400px" ofType:@"gif"]];
    siteIsolationWriteImageDataToPasteboard(UTTypeGIF.identifier, data);
    [webView paste:nil];

    [webView mouseEnterAtPoint:eventLocationInWindow];
    [webView mouseMoveToPoint:eventLocationInWindow withFlags:0];
    [webView mouseDownAtPoint:eventLocationInWindow simulatePressure:NO];
    [webView mouseUpAtPoint:eventLocationInWindow];
    [webView waitForPendingMouseEvents];

    NSArray<NSString *> *events = [webView objectByEvaluatingJavaScript:@"window.events"];
    EXPECT_EQ(1U, events.count);
    EXPECT_WK_STREQ("image.gif", events[0]);
}

} // namespace TestWebKitAPI
#endif
#if PLATFORM(MAC)
namespace TestWebKitAPI {

TEST(SiteIsolation, AppKitText)
{
    HTTPServer server({
        { "/mainframe"_s, { "<iframe id='iframe' src='https://domain2.com/subframe'></iframe>"_s } },
        { "/subframe"_s, { "<html><body><input id='input' value='test'></input></body></html>"_s } }
    }, HTTPServer::Protocol::HttpsProxy);
    auto configuration = server.httpsProxyConfiguration();
    enableSiteIsolation(configuration);
    RetainPtr webView = adoptNS([[TestWKWebView alloc] initWithFrame:NSMakeRect(0, 0, 800, 600) configuration:configuration]);
    RetainPtr navigationDelegate = adoptNS([TestNavigationDelegate new]);
    [navigationDelegate allowAnyTLSCertificate];
    webView.get().navigationDelegate = navigationDelegate.get();

    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://domain1.com/mainframe"]]];
    [navigationDelegate waitForDidFinishNavigation];
    RetainPtr childFrameInfo = [webView firstChildFrame];
    auto textLocation = NSMakePoint(23, 564);
    while ("TEST"_s != String([webView stringByEvaluatingJavaScript:@"input.value" inFrame:childFrameInfo.get()])) {
        [webView sendClickAtPoint:textLocation];
        Util::runFor(10_ms);
        [webView uppercaseWord:nil];
        Util::runFor(10_ms);
    }
    while ("test"_s != String([webView stringByEvaluatingJavaScript:@"input.value" inFrame:childFrameInfo.get()])) {
        [webView sendClickAtPoint:textLocation];
        Util::runFor(10_ms);
        [webView lowercaseWord:nil];
        Util::runFor(10_ms);
    }
    while ("Test"_s != String([webView stringByEvaluatingJavaScript:@"input.value" inFrame:childFrameInfo.get()])) {
        [webView sendClickAtPoint:textLocation];
        Util::runFor(10_ms);
        [webView capitalizeWord:nil];
        Util::runFor(10_ms);
    }
}

TEST(SiteIsolation, HandleAcceptedCandidateInCrossOriginIframe)
{
    HTTPServer server({
        { "/mainframe"_s, { "<iframe src='https://domain2.com/subframe'></iframe>"_s } },
        { "/subframe"_s, { "<body><input id='input' value='a'></body>"_s } }
    }, HTTPServer::Protocol::HttpsProxy);
    auto configuration = server.httpsProxyConfiguration();
    enableSiteIsolation(configuration);
    RetainPtr webView = adoptNS([[TestWKWebView alloc] initWithFrame:NSMakeRect(0, 0, 800, 600) configuration:configuration]);
    RetainPtr navigationDelegate = adoptNS([TestNavigationDelegate new]);
    [navigationDelegate allowAnyTLSCertificate];
    webView.get().navigationDelegate = navigationDelegate.get();
    [webView _setContinuousSpellCheckingEnabledForTesting:YES];

    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://domain1.com/mainframe"]]];
    [navigationDelegate waitForDidFinishNavigation];

    RetainPtr childFrameInfo = [webView firstChildFrame];
    RetainPtr candidate = [NSTextCheckingResult replacementCheckingResultWithRange:NSMakeRange(0, 0) replacementString:@"b"];

    // Accept a candidate while the cross-origin iframe's input is focused with its text selected.
    // The IPC must reach the iframe's process; if it is routed to the main frame the candidate is
    // dropped (the main process has no local focused frame) and the input is never updated.
    // Use WithUserGesture because Element::focus() is a no-op for cross-origin non-main-frame
    // iframes without a user gesture.
    while ("b"_s != String([webView stringByEvaluatingJavaScript:@"input.value" inFrame:childFrameInfo.get()])) {
        [webView objectByEvaluatingJavaScriptWithUserGesture:@"input.focus(); input.select()" inFrame:childFrameInfo.get()];
        Util::runFor(10_ms);
        [webView _forceRequestCandidates];
        Util::runFor(10_ms);
        [webView _handleAcceptedCandidate:candidate.get()];
        Util::runFor(10_ms);
    }
}

static NSArray<NSTextCheckingResult *> *swizzledCheckStringForMisspelledWord(id, SEL, NSString *stringToCheck, NSRange, NSTextCheckingTypes types, NSDictionary *, NSInteger, NSOrthography **, NSInteger *)
{
    NSRange range = [stringToCheck rangeOfString:@"zzr"];
    if (range.location == NSNotFound || !(types & NSTextCheckingTypeSpelling))
        return @[ ];
    return @[ [NSTextCheckingResult spellCheckingResultWithRange:range] ];
}

TEST(SiteIsolation, ToggleContinuousSpellCheckingInCrossOriginIframe)
{
    HTTPServer server({
        { "/mainframe"_s, { "<iframe id='iframe' src='https://domain2.com/subframe'></iframe>"_s } },
        { "/subframe"_s, { "<body contenteditable></body>"_s } }
    }, HTTPServer::Protocol::HttpsProxy);
    RetainPtr configuration = [WKWebViewConfiguration _test_configurationWithTestPlugInClassName:@"WebProcessPlugInWithInternals" configureJSCForTesting:YES];
    RetainPtr storeConfiguration = adoptNS([[_WKWebsiteDataStoreConfiguration alloc] initNonPersistentConfiguration]);
    [storeConfiguration setHTTPSProxy:[NSURL URLWithString:[NSString stringWithFormat:@"https://127.0.0.1:%d/", server.port()]]];
    [configuration setWebsiteDataStore:adoptNS([[WKWebsiteDataStore alloc] _initWithConfiguration:storeConfiguration.get()]).get()];
    enableSiteIsolation(configuration.get());
    RetainPtr webView = adoptNS([[TestWKWebView<NSTextInputClient> alloc] initWithFrame:NSMakeRect(0, 0, 800, 600) configuration:configuration.get()]);
    RetainPtr navigationDelegate = adoptNS([TestNavigationDelegate new]);
    [navigationDelegate allowAnyTLSCertificate];
    webView.get().navigationDelegate = navigationDelegate.get();

    InstanceMethodSwizzler checkStringSwizzler {
        NSSpellChecker.sharedSpellChecker.class,
        @selector(checkString:range:types:options:inSpellDocumentWithTag:orthography:wordCount:),
        reinterpret_cast<IMP>(swizzledCheckStringForMisspelledWord)
    };

    [webView _setContinuousSpellCheckingEnabledForTesting:NO];
    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://domain1.com/mainframe"]]];
    [navigationDelegate waitForDidFinishNavigation];

    [webView evaluateJavaScript:@"document.getElementById('iframe').focus()" completionHandler:nil];
    RetainPtr childFrame = [webView firstChildFrame];
    while (![childFrame _isFocused])
        childFrame = [webView firstChildFrame];
    [webView objectByEvaluatingJavaScript:@"getSelection().setPosition(document.body)" inFrame:childFrame.get()];

    auto spellingMarkerCount = [&] {
        return [[webView objectByEvaluatingJavaScript:@"internals.markerCountForNode(document.body.firstChild, 'spelling')" inFrame:childFrame.get()] intValue];
    };

    [webView toggleContinuousSpellChecking:nil];
    [webView insertText:@"zzr " replacementRange:NSMakeRange(0, 0)];
    EXPECT_TRUE(Util::waitFor([&] {
        return spellingMarkerCount() > 0;
    }));

    [webView toggleContinuousSpellChecking:nil];
    EXPECT_TRUE(Util::waitFor([&] {
        return !spellingMarkerCount();
    }));
}

TEST(SiteIsolation, SetMarkedTextInCrossOriginIframe)
{
    HTTPServer server({
        { "/mainframe"_s, { "<iframe src='https://domain2.com/subframe'></iframe>"_s } },
        { "/subframe"_s, { "<body><input id='input'></body>"_s } }
    }, HTTPServer::Protocol::HttpsProxy);
    auto configuration = server.httpsProxyConfiguration();
    enableSiteIsolation(configuration);
    // setMarkedText:selectedRange:replacementRange: and unmarkText are NSTextInputClient methods;
    // parameterize the type so the compiler sees them (WKWebView conforms via a private category).
    RetainPtr webView = adoptNS([[TestWKWebView<NSTextInputClient> alloc] initWithFrame:NSMakeRect(0, 0, 800, 600) configuration:configuration]);
    RetainPtr navigationDelegate = adoptNS([TestNavigationDelegate new]);
    [navigationDelegate allowAnyTLSCertificate];
    webView.get().navigationDelegate = navigationDelegate.get();

    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://domain1.com/mainframe"]]];
    [navigationDelegate waitForDidFinishNavigation];

    RetainPtr childFrameInfo = [webView firstChildFrame];

    // Set marked (composition) text while the cross-origin iframe's input is focused.
    // setMarkedText: routes to WebViewImpl::setMarkedText -> WebPageProxy::setCompositionAsync.
    // The IPC must reach the iframe's process; if it is routed to the main frame the composition
    // is dropped (the main process has no local focused frame) and the input is never updated.
    // Use WithUserGesture because Element::focus() is a no-op for cross-origin non-main-frame
    // iframes without a user gesture. The loop is bounded so a regression fails via the assertion
    // below rather than hanging forever.
    bool markedTextLanded = false;
    for (unsigned attempt = 0; attempt < 500 && !markedTextLanded; ++attempt) {
        [webView objectByEvaluatingJavaScriptWithUserGesture:@"input.focus(); input.select()" inFrame:childFrameInfo.get()];
        Util::runFor(10_ms);
        [webView setMarkedText:@"hello" selectedRange:NSMakeRange(5, 0) replacementRange:NSMakeRange(NSNotFound, 0)];
        Util::runFor(10_ms);
        markedTextLanded = "hello"_s == String([webView stringByEvaluatingJavaScript:@"input.value" inFrame:childFrameInfo.get()]);
    }
    EXPECT_TRUE(markedTextLanded);

    // Confirm the composition. unmarkText routes to WebViewImpl::unmarkText ->
    // WebPageProxy::confirmCompositionAsync, which must also reach the focused (sub)frame's
    // process; the committed value must remain in the iframe's input.
    [webView unmarkText];
    Util::runFor(10_ms);
    EXPECT_WK_STREQ("hello", [webView stringByEvaluatingJavaScript:@"input.value" inFrame:childFrameInfo.get()]);
}

TEST(SiteIsolation, TypingInCrossOriginIframeScrollsMainFrameToCaret)
{
    HTTPServer server({
        { "/mainframe"_s, { "<body style='margin: 0; height: 3000px'><iframe id='iframe' style='position: absolute; left: 0; top: 1500px; width: 400px; height: 300px; border: none' src='https://b.com/field'></iframe></body>"_s } },
        { "/mainframeWithGrandchild"_s, { "<body style='margin: 0; height: 3000px'><iframe id='iframe' style='position: absolute; left: 0; top: 1500px; width: 400px; height: 300px; border: none' src='https://b.com/child'></iframe></body>"_s } },
        { "/child"_s, { "<body style='margin: 0'><iframe style='position: absolute; left: 0; top: 0; width: 300px; height: 150px; border: none' src='https://c.com/field'></iframe></body>"_s } },
        { "/field"_s, { "<body style='margin: 0'><input id='input' style='position: absolute; left: 0; top: 0'></body>"_s } },
    }, HTTPServer::Protocol::HttpsProxy);

    for (bool isFieldInGrandchildFrame : { false, true }) {
        SCOPED_TRACE(isFieldInGrandchildFrame ? "field in a cross-site grandchild frame" : "field in a cross-site child frame");
        auto [webView, navigationDelegate] = siteIsolatedViewAndDelegate(server, CGRectMake(0, 0, 800, 600));
        [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:isFieldInGrandchildFrame ? @"https://a.com/mainframeWithGrandchild" : @"https://a.com/mainframe"]]];
        [navigationDelegate waitForDidFinishNavigation];

        auto fieldFrameInfo { [&webView, isFieldInGrandchildFrame] {
            RetainPtr childFrame { [webView mainFrame].childFrames.firstObject };
            return isFieldInGrandchildFrame ? [childFrame childFrames].firstObject.info : [childFrame info];
        } };
        RetainPtr frame { fieldFrameInfo() };
        ASSERT_TRUE(frame);
        [webView objectByEvaluatingJavaScriptWithUserGesture:@"input.focus({ preventScroll: true })" inFrame:frame];
        ASSERT_TRUE(Util::waitFor([&] {
            return static_cast<bool>([fieldFrameInfo() _isFocused]);
        }));
        [webView objectByEvaluatingJavaScript:@"scrollTo(0, 0); true"];
        [webView waitForNextPresentationUpdate];
        EXPECT_EQ(0, [[webView objectByEvaluatingJavaScript:@"scrollY"] doubleValue]);

        [webView typeCharacter:'a'];
        EXPECT_TRUE(Util::waitFor([&] {
            return static_cast<bool>([[webView stringByEvaluatingJavaScript:@"input.value" inFrame:frame] isEqualToString:@"a"]);
        }));
        double fieldBottom { [[webView objectByEvaluatingJavaScript:@"input.getBoundingClientRect().bottom" inFrame:frame] doubleValue] };
        RetainPtr fieldIntersectsViewportScript { [NSString stringWithFormat:@"(() => { const top = iframe.getBoundingClientRect().top; return scrollY > 0 && top + %f > 0 && top < innerHeight; })()", fieldBottom] };
        EXPECT_TRUE(Util::waitFor([&] {
            return static_cast<bool>([[webView objectByEvaluatingJavaScript:fieldIntersectsViewportScript] boolValue]);
        }));
    }
}

static void checkFirstRectForCharacterRangeInCrossOriginIframe(const String& mainframeHTML, const String& subframeHTML, void (^prepareBeforeFocusing)(TestWKWebView *, WKFrameInfo *) = nil)
{
    HTTPServer server({
        { "/control"_s, { "<body style='margin: 0'><input id='input' style='position: absolute; left: 120px; top: 130px;' value='test'></body>"_s } },
        { "/mainframe"_s, { mainframeHTML } },
        { "/subframe"_s, { subframeHTML } }
    }, HTTPServer::Protocol::HttpsProxy);
    RetainPtr configuration = server.httpsProxyConfiguration();
    enableSiteIsolation(configuration);
    RetainPtr webView = adoptNS([[TestWKWebView alloc] initWithFrame:NSMakeRect(0, 0, 800, 600) configuration:configuration]);
    RetainPtr navigationDelegate = adoptNS([TestNavigationDelegate new]);
    [navigationDelegate allowAnyTLSCertificate];
    webView.get().navigationDelegate = navigationDelegate.get();

    auto firstRectForRange = [webView] {
        __block bool done = false;
        __block NSRect result = NSZeroRect;
        [static_cast<id<NSTextInputClient_Async>>(webView.get()) firstRectForCharacterRange:NSMakeRange(0, 1) completionHandler:^(NSRect rect, NSRange) {
            result = rect;
            done = true;
        }];
        Util::run(&done);
        return result;
    };

    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://domain1.com/control"]]];
    [navigationDelegate waitForDidFinishNavigation];
    [webView stringByEvaluatingJavaScript:@"input.focus()"];
    [webView waitForNextPresentationUpdate];
    NSRect controlRect = firstRectForRange();
    EXPECT_FALSE(NSIsEmptyRect(controlRect));

    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://domain1.com/mainframe"]]];
    [navigationDelegate waitForDidFinishNavigation];
    RetainPtr childFrameInfo = [webView firstChildFrame];

    if (prepareBeforeFocusing)
        prepareBeforeFocusing(webView, childFrameInfo);

    // Focus is a no-op for cross-origin non-main-frame iframes without a user gesture; retry until
    // it lands (bounded, so a regression fails the assertion below rather than hanging).
    // If the query is routed to the wrong process (the main frame's, which has no focused element),
    // it silently returns an empty rect forever.
    NSRect rect = NSZeroRect;
    EXPECT_TRUE(Util::waitFor([&] {
        [webView objectByEvaluatingJavaScriptWithUserGesture:@"input.focus()" inFrame:childFrameInfo.get()];
        [webView waitForNextPresentationUpdate];
        rect = firstRectForRange();
        return !NSIsEmptyRect(rect);
    }, 500));

    EXPECT_NEAR(rect.origin.x, controlRect.origin.x, 2);
    EXPECT_NEAR(rect.origin.y, controlRect.origin.y, 2);
}

static ASCIILiteral defaultCrossOriginIframeInputHTML = "<body style='margin: 0'><input id='input' style='position: absolute; left: 20px; top: 30px;' value='test'></body>"_s;

static ASCIILiteral tallCrossOriginIframeInputHTML = "<body style='margin: 0; min-height: 1000px'><input id='input' style='position: absolute; left: 20px; top: 530px;' value='test'></body>"_s;

TEST(SiteIsolation, FirstRectForCharacterRangeInCrossOriginIframe)
{
    checkFirstRectForCharacterRangeInCrossOriginIframe(
        "<body style='margin: 0'><iframe id='iframe' style='margin: 100px; width: 400px; height: 300px; border: none;' src='https://domain2.com/subframe'></iframe></body>"_s,
        defaultCrossOriginIframeInputHTML
    );
}

TEST(SiteIsolation, FirstRectForCharacterRangeInCrossOriginIframeWithScrolledMainFrame)
{
    checkFirstRectForCharacterRangeInCrossOriginIframe(
        "<body style='margin: 0; height: 2000px'><iframe id='iframe' style='display: block; margin-left: 100px; margin-top: 500px; width: 400px; height: 300px; border: none;' src='https://domain2.com/subframe'></iframe></body>"_s,
        defaultCrossOriginIframeInputHTML,
        ^(TestWKWebView *webView, WKFrameInfo *) {
            [webView objectByEvaluatingJavaScript:@"window.scrollTo(0, 400)"];
            EXPECT_TRUE(Util::waitFor([&] {
                return [[webView objectByEvaluatingJavaScript:@"window.scrollY"] intValue] == 400;
            }));
            [webView waitForNextPresentationUpdate];
        }
    );
}

TEST(SiteIsolation, FirstRectForCharacterRangeInScrolledCrossOriginIframe)
{
    checkFirstRectForCharacterRangeInCrossOriginIframe(
        "<body style='margin: 0'><iframe id='iframe' style='margin: 100px; width: 400px; height: 300px; border: none;' src='https://domain2.com/subframe'></iframe></body>"_s,
        tallCrossOriginIframeInputHTML,
        ^(TestWKWebView *webView, WKFrameInfo *childFrameInfo) {
            [webView objectByEvaluatingJavaScript:@"window.scrollTo(0, 500)" inFrame:childFrameInfo];
            EXPECT_TRUE(Util::waitFor([&] {
                return [[webView objectByEvaluatingJavaScript:@"window.scrollY" inFrame:childFrameInfo] intValue] == 500;
            }));
            [webView waitForNextPresentationUpdate];
        }
    );
}

TEST(SiteIsolation, FirstRectForCharacterRangeInScrolledCrossOriginIframeWithScrolledMainFrame)
{
    checkFirstRectForCharacterRangeInCrossOriginIframe(
        "<body style='margin: 0; height: 2000px'><iframe id='iframe' style='display: block; margin-left: 100px; margin-top: 500px; width: 400px; height: 300px; border: none;' src='https://domain2.com/subframe'></iframe></body>"_s,
        tallCrossOriginIframeInputHTML,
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

static bool didReturnCorrectionPanelGrammarMarker = false;

static bool didShowCorrectionPanelIndicator = false;

static NSRect capturedCorrectionPanelAnchorRect = NSZeroRect;

static NSArray<NSTextCheckingResult *> *swizzledCheckStringForCorrectionPanelAnchor(id, SEL, NSString *stringToCheck, NSRange, NSTextCheckingTypes types, NSDictionary *, NSInteger, NSOrthography **, NSInteger *)
{
    NSRange phraseRange = [stringToCheck rangeOfString:@"go in then"];
    if (phraseRange.location == NSNotFound)
        return @[ ];

    RetainPtr results = adoptNS([[NSMutableArray alloc] init]);
    if (types & NSTextCheckingTypeSpelling)
        [results addObject:[NSTextCheckingResult spellCheckingResultWithRange:phraseRange]];
    if (types & NSTextCheckingTypeGrammar) {
        NSRange grammarRange = NSMakeRange(phraseRange.location + 3, phraseRange.length - 3);
        NSDictionary *detail = @{
            NSGrammarRange: [NSValue valueWithRange:NSMakeRange(0, grammarRange.length)],
            NSGrammarCorrections: @[ @"in the" ],
        };
        [results addObject:[NSTextCheckingResult grammarCheckingResultWithRange:grammarRange details:@[ detail ]]];
        didReturnCorrectionPanelGrammarMarker = true;
    }
    return results.autorelease();
}

using CorrectionPanelIndicatorCompletionHandler = void (^)(NSString *);

static void swizzledShowCorrectionIndicatorCapturingAnchorRect(id, SEL, NSCorrectionIndicatorType, NSString *, NSArray<NSString *> *, NSRect anchorRect, NSView *, CorrectionPanelIndicatorCompletionHandler completionHandler)
{
    capturedCorrectionPanelAnchorRect = anchorRect;
    didShowCorrectionPanelIndicator = true;
    if (completionHandler)
        completionHandler(nil);
}

static NSString * const correctionPanelTestText = @"Let's go in then store\n";

static NSRect triggerCorrectionPanelAndCaptureAnchorRect(TestWKWebView<NSTextInputClient> *webView, WKFrameInfo *frame)
{
    didReturnCorrectionPanelGrammarMarker = false;
    didShowCorrectionPanelIndicator = false;
    capturedCorrectionPanelAnchorRect = NSZeroRect;

    auto evaluate = [webView, frame](NSString *script) {
        if (frame)
            [webView objectByEvaluatingJavaScript:script inFrame:frame];
        else
            [webView objectByEvaluatingJavaScript:script];
    };

    evaluate(@"getSelection().setPosition(document.body)");
    [webView insertText:correctionPanelTestText replacementRange:NSMakeRange(0, 0)];
    [webView waitForNextPresentationUpdate];

    EXPECT_TRUE(Util::runFor(&didReturnCorrectionPanelGrammarMarker, 2_s));

    // Establish an old selection in a different word so respondToChangedSelection fires below.
    evaluate(@"(() => { const r = document.createRange(); r.setStart(document.body.firstChild, 19); r.collapse(true); const s = getSelection(); s.removeAllRanges(); s.addRange(r); })()");
    [webView waitForNextPresentationUpdate];

    // End-of-word for the caret in "then" is offset 16, matching both markers' endOffsets.
    evaluate(@"(() => { const r = document.createRange(); r.setStart(document.body.firstChild, 14); r.collapse(true); const s = getSelection(); s.removeAllRanges(); s.addRange(r); })()");

    Util::runFor(&didShowCorrectionPanelIndicator, 3_s);
    return capturedCorrectionPanelAnchorRect;
}

static void checkCorrectionPanelAnchorInCrossOriginIframe(const String& mainframeHTML, const String& subframeHTML, void (^prepareBeforeTyping)(TestWKWebView<NSTextInputClient> *, WKFrameInfo *) = nil)
{
    HTTPServer server({
        { "/control"_s, { "<body contenteditable style='margin: 100px 0 0 100px; font-family: monospace; font-size: 24px; width: 500px;'></body>"_s } },
        { "/mainframe"_s, { mainframeHTML } },
        { "/subframe"_s, { subframeHTML } }
    }, HTTPServer::Protocol::HttpsProxy);
    RetainPtr configuration = server.httpsProxyConfiguration();
    enableSiteIsolation(configuration);
    RetainPtr webView = adoptNS([[TestWKWebView<NSTextInputClient> alloc] initWithFrame:NSMakeRect(0, 0, 800, 600) configuration:configuration.get()]);
    RetainPtr navigationDelegate = adoptNS([TestNavigationDelegate new]);
    [navigationDelegate allowAnyTLSCertificate];
    webView.get().navigationDelegate = navigationDelegate.get();

    InstanceMethodSwizzler checkStringSwizzler {
        NSSpellChecker.sharedSpellChecker.class,
        @selector(checkString:range:types:options:inSpellDocumentWithTag:orthography:wordCount:),
        reinterpret_cast<IMP>(swizzledCheckStringForCorrectionPanelAnchor)
    };
    InstanceMethodSwizzler showIndicatorSwizzler {
        NSSpellChecker.sharedSpellChecker.class,
        @selector(showCorrectionIndicatorOfType:primaryString:alternativeStrings:forStringInRect:view:completionHandler:),
        reinterpret_cast<IMP>(swizzledShowCorrectionIndicatorCapturingAnchorRect)
    };

    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://domain1.com/control"]]];
    [navigationDelegate waitForDidFinishNavigation];
    [webView _setContinuousSpellCheckingEnabledForTesting:YES];
    [webView _setGrammarCheckingEnabledForTesting:YES];
    NSRect controlRect = triggerCorrectionPanelAndCaptureAnchorRect(webView.get(), nil);
    EXPECT_TRUE(didShowCorrectionPanelIndicator);

    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://domain1.com/mainframe"]]];
    [navigationDelegate waitForDidFinishNavigation];
    [webView _setContinuousSpellCheckingEnabledForTesting:YES];
    [webView _setGrammarCheckingEnabledForTesting:YES];
    RetainPtr childFrameInfo = [webView firstChildFrame];

    // focus() is a no-op for cross-origin non-main-frame iframes without a user gesture; retry
    // until the child frame reports itself as focused.
    [webView evaluateJavaScript:@"document.getElementById('iframe').focus()" completionHandler:nil];
    while (![childFrameInfo _isFocused])
        childFrameInfo = [webView firstChildFrame];

    if (prepareBeforeTyping)
        prepareBeforeTyping(webView.get(), childFrameInfo.get());

    NSRect rect = triggerCorrectionPanelAndCaptureAnchorRect(webView.get(), childFrameInfo.get());

    // If the anchor rect were left in the iframe's local root-view coordinates instead of being
    // converted to main-frame view coordinates, this would not match the control's on-screen position.
    EXPECT_TRUE(didShowCorrectionPanelIndicator);
    EXPECT_NEAR(rect.origin.x, controlRect.origin.x, 2);
    EXPECT_NEAR(rect.origin.y, controlRect.origin.y, 2);
}

static ASCIILiteral defaultCrossOriginIframeEditableBodyHTML = "<body contenteditable style='margin: 0; font-family: monospace; font-size: 24px;'></body>"_s;

static ASCIILiteral tallCrossOriginIframeEditableBodyHTML = "<body contenteditable style='margin: 0; padding-top: 500px; min-height: 1000px; font-family: monospace; font-size: 24px;'></body>"_s;

TEST(SiteIsolation, CorrectionPanelAnchorInCrossOriginIframe)
{
    checkCorrectionPanelAnchorInCrossOriginIframe(
        "<body style='margin: 0'><iframe id='iframe' style='margin: 100px; width: 500px; height: 300px; border: none;' src='https://domain2.com/subframe'></iframe></body>"_s,
        defaultCrossOriginIframeEditableBodyHTML
    );
}

TEST(SiteIsolation, CorrectionPanelAnchorInCrossOriginIframeWithScrolledMainFrame)
{
    checkCorrectionPanelAnchorInCrossOriginIframe(
        "<body style='margin: 0; height: 2000px'><iframe id='iframe' style='display: block; margin-left: 100px; margin-top: 500px; width: 500px; height: 300px; border: none;' src='https://domain2.com/subframe'></iframe></body>"_s,
        defaultCrossOriginIframeEditableBodyHTML,
        ^(TestWKWebView<NSTextInputClient> *webView, WKFrameInfo *) {
            [webView objectByEvaluatingJavaScript:@"window.scrollTo(0, 400)"];
            EXPECT_TRUE(Util::waitFor([&] {
                return [[webView objectByEvaluatingJavaScript:@"window.scrollY"] intValue] == 400;
            }));
            [webView waitForNextPresentationUpdate];
        }
    );
}

TEST(SiteIsolation, CorrectionPanelAnchorInScrolledCrossOriginIframe)
{
    checkCorrectionPanelAnchorInCrossOriginIframe(
        "<body style='margin: 0'><iframe id='iframe' style='margin: 100px; width: 500px; height: 300px; border: none;' src='https://domain2.com/subframe'></iframe></body>"_s,
        tallCrossOriginIframeEditableBodyHTML,
        ^(TestWKWebView<NSTextInputClient> *webView, WKFrameInfo *childFrameInfo) {
            [webView objectByEvaluatingJavaScript:@"window.scrollTo(0, 500)" inFrame:childFrameInfo];
            EXPECT_TRUE(Util::waitFor([&] {
                return [[webView objectByEvaluatingJavaScript:@"window.scrollY" inFrame:childFrameInfo] intValue] == 500;
            }));
            [webView waitForNextPresentationUpdate];
        }
    );
}

TEST(SiteIsolation, CorrectionPanelAnchorInScrolledCrossOriginIframeWithScrolledMainFrame)
{
    checkCorrectionPanelAnchorInCrossOriginIframe(
        "<body style='margin: 0; height: 2000px'><iframe id='iframe' style='display: block; margin-left: 100px; margin-top: 500px; width: 500px; height: 300px; border: none;' src='https://domain2.com/subframe'></iframe></body>"_s,
        tallCrossOriginIframeEditableBodyHTML,
        ^(TestWKWebView<NSTextInputClient> *webView, WKFrameInfo *childFrameInfo) {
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

static NSRect triggerDictationAlternativesAndCaptureAnchorRect(TestWKWebView<NSTextInputClient> *webView, WKFrameInfo *frame)
{
    didShowCorrectionPanelIndicator = false;
    capturedCorrectionPanelAnchorRect = NSZeroRect;

    auto evaluate = [webView, frame](NSString *script) {
        if (frame)
            [webView objectByEvaluatingJavaScript:script inFrame:frame];
        else
            [webView objectByEvaluatingJavaScript:script];
    };

    evaluate(@"getSelection().setPosition(document.body)");
    RetainPtr alternatives = adoptNS([[NSTextAlternatives alloc] initWithPrimaryString:@"hello" alternativeStrings:@[ @"yellow" ]]);
    RetainPtr string = adoptNS([[NSMutableAttributedString alloc] initWithString:@"hello world"]);
    [string addAttribute:NSTextAlternativesAttributeName value:alternatives.get() range:NSMakeRange(0, 5)];
    [webView insertText:string.get() replacementRange:NSMakeRange(NSNotFound, 0)];
    [webView waitForNextPresentationUpdate];

    // Establish an old selection in a different word so respondToChangedSelection fires below.
    evaluate(@"getSelection().setPosition(document.body.firstChild, 8)");
    [webView waitForNextPresentationUpdate];

    // End-of-word for the caret in "hello" is offset 5, matching the dictation alternatives marker's endOffset.
    evaluate(@"getSelection().setPosition(document.body.firstChild, 2)");

    Util::runFor(&didShowCorrectionPanelIndicator, 3_s);
    return capturedCorrectionPanelAnchorRect;
}

static void checkDictationAlternativesAnchorInCrossOriginIframe(const String& mainframeHTML, const String& subframeHTML, void (^prepareBeforeTyping)(TestWKWebView<NSTextInputClient> *, WKFrameInfo *) = nil)
{
    HTTPServer server({
        { "/control"_s, { "<body contenteditable style='margin: 100px 0 0 100px; font-family: monospace; font-size: 24px; width: 500px;'></body>"_s } },
        { "/mainframe"_s, { mainframeHTML } },
        { "/subframe"_s, { subframeHTML } }
    }, HTTPServer::Protocol::HttpsProxy);
    RetainPtr configuration = server.httpsProxyConfiguration();
    enableSiteIsolation(configuration);
    RetainPtr webView = adoptNS([[TestWKWebView<NSTextInputClient> alloc] initWithFrame:NSMakeRect(0, 0, 800, 600) configuration:configuration.get()]);
    RetainPtr navigationDelegate = adoptNS([TestNavigationDelegate new]);
    [navigationDelegate allowAnyTLSCertificate];
    webView.get().navigationDelegate = navigationDelegate.get();

    InstanceMethodSwizzler showIndicatorSwizzler {
        NSSpellChecker.sharedSpellChecker.class,
        @selector(showCorrectionIndicatorOfType:primaryString:alternativeStrings:forStringInRect:view:completionHandler:),
        reinterpret_cast<IMP>(swizzledShowCorrectionIndicatorCapturingAnchorRect)
    };

    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://domain1.com/control"]]];
    [navigationDelegate waitForDidFinishNavigation];
    NSRect controlRect = triggerDictationAlternativesAndCaptureAnchorRect(webView.get(), nil);
    EXPECT_TRUE(didShowCorrectionPanelIndicator);

    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://domain1.com/mainframe"]]];
    [navigationDelegate waitForDidFinishNavigation];
    RetainPtr childFrameInfo = [webView firstChildFrame];

    // focus() is a no-op for cross-origin non-main-frame iframes without a user gesture; retry
    // until the child frame reports itself as focused.
    [webView evaluateJavaScript:@"document.getElementById('iframe').focus()" completionHandler:nil];
    while (![childFrameInfo _isFocused])
        childFrameInfo = [webView firstChildFrame];

    if (prepareBeforeTyping)
        prepareBeforeTyping(webView.get(), childFrameInfo.get());

    NSRect rect = triggerDictationAlternativesAndCaptureAnchorRect(webView.get(), childFrameInfo.get());

    // If the anchor rect were left in the iframe's local root-view coordinates instead of being
    // converted to main-frame view coordinates, this would not match the control's on-screen position.
    EXPECT_TRUE(didShowCorrectionPanelIndicator);
    EXPECT_NEAR(rect.origin.x, controlRect.origin.x, 2);
    EXPECT_NEAR(rect.origin.y, controlRect.origin.y, 2);
}

TEST(SiteIsolation, DictationAlternativesAnchorInCrossOriginIframe)
{
    checkDictationAlternativesAnchorInCrossOriginIframe(
        "<body style='margin: 0'><iframe id='iframe' style='margin: 100px; width: 500px; height: 300px; border: none;' src='https://domain2.com/subframe'></iframe></body>"_s,
        defaultCrossOriginIframeEditableBodyHTML
    );
}

TEST(SiteIsolation, DictationAlternativesAnchorInCrossOriginIframeWithScrolledMainFrame)
{
    checkDictationAlternativesAnchorInCrossOriginIframe(
        "<body style='margin: 0; height: 2000px'><iframe id='iframe' style='display: block; margin-left: 100px; margin-top: 500px; width: 500px; height: 300px; border: none;' src='https://domain2.com/subframe'></iframe></body>"_s,
        defaultCrossOriginIframeEditableBodyHTML,
        ^(TestWKWebView<NSTextInputClient> *webView, WKFrameInfo *) {
            [webView objectByEvaluatingJavaScript:@"window.scrollTo(0, 400)"];
            EXPECT_TRUE(Util::waitFor([&] {
                return [[webView objectByEvaluatingJavaScript:@"window.scrollY"] intValue] == 400;
            }));
            [webView waitForNextPresentationUpdate];
        }
    );
}

TEST(SiteIsolation, DictationAlternativesAnchorInScrolledCrossOriginIframe)
{
    checkDictationAlternativesAnchorInCrossOriginIframe(
        "<body style='margin: 0'><iframe id='iframe' style='margin: 100px; width: 500px; height: 300px; border: none;' src='https://domain2.com/subframe'></iframe></body>"_s,
        tallCrossOriginIframeEditableBodyHTML,
        ^(TestWKWebView<NSTextInputClient> *webView, WKFrameInfo *childFrameInfo) {
            [webView objectByEvaluatingJavaScript:@"window.scrollTo(0, 500)" inFrame:childFrameInfo];
            EXPECT_TRUE(Util::waitFor([&] {
                return [[webView objectByEvaluatingJavaScript:@"window.scrollY" inFrame:childFrameInfo] intValue] == 500;
            }));
            [webView waitForNextPresentationUpdate];
        }
    );
}

TEST(SiteIsolation, DictationAlternativesAnchorInScrolledCrossOriginIframeWithScrolledMainFrame)
{
    checkDictationAlternativesAnchorInCrossOriginIframe(
        "<body style='margin: 0; height: 2000px'><iframe id='iframe' style='display: block; margin-left: 100px; margin-top: 500px; width: 500px; height: 300px; border: none;' src='https://domain2.com/subframe'></iframe></body>"_s,
        tallCrossOriginIframeEditableBodyHTML,
        ^(TestWKWebView<NSTextInputClient> *webView, WKFrameInfo *childFrameInfo) {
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

static bool shouldReportBadGrammar = false;

static RetainPtr<NSString> stringForGrammarReview;

static BlockPtr<void(NSInteger, NSArray<NSTextCheckingResult *> *)> grammarReviewCompletionHandler;

static NSArray<NSTextCheckingResult *> *badGrammarResults(NSString *string)
{
    NSRange range = [string rangeOfString:@"in then"];
    if (range.location == NSNotFound)
        return @[ ];
    NSDictionary *detail = @{
        NSGrammarRange: [NSValue valueWithRange:NSMakeRange(0, range.length)],
        NSGrammarCorrections: @[ @"in the" ],
    };
    return @[ [NSTextCheckingResult grammarCheckingResultWithRange:range details:@[ detail ]] ];
}

static NSArray<NSTextCheckingResult *> *swizzledCheckStringForGrammarReview(id, SEL, NSString *stringToCheck, NSRange, NSTextCheckingTypes types, NSDictionary *, NSInteger, NSOrthography **, NSInteger *)
{
    if (!shouldReportBadGrammar || !(types & NSTextCheckingTypeGrammar))
        return @[ ];
    return badGrammarResults(stringToCheck);
}

using GrammarReviewCompletionHandler = void (^)(NSInteger, NSArray<NSTextCheckingResult *> *);

static NSInteger swizzledRequestGrammarReview(id, SEL, NSString *stringToCheck, NSRange, NSString *, NSDictionary *, GrammarReviewCompletionHandler completionHandler)
{
    if ([stringToCheck containsString:@"in then"]) {
        stringForGrammarReview = stringToCheck;
        grammarReviewCompletionHandler = makeBlockPtr(completionHandler);
    }
    return 0;
}

TEST(SiteIsolation, ExtendedProofreadingGrammarMarkerInCrossOriginIframe)
{
    shouldReportBadGrammar = false;
    stringForGrammarReview = nil;
    grammarReviewCompletionHandler = nullptr;

    HTTPServer server({
        { "/mainframe"_s, { mainFrameTextWithCrossOriginIframe } },
        { "/iframe"_s, { "<body contenteditable></body>"_s } }
    }, HTTPServer::Protocol::HttpsProxy);

    InstanceMethodSwizzler checkStringSwizzler {
        NSSpellChecker.sharedSpellChecker.class,
        @selector(checkString:range:types:options:inSpellDocumentWithTag:orthography:wordCount:),
        reinterpret_cast<IMP>(swizzledCheckStringForGrammarReview)
    };
    InstanceMethodSwizzler requestGrammarCheckingSwizzler {
        NSSpellChecker.sharedSpellChecker.class,
        @selector(requestGrammarCheckingOfString:range:language:options:completionHandler:),
        reinterpret_cast<IMP>(swizzledRequestGrammarReview)
    };

    RetainPtr configuration = [WKWebViewConfiguration _test_configurationWithTestPlugInClassName:@"WebProcessPlugInWithInternals" configureJSCForTesting:YES];
    [configuration setWebsiteDataStore:[server.httpsProxyConfiguration() websiteDataStore]];
    setFeatureEnabled(configuration.get(), @"ExtendedProofreadingEnabled", true);
    auto [webView, navigationDelegate, childFrame] = webViewWithFocusedCrossOriginIframe(server, configuration.get());
    [webView _setContinuousSpellCheckingEnabledForTesting:YES];
    [webView _setGrammarCheckingEnabledForTesting:YES];
    [webView objectByEvaluatingJavaScriptWithUserGesture:@"document.body.focus()" inFrame:childFrame.get()];

    [webView objectByEvaluatingJavaScript:@"getSelection().setPosition(document.body)" inFrame:childFrame.get()];
    [(id<NSTextInputClient>)webView.get() insertText:@"Let's go in then store\n" replacementRange:NSMakeRange(NSNotFound, 0)];
    ASSERT_TRUE(Util::waitFor([] {
        return !!grammarReviewCompletionHandler;
    }));

    shouldReportBadGrammar = true;
    grammarReviewCompletionHandler(0, badGrammarResults(stringForGrammarReview.get()));
    EXPECT_TRUE(Util::waitFor([&] {
        return [[webView objectByEvaluatingJavaScript:@"internals.markerCountForNode(document.body.firstChild, 'grammar')" inFrame:childFrame.get()] intValue] > 0;
    }));

    shouldReportBadGrammar = false;
    stringForGrammarReview = nil;
    grammarReviewCompletionHandler = nullptr;
}

} // namespace TestWebKitAPI
#endif

namespace TestWebKitAPI {

TEST(SiteIsolation, FindStringInFrame)
{
    HTTPServer server({
        { "/mainframe"_s, { "<iframe src='https://domain2.com/subframe'></iframe>"_s } },
        { "/subframe"_s, { "<p>Hello world</p>"_s } }
    }, HTTPServer::Protocol::HttpsProxy);
    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegate(server);

    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://domain1.com/mainframe"]]];
    [navigationDelegate waitForDidFinishNavigation];

    RetainPtr findConfiguration = adoptNS([[WKFindConfiguration alloc] init]);
    EXPECT_TRUE([[webView findStringAndWait:@"Hello World" withConfiguration:findConfiguration.get()] matchFound]);
    EXPECT_FALSE([[webView findStringAndWait:@"Missing string" withConfiguration:findConfiguration.get()] matchFound]);
}

TEST(SiteIsolation, FindStringInNestedFrame)
{
    HTTPServer server({
        { "/mainframe"_s, { "<iframe src='https://domain2.com/subframe'></iframe>"_s } },
        { "/subframe"_s, { "<iframe src='https://domain3.com/nested_subframe'></iframe>"_s } },
        { "/nested_subframe"_s, { "<p>Hello world</p>"_s } }
    }, HTTPServer::Protocol::HttpsProxy);
    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegate(server);

    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://domain1.com/mainframe"]]];
    [navigationDelegate waitForDidFinishNavigation];

    RetainPtr findConfiguration = adoptNS([[WKFindConfiguration alloc] init]);
    EXPECT_TRUE([[webView findStringAndWait:@"Hello World" withConfiguration:findConfiguration.get()] matchFound]);
    EXPECT_FALSE([[webView findStringAndWait:@"Missing string" withConfiguration:findConfiguration.get()] matchFound]);
}

} // namespace TestWebKitAPI

#if PLATFORM(MAC)
namespace TestWebKitAPI {

static CGRect findIndicatorRectInIsolatedIframe(int mainFrameScrollY, CGFloat topObscuredInset = 0, bool setInsetsAfterLoad = false)
{
    HTTPServer server({
        { "/mainframe"_s, { "<body style='margin: 0; height: 2000px'><iframe style='display: block; margin-left: 100px; margin-top: 500px; width: 400px; height: 300px; border: none;' src='https://domain2.com/subframe'></iframe></body>"_s } },
        { "/subframe"_s, { "<!DOCTYPE html><body style='margin: 0'><p style='margin: 50px'>Hello world</p></body>"_s } }
    }, HTTPServer::Protocol::HttpsProxy);

    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegate(server, CGRectMake(0, 0, 800, 600));

    if (topObscuredInset) {
        [webView _setAutomaticallyAdjustsContentInsets:NO];
        if (!setInsetsAfterLoad)
            [webView setObscuredContentInsets:NSEdgeInsetsMake(topObscuredInset, 0, 0, 0)];
    }

    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://domain1.com/mainframe"]]];
    [navigationDelegate waitForDidFinishNavigation];
    [webView waitForNextPresentationUpdate];

    if (topObscuredInset && setInsetsAfterLoad) {
        [webView setObscuredContentInsets:NSEdgeInsetsMake(topObscuredInset, 0, 0, 0)];
        [webView waitForNextPresentationUpdate];
    }

    if (mainFrameScrollY) {
        [webView objectByEvaluatingJavaScript:[NSString stringWithFormat:@"window.scrollTo(0, %d)", mainFrameScrollY]];
        while ([[webView objectByEvaluatingJavaScript:@"window.scrollY"] intValue] != mainFrameScrollY)
            Util::spinRunLoop();
        [webView waitForNextPresentationUpdate];
    }

    [webView _findString:@"Hello world" options:_WKFindOptionsCaseInsensitive | _WKFindOptionsWrapAround | _WKFindOptionsShowFindIndicator | _WKFindOptionsShowOverlay maxCount:1];

    CGRect rect = CGRectNull;
    while (CGRectIsNull(rect)) {
        Util::spinRunLoop();
        rect = [webView _textIndicatorBoundingRectForTesting];
    }
    return rect;
}

TEST(SiteIsolation, FindStringIndicatorPositionInIsolatedIframe)
{
    auto rect = findIndicatorRectInIsolatedIframe(0);

    EXPECT_NEAR(CGRectGetMinX(rect), 150, 5);
    EXPECT_NEAR(CGRectGetMinY(rect), 550, 5);
    EXPECT_GE(CGRectGetMinY(rect), 500);
    EXPECT_LE(CGRectGetMaxY(rect), 800);
}

TEST(SiteIsolation, FindStringIndicatorPositionWithScrolledMainFrame)
{
    auto rect = findIndicatorRectInIsolatedIframe(400);

    EXPECT_NEAR(CGRectGetMinX(rect), 150, 5);
    EXPECT_NEAR(CGRectGetMinY(rect), 150, 5);
}

TEST(SiteIsolation, FindStringIndicatorPositionWithObscuredContentInsets)
{
    auto rect = findIndicatorRectInIsolatedIframe(0, 100);

    EXPECT_NEAR(CGRectGetMinX(rect), 150, 5);
    EXPECT_NEAR(CGRectGetMinY(rect), 340, 5);
}

TEST(SiteIsolation, FindStringIndicatorPositionWithObscuredContentInsetsChangedAfterLoad)
{
    auto rect = findIndicatorRectInIsolatedIframe(0, 100, true);

    EXPECT_NEAR(CGRectGetMinX(rect), 150, 5);
    EXPECT_NEAR(CGRectGetMinY(rect), 340, 5);
}

} // namespace TestWebKitAPI
#endif

namespace TestWebKitAPI {

TEST(SiteIsolation, FindStringSelection)
{
    auto mainframeHTML = "<p>Hello world</p>"
        "<iframe src='https://domain2.com/subframe'></iframe>"
        "<iframe src='https://domain3.com/subframe'></iframe>"_s;
    HTTPServer server({
        { "/mainframe"_s, { mainframeHTML } },
        { "/subframe"_s, { "<p>Hello world</p>"_s } }
    }, HTTPServer::Protocol::HttpsProxy);
    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegate(server);
    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://domain1.com/mainframe"]]];
    [navigationDelegate waitForDidFinishNavigation];

    RetainPtr findConfiguration = adoptNS([[WKFindConfiguration alloc] init]);
    using SelectionOffsets = std::array<std::pair<int, int>, 3>;
    auto findStringAndValidateResults = [&findConfiguration](TestWKWebView *webView, const SelectionOffsets& offsets) {
        EXPECT_TRUE([[webView findStringAndWait:@"Hello World" withConfiguration:findConfiguration.get()] matchFound]);
        auto mainFrame = [webView mainFrame];
        EXPECT_TRUE([webView selectionRangeHasStartOffset:offsets[0].first endOffset:offsets[0].second inFrame:mainFrame.info]);
        EXPECT_TRUE([webView selectionRangeHasStartOffset:offsets[1].first endOffset:offsets[1].second inFrame:mainFrame.childFrames[0].info]);
        EXPECT_TRUE([webView selectionRangeHasStartOffset:offsets[2].first endOffset:offsets[2].second inFrame:mainFrame.childFrames[1].info]);
    };

    std::array<SelectionOffsets, 4> selectionOffsetsForFrames = { {
        { { { 0, 11 }, { 0, 0 }, { 0, 0 } } },
        { { { 0, 0 }, { 0, 11 }, { 0, 0 } } },
        { { { 0, 0 }, { 0, 0 }, { 0, 11 } } },
        { { { 0, 11 }, { 0, 0 }, { 0, 0 } } }
    } };
    for (auto& offsets : selectionOffsetsForFrames)
        findStringAndValidateResults(webView.get(), offsets);
    findConfiguration.get().backwards = YES;
    for (auto it = selectionOffsetsForFrames.rbegin() + 1; it != selectionOffsetsForFrames.rend(); ++it)
        findStringAndValidateResults(webView.get(), *it);
}

TEST(SiteIsolation, FindStringSelectionWithEmptyFrames)
{
    auto mainframeHTML = "<p>Hello world</p>"
        "<iframe src='https://domain2.com/subframe'></iframe>"
        "<iframe src='https://domain3.com/empty_subframe'></iframe>"
        "<iframe src='https://domain4.com/subframe'></iframe>"
        "<iframe src='https://domain5.com/empty_subframe'></iframe>"_s;
    HTTPServer server({
        { "/mainframe"_s, { mainframeHTML } },
        { "/subframe"_s, { "<p>Hello world</p>"_s } },
        { "/empty_subframe"_s, { ""_s } }
    }, HTTPServer::Protocol::HttpsProxy);
    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegate(server);
    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://domain1.com/mainframe"]]];
    [navigationDelegate waitForDidFinishNavigation];

    RetainPtr findConfiguration = adoptNS([[WKFindConfiguration alloc] init]);
    using SelectionOffsets = std::array<std::pair<int, int>, 3>;
    auto findStringAndValidateResults = [&findConfiguration](TestWKWebView *webView, const SelectionOffsets& offsets) {
        EXPECT_TRUE([[webView findStringAndWait:@"Hello World" withConfiguration:findConfiguration.get()] matchFound]);
        auto mainFrame = [webView mainFrame];
        EXPECT_TRUE([webView selectionRangeHasStartOffset:offsets[0].first endOffset:offsets[0].second inFrame:mainFrame.info]);
        EXPECT_TRUE([webView selectionRangeHasStartOffset:offsets[1].first endOffset:offsets[1].second inFrame:mainFrame.childFrames[0].info]);
        EXPECT_TRUE([webView selectionRangeHasStartOffset:offsets[2].first endOffset:offsets[2].second inFrame:mainFrame.childFrames[2].info]);
    };

    std::array<SelectionOffsets, 4> selectionOffsetsForFrames = { {
        { { { 0, 11 }, { 0, 0 }, { 0, 0 } } },
        { { { 0, 0 }, { 0, 11 }, { 0, 0 } } },
        { { { 0, 0 }, { 0, 0 }, { 0, 11 } } },
        { { { 0, 11 }, { 0, 0 }, { 0, 0 } } }
    } };
    for (auto& offsets : selectionOffsetsForFrames)
        findStringAndValidateResults(webView.get(), offsets);
    findConfiguration.get().backwards = YES;
    for (auto it = selectionOffsetsForFrames.rbegin() + 1; it != selectionOffsetsForFrames.rend(); ++it)
        findStringAndValidateResults(webView.get(), *it);
}

TEST(SiteIsolation, FindStringSelectionNoWrap)
{
    auto mainframeHTML = "<p>Hello world</p>"
        "<iframe src='https://domain2.com/subframe'></iframe>"_s;
    HTTPServer server({
        { "/mainframe"_s, { mainframeHTML } },
        { "/subframe"_s, { "<p>Hello world</p>"_s } }
    }, HTTPServer::Protocol::HttpsProxy);
    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegate(server);
    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://domain1.com/mainframe"]]];
    [navigationDelegate waitForDidFinishNavigation];

    RetainPtr findConfiguration = adoptNS([[WKFindConfiguration alloc] init]);
    findConfiguration.get().wraps = NO;
    using SelectionOffsets = std::array<std::pair<int, int>, 2>;
    auto findStringAndValidateResults = [findConfiguration](TestWKWebView *webView, const SelectionOffsets& offsets) {
        [[webView findStringAndWait:@"Hello World" withConfiguration:findConfiguration.get()] matchFound];
        auto mainFrame = [webView mainFrame];
        EXPECT_TRUE([webView selectionRangeHasStartOffset:offsets[0].first endOffset:offsets[0].second inFrame:mainFrame.info]);
        EXPECT_TRUE([webView selectionRangeHasStartOffset:offsets[1].first endOffset:offsets[1].second inFrame:mainFrame.childFrames[0].info]);
    };

    std::array<SelectionOffsets, 3> selectionOffsetsForFrames = { {
        { { { 0, 11 }, { 0, 0 } } },
        { { { 0, 0 }, { 0, 11 } } },
        { { { 0, 0 }, { 0, 0 } } }
    } };
    for (auto& offsets : selectionOffsetsForFrames)
        findStringAndValidateResults(webView.get(), offsets);
    findConfiguration.get().backwards = YES;
    for (auto it = selectionOffsetsForFrames.rbegin() + 1; it != selectionOffsetsForFrames.rend(); ++it)
        findStringAndValidateResults(webView.get(), *it);
}

TEST(SiteIsolation, FindStringSelectionBackwards)
{
    auto mainframeHTML = "<p>Hello world</p>"
        "<iframe src='https://domain2.com/subframe'></iframe>"
        "<iframe src='https://domain3.com/subframe'></iframe>"_s;
    HTTPServer server({
        { "/mainframe"_s, { mainframeHTML } },
        { "/subframe"_s, { "<p>Hello world</p>"_s } }
    }, HTTPServer::Protocol::HttpsProxy);
    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegate(server);
    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://domain1.com/mainframe"]]];
    [navigationDelegate waitForDidFinishNavigation];

    RetainPtr findConfiguration = adoptNS([[WKFindConfiguration alloc] init]);
    findConfiguration.get().backwards = YES;
    using SelectionOffsets = std::array<std::pair<int, int>, 3>;
    auto findStringAndValidateResults = [&findConfiguration](TestWKWebView *webView, const SelectionOffsets& offsets) {
        EXPECT_TRUE([[webView findStringAndWait:@"Hello World" withConfiguration:findConfiguration.get()] matchFound]);
        auto mainFrame = [webView mainFrame];
        EXPECT_TRUE([webView selectionRangeHasStartOffset:offsets[0].first endOffset:offsets[0].second inFrame:mainFrame.info]);
        EXPECT_TRUE([webView selectionRangeHasStartOffset:offsets[1].first endOffset:offsets[1].second inFrame:mainFrame.childFrames[0].info]);
        EXPECT_TRUE([webView selectionRangeHasStartOffset:offsets[2].first endOffset:offsets[2].second inFrame:mainFrame.childFrames[1].info]);
    };

    std::array<SelectionOffsets, 4> selectionOffsetsForFrames = { {
        { { { 0, 11 }, { 0, 0 }, { 0, 0 } } },
        { { { 0, 0 }, { 0, 0 }, { 0, 11 } } },
        { { { 0, 0 }, { 0, 11 }, { 0, 0 } } },
        { { { 0, 11 }, { 0, 0 }, { 0, 0 } } }
    } };
    for (auto& offsets : selectionOffsetsForFrames)
        findStringAndValidateResults(webView.get(), offsets);
}

TEST(SiteIsolation, FindStringSelectionSameOriginFrames)
{
    auto mainframeHTML = "<p>Hello world</p>"
        "<iframe src='https://domain2.com/subframe'></iframe>"
        "<iframe src='https://domain2.com/subframe'></iframe>"_s;
    HTTPServer server({
        { "/mainframe"_s, { mainframeHTML } },
        { "/subframe"_s, { "<p>Hello world</p>"_s } }
    }, HTTPServer::Protocol::HttpsProxy);
    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegate(server);
    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://domain1.com/mainframe"]]];
    [navigationDelegate waitForDidFinishNavigation];

    RetainPtr findConfiguration = adoptNS([[WKFindConfiguration alloc] init]);
    using SelectionOffsets = std::array<std::pair<int, int>, 3>;
    auto findStringAndValidateResults = [&findConfiguration](TestWKWebView *webView, const SelectionOffsets& offsets) {
        EXPECT_TRUE([[webView findStringAndWait:@"Hello World" withConfiguration:findConfiguration.get()] matchFound]);
        auto mainFrame = [webView mainFrame];
        EXPECT_TRUE([webView selectionRangeHasStartOffset:offsets[0].first endOffset:offsets[0].second inFrame:mainFrame.info]);
        EXPECT_TRUE([webView selectionRangeHasStartOffset:offsets[1].first endOffset:offsets[1].second inFrame:mainFrame.childFrames[0].info]);
        EXPECT_TRUE([webView selectionRangeHasStartOffset:offsets[2].first endOffset:offsets[2].second inFrame:mainFrame.childFrames[1].info]);
    };

    std::array<SelectionOffsets, 4> selectionOffsetsForFrames = { {
        { { { 0, 11 }, { 0, 0 }, { 0, 0 } } },
        { { { 0, 0 }, { 0, 11 }, { 0, 0 } } },
        { { { 0, 0 }, { 0, 0 }, { 0, 11 } } },
        { { { 0, 11 }, { 0, 0 }, { 0, 0 } } }
    } };
    for (auto& offsets : selectionOffsetsForFrames)
        findStringAndValidateResults(webView.get(), offsets);
    findConfiguration.get().backwards = YES;
    for (auto it = selectionOffsetsForFrames.rbegin() + 1; it != selectionOffsetsForFrames.rend(); ++it)
        findStringAndValidateResults(webView.get(), *it);
}

TEST(SiteIsolation, FindStringSelectionNestedFrames)
{
    auto mainframeHTML = "<p>Hello world</p>"
        "<iframe src='https://domain2.com/subframe'></iframe>"
        "<iframe src='https://domain3.com/subframe'></iframe>"_s;
    auto subframeHTML = "<p>Hello world</p>"
        "<iframe src='https://domain4.com/nested_subframe'></iframe>"_s;
    HTTPServer server({
        { "/mainframe"_s, { mainframeHTML } },
        { "/subframe"_s, { subframeHTML } },
        { "/nested_subframe"_s, { "<p>Hello world</p>"_s } }
    }, HTTPServer::Protocol::HttpsProxy);
    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegate(server);
    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://domain1.com/mainframe"]]];
    [navigationDelegate waitForDidFinishNavigation];

    RetainPtr findConfiguration = adoptNS([[WKFindConfiguration alloc] init]);
    using SelectionOffsets = std::array<std::pair<int, int>, 5>;
    auto findStringAndValidateResults = [&findConfiguration](TestWKWebView *webView, const SelectionOffsets& offsets) {
        EXPECT_TRUE([[webView findStringAndWait:@"Hello World" withConfiguration:findConfiguration.get()] matchFound]);
        auto mainFrame = [webView mainFrame];
        EXPECT_TRUE([webView selectionRangeHasStartOffset:offsets[0].first endOffset:offsets[0].second inFrame:mainFrame.info]);
        EXPECT_TRUE([webView selectionRangeHasStartOffset:offsets[1].first endOffset:offsets[1].second inFrame:mainFrame.childFrames[0].info]);
        EXPECT_TRUE([webView selectionRangeHasStartOffset:offsets[2].first endOffset:offsets[2].second inFrame:mainFrame.childFrames[1].info]);
        EXPECT_TRUE([webView selectionRangeHasStartOffset:offsets[3].first endOffset:offsets[3].second inFrame:mainFrame.childFrames[0].childFrames[0].info]);
        EXPECT_TRUE([webView selectionRangeHasStartOffset:offsets[4].first endOffset:offsets[4].second inFrame:mainFrame.childFrames[1].childFrames[0].info]);
    };

    std::array<SelectionOffsets, 5> selectionOffsetsForFrames = { {
        { { { 0, 11 }, { 0, 0 }, { 0, 0 }, { 0, 0 }, { 0, 0 } } },
        { { { 0, 0 }, { 0, 11 }, { 0, 0 }, { 0, 0 }, { 0, 0 } } },
        { { { 0, 0 }, { 0, 0 }, { 0, 0 }, { 0, 11 }, { 0, 0 } } },
        { { { 0, 0 }, { 0, 0 }, { 0, 11 }, { 0, 0 }, { 0, 0 } } },
        { { { 0, 0 }, { 0, 0 }, { 0, 0 }, { 0, 0 }, { 0, 11 } } }
    } };
    for (auto& offsets : selectionOffsetsForFrames)
        findStringAndValidateResults(webView.get(), offsets);
    findConfiguration.get().backwards = YES;
    for (auto it = selectionOffsetsForFrames.rbegin() + 1; it != selectionOffsetsForFrames.rend(); ++it)
        findStringAndValidateResults(webView.get(), *it);
}

TEST(SiteIsolation, FindStringSelectionMultipleMatchesInMainFrame)
{
    auto mainframeHTML = "<p>Hello world Hello world Hello world</p>"
        "<iframe src='https://domain2.com/subframe'></iframe>"_s;
    HTTPServer server({
        { "/mainframe"_s, { mainframeHTML } },
        { "/subframe"_s, { "<p>Hello world</p>"_s } }
    }, HTTPServer::Protocol::HttpsProxy);
    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegate(server);
    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://domain1.com/mainframe"]]];
    [navigationDelegate waitForDidFinishNavigation];

    RetainPtr findConfiguration = adoptNS([[WKFindConfiguration alloc] init]);
    using SelectionOffsets = std::array<std::pair<int, int>, 2>;
    auto findStringAndValidateResults = [&findConfiguration](TestWKWebView *webView, const SelectionOffsets& offsets) {
        EXPECT_TRUE([[webView findStringAndWait:@"Hello World" withConfiguration:findConfiguration.get()] matchFound]);
        auto mainFrame = [webView mainFrame];
        EXPECT_TRUE([webView selectionRangeHasStartOffset:offsets[0].first endOffset:offsets[0].second inFrame:mainFrame.info]);
        EXPECT_TRUE([webView selectionRangeHasStartOffset:offsets[1].first endOffset:offsets[1].second inFrame:mainFrame.childFrames[0].info]);
    };

    std::array<SelectionOffsets, 5> selectionOffsetsForFrames = { {
        { { { 0, 11 }, { 0, 0 } } },
        { { { 12, 23 }, { 0, 0 } } },
        { { { 24, 35 }, { 0, 0 } } },
        { { { 0, 0 }, { 0, 11 } } },
        { { { 0, 11 }, { 0, 0 } } }
    } };
    for (auto& offsets : selectionOffsetsForFrames)
        findStringAndValidateResults(webView.get(), offsets);
    findConfiguration.get().backwards = YES;
    for (auto it = selectionOffsetsForFrames.rbegin() + 1; it != selectionOffsetsForFrames.rend(); ++it)
        findStringAndValidateResults(webView.get(), *it);
}

TEST(SiteIsolation, FindStringSelectionMultipleMatchesInChildFrame)
{
    auto mainframeHTML = "<p>Hello world</p>"
        "<iframe src='https://domain2.com/subframe'></iframe>"_s;
    HTTPServer server({
        { "/mainframe"_s, { mainframeHTML } },
        { "/subframe"_s, { "<p>Hello world Hello world Hello world</p>"_s } }
    }, HTTPServer::Protocol::HttpsProxy);
    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegate(server);
    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://domain1.com/mainframe"]]];
    [navigationDelegate waitForDidFinishNavigation];

    RetainPtr findConfiguration = adoptNS([[WKFindConfiguration alloc] init]);
    using SelectionOffsets = std::array<std::pair<int, int>, 2>;
    auto findStringAndValidateResults = [&findConfiguration](TestWKWebView *webView, const SelectionOffsets& offsets) {
        EXPECT_TRUE([[webView findStringAndWait:@"Hello World" withConfiguration:findConfiguration.get()] matchFound]);
        auto mainFrame = [webView mainFrame];
        EXPECT_TRUE([webView selectionRangeHasStartOffset:offsets[0].first endOffset:offsets[0].second inFrame:mainFrame.info]);
        EXPECT_TRUE([webView selectionRangeHasStartOffset:offsets[1].first endOffset:offsets[1].second inFrame:mainFrame.childFrames[0].info]);
    };

    std::array<SelectionOffsets, 5> selectionOffsetsForFrames = { {
        { { { 0, 11 }, { 0, 0 } } },
        { { { 0, 0 }, { 0, 11 } } },
        { { { 0, 0 }, { 12, 23 } } },
        { { { 0, 0 }, { 24, 35 } } },
        { { { 0, 11 }, { 0, 0 } } }
    } };
    for (auto& offsets : selectionOffsetsForFrames)
        findStringAndValidateResults(webView.get(), offsets);
    findConfiguration.get().backwards = YES;
    for (auto it = selectionOffsetsForFrames.rbegin() + 1; it != selectionOffsetsForFrames.rend(); ++it)
        findStringAndValidateResults(webView.get(), *it);
}

TEST(SiteIsolation, FindStringSelectionSameOriginFrameBeforeWrap)
{
    auto mainframeHTML = "<p>Hello world</p>"
        "<iframe src='https://domain2.com/subframe'></iframe>"
        "<iframe src='https://domain1.com/subframe'></iframe>"_s;
    HTTPServer server({
        { "/mainframe"_s, { mainframeHTML } },
        { "/subframe"_s, { "<p>Hello world</p>"_s } }
    }, HTTPServer::Protocol::HttpsProxy);
    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegate(server);
    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://domain1.com/mainframe"]]];
    [navigationDelegate waitForDidFinishNavigation];

    RetainPtr findConfiguration = adoptNS([[WKFindConfiguration alloc] init]);
    using SelectionOffsets = std::array<std::pair<int, int>, 3>;
    auto findStringAndValidateResults = [&findConfiguration](TestWKWebView *webView, const SelectionOffsets& offsets) {
        EXPECT_TRUE([[webView findStringAndWait:@"Hello World" withConfiguration:findConfiguration.get()] matchFound]);
        auto mainFrame = [webView mainFrame];
        EXPECT_TRUE([webView selectionRangeHasStartOffset:offsets[0].first endOffset:offsets[0].second inFrame:mainFrame.info]);
        EXPECT_TRUE([webView selectionRangeHasStartOffset:offsets[1].first endOffset:offsets[1].second inFrame:mainFrame.childFrames[0].info]);
        EXPECT_TRUE([webView selectionRangeHasStartOffset:offsets[2].first endOffset:offsets[2].second inFrame:mainFrame.childFrames[1].info]);
    };

    std::array<SelectionOffsets, 4> selectionOffsetsForFrames = { {
        { { { 0, 11 }, { 0, 0 }, { 0, 0 } } },
        { { { 0, 0 }, { 0, 11 }, { 0, 0 } } },
        { { { 0, 0 }, { 0, 0 }, { 0, 11 } } },
        { { { 0, 11 }, { 0, 0 }, { 0, 0 } } }
    } };
    for (auto& offsets : selectionOffsetsForFrames)
        findStringAndValidateResults(webView.get(), offsets);
    findConfiguration.get().backwards = YES;
    for (auto it = selectionOffsetsForFrames.rbegin() + 1; it != selectionOffsetsForFrames.rend(); ++it)
        findStringAndValidateResults(webView.get(), *it);
}

static void checkFindStringMatchCount(TestWKWebView *webView, TestNavigationDelegate *navigationDelegate)
{
    RetainPtr findDelegate = adoptNS([[WKWebViewFindStringFindDelegate alloc] init]);
    [webView _setFindDelegate:findDelegate.get()];

    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://domain1.com/mainframe"]]];
    [navigationDelegate waitForDidFinishNavigation];

    RetainPtr findConfiguration = adoptNS([[WKFindConfiguration alloc] init]);
    EXPECT_TRUE([[webView findStringAndWait:@"Hello World" withConfiguration:findConfiguration.get()] matchFound]);
    // Without a counting option this only reports that the string was found.
    EXPECT_EQ(1ul, [findDelegate matchesCount]);

    isDone = false;
    // The main frame's only match is the one the find above selected, and StartInSelection searches
    // past it, so WrapAround is what finds it again. Without it that process reports no match and
    // the total is 2.
    [webView _findString:@"Hello World" options:_WKFindOptionsCaseInsensitive | _WKFindOptionsWrapAround | _WKFindOptionsDetermineMatchIndex maxCount:100];
    Util::run(&isDone);
    EXPECT_EQ(3ul, [findDelegate matchesCount]);
}

static HTTPServer findStringMatchCountServer()
{
    auto mainframeHTML = "<p>Hello world</p>"
        "<iframe src='https://domain2.com/subframe'></iframe>"
        "<iframe src='https://domain3.com/subframe'></iframe>"_s;
    return HTTPServer({
        { "/mainframe"_s, { mainframeHTML } },
        { "/subframe"_s, { "<p>Hello world</p>"_s } }
    }, HTTPServer::Protocol::HttpsProxy);
}

TEST(SiteIsolation, FindStringMatchCount)
{
    auto server = findStringMatchCountServer();
    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegateWithoutSharedProcess(server);
    checkFindStringMatchCount(webView.get(), navigationDelegate.get());
}

TEST(SiteIsolation, FindStringMatchCountWithSharedProcess)
{
    auto server = findStringMatchCountServer();
    auto [webView, navigationDelegate] = siteIsolatedViewWithSharedProcess(server);
    checkFindStringMatchCount(webView.get(), navigationDelegate.get());
}

TEST(SiteIsolation, CountStringMatches)
{
    HTTPServer server({
        { "/mainframe"_s, { "<p>Hello world</p><iframe src='https://webkit.org/subframe'></iframe>"_s } },
        { "/subframe"_s, { "<p>Hello world</p>"_s } }
    }, HTTPServer::Protocol::HttpsProxy);
    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegate(server);
    RetainPtr findConfiguration = adoptNS([[WKFindConfiguration alloc] init]);
    RetainPtr findDelegate = adoptNS([[WKWebViewFindStringFindDelegate alloc] init]);
    [webView _setFindDelegate:findDelegate.get()];
    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://apple.com/mainframe"]]];
    [navigationDelegate waitForDidFinishNavigation];

    [webView _countStringMatches:@"Hello world" options:0 maxCount:100];
    while ([findDelegate matchesCount] != 2)
        Util::spinRunLoop();
}

TEST(SiteIsolation, HideFindUIClearsTextMatchMarkersInFrame)
{
    HTTPServer server({
        { "/mainframe"_s, { "<p>Hello world</p><iframe src='https://domain2.com/subframe'></iframe>"_s } },
        { "/subframe"_s, { "<p>Hello world</p>"_s } }
    }, HTTPServer::Protocol::HttpsProxy);
    RetainPtr configuration = [WKWebViewConfiguration _test_configurationWithTestPlugInClassName:@"WebProcessPlugInWithInternals" configureJSCForTesting:YES];
    [configuration setWebsiteDataStore:server.httpsProxyConfiguration().websiteDataStore];
    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegate(configuration);
    RetainPtr findDelegate = adoptNS([[WKWebViewFindStringFindDelegate alloc] init]);
    [webView _setFindDelegate:findDelegate.get()];
    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://domain1.com/mainframe"]]];
    [navigationDelegate waitForDidFinishNavigation];

    auto* mainFrameInfo = [webView mainFrame].info;
    RetainPtr childFrame = [webView firstChildFrame];
    auto textMatchMarkerCount = [&](WKFrameInfo *frame) {
        return [[webView objectByEvaluatingJavaScript:@"internals.markerCountForNode(document.querySelector('p').firstChild, 'textmatch')" inFrame:frame] unsignedIntValue];
    };

    [webView _countStringMatches:@"Hello world" options:_WKFindOptionsShowOverlay maxCount:100];
    while ([findDelegate matchesCount] != 2)
        Util::spinRunLoop();
    EXPECT_EQ(1u, textMatchMarkerCount(mainFrameInfo));
    EXPECT_EQ(1u, textMatchMarkerCount(childFrame.get()));

    [webView _hideFindUI];
    EXPECT_TRUE(Util::waitFor([&] {
        return !textMatchMarkerCount(mainFrameInfo) && !textMatchMarkerCount(childFrame.get());
    }));
}

TEST(SiteIsolation, FindStringMatchIndexAcrossFrames)
{
    auto mainframeHTML = "<p>word word</p>"
        "<iframe src='https://domain2.com/subframe'></iframe>"_s;
    HTTPServer server({
        { "/mainframe"_s, { mainframeHTML } },
        { "/subframe"_s, { "<p>word word</p>"_s } }
    }, HTTPServer::Protocol::HttpsProxy);

    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegate(server, CGRectMake(0, 0, 800, 600));

    RetainPtr findDelegate = adoptNS([[WKWebViewFindStringFindDelegate alloc] init]);
    [webView _setFindDelegate:findDelegate.get()];

    [webView loadURL:[NSURL URLWithString:@"https://domain1.com/mainframe"]];
    [navigationDelegate waitForDidFinishNavigation];

    auto findNextWord = [&] {
        isDone = false;
        [webView _findString:@"word" options:_WKFindOptionsWrapAround | _WKFindOptionsDetermineMatchIndex maxCount:100];
        Util::run(&isDone);
    };

    findNextWord();
    EXPECT_EQ(4u, [findDelegate matchesCount]);
    EXPECT_EQ(0, [findDelegate matchIndex]);

    findNextWord();
    EXPECT_EQ(4u, [findDelegate matchesCount]);
    EXPECT_EQ(1, [findDelegate matchIndex]);

    findNextWord();
    EXPECT_EQ(4u, [findDelegate matchesCount]);
    EXPECT_EQ(2, [findDelegate matchIndex]);

    findNextWord();
    EXPECT_EQ(4u, [findDelegate matchesCount]);
    EXPECT_EQ(3, [findDelegate matchIndex]);
}

TEST(SiteIsolation, CountStringMatchesOverflowSaturates)
{
    HTTPServer server({
        { "/mainframe"_s, { "<p>word word word</p><iframe src='https://domain2.com/subframe'></iframe>"_s } },
        { "/subframe"_s, { "<p>word</p>"_s } }
    }, HTTPServer::Protocol::HttpsProxy);
    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegate(server);
    RetainPtr findDelegate = adoptNS([[WKWebViewFindStringFindDelegate alloc] init]);
    [webView _setFindDelegate:findDelegate.get()];
    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://domain1.com/mainframe"]]];
    [navigationDelegate waitForDidFinishNavigation];

    isDone = false;
    [webView _countStringMatches:@"word" options:0 maxCount:2];
    Util::run(&isDone);

    EXPECT_EQ(static_cast<uint32_t>(kWKMoreThanMaximumMatchCount), [findDelegate matchesCount]);

    isDone = false;
    [webView _countStringMatches:@"word" options:0 maxCount:3];
    Util::run(&isDone);

    EXPECT_EQ(static_cast<uint32_t>(kWKMoreThanMaximumMatchCount), [findDelegate matchesCount]);
}

TEST(SiteIsolation, SynchronouslyExecuteEditCommandSelectAll)
{
    HTTPServer server({
        { "/example"_s, { "<iframe id='iframe' src='https://webkit.org/frame'></iframe>"_s } },
        { "/frame"_s, { "test"_s } }
    }, HTTPServer::Protocol::HttpsProxy);
    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegate(server);

    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/example"]]];
    [navigationDelegate waitForDidFinishNavigation];

    RetainPtr childFrame = [webView firstChildFrame];
    [webView evaluateJavaScript:@"document.getElementById('iframe').focus()" completionHandler:nil];
    while (![childFrame _isFocused])
        childFrame = [webView firstChildFrame];

    [webView _synchronouslyExecuteEditCommand:@"SelectAll" argument:nil];
    while (![webView selectionRangeHasStartOffset:0 endOffset:4 inFrame:childFrame.get()])
        Util::spinRunLoop();
}

} // namespace TestWebKitAPI

#if PLATFORM(MAC)
namespace TestWebKitAPI {

TEST(SiteIsolation, SelectAll)
{
    HTTPServer server({
        { "/example"_s, { "<iframe id='iframe' src='https://webkit.org/frame'></iframe>"_s } },
        { "/frame"_s, { "test"_s } }
    }, HTTPServer::Protocol::HttpsProxy);
    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegate(server);
    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/example"]]];
    [navigationDelegate waitForDidFinishNavigation];

    RetainPtr childFrame = [webView firstChildFrame];
    [webView evaluateJavaScript:@"document.getElementById('iframe').focus()" completionHandler:nil];
    while (![childFrame _isFocused])
        childFrame = [webView firstChildFrame];

    [webView selectAll:nil];
    while (![webView selectionRangeHasStartOffset:0 endOffset:4 inFrame:childFrame.get()])
        Util::spinRunLoop();
}

} // namespace TestWebKitAPI
#endif

namespace TestWebKitAPI {

RetainPtr<_WKTextManipulationToken> createToken(NSString *identifier, NSString *content)
{
    RetainPtr<_WKTextManipulationToken> token = adoptNS([[_WKTextManipulationToken alloc] init]);
    [token setIdentifier: identifier];
    [token setContent: content];
    return token;
}

static RetainPtr<_WKTextManipulationItem> createItem(NSString *itemIdentifier, const Vector<RetainPtr<_WKTextManipulationToken>>& tokens)
{
    RetainPtr<NSMutableArray> wkTokens = adoptNS([[NSMutableArray alloc] init]);
    for (auto& token : tokens)
        [wkTokens addObject:token.get()];

    return adoptNS([[_WKTextManipulationItem alloc] initWithIdentifier:itemIdentifier tokens:wkTokens.get()]);
}

TEST(SiteIsolation, CompleteTextManipulation)
{
    static constexpr auto mainFrameBytes = R"TESTRESOURCE(
    <div id='text'>mainframe content</div>
    <script>
        function getTextContent() {
            window.webkit.messageHandlers.testHandler.postMessage(document.getElementById('text').innerHTML);
        }
        function getIframeTextContent() {
            document.getElementById('iframe').contentWindow.postMessage('print', '*');
        }
        function postResult(event) {
            window.webkit.messageHandlers.testHandler.postMessage(event.data);
        }
        addEventListener('message', postResult, false);
    </script>
    <iframe id='iframe' src='https://apple.com/apple'></iframe>
    )TESTRESOURCE"_s;

    static constexpr auto iframeBytes = R"TESTRESOURCE(
    <div id='text'>iframe content</div>
    <script>
        addEventListener('message', () => {
            let textElement = document.getElementById('text');
            parent.postMessage(textElement.innerHTML, '*');
        }, false);
        parent.postMessage('loaded', '*');
    </script>
    )TESTRESOURCE"_s;

    HTTPServer server({
        { "/example"_s, { mainFrameBytes } },
        { "/apple"_s, { iframeBytes } },
    }, HTTPServer::Protocol::HttpsProxy);

    bool didLoad = false;
    bool didReceiveMainFrameContent = false;
    bool didReceiveIframeContent = false;
    auto webViewAndDelegates = makeSiteIsolatedWebViewAndDelegates(server);
    [webViewAndDelegates.messageHandler addMessage:@"loaded" withHandler:[&] {
        didLoad = true;
    }];
    [webViewAndDelegates.messageHandler addMessage:@"MAINFRAME CONTENT" withHandler:[&] {
        didReceiveMainFrameContent = true;
    }];
    [webViewAndDelegates.messageHandler addMessage:@"IFRAME CONTENT" withHandler:[&] {
        didReceiveIframeContent = true;
    }];
    RetainPtr webView = webViewAndDelegates.webView;
    RetainPtr textManipulationDelegate = adoptNS([[SiteIsolationTextManipulationDelegate alloc] init]);
    [webView _setTextManipulationDelegate:textManipulationDelegate.get()];
    RetainPtr manipulationConfiguration = adoptNS([[_WKTextManipulationConfiguration alloc] init]);
    manipulationConfiguration.get().includeSubframes = YES;

    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/example"]]];
    Util::run(&didLoad);

    [webView _startTextManipulationsWithConfiguration:manipulationConfiguration.get() completion:^{ }];
    while ([textManipulationDelegate items].count < 2)
        Util::spinRunLoop();

    RetainPtr items = [textManipulationDelegate items];
    auto sortFunction = ^(_WKTextManipulationItem *item1, _WKTextManipulationItem *item2) {
        auto value1 = [NSNumber numberWithBool:item1.isSubframe];
        auto value2 = [NSNumber numberWithBool:item2.isSubframe];
        return [value1 compare:value2];
    };
    RetainPtr sortedItems = [items.get() sortedArrayUsingComparator:sortFunction];
    EXPECT_EQ(items.get().count, 2UL);
    auto firstItem = [sortedItems objectAtIndex:0];
    auto secondItem = [sortedItems objectAtIndex:1];
    EXPECT_EQ(firstItem.isSubframe, NO);
    EXPECT_EQ(firstItem.isCrossSiteSubframe, NO);
    EXPECT_EQ(firstItem.tokens.count, 1UL);
    EXPECT_STREQ("mainframe content", firstItem.tokens[0].content.UTF8String);
    EXPECT_EQ(secondItem.isSubframe, YES);
    EXPECT_EQ(secondItem.isCrossSiteSubframe, YES);
    EXPECT_EQ(secondItem.tokens.count, 1UL);
    EXPECT_STREQ("iframe content", secondItem.tokens[0].content.UTF8String);

    __block bool done = false;
    [webView _completeTextManipulationForItems:@[
        (_WKTextManipulationItem *)createItem(firstItem.identifier, { createToken(firstItem.tokens[0].identifier, @"MAINFRAME CONTENT") }),
        (_WKTextManipulationItem *)createItem(secondItem.identifier, { createToken(secondItem.tokens[0].identifier, @"IFRAME CONTENT") })
    ] completion:^(NSArray<NSError *> *errors) {
        EXPECT_EQ(errors, nil);
        done = true;
    }];
    Util::run(&done);

    [webView evaluateJavaScript:@"getTextContent()" completionHandler:nil];
    Util::run(&didReceiveMainFrameContent);

    [webView evaluateJavaScript:@"getIframeTextContent()" completionHandler:nil];
    Util::run(&didReceiveIframeContent);
}

TEST(SiteIsolation, CompleteTextManipulationFailsInSomeFrame)
{
    static constexpr auto mainFrameBytes = R"TESTRESOURCE(
    <div>mainframe content</div>
    <script>
        function removeIframe() {
            let element = document.getElementById('iframe');
            element.parentNode.removeChild(element);
        }
        let messageCount = 0;
        addEventListener('message', () => {
            if (++messageCount == 2)
                window.webkit.messageHandlers.testHandler.postMessage('loaded');
        }, false);
    </script>
    <iframe id='iframe' src='https://apple.com/iframe'></iframe>
    <iframe src='https://webkit.org/iframe'></iframe>
    )TESTRESOURCE"_s;

    static constexpr auto iframeBytes = R"TESTRESOURCE(
    <div>iframe content</div>
    <script>
        parent.postMessage('loaded', '*');
    </script>
    )TESTRESOURCE"_s;

    HTTPServer server({
        { "/mainframe"_s, { mainFrameBytes } },
        { "/iframe"_s, { iframeBytes } }
    }, HTTPServer::Protocol::HttpsProxy);

    bool receivedMessage = false;
    auto webViewAndDelegates = makeSiteIsolatedWebViewAndDelegates(server);
    [webViewAndDelegates.messageHandler addMessage:@"loaded" withHandler:[&] {
        receivedMessage = true;
    }];
    RetainPtr webView = webViewAndDelegates.webView;
    RetainPtr textManipulationDelegate = adoptNS([[SiteIsolationTextManipulationDelegate alloc] init]);
    [webView _setTextManipulationDelegate:textManipulationDelegate.get()];
    RetainPtr manipulationConfiguration = adoptNS([[_WKTextManipulationConfiguration alloc] init]);
    manipulationConfiguration.get().includeSubframes = YES;

    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/mainframe"]]];
    Util::run(&receivedMessage);

    [webView _startTextManipulationsWithConfiguration:manipulationConfiguration.get() completion:^{ }];
    while ([textManipulationDelegate items].count < 3)
        Util::spinRunLoop();

    RetainPtr items = [textManipulationDelegate items];
    auto sortFunction = ^(_WKTextManipulationItem *item1, _WKTextManipulationItem *item2) {
        auto value1 = [NSNumber numberWithBool:item1.isSubframe];
        auto value2 = [NSNumber numberWithBool:item2.isSubframe];
        return [value1 compare:value2];
    };

    RetainPtr sortedItems = [items.get() sortedArrayUsingComparator:sortFunction];
    EXPECT_EQ(items.get().count, 3UL);
    auto item1 = [sortedItems objectAtIndex:0];
    auto item2 = [sortedItems objectAtIndex:1];
    auto item3 = [sortedItems objectAtIndex:2];
    EXPECT_EQ(item1.isSubframe, NO);
    EXPECT_EQ(item1.isCrossSiteSubframe, NO);
    EXPECT_EQ(item1.tokens.count, 1UL);
    EXPECT_STREQ("mainframe content", item1.tokens[0].content.UTF8String);
    EXPECT_EQ(item2.isSubframe, YES);
    EXPECT_EQ(item2.isCrossSiteSubframe, YES);
    EXPECT_EQ(item2.tokens.count, 1UL);
    EXPECT_STREQ("iframe content", item2.tokens[0].content.UTF8String);
    EXPECT_EQ(item3.isSubframe, YES);
    EXPECT_EQ(item3.isCrossSiteSubframe, YES);
    EXPECT_EQ(item3.tokens.count, 1UL);
    EXPECT_STREQ("iframe content", item3.tokens[0].content.UTF8String);

    __block bool done = false;
    [webView evaluateJavaScript:@"removeIframe()" completionHandler:^(id, NSError *) {
        done = true;
    }];
    Util::run(&done);

    __block RetainPtr newItem1 = createItem(item1.identifier, { createToken(item1.tokens[0].identifier, @"MAINFRAME CONTENT") });
    __block RetainPtr newItem2 = createItem(item2.identifier, { createToken(item2.tokens[0].identifier, @"IFRAME CONTENT") });
    __block RetainPtr newItem3 = createItem(item3.identifier, { createToken(item3.tokens[0].identifier, @"IFRAME CONTENT") });
    [webView _completeTextManipulationForItems:@[ newItem1.get(), newItem2.get(), newItem3.get()] completion:^(NSArray<NSError *> *errors) {
        EXPECT_NOT_NULL(errors);
        EXPECT_EQ(errors.count, 1UL);
        EXPECT_EQ(errors.firstObject.domain, _WKTextManipulationItemErrorDomain);
        EXPECT_EQ(errors.firstObject.code, _WKTextManipulationItemErrorContentChanged);
        EXPECT_EQ(errors.firstObject.userInfo[_WKTextManipulationItemErrorItemKey], newItem2.get());
        done = true;
    }];
    TestWebKitAPI::Util::run(&done);
}

TEST(SiteIsolation, TextManipulationInIframeIfIframeIsAddedAfterTranslationCall)
{
    HTTPServer server({
        { "/example"_s, {
        "<script>"
        "    function addCrossDomainIframe() {"
        "        const iframe = document.createElement('iframe');"
        "        iframe.src = 'https://apple.com/iframe.html';"
        "        document.body.appendChild(iframe);"
        "    }"
        "</script>"_s } },

        { "/iframe.html"_s, { "<html><body>hello<br>world<div>WebKit</div></body></html>"_s } }
    }, HTTPServer::Protocol::HttpsProxy);

    auto webViewAndDelegates = makeSiteIsolatedWebViewAndDelegates(server);
    RetainPtr webView = webViewAndDelegates.webView;
    RetainPtr navigationDelegate = webViewAndDelegates.navigationDelegate;
    RetainPtr uiDelegate = webViewAndDelegates.uiDelegate;

    RetainPtr textManipulationDelegate = adoptNS([[SiteIsolationTextManipulationDelegate alloc] init]);
    [webView _setTextManipulationDelegate:textManipulationDelegate.get()];
    RetainPtr manipulationConfiguration = adoptNS([[_WKTextManipulationConfiguration alloc] init]);
    manipulationConfiguration.get().includeSubframes = YES;

    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/example"]]];
    [navigationDelegate waitForDidFinishNavigation];

    __block bool done = false;
    [webView _startTextManipulationsWithConfiguration:manipulationConfiguration.get() completion:^{
        done = true;
    }];
    Util::run(&done);

    [webView evaluateJavaScript:@"addCrossDomainIframe();" completionHandler:nil];

    while ([textManipulationDelegate items].count < 3)
        Util::spinRunLoop();

    RetainPtr items = [textManipulationDelegate items];
    EXPECT_EQ(items.get().count, 3UL);
}

} // namespace TestWebKitAPI

#if !PLATFORM(WATCHOS) && !PLATFORM(APPLETV)
namespace TestWebKitAPI {

static RetainPtr<NSAttributedString> attributedStringFromGeneralPasteboard()
{
#if PLATFORM(MAC)
    RetainPtr objects = [NSPasteboard.generalPasteboard readObjectsForClasses:@[NSAttributedString.class] options:@{ }];
    EXPECT_EQ([objects count], 1u);
    return [objects firstObject];
#else
    RetainPtr itemProvider = [[UIPasteboard.generalPasteboard itemProviders] firstObject];
    __block bool doneLoading = false;
    __block RetainPtr<NSAttributedString> result;
    [itemProvider loadObjectOfClass:NSAttributedString.class completionHandler:^(NSAttributedString *string, NSError *) {
        result = string;
        doneLoading = true;
    }];
    Util::run(&doneLoading);
    return result;
#endif
}

TEST(SiteIsolation, ReadAttributedStringFromPasteboardAfterCopyWithCrossSiteIframe)
{
    static constexpr auto mainframeBytes = R"TESTRESOURCE(
    <!DOCTYPE html>
    mainframecontent
    <iframe id='subframe' src='https://example2.com/subframe'></iframe>
    <script>
        function alertSubframe() { document.getElementById('subframe').contentWindow.postMessage('alert', '*'); }
    </script>
    )TESTRESOURCE"_s;

    static constexpr auto subframeBytes = R"TESTRESOURCE(
    <!DOCTYPE html>
    subframecontent
    <script>
        window.addEventListener('message', function(event) {
            alert('hi');
        });
    </script>
    )TESTRESOURCE"_s;

    HTTPServer server({
        { "/mainframe"_s, { mainframeBytes } },
        { "/subframe"_s, { subframeBytes } }
    }, HTTPServer::Protocol::HttpsProxy);

    auto webViewAndDelegates = makeSiteIsolatedWebViewAndDelegates(server);
    RetainPtr webView = webViewAndDelegates.webView;
    RetainPtr navigationDelegate = webViewAndDelegates.navigationDelegate;
    RetainPtr uiDelegate = webViewAndDelegates.uiDelegate;
    WKPreferencesSetWriteRichTextDataWhenCopyingOrDragging((__bridge WKPreferencesRef)[[webView configuration] preferences], true);
    static bool alerted = false;
    [uiDelegate setRunJavaScriptAlertPanelWithMessage:^(WKWebView *, NSString *message, WKFrameInfo *, void (^completionHandler)()) {
        alerted = true;
        completionHandler();
    }];

    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/mainframe"]]];
    [navigationDelegate waitForDidFinishNavigation];

    checkFrameTreesInProcesses(webView, {
        { "https://example.com"_s,
            { { RemoteFrame } }
        }, { RemoteFrame,
            { { "https://example2.com"_s } }
        },
    });

    [webView stringByEvaluatingJavaScript:@"getSelection().selectAllChildren(document.body)"];
    [webView waitForNextPresentationUpdate];

    [webView copy:nil];
    [webView waitForNextPresentationUpdate];

    [webView evaluateJavaScript:@"alertSubframe()" completionHandler:nil];
    Util::run(&alerted);

    RetainPtr result = attributedStringFromGeneralPasteboard();
    EXPECT_TRUE([[result string] containsString:@"mainframecontent"]);
    EXPECT_TRUE([[result string] containsString:@"subframecontent"]);
}

TEST(SiteIsolation, ReadAttributedStringFromPasteboardAfterCopyWithNestedCrossSiteIframes)
{
    static constexpr auto mainframeBytes = R"TESTRESOURCE(
    <!DOCTYPE html>
    mainframecontent
    <iframe id='subframe' src='https://example2.com/subframe'></iframe>
    <iframe src='https://example.com/samesiteframe'></iframe>
    <script>
        function alertSubframe() { document.getElementById('subframe').contentWindow.postMessage('alert', '*'); }
    </script>
    )TESTRESOURCE"_s;

    static constexpr auto subframeBytes = R"TESTRESOURCE(
    <!DOCTYPE html>
    subframecontent
    <iframe src='https://example3.com/nestedframe'></iframe>
    <iframe src='https://example.com/nestedframeinmainframeprocess'></iframe>
    <script>
        window.addEventListener('message', function(event) {
            alert('hi');
        });
    </script>
    )TESTRESOURCE"_s;

    static constexpr auto samesiteframeBytes = R"TESTRESOURCE(
    <!DOCTYPE html>
    samesiteframecontent
    <iframe src='https://example4.com/nestedframeundersamesiteframe'></iframe>
    )TESTRESOURCE"_s;

    HTTPServer server({
        { "/mainframe"_s, { mainframeBytes } },
        { "/subframe"_s, { subframeBytes } },
        { "/samesiteframe"_s, { samesiteframeBytes } },
        { "/nestedframe"_s, { "nestedframecontent"_s } },
        { "/nestedframeinmainframeprocess"_s, { "nestedframeinmainframeprocesscontent"_s } },
        { "/nestedframeundersamesiteframe"_s, { "nestedframeundersamesiteframecontent"_s } },
    }, HTTPServer::Protocol::HttpsProxy);

    auto webViewAndDelegates = makeSiteIsolatedWebViewAndDelegates(server);
    RetainPtr webView = webViewAndDelegates.webView;
    RetainPtr navigationDelegate = webViewAndDelegates.navigationDelegate;
    RetainPtr uiDelegate = webViewAndDelegates.uiDelegate;
    WKPreferencesSetWriteRichTextDataWhenCopyingOrDragging((__bridge WKPreferencesRef)[[webView configuration] preferences], true);
    static bool alerted = false;
    [uiDelegate setRunJavaScriptAlertPanelWithMessage:^(WKWebView *, NSString *message, WKFrameInfo *, void (^completionHandler)()) {
        alerted = true;
        completionHandler();
    }];

    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/mainframe"]]];
    [navigationDelegate waitForDidFinishNavigation];

    [webView stringByEvaluatingJavaScript:@"getSelection().selectAllChildren(document.body)"];
    [webView waitForNextPresentationUpdate];

    [webView copy:nil];
    [webView waitForNextPresentationUpdate];

    [webView evaluateJavaScript:@"alertSubframe()" completionHandler:nil];
    Util::run(&alerted);

    RetainPtr result = attributedStringFromGeneralPasteboard();
    EXPECT_TRUE([[result string] containsString:@"mainframecontent"]);
    EXPECT_TRUE([[result string] containsString:@"subframecontent"]);

    // Nested inside a cross-site frame, in a third process.
    EXPECT_TRUE([[result string] containsString:@"nestedframecontent"]);

    // Nested inside a same-site frame, which the copying process converts inline.
    EXPECT_TRUE([[result string] containsString:@"samesiteframecontent"]);
    EXPECT_TRUE([[result string] containsString:@"nestedframeundersamesiteframecontent"]);

    // Nested inside a cross-site frame, but back in the main frame's process.
    EXPECT_TRUE([[result string] containsString:@"nestedframeinmainframeprocesscontent"]);
}

} // namespace TestWebKitAPI
#endif
#if ENABLE(DRAG_SUPPORT) && PLATFORM(MAC)
namespace TestWebKitAPI {

static NSPoint selectionDragImageLocationInSubframe(bool siteIsolationEnabled, unsigned mainFrameScrollY, unsigned subframeScrollY)
{
    // The iframe and the editable text are offset by the scroll amounts so that they appear at the same place in the view after scrolling.
    auto mainframeHTML = makeString("<body style='margin: 0; height: 3000px;'><iframe width='300' height='300' style='position: absolute; top: "_s, 200 + mainFrameScrollY, "px; left: 200px; border: 2px solid red;' src='https://domain2.com/subframe'></iframe></body>"_s);
    auto subframeHTML = makeString("<body style='margin: 0; height: 3000px;'>"
        "<div id='editor' contenteditable style='position: absolute; top: "_s, 50 + subframeScrollY, "px; left: 50px; font-size: 24px; line-height: 30px;'>Hello world</div>"
        "</body>"_s);

    HTTPServer server({
        { "/mainframe"_s, { mainframeHTML } },
        { "/subframe"_s, { subframeHTML } }
    }, HTTPServer::Protocol::HttpsProxy);

    RetainPtr navigationDelegate = adoptNS([TestNavigationDelegate new]);
    [navigationDelegate allowAnyTLSCertificate];
    RetainPtr configuration = server.httpsProxyConfiguration();
    if (siteIsolationEnabled)
        enableSiteIsolation(configuration.get());
    RetainPtr simulator = adoptNS([[DragAndDropSimulator alloc] initWithWebViewFrame:NSMakeRect(0, 0, 600, 600) configuration:configuration.get()]);
    RetainPtr webView = [simulator webView];
    [webView setNavigationDelegate:navigationDelegate.get()];

    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://domain1.com/mainframe"]]];
    [navigationDelegate waitForDidFinishNavigation];
    [webView objectByEvaluatingJavaScript:[NSString stringWithFormat:@"scrollTo(0, %u); true", mainFrameScrollY]];
    [webView objectByEvaluatingJavaScript:[NSString stringWithFormat:@"scrollTo(0, %u); getSelection().selectAllChildren(document.getElementById('editor')); true", subframeScrollY] inFrame:[webView firstChildFrame]];
    [webView waitForNextPresentationUpdate];

    // The iframe's content box starts at (202, 202), so "Hello world" starts at (252, 252) in the view.
    [simulator runFrom:CGPointMake(280, 267) to:CGPointMake(380, 367)];
    return [simulator initialDragImageLocationInView];
}

static void testSelectionDragImageLocation(unsigned mainFrameScrollY, unsigned subframeScrollY)
{
    auto expected = selectionDragImageLocationInSubframe(false, mainFrameScrollY, subframeScrollY);
    auto actual = selectionDragImageLocationInSubframe(true, mainFrameScrollY, subframeScrollY);
    EXPECT_GT(expected.x, 250);
    EXPECT_GT(expected.y, 250);
    EXPECT_EQ(expected, actual);
}

TEST(SiteIsolation, SelectionDragImageLocation)
{
    testSelectionDragImageLocation(0, 0);
}

TEST(SiteIsolation, SelectionDragImageLocationInScrolledMainFrame)
{
    testSelectionDragImageLocation(500, 0);
}

TEST(SiteIsolation, SelectionDragImageLocationInScrolledSubframe)
{
    testSelectionDragImageLocation(0, 500);
}

TEST(SiteIsolation, SelectionDragImageLocationInScrolledMainFrameAndSubframe)
{
    testSelectionDragImageLocation(500, 500);
}

} // namespace TestWebKitAPI
#endif
#if PLATFORM(IOS_FAMILY)
namespace SiteIsolationDOMPaste {

static CGRect capturedElementRect;

static bool receivedRequest;

static void swizzledRequestDOMPasteAccess(id, SEL,
    WebCore::DOMPasteAccessCategory,
    WebCore::DOMPasteRequiresInteraction,
    WebCore::FrameIdentifier,
    const WebCore::IntRect& elementRect,
    const String&,
    CompletionHandler<void(WebCore::DOMPasteAccessResponse)>&& completionHandler)
{
    capturedElementRect = CGRectMake(elementRect.x(), elementRect.y(), elementRect.width(), elementRect.height());
    receivedRequest = true;
    completionHandler(WebCore::DOMPasteAccessResponse::DeniedForGesture);
}

} // namespace SiteIsolationDOMPaste

namespace TestWebKitAPI {

static ASCIILiteral defaultDOMPasteMainframeHTML = "<body style='margin: 0'><iframe style='margin: 100px; width: 400px; height: 300px; border: none;' src='https://webkit.org/iframe'></iframe></body>"_s;

static ASCIILiteral defaultDOMPasteSubframeHTML = "<!DOCTYPE html><body style='margin: 0'><textarea style='margin: 50px; width: 100px; height: 50px; border: none; padding: 0;'></textarea></body>"_s;

static ASCIILiteral tallDOMPasteSubframeHTML = "<!DOCTYPE html><body style='margin: 0; min-height: 1000px'><textarea style='margin: 50px; width: 100px; height: 50px; border: none; padding: 0;'></textarea></body>"_s;

static CGPoint checkDOMPasteAccessRectInCrossOriginIframe(const String& mainframeHTML, const String& subframeHTML, void (^prepareBeforeFocusing)(TestWKWebView *, WKFrameInfo *) = nil)
{
    HTTPServer server({
        { "/mainframe"_s, { mainframeHTML } },
        { "/iframe"_s, { subframeHTML } }
    }, HTTPServer::Protocol::HttpsProxy);

    SiteIsolationDOMPaste::capturedElementRect = CGRectZero;
    SiteIsolationDOMPaste::receivedRequest = false;

    InstanceMethodSwizzler pasteSwizzler {
        NSClassFromString(@"WKContentView"),
        NSSelectorFromString(@"_requestDOMPasteAccessForCategory:requiresInteraction:frameID:elementRect:originIdentifier:completionHandler:"),
        reinterpret_cast<IMP>(SiteIsolationDOMPaste::swizzledRequestDOMPasteAccess)
    };

    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegate(server, CGRectMake(0, 0, 800, 600));

    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/mainframe"]]];
    [navigationDelegate waitForDidFinishNavigation];
    [webView waitForNextPresentationUpdate];
    RetainPtr childFrameInfo = [webView firstChildFrame];

    if (prepareBeforeFocusing)
        prepareBeforeFocusing(webView.get(), childFrameInfo.get());

    [webView evaluateJavaScript:@"document.querySelector('textarea').focus(); document.execCommand('paste')" inFrame:childFrameInfo.get() completionHandler:nil];
    Util::run(&SiteIsolationDOMPaste::receivedRequest);

    // Without a real touch event, the reported rect comes from a hit-test at the origin of the
    // subframe's viewport (i.e. the enclosing <body>), converted to main-frame coordinates -- not
    // from the focused <textarea>'s own bounds.
    return SiteIsolationDOMPaste::capturedElementRect.origin;
}

TEST(SiteIsolation, DOMPasteAccessRectInCrossOriginIframe)
{
    CGPoint origin = checkDOMPasteAccessRectInCrossOriginIframe(defaultDOMPasteMainframeHTML, defaultDOMPasteSubframeHTML);
    EXPECT_EQ(origin.x, 100);
    EXPECT_EQ(origin.y, 100);
}

TEST(SiteIsolation, DOMPasteAccessRectInScrolledCrossOriginIframe)
{
    CGPoint origin = checkDOMPasteAccessRectInCrossOriginIframe(defaultDOMPasteMainframeHTML, tallDOMPasteSubframeHTML,
        ^(TestWKWebView *webView, WKFrameInfo *childFrameInfo) {
            [webView objectByEvaluatingJavaScript:@"window.scrollTo(0, 500)" inFrame:childFrameInfo];
            EXPECT_TRUE(Util::waitFor([&] {
                return [[webView objectByEvaluatingJavaScript:@"window.scrollY" inFrame:childFrameInfo] intValue] == 500;
            }));
            [webView waitForNextPresentationUpdate];
        });
    EXPECT_EQ(origin.x, 100);
    EXPECT_EQ(origin.y, -400);
}

TEST(SiteIsolation, ApplyAutocorrectionInCrossOriginIframe)
{
    HTTPServer server({
        { "/mainframe"_s, { "<iframe id='iframe' src='https://domain2.com/subframe'></iframe>"_s } },
        { "/subframe"_s, { "<body contenteditable>teh</body>"_s } }
    }, HTTPServer::Protocol::HttpsProxy);

    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegate(server, CGRectMake(0, 0, 800, 600));

    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/mainframe"]]];
    [navigationDelegate waitForDidFinishNavigation];

    // Focus the cross-origin iframe so the UI process tracks it as the focused frame, then select the
    // misspelled word inside it.
    RetainPtr childFrame = [webView firstChildFrame];
    [webView evaluateJavaScript:@"document.getElementById('iframe').focus()" completionHandler:nil];
    while (![childFrame _isFocused])
        childFrame = [webView firstChildFrame];

    [webView _synchronouslyExecuteEditCommand:@"SelectAll" argument:nil];
    while (![[webView stringByEvaluatingJavaScript:@"getSelection().toString()" inFrame:childFrame.get()] isEqualToString:@"teh"])
        Util::spinRunLoop();

    // Apply the autocorrection. Under site isolation this IPC must reach the iframe's process; if it
    // is routed to the main frame instead the iframe's content is never corrected.
    __block bool didApplyAutocorrection = false;
    [webView replaceText:@"teh" withText:@"the" shouldUnderline:NO completion:^{
        didApplyAutocorrection = true;
    }];
    Util::run(&didApplyAutocorrection);

    EXPECT_WK_STREQ("the", [webView stringByEvaluatingJavaScript:@"document.body.textContent" inFrame:childFrame.get()]);
}

TEST(SiteIsolation, InsertDictatedTextWithAlternativesInCrossOriginIframe)
{
    HTTPServer server({
        { "/mainframe"_s, { "<iframe id='iframe' src='https://domain2.com/subframe'></iframe>"_s } },
        { "/subframe"_s, { "<body contenteditable></body>"_s } }
    }, HTTPServer::Protocol::HttpsProxy);

    // Use the internals-enabled plug-in so window.internals is reachable inside the cross-origin
    // subframe, and point the data store at the test HTTPS proxy (as the media-in-remote-frame tests
    // do), since _test_configurationWithTestPlugInClassName: does not set one up.
    RetainPtr configuration = [WKWebViewConfiguration _test_configurationWithTestPlugInClassName:@"WebProcessPlugInWithInternals" configureJSCForTesting:YES];
    RetainPtr storeConfiguration = adoptNS([[_WKWebsiteDataStoreConfiguration alloc] initNonPersistentConfiguration]);
    [storeConfiguration setHTTPSProxy:[NSURL URLWithString:[NSString stringWithFormat:@"https://127.0.0.1:%d/", server.port()]]];
    [configuration setWebsiteDataStore:adoptNS([[WKWebsiteDataStore alloc] _initWithConfiguration:storeConfiguration.get()]).get()];
    enableSiteIsolation(configuration.get());

    RetainPtr webView = adoptNS([[TestWKWebView alloc] initWithFrame:CGRectMake(0, 0, 800, 600) configuration:configuration.get()]);
    RetainPtr navigationDelegate = adoptNS([TestNavigationDelegate new]);
    [navigationDelegate allowAnyTLSCertificate];
    webView.get().navigationDelegate = navigationDelegate.get();

    // Allow an input session to begin when the subframe's editable element is focused.
    bool didStartInputSession = false;
    RetainPtr inputDelegate = adoptNS([[TestInputDelegate alloc] init]);
    [inputDelegate setFocusStartsInputSessionPolicyHandler:[&](WKWebView *, id<_WKFocusedElementInfo>) {
        didStartInputSession = true;
        return _WKFocusStartsInputSessionPolicyAllow;
    }];
    [webView _setInputDelegate:inputDelegate.get()];

    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://domain1.com/mainframe"]]];
    [navigationDelegate waitForDidFinishNavigation];
    [webView waitForNextPresentationUpdate];
    [webView focusInWindow];

    // Focus the cross-origin iframe's contenteditable body with a user gesture (Element::focus() is a
    // no-op for cross-origin non-main-frame iframes without one), then wait until the UI process tracks
    // the subframe as the focused frame and the input session has started.
    RetainPtr childFrame = [webView firstChildFrame];
    [webView objectByEvaluatingJavaScriptWithUserGesture:@"document.body.focus()" inFrame:childFrame.get()];
    Util::run(&didStartInputSession);
    while (![childFrame _isFocused]) {
        Util::spinRunLoop();
        childFrame = [webView firstChildFrame];
    }

    // Drive the non-empty dictationAlternatives path of insertDictatedTextAsync. Under site isolation
    // this IPC must reach the iframe's process; if it is routed to the main frame instead (which has no
    // local focused frame) the text is never inserted into the subframe.
    [[webView textInputContentView] insertText:@"hello" alternatives:@[@"yellow"] style:UITextAlternativeStyleNone];

    // Primary assertion: the text reaches the subframe (proves cross-process routing).
    EXPECT_TRUE(Util::waitFor([&] {
        return [[webView stringByEvaluatingJavaScript:@"document.body.textContent" inFrame:childFrame.get()] isEqualToString:@"hello"];
    }));
    EXPECT_WK_STREQ("hello", [webView stringByEvaluatingJavaScript:@"document.body.textContent" inFrame:childFrame.get()]);

    // Secondary assertion: it went through the alternatives branch specifically, so a dictation
    // alternatives marker was added around the inserted text in the subframe.
    EXPECT_TRUE(Util::waitFor([&] {
        return [[webView objectByEvaluatingJavaScript:@"internals.hasDictationAlternativesMarker(0, 5)" inFrame:childFrame.get()] boolValue];
    }));
}

TEST(SiteIsolation, ReplaceDictatedTextInCrossOriginIframe)
{
    HTTPServer server({
        { "/mainframe"_s, { "<iframe id='iframe' src='https://domain2.com/subframe'></iframe>"_s } },
        { "/subframe"_s, { "<body contenteditable></body>"_s } }
    }, HTTPServer::Protocol::HttpsProxy);

    RetainPtr configuration = [WKWebViewConfiguration _test_configurationWithTestPlugInClassName:@"WebProcessPlugInWithInternals" configureJSCForTesting:YES];
    RetainPtr storeConfiguration = adoptNS([[_WKWebsiteDataStoreConfiguration alloc] initNonPersistentConfiguration]);
    [storeConfiguration setHTTPSProxy:[NSURL URLWithString:[NSString stringWithFormat:@"https://127.0.0.1:%d/", server.port()]]];
    [configuration setWebsiteDataStore:adoptNS([[WKWebsiteDataStore alloc] _initWithConfiguration:storeConfiguration.get()]).get()];
    enableSiteIsolation(configuration.get());

    RetainPtr webView = adoptNS([[TestWKWebView alloc] initWithFrame:CGRectMake(0, 0, 800, 600) configuration:configuration.get()]);
    RetainPtr navigationDelegate = adoptNS([TestNavigationDelegate new]);
    [navigationDelegate allowAnyTLSCertificate];
    webView.get().navigationDelegate = navigationDelegate.get();

    bool didStartInputSession = false;
    RetainPtr inputDelegate = adoptNS([[TestInputDelegate alloc] init]);
    [inputDelegate setFocusStartsInputSessionPolicyHandler:[&](WKWebView *, id<_WKFocusedElementInfo>) {
        didStartInputSession = true;
        return _WKFocusStartsInputSessionPolicyAllow;
    }];
    [webView _setInputDelegate:inputDelegate.get()];

    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://domain1.com/mainframe"]]];
    [navigationDelegate waitForDidFinishNavigation];
    [webView waitForNextPresentationUpdate];
    [webView focusInWindow];

    RetainPtr childFrame = [webView firstChildFrame];
    [webView objectByEvaluatingJavaScriptWithUserGesture:@"document.body.focus()" inFrame:childFrame.get()];
    Util::run(&didStartInputSession);
    while (![childFrame _isFocused]) {
        Util::spinRunLoop();
        childFrame = [webView firstChildFrame];
    }

    // Seed the subframe with dictated text, then replace it. replaceDictatedText (iOS) must likewise
    // route to the focused frame's process under site isolation; otherwise the subframe keeps "hello".
    [[webView textInputContentView] insertText:@"hello" alternatives:@[@"yellow"] style:UITextAlternativeStyleNone];
    EXPECT_TRUE(Util::waitFor([&] {
        return [[webView stringByEvaluatingJavaScript:@"document.body.textContent" inFrame:childFrame.get()] isEqualToString:@"hello"];
    }));

    [[webView textInputContentView] replaceDictatedText:@"hello" withText:@"world"];
    EXPECT_TRUE(Util::waitFor([&] {
        return [[webView stringByEvaluatingJavaScript:@"document.body.textContent" inFrame:childFrame.get()] isEqualToString:@"world"];
    }));
    EXPECT_WK_STREQ("world", [webView stringByEvaluatingJavaScript:@"document.body.textContent" inFrame:childFrame.get()]);
}

TEST(SiteIsolation, SelectAllAndCopyInCrossOriginIframe)
{
    HTTPServer server({
        { "/mainframe"_s, { "<body style='margin: 0'>main frame text<iframe id='iframe' style='margin: 100px; width: 400px; height: 300px; border: none;' src='https://webkit.org/iframe'></iframe></body>"_s } },
        { "/iframe"_s, { "<!DOCTYPE html><body style='margin: 0'>subframe text</body>"_s } }
    }, HTTPServer::Protocol::HttpsProxy);

    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegate(server, CGRectMake(0, 0, 800, 600));

    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/mainframe"]]];
    [navigationDelegate waitForDidFinishNavigation];
    [webView waitForNextPresentationUpdate];
    [webView focusInWindow];

    RetainPtr childFrame = [webView firstChildFrame];
    [webView evaluateJavaScript:@"document.getElementById('iframe').focus()" completionHandler:nil];
    while (![childFrame _isFocused]) {
        Util::spinRunLoop();
        childFrame = [webView firstChildFrame];
    }

    [webView selectAll:nil];

    EXPECT_TRUE(Util::waitFor([&] {
        return [[webView stringByEvaluatingJavaScript:@"getSelection().toString()" inFrame:childFrame.get()] isEqualToString:@"subframe text"];
    }));
    EXPECT_WK_STREQ("", [webView stringByEvaluatingJavaScript:@"getSelection().toString()"]);

    auto changeCountBeforeCopy = [UIPasteboard.generalPasteboard changeCount];
    [webView copy:nil];
    EXPECT_TRUE(Util::waitFor([&] {
        return [UIPasteboard.generalPasteboard changeCount] != changeCountBeforeCopy;
    }));
    EXPECT_WK_STREQ("subframe text", [UIPasteboard.generalPasteboard string]);
}

// Selection commands are sent to the process containing the focused frame. These tests put the
// selection in a cross-origin iframe and check that each command takes effect there; if the message
// is routed to the main frame's process instead it finds no selection and silently does nothing.

static constexpr auto mainFrameWithCrossOriginIframe = "<body style='margin: 0'>main frame text<iframe id='iframe' style='margin: 100px; width: 400px; height: 300px; border: none;' src='https://webkit.org/iframe'></iframe></body>"_s;

struct SiteIsolatedViewWithFocusedIframe {
    RetainPtr<TestWKWebView> webView;
    RetainPtr<TestNavigationDelegate> navigationDelegate;
    RetainPtr<WKFrameInfo> childFrame;
};

static SiteIsolatedViewWithFocusedIframe siteIsolatedViewWithFocusedIframe(const HTTPServer& server)
{
    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegate(server, CGRectMake(0, 0, 800, 600));

    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/mainframe"]]];
    [navigationDelegate waitForDidFinishNavigation];
    [webView waitForNextPresentationUpdate];
    [webView focusInWindow];

    RetainPtr childFrame = [webView firstChildFrame];
    [webView evaluateJavaScript:@"document.getElementById('iframe').focus()" completionHandler:nil];
    while (![childFrame _isFocused]) {
        Util::spinRunLoop();
        childFrame = [webView firstChildFrame];
    }

    return { WTF::move(webView), WTF::move(navigationDelegate), WTF::move(childFrame) };
}

TEST(SiteIsolation, SelectWordInCrossOriginIframe)
{
    HTTPServer server({
        { "/mainframe"_s, { mainFrameWithCrossOriginIframe } },
        { "/iframe"_s, { "<!DOCTYPE html><body style='margin: 0'>subframe text</body>"_s } }
    }, HTTPServer::Protocol::HttpsProxy);

    auto [webView, navigationDelegate, childFrame] = siteIsolatedViewWithFocusedIframe(server);

    // Put the caret inside "subframe" so that selecting a word has to extend the selection in the
    // iframe's process.
    [webView objectByEvaluatingJavaScript:@"getSelection().collapse(document.body.firstChild, 3)" inFrame:childFrame.get()];

    [webView select:nil];

    EXPECT_TRUE(Util::waitFor([&] {
        return [[webView stringByEvaluatingJavaScript:@"getSelection().toString()" inFrame:childFrame.get()] isEqualToString:@"subframe"];
    }));
    EXPECT_WK_STREQ("", [webView stringByEvaluatingJavaScript:@"getSelection().toString()"]);
}

TEST(SiteIsolation, SelectWordBackwardInCrossOriginIframe)
{
    HTTPServer server({
        { "/mainframe"_s, { mainFrameWithCrossOriginIframe } },
        { "/iframe"_s, { "<!DOCTYPE html><body style='margin: 0'>subframe text</body>"_s } }
    }, HTTPServer::Protocol::HttpsProxy);

    auto [webView, navigationDelegate, childFrame] = siteIsolatedViewWithFocusedIframe(server);

    // Caret at the end of "subframe text"; selecting the word backward must select "text".
    [webView objectByEvaluatingJavaScript:@"getSelection().collapse(document.body.firstChild, 13)" inFrame:childFrame.get()];

    [webView selectWordBackwardForTesting];

    EXPECT_TRUE(Util::waitFor([&] {
        return [[webView stringByEvaluatingJavaScript:@"getSelection().toString()" inFrame:childFrame.get()] isEqualToString:@"text"];
    }));
}

TEST(SiteIsolation, SelectWordForReplacementInCrossOriginIframe)
{
    HTTPServer server({
        { "/mainframe"_s, { mainFrameWithCrossOriginIframe } },
        { "/iframe"_s, { "<!DOCTYPE html><body style='margin: 0'>subframe text</body>"_s } }
    }, HTTPServer::Protocol::HttpsProxy);

    auto [webView, navigationDelegate, childFrame] = siteIsolatedViewWithFocusedIframe(server);

    [webView objectByEvaluatingJavaScript:@"getSelection().collapse(document.body.firstChild, 3)" inFrame:childFrame.get()];

    [[webView textInputContentView] selectWordForReplacement];

    EXPECT_TRUE(Util::waitFor([&] {
        return [[webView stringByEvaluatingJavaScript:@"getSelection().toString()" inFrame:childFrame.get()] isEqualToString:@"subframe"];
    }));
}

TEST(SiteIsolation, MoveSelectionByOffsetInCrossOriginIframe)
{
    HTTPServer server({
        { "/mainframe"_s, { mainFrameWithCrossOriginIframe } },
        { "/iframe"_s, { "<!DOCTYPE html><body style='margin: 0'>subframe text</body>"_s } }
    }, HTTPServer::Protocol::HttpsProxy);

    auto [webView, navigationDelegate, childFrame] = siteIsolatedViewWithFocusedIframe(server);

    [webView objectByEvaluatingJavaScript:@"getSelection().collapse(document.body.firstChild, 3)" inFrame:childFrame.get()];

    [[webView textInputContentView] moveByOffset:-1];

    EXPECT_TRUE(Util::waitFor([&] {
        return [webView selectionRangeHasStartOffset:2 endOffset:2 inFrame:childFrame.get()];
    }));
}

TEST(SiteIsolation, MoveSelectionAtBoundaryInCrossOriginIframe)
{
    HTTPServer server({
        { "/mainframe"_s, { mainFrameWithCrossOriginIframe } },
        { "/iframe"_s, { "<!DOCTYPE html><body style='margin: 0'>subframe text</body>"_s } }
    }, HTTPServer::Protocol::HttpsProxy);

    auto [webView, navigationDelegate, childFrame] = siteIsolatedViewWithFocusedIframe(server);

    // Caret in the middle of "subframe"; moving to the word boundary to the left lands at offset 0.
    [webView objectByEvaluatingJavaScript:@"getSelection().collapse(document.body.firstChild, 3)" inFrame:childFrame.get()];

    __block bool didMoveSelection = false;
    [[webView textInputContentView] moveSelectionAtBoundary:UITextGranularityWord inDirection:UITextLayoutDirectionLeft completionHandler:^{
        didMoveSelection = true;
    }];
    Util::run(&didMoveSelection);

    EXPECT_TRUE(Util::waitFor([&] {
        return [webView selectionRangeHasStartOffset:0 endOffset:0 inFrame:childFrame.get()];
    }));
}

TEST(SiteIsolation, ReplaceSelectedTextInCrossOriginIframe)
{
    HTTPServer server({
        { "/mainframe"_s, { mainFrameWithCrossOriginIframe } },
        { "/iframe"_s, { "<!DOCTYPE html><body style='margin: 0' contenteditable>subframe text</body>"_s } }
    }, HTTPServer::Protocol::HttpsProxy);

    auto [webView, navigationDelegate, childFrame] = siteIsolatedViewWithFocusedIframe(server);

    [webView _synchronouslyExecuteEditCommand:@"SelectAll" argument:nil];
    EXPECT_TRUE(Util::waitFor([&] {
        return [[webView stringByEvaluatingJavaScript:@"getSelection().toString()" inFrame:childFrame.get()] isEqualToString:@"subframe text"];
    }));

    [[webView textInputContentView] replaceText:@"subframe text" withText:@"replaced"];

    EXPECT_TRUE(Util::waitFor([&] {
        return [[webView stringByEvaluatingJavaScript:@"document.body.textContent" inFrame:childFrame.get()] isEqualToString:@"replaced"];
    }));
}

TEST(SiteIsolation, SelectionBoundingRectInCrossOriginIframeUsesMainFrameCoordinates)
{
    HTTPServer server({
        { "/mainframe"_s, { "<body style='margin: 0'><iframe id='iframe' style='margin: 100px; width: 400px; height: 300px; border: none;' src='https://webkit.org/iframe'></iframe></body>"_s } },
        { "/iframe"_s, { "<!DOCTYPE html><body style='margin: 0'>test</body>"_s } }
    }, HTTPServer::Protocol::HttpsProxy);

    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegate(server, CGRectMake(0, 0, 800, 600));

    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/mainframe"]]];
    [navigationDelegate waitForDidFinishNavigation];
    [webView waitForNextPresentationUpdate];

    RetainPtr childFrame = [webView firstChildFrame];
    [webView evaluateJavaScript:@"document.getElementById('iframe').focus()" completionHandler:nil];
    while (![childFrame _isFocused])
        childFrame = [webView firstChildFrame];

    [webView _synchronouslyExecuteEditCommand:@"SelectAll" argument:nil];
    while (![webView selectionRangeHasStartOffset:0 endOffset:4 inFrame:childFrame.get()])
        Util::spinRunLoop();

    // The iframe is at (100, 100) in the main frame, so the subframe selection rect must be
    // converted to main-frame coordinates; without the fix it would be near the origin.
    __block CGRect rect = CGRectZero;
    while (true) {
        __block bool didReceiveRect = false;
        [webView _selectionBoundingRectInMainFrameCoordinatesForTesting:^(CGRect receivedRect) {
            rect = receivedRect;
            didReceiveRect = true;
        }];
        Util::run(&didReceiveRect);
        if (!CGRectIsEmpty(rect))
            break;
        Util::spinRunLoop();
    }

    EXPECT_GE(CGRectGetMinX(rect), 100);
    EXPECT_GE(CGRectGetMinY(rect), 100);
}

TEST(SiteIsolation, SelectionBoundingRectInNestedCrossOriginIframesUsesMainFrameCoordinates)
{
    HTTPServer server({
        { "/mainframe"_s, { "<body style='margin: 0'><iframe style='margin: 100px; width: 400px; height: 300px; border: none;' src='https://domain2.com/middle'></iframe></body>"_s } },
        { "/middle"_s, { "<!DOCTYPE html><body style='margin: 0'><iframe id='inner' style='margin: 50px; width: 200px; height: 150px; border: none;' src='https://domain3.com/inner'></iframe></body>"_s } },
        { "/inner"_s, { "<!DOCTYPE html><body style='margin: 0'>test</body>"_s } }
    }, HTTPServer::Protocol::HttpsProxy);

    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegate(server, CGRectMake(0, 0, 800, 600));

    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/mainframe"]]];
    [navigationDelegate waitForDidFinishNavigation];
    [webView waitForNextPresentationUpdate];

    // Wait for the deepest cross-origin iframe (domain3) to appear in the frame tree, then focus it
    // from its parent (domain2) and select its text.
    while (![webView mainFrame].childFrames.firstObject.childFrames.firstObject)
        Util::spinRunLoop();

    [webView evaluateJavaScript:@"document.getElementById('inner').focus()" inFrame:[webView mainFrame].childFrames.firstObject.info completionHandler:nil];
    while (![[webView mainFrame].childFrames.firstObject.childFrames.firstObject.info _isFocused])
        Util::spinRunLoop();

    [webView _synchronouslyExecuteEditCommand:@"SelectAll" argument:nil];
    while (![webView selectionRangeHasStartOffset:0 endOffset:4 inFrame:[webView mainFrame].childFrames.firstObject.childFrames.firstObject.info])
        Util::spinRunLoop();

    // The domain2 iframe is at (100, 100) in the main frame and the domain3 iframe is at (50, 50)
    // within it, so the selection's bounding rect must be converted through both cross-process hops
    // to land at >= (150, 150) in main-frame coordinates.
    __block CGRect rect = CGRectZero;
    while (true) {
        __block bool didReceiveRect = false;
        [webView _selectionBoundingRectInMainFrameCoordinatesForTesting:^(CGRect receivedRect) {
            rect = receivedRect;
            didReceiveRect = true;
        }];
        Util::run(&didReceiveRect);
        if (!CGRectIsEmpty(rect))
            break;
        Util::spinRunLoop();
    }

    EXPECT_GE(CGRectGetMinX(rect), 150);
    EXPECT_GE(CGRectGetMinY(rect), 150);
}

TEST(SiteIsolation, SelectionBoundingRectInMainFrameIsNotOffset)
{
    HTTPServer server({
        { "/mainframe"_s, { "<body style='margin: 0'>test</body>"_s } }
    }, HTTPServer::Protocol::HttpsProxy);

    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegate(server, CGRectMake(0, 0, 800, 600));

    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/mainframe"]]];
    [navigationDelegate waitForDidFinishNavigation];
    [webView waitForNextPresentationUpdate];

    [webView _synchronouslyExecuteEditCommand:@"SelectAll" argument:nil];
    while (![webView selectionRangeHasStartOffset:0 endOffset:4])
        Util::spinRunLoop();

    // The selection is in the main frame, so no conversion is needed and the rect must stay near the
    // top-left where the text is laid out (margin: 0). A spurious conversion would push it past 100.
    __block CGRect rect = CGRectZero;
    while (true) {
        __block bool didReceiveRect = false;
        [webView _selectionBoundingRectInMainFrameCoordinatesForTesting:^(CGRect receivedRect) {
            rect = receivedRect;
            didReceiveRect = true;
        }];
        Util::run(&didReceiveRect);
        if (!CGRectIsEmpty(rect))
            break;
        Util::spinRunLoop();
    }

    EXPECT_LT(CGRectGetMinX(rect), 50);
    EXPECT_LT(CGRectGetMinY(rect), 50);
}

TEST(SiteIsolation, SelectionInCrossOriginIframeTracksMainFrameScroll)
{
    HTTPServer server({
        { "/mainframe"_s, { "<body style='margin: 0; height: 3000px'>"
            "<iframe id='sameorigin' style='display: block; position: absolute; top: 100px; left: 100px; width: 400px; height: 200px; border: none;' src='https://example.com/iframe'></iframe>"
            "<iframe id='crossorigin' style='display: block; position: absolute; top: 500px; left: 100px; width: 400px; height: 200px; border: none;' src='https://webkit.org/iframe'></iframe>"
            "</body>"_s } },
        { "/iframe"_s, { "<!DOCTYPE html><body style='margin: 0'>test</body>"_s } }
    }, HTTPServer::Protocol::HttpsProxy);

    RetainPtr configuration = server.httpsProxyConfiguration();
    enableSiteIsolation(configuration.get());
    for (_WKFeature *feature in WKPreferences._features) {
        if ([feature.key isEqualToString:@"SelectionHonorsOverflowScrolling"])
            [[configuration preferences] _setEnabled:YES forFeature:feature];
    }

    RetainPtr navigationDelegate = adoptNS([TestNavigationDelegate new]);
    [navigationDelegate allowAnyTLSCertificate];
    RetainPtr webView = adoptNS([[TestWKWebView alloc] initWithFrame:CGRectMake(0, 0, 800, 600) configuration:configuration.get() addToWindow:YES]);
    webView.get().navigationDelegate = navigationDelegate.get();

    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/mainframe"]]];
    [navigationDelegate waitForDidFinishNavigation];
    [webView waitForNextPresentationUpdate];

    // Locate the same-origin and cross-origin iframes in the frame tree.
    auto childInfoForHost = [&](NSString *host) -> RetainPtr<WKFrameInfo> {
        for (_WKFrameTreeNode *child in [webView mainFrame].childFrames) {
            if ([child.info.securityOrigin.host isEqualToString:host])
                return child.info;
        }
        return nil;
    };
    while (!childInfoForHost(@"example.com") || !childInfoForHost(@"webkit.org"))
        Util::spinRunLoop();

    auto readSelectionRect = [&] -> CGRect {
        __block CGRect rect = CGRectZero;
        __block bool didReceiveRect = false;
        [webView _selectionBoundingRectInMainFrameCoordinatesForTesting:^(CGRect receivedRect) {
            rect = receivedRect;
            didReceiveRect = true;
        }];
        Util::run(&didReceiveRect);
        return rect;
    };

    // Focus the given iframe and select all of its text so the editor state is recomputed with the
    // main frame at its current scroll offset, then report the selection rect. WKFrameInfo's focus
    // state is a snapshot, so re-fetch it each spin. Clear the frame's selection first (so the
    // subsequent SelectAll always recomputes) and key the waits off the specific frame.
    auto selectTextAndReadRect = [&](NSString *elementID, NSString *host) -> CGRect {
        [webView evaluateJavaScript:[NSString stringWithFormat:@"document.getElementById('%@').focus()", elementID] completionHandler:nil];
        RetainPtr<WKFrameInfo> frame;
        while (!(frame = childInfoForHost(host)) || ![frame _isFocused])
            Util::spinRunLoop();
        [webView evaluateJavaScript:@"getSelection().removeAllRanges()" inFrame:frame.get() completionHandler:nil];
        while ([webView selectionRangeHasStartOffset:0 endOffset:4 inFrame:frame.get()])
            Util::spinRunLoop();
        [webView _synchronouslyExecuteEditCommand:@"SelectAll" argument:nil];
        while (![webView selectionRangeHasStartOffset:0 endOffset:4 inFrame:frame.get()])
            Util::spinRunLoop();
        [webView waitForNextPresentationUpdate];
        return readSelectionRect();
    };

    auto scrollDelta = [&](NSString *elementID, NSString *host) -> CGFloat {
        [[webView scrollView] setContentOffset:CGPointZero animated:NO];
        [webView waitForNextPresentationUpdate];
        CGRect before = selectTextAndReadRect(elementID, host);

        [[webView scrollView] setContentOffset:CGPointMake(0, 200) animated:NO];
        [webView waitForNextPresentationUpdate];
        CGRect after = selectTextAndReadRect(elementID, host);

        return CGRectGetMinY(after) - CGRectGetMinY(before);
    };

    // A same-origin iframe shares the main frame's process, so its selection rect uses the ordinary
    // (known-correct) conversion; a cross-origin iframe's rect goes through the site-isolation
    // conversion. The two must respond to main-frame scrolling identically -- otherwise the selection
    // (and caret) in the cross-origin iframe is drawn at the wrong location once the main frame is
    // scrolled, because the main frame's RemoteFrameView proxy subtracts its scroll offset while the
    // real main frame (which delegates scrolling to the UIScrollView) does not.
    CGFloat sameOriginDelta = scrollDelta(@"sameorigin", @"example.com");
    CGFloat crossOriginDelta = scrollDelta(@"crossorigin", @"webkit.org");
    EXPECT_EQ(crossOriginDelta, sameOriginDelta);
}

} // namespace TestWebKitAPI

#if HAVE(UI_TEXT_SELECTION_DISPLAY_INTERACTION)
namespace TestWebKitAPI {

TEST(SiteIsolation, SelectionInCrossOriginIframeIsContainedByContentView)
{
    HTTPServer server({
        { "/mainframe"_s, { "<body style='margin: 0'><iframe id='iframe' style='margin: 100px; width: 400px; height: 300px; border: none;' src='https://webkit.org/iframe'></iframe></body>"_s } },
        { "/iframe"_s, { "<!DOCTYPE html><body style='margin: 0'>test</body>"_s } }
    }, HTTPServer::Protocol::HttpsProxy);

    // The selection container is only ever the enclosing overflow-scroll layer when
    // SelectionHonorsOverflowScrolling is enabled, so enable it to exercise the code path this test
    // guards.
    RetainPtr configuration = server.httpsProxyConfiguration();
    enableSiteIsolation(configuration.get());
    for (_WKFeature *feature in WKPreferences._features) {
        if ([feature.key isEqualToString:@"SelectionHonorsOverflowScrolling"])
            [[configuration preferences] _setEnabled:YES forFeature:feature];
    }

    RetainPtr navigationDelegate = adoptNS([TestNavigationDelegate new]);
    [navigationDelegate allowAnyTLSCertificate];
    // The container is the enclosing layer only when that layer is in a window, so host the view.
    RetainPtr webView = adoptNS([[TestWKWebView alloc] initWithFrame:CGRectMake(0, 0, 800, 600) configuration:configuration.get() addToWindow:YES]);
    webView.get().navigationDelegate = navigationDelegate.get();

    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/mainframe"]]];
    [navigationDelegate waitForDidFinishNavigation];
    [webView waitForNextPresentationUpdate];

    RetainPtr childFrame = [webView firstChildFrame];
    [webView evaluateJavaScript:@"document.getElementById('iframe').focus()" completionHandler:nil];
    while (![childFrame _isFocused])
        childFrame = [webView firstChildFrame];

    [webView _synchronouslyExecuteEditCommand:@"SelectAll" argument:nil];
    while (![webView selectionRangeHasStartOffset:0 endOffset:4 inFrame:childFrame.get()])
        Util::spinRunLoop();
    [webView waitForNextPresentationUpdate];

    // The selection lives in a cross-origin subframe, whose rects are reported in main-frame
    // coordinates, so it must be contained by the WKContentView itself -- not the subframe's
    // overflow-scroll layer (which is offset by the subframe's position and scroll). Otherwise the
    // selection loupe/handles are positioned in the wrong coordinate space.
    EXPECT_EQ(webView.get().selectionHighlightView.superview, webView.get().textInputContentView);
}

TEST(SiteIsolation, SelectionInCrossOriginIframeIsClippedToIframe)
{
    HTTPServer server({
        { "/mainframe"_s, { "<body style='margin: 0'><iframe id='iframe' style='margin: 100px; width: 400px; height: 300px; border: none;' src='https://webkit.org/iframe'></iframe></body>"_s } },
        { "/iframe"_s, { "<!DOCTYPE html><body style='margin: 0; font: 50px/60px monospace'>test test test test test test test test test test test test test test test test test test test test</body>"_s } }
    }, HTTPServer::Protocol::HttpsProxy);

    RetainPtr configuration = server.httpsProxyConfiguration();
    enableSiteIsolation(configuration.get());
    for (_WKFeature *feature in WKPreferences._features) {
        if ([feature.key isEqualToString:@"SelectionHonorsOverflowScrolling"])
            [[configuration preferences] _setEnabled:YES forFeature:feature];
    }

    RetainPtr navigationDelegate = adoptNS([TestNavigationDelegate new]);
    [navigationDelegate allowAnyTLSCertificate];
    RetainPtr webView = adoptNS([[TestWKWebView alloc] initWithFrame:CGRectMake(0, 0, 800, 600) configuration:configuration.get() addToWindow:YES]);
    webView.get().navigationDelegate = navigationDelegate.get();

    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/mainframe"]]];
    [navigationDelegate waitForDidFinishNavigation];
    [webView waitForNextPresentationUpdate];

    RetainPtr childFrame = [webView firstChildFrame];
    [webView evaluateJavaScript:@"document.getElementById('iframe').focus()" completionHandler:nil];
    while (![childFrame _isFocused])
        childFrame = [webView firstChildFrame];

    [webView _synchronouslyExecuteEditCommand:@"SelectAll" argument:nil];
    while (CGRectIsNull([webView selectionClipRect]))
        Util::spinRunLoop();
    [webView waitForNextPresentationUpdate];

    // The selected text extends below the bottom of the iframe, so the selection must be clipped to
    // the iframe's bounds (in main-frame coordinates) as it would be for a same-process iframe.
    EXPECT_GT([[webView objectByEvaluatingJavaScript:@"document.body.scrollHeight" inFrame:childFrame.get()] intValue], 300);
    auto selectionClipRect = [webView selectionClipRect];
    EXPECT_EQ(100, selectionClipRect.origin.x);
    EXPECT_EQ(100, selectionClipRect.origin.y);
    EXPECT_EQ(400, selectionClipRect.size.width);
    EXPECT_EQ(300, selectionClipRect.size.height);

    // UIKit clips the highlight to the selection clip rect.
    CGRect selectionBounds = CGRectNull;
    for (NSValue *rect in [webView selectionViewRectsInContentCoordinates])
        selectionBounds = CGRectUnion(selectionBounds, rect.CGRectValue);
    EXPECT_FALSE(CGRectIsNull(selectionBounds));
    EXPECT_TRUE(CGRectContainsRect(selectionClipRect, selectionBounds));
}

TEST(SiteIsolation, SelectionInOverflowScrollerInCrossOriginIframeIsClippedToScroller)
{
    HTTPServer server({
        { "/mainframe"_s, { "<body style='margin: 0'><iframe id='iframe' style='margin: 100px; width: 400px; height: 300px; border: none;' src='https://webkit.org/iframe'></iframe></body>"_s } },
        { "/iframe"_s, { "<!DOCTYPE html><body style='margin: 0'><div id='scroller' style='margin: 20px; width: 200px; height: 100px; overflow: scroll; font: 50px/60px monospace'>test test test test test test test test test test</div></body>"_s } }
    }, HTTPServer::Protocol::HttpsProxy);

    RetainPtr configuration = server.httpsProxyConfiguration();
    enableSiteIsolation(configuration.get());
    for (_WKFeature *feature in WKPreferences._features) {
        if ([feature.key isEqualToString:@"SelectionHonorsOverflowScrolling"])
            [[configuration preferences] _setEnabled:YES forFeature:feature];
    }

    RetainPtr navigationDelegate = adoptNS([TestNavigationDelegate new]);
    [navigationDelegate allowAnyTLSCertificate];
    RetainPtr webView = adoptNS([[TestWKWebView alloc] initWithFrame:CGRectMake(0, 0, 800, 600) configuration:configuration.get() addToWindow:YES]);
    webView.get().navigationDelegate = navigationDelegate.get();

    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/mainframe"]]];
    [navigationDelegate waitForDidFinishNavigation];
    [webView waitForNextPresentationUpdate];

    RetainPtr childFrame = [webView firstChildFrame];
    [webView evaluateJavaScript:@"document.getElementById('iframe').focus()" completionHandler:nil];
    while (![childFrame _isFocused])
        childFrame = [webView firstChildFrame];

    [webView objectByEvaluatingJavaScript:@"const text = document.getElementById('scroller').firstChild; getSelection().setBaseAndExtent(text, 0, text, text.length); true" inFrame:childFrame.get()];
    while (![webView selectionRangeHasStartOffset:0 endOffset:49 inFrame:childFrame.get()])
        Util::spinRunLoop();
    [webView waitForNextPresentationUpdate];

    // The selected text overflows the scroller, which is 200x100 at (120, 120) in main-frame
    // coordinates, so the selection must be clipped to the scroller rather than to the iframe.
    EXPECT_GT([[webView objectByEvaluatingJavaScript:@"document.getElementById('scroller').scrollHeight" inFrame:childFrame.get()] intValue], 100);
    auto selectionClipRect = [webView selectionClipRect];
    EXPECT_EQ(120, selectionClipRect.origin.x);
    EXPECT_EQ(120, selectionClipRect.origin.y);
    EXPECT_EQ(200, selectionClipRect.size.width);
    EXPECT_EQ(100, selectionClipRect.size.height);

    CGRect selectionBounds = CGRectNull;
    for (NSValue *rect in [webView selectionViewRectsInContentCoordinates])
        selectionBounds = CGRectUnion(selectionBounds, rect.CGRectValue);
    EXPECT_FALSE(CGRectIsNull(selectionBounds));
    EXPECT_TRUE(CGRectContainsRect(selectionClipRect, selectionBounds));
}

TEST(SiteIsolation, SelectionInSameSiteIframeNestedInCrossOriginIframeIsClippedToInnerIframe)
{
    HTTPServer server({
        { "/mainframe"_s, { "<body style='margin: 0'><iframe id='iframe' style='margin: 100px; width: 400px; height: 300px; border: none;' src='https://webkit.org/child'></iframe></body>"_s } },
        { "/child"_s, { "<body style='margin: 0'><iframe style='margin: 50px; width: 200px; height: 100px; border: none;' src='/grandchild'></iframe></body>"_s } },
        { "/grandchild"_s, { "<!DOCTYPE html><body style='margin: 0; font: 50px/60px monospace'>test test test test test test test test test test test test test test test test test test test test</body>"_s } }
    }, HTTPServer::Protocol::HttpsProxy);

    RetainPtr configuration = server.httpsProxyConfiguration();
    enableSiteIsolation(configuration.get());
    for (_WKFeature *feature in WKPreferences._features) {
        if ([feature.key isEqualToString:@"SelectionHonorsOverflowScrolling"])
            [[configuration preferences] _setEnabled:YES forFeature:feature];
    }

    RetainPtr navigationDelegate = adoptNS([TestNavigationDelegate new]);
    [navigationDelegate allowAnyTLSCertificate];
    RetainPtr webView = adoptNS([[TestWKWebView alloc] initWithFrame:CGRectMake(0, 0, 800, 600) configuration:configuration.get() addToWindow:YES]);
    webView.get().navigationDelegate = navigationDelegate.get();

    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/mainframe"]]];
    [navigationDelegate waitForDidFinishNavigation];
    [webView waitForNextPresentationUpdate];

    RetainPtr childFrame = [webView firstChildFrame];
    auto grandchildFrame = [&] {
        return [webView mainFrame].childFrames.firstObject.childFrames.firstObject.info;
    };
    [webView evaluateJavaScript:@"document.querySelector('iframe').focus()" inFrame:childFrame.get() completionHandler:nil];
    while (![grandchildFrame() _isFocused])
        Util::spinRunLoop();

    [webView _synchronouslyExecuteEditCommand:@"SelectAll" argument:nil];
    while (![webView selectionRangeHasStartOffset:0 endOffset:99 inFrame:grandchildFrame()])
        Util::spinRunLoop();
    [webView waitForNextPresentationUpdate];

    CGRect selectionBounds = CGRectNull;
    for (NSValue *rect in [webView selectionViewRectsInContentCoordinates])
        selectionBounds = CGRectUnion(selectionBounds, rect.CGRectValue);
    EXPECT_EQ(150, CGRectGetMinX(selectionBounds));
    EXPECT_NEAR(150, CGRectGetMinY(selectionBounds), 2);

    // The inner iframe is 200x100 at (150, 150) in main-frame coordinates, and the selected text
    // extends below it, so the selection must be clipped to the inner iframe rather than the outer one.
    auto selectionClipRect = [webView selectionClipRect];
    EXPECT_EQ(150, selectionClipRect.origin.x);
    EXPECT_EQ(150, selectionClipRect.origin.y);
    EXPECT_EQ(200, selectionClipRect.size.width);
    EXPECT_EQ(100, selectionClipRect.size.height);
}

} // namespace TestWebKitAPI
#endif
#if HAVE(UI_EDIT_MENU_INTERACTION)
namespace TestWebKitAPI {

TEST(SiteIsolation, EditMenuSelectsWordInCrossOriginIframe)
{
    HTTPServer server({
        { "/mainframe"_s, { "<body style='margin: 0'><iframe id='iframe' style='display: block; position: absolute; top: 100px; left: 100px; width: 400px; height: 200px; border: none;' src='https://webkit.org/iframe'></iframe></body>"_s } },
        { "/iframe"_s, { "<!DOCTYPE html><body style='margin: 0; font: 50px/60px monospace'>Hello world</body>"_s } }
    }, HTTPServer::Protocol::HttpsProxy);

    RetainPtr configuration = server.httpsProxyConfiguration();
    enableSiteIsolation(configuration.get());

    RetainPtr navigationDelegate = adoptNS([TestNavigationDelegate new]);
    [navigationDelegate allowAnyTLSCertificate];
    RetainPtr webView = adoptNS([[TestWKWebView alloc] initWithFrame:CGRectMake(0, 0, 800, 600) configuration:configuration.get() addToWindow:YES]);
    webView.get().navigationDelegate = navigationDelegate.get();

    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/mainframe"]]];
    [navigationDelegate waitForDidFinishNavigation];
    [webView waitForNextPresentationUpdate];

    RetainPtr childFrame = [webView firstChildFrame];
    __block bool done = false;
    [webView selectTextForContextMenuWithLocationInView:CGPointMake(140, 130) completion:^(BOOL shouldPresentMenu) {
        EXPECT_TRUE(shouldPresentMenu);
        done = true;
    }];
    Util::run(&done);

    EXPECT_WK_STREQ("Hello", [webView stringByEvaluatingJavaScript:@"getSelection().toString()" inFrame:childFrame.get()]);
    EXPECT_WK_STREQ("", [webView stringByEvaluatingJavaScript:@"getSelection().toString()"]);
}

} // namespace TestWebKitAPI
#endif
#endif
#if HAVE(UIFINDINTERACTION)
namespace TestWebKitAPI {

TEST(SiteIsolation, FindStringInFrameIOS)
{
    HTTPServer server({
        { "/mainframe"_s, { "<iframe src='https://domain2.com/subframe'></iframe>"_s } },
        { "/subframe"_s, { "<p>Hello world</p>"_s } }
    }, HTTPServer::Protocol::HttpsProxy);
    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegate(server);

    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://domain1.com/mainframe"]]];
    [navigationDelegate waitForDidFinishNavigation];

    RetainPtr searchOptions = adoptNS([[UITextSearchOptions alloc] init]);
    testPerformTextSearchWithQueryStringInWebView(webView.get(), @"Hello world", searchOptions.get(), 1UL);
    testPerformTextSearchWithQueryStringInWebView(webView.get(), @"Missing string", searchOptions.get(), 0UL);
}

TEST(SiteIsolation, FindStringInNestedFrameIOS)
{
    HTTPServer server({
        { "/mainframe"_s, { "<iframe src='https://domain2.com/subframe'></iframe>"_s } },
        { "/subframe"_s, { "<iframe src='https://domain3.com/nested_subframe'></iframe>"_s } },
        { "/nested_subframe"_s, { "<p>Hello world</p>"_s } }
    }, HTTPServer::Protocol::HttpsProxy);
    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegate(server);

    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://domain1.com/mainframe"]]];
    [navigationDelegate waitForDidFinishNavigation];

    RetainPtr searchOptions = adoptNS([[UITextSearchOptions alloc] init]);
    testPerformTextSearchWithQueryStringInWebView(webView.get(), @"Hello world", searchOptions.get(), 1UL);
    testPerformTextSearchWithQueryStringInWebView(webView.get(), @"Missing string", searchOptions.get(), 0UL);
}

TEST(SiteIsolation, FindStringAcrossMultipleFramesIOS)
{
    const auto mainFrameSrc = "<iframe src='https://domain2.com/subframe'></iframe>"
    "<iframe src='https://domain3.com/subframe2'></iframe>"
    "<p>foobar</p>"
    "<iframe src='https://domain4.com/subframe3'></iframe>"_s;

    HTTPServer server({
        { "/mainframe"_s, { mainFrameSrc } },
        { "/subframe"_s, { "<iframe src='https://domain3.com/nested_subframe'></iframe>"_s } },
        { "/nested_subframe"_s, { "<p>I am going to write a bunch of words and the word foobar will be somewhere in the middle.</p>"_s } },
        { "/subframe2"_s, { "<iframe src='https://domain5.com/nested_subframe2'></iframe>"_s } },
        { "/nested_subframe2"_s, { "<p>nested foobarfoobar</p>"_s } },
        { "/subframe3"_s, { "<p>foobar</p>"_s } },
    }, HTTPServer::Protocol::HttpsProxy);
    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegate(server);

    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://domain1.com/mainframe"]]];
    [navigationDelegate waitForDidFinishNavigation];

    RetainPtr searchOptions = adoptNS([[UITextSearchOptions alloc] init]);
    testPerformTextSearchWithQueryStringInWebView(webView.get(), @"foobar", searchOptions.get(), 5UL);
    testPerformTextSearchWithQueryStringInWebView(webView.get(), @"nothing", searchOptions.get(), 0UL);
}

TEST(SiteIsolation, FindStringInFrameAndReplaceIOS)
{
    HTTPServer server({
        { "/mainframe"_s, { "<iframe src='https://domain2.com/subframe'></iframe>"_s } },
        { "/subframe"_s, { "<body contenteditable><p>foobar</p><p>shoebar foobar</p></body>"_s } },
    }, HTTPServer::Protocol::HttpsProxy);
    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegate(server);

    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://domain1.com/mainframe"]]];
    [navigationDelegate waitForDidFinishNavigation];

    auto ranges = textRangesForQueryString(webView.get(), @"foobar");

    EXPECT_EQ([ranges count], (NSUInteger)2);

    [webView _setEditable:YES];

    // replace first instance of "foobar" with "here"
    auto range = [ranges firstObject];
    [webView replaceFoundTextInRange:range inDocument:nil withText:@"here"];

    [webView waitForNextPresentationUpdate];

    RetainPtr searchOptions = adoptNS([[UITextSearchOptions alloc] init]);
    testPerformTextSearchWithQueryStringInWebView(webView.get(), @"here", searchOptions.get(), 1UL);
    testPerformTextSearchWithQueryStringInWebView(webView.get(), @"foobar", searchOptions.get(), 1UL);
}

TEST(SiteIsolation, FindStringAcrossMultipleFramesOrderIOS)
{
    const auto mainFrameSrc = "<p>match1</p>"
    "<iframe src='https://domain2.com/frame1'></iframe>"
    "<p>match2</p>"
    "<iframe src='https://domain3.com/frame2'></iframe>"
    "<p>match3</p>"_s;

    HTTPServer server({
        { "/mainframe"_s, { mainFrameSrc } },
        { "/frame1"_s, { "<p>match4</p><p>match5</p>"_s } },
        { "/frame2"_s, { "<p>match6</p>"_s } },
    }, HTTPServer::Protocol::HttpsProxy);
    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegate(server);

    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://domain1.com/mainframe"]]];
    [navigationDelegate waitForDidFinishNavigation];

    RetainPtr foundRanges = textRangesForQueryString(webView.get(), @"match");

    EXPECT_EQ([foundRanges count], 6UL);

    for (NSUInteger i = 0; i < [foundRanges count] - 1; i++) {
        UITextRange *current = foundRanges.get()[i];
        UITextRange *next = foundRanges.get()[i + 1];

        NSComparisonResult result = [webView compareFoundRange:current toRange:next inDocument:nil];
        EXPECT_EQ(result, NSOrderedAscending); // current < next
    }
}

TEST(SiteIsolation, FindStringNestedFramesOrderIOS)
{
    HTTPServer server({
        { "/main"_s, { "<p>resultA</p><iframe src='https://d2.com/f1'></iframe><p>resultB</p>"_s } },
        { "/f1"_s, { "<p>resultC</p><iframe src='https://d3.com/f2'></iframe><p>resultD</p>"_s } },
        { "/f2"_s, { "<p>resultE</p>"_s } },
    }, HTTPServer::Protocol::HttpsProxy);
    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegate(server);

    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://d1.com/main"]]];
    [navigationDelegate waitForDidFinishNavigation];

    RetainPtr foundRanges = textRangesForQueryString(webView.get(), @"result");

    EXPECT_EQ([foundRanges count], 5UL);

    for (NSUInteger i = 0; i < [foundRanges count] - 1; i++) {
        NSComparisonResult result = [webView compareFoundRange:foundRanges.get()[i] toRange:foundRanges.get()[i + 1] inDocument:nil];
        EXPECT_EQ(result, NSOrderedAscending);
    }
}

TEST(SiteIsolation, DecorateFoundTextRangeIOS)
{
    HTTPServer server({
        { "/mainframe"_s, { "<iframe src='https://domain2.com/subframe'></iframe>"_s } },
        { "/subframe"_s, { "<p>Hello world</p>"_s } },
    }, HTTPServer::Protocol::HttpsProxy);
    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegate(server);

    RetainPtr findDelegate = adoptNS([[TestFindDelegate alloc] init]);
    [webView _setFindDelegate:findDelegate.get()];

    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://domain1.com/mainframe"]]];
    [navigationDelegate waitForDidFinishNavigation];

    auto ranges = textRangesForQueryString(webView.get(), @"world");

    EXPECT_EQ([ranges count], (NSUInteger)1);
    UITextRange *range = [ranges objectAtIndex:0];

    // Start text search operation to create find overlay
    __block bool didAddOverlay = false;
    [findDelegate setDidAddLayerForFindOverlayHandler:^{
        didAddOverlay = true;
    }];

    [webView didBeginTextSearchOperation];

    TestWebKitAPI::Util::run(&didAddOverlay);
    EXPECT_NOT_NULL([webView _layerForFindOverlay]);

    // Test all decoration styles - Normal, Found, and Highlighted
    [webView decorateFoundTextRange:range inDocument:nil usingStyle:(UITextSearchFoundTextStyle)_UIFoundTextStyleNormal];
    [webView decorateFoundTextRange:range inDocument:nil usingStyle:(UITextSearchFoundTextStyle)_UIFoundTextStyleFound];

    // Verify we can still get a rect for the decorated range
    __block bool didReceiveRect = false;
    __block CGRect receivedRect = CGRectZero;
    [webView _requestRectForFoundTextRange:range completionHandler:^(CGRect rect) {
        receivedRect = rect;
        didReceiveRect = true;
    }];
    TestWebKitAPI::Util::run(&didReceiveRect);
    EXPECT_FALSE(CGRectIsEmpty(receivedRect));

    [webView decorateFoundTextRange:range inDocument:nil usingStyle:(UITextSearchFoundTextStyle)_UIFoundTextStyleHighlighted];

    // Verify the range is still valid after highlighting and overlay still exists
    didReceiveRect = false;
    receivedRect = CGRectZero;
    [webView _requestRectForFoundTextRange:range completionHandler:^(CGRect rect) {
        receivedRect = rect;
        didReceiveRect = true;
    }];
    TestWebKitAPI::Util::run(&didReceiveRect);
    EXPECT_FALSE(CGRectIsEmpty(receivedRect));
    EXPECT_NOT_NULL([webView _layerForFindOverlay]);
}

TEST(SiteIsolation, ScrollTextRangeToVisibleIOS)
{
    // Position the iframe far down the page so the main frame needs to scroll
    const auto mainframeSrc = "<div style='height: 2000px;'>Spacer content at top</div>"
    "<iframe src='https://domain2.com/subframe' style='width: 100%; height: 400px;'></iframe>"_s;

    const auto subframeSrc = "<p>Target text in iframe</p>"_s;

    HTTPServer server({
        { "/mainframe"_s, { mainframeSrc } },
        { "/subframe"_s, { subframeSrc } },
    }, HTTPServer::Protocol::HttpsProxy);

    // Create webView with explicit size so it can scroll
    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegate(server, CGRectMake(0, 0, 400, 600));

    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://domain1.com/mainframe"]]];
    [navigationDelegate waitForDidFinishNavigation];

    auto ranges = textRangesForQueryString(webView.get(), @"Target text");

    EXPECT_EQ([ranges count], (NSUInteger)1);
    UITextRange *range = [ranges firstObject];

    // Scroll the found text range into view
    // This primarily tests that scrollTextRangeToVisible works with FrameIdentifier
    // tracking and doesn't crash with site-isolated iframes
    [webView scrollRangeToVisible:range inDocument:nil];
}

TEST(SiteIsolation, ClearAllDecoratedFoundTextIOS)
{
    HTTPServer server({
        { "/mainframe"_s, { "<iframe src='https://domain2.com/subframe'></iframe><iframe src='https://domain3.com/subframe2'></iframe>"_s } },
        { "/subframe"_s, { "<p>foobar</p>"_s } },
        { "/subframe2"_s, { "<p>foobar</p>"_s } },
    }, HTTPServer::Protocol::HttpsProxy);
    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegate(server);

    RetainPtr findDelegate = adoptNS([[TestFindDelegate alloc] init]);
    [webView _setFindDelegate:findDelegate.get()];

    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://domain1.com/mainframe"]]];
    [navigationDelegate waitForDidFinishNavigation];

    auto ranges = textRangesForQueryString(webView.get(), @"foobar");
    EXPECT_EQ([ranges count], (NSUInteger)2);

    __block bool didAddOverlay = false;
    [findDelegate setDidAddLayerForFindOverlayHandler:^{
        didAddOverlay = true;
    }];

    [webView didBeginTextSearchOperation];
    TestWebKitAPI::Util::run(&didAddOverlay);
    EXPECT_NOT_NULL([webView _layerForFindOverlay]);

    // Decorate ranges across multiple site-isolated iframes
    for (UITextRange *range in ranges.get())
        [webView decorateFoundTextRange:range inDocument:nil usingStyle:(UITextSearchFoundTextStyle)_UIFoundTextStyleHighlighted];

    [webView clearAllDecoratedFoundText];

    // Verify we can still find and decorate text after clearing
    auto rangesAfterClear = textRangesForQueryString(webView.get(), @"foobar");
    EXPECT_EQ([rangesAfterClear count], (NSUInteger)2);

    for (UITextRange *range in rangesAfterClear.get())
        [webView decorateFoundTextRange:range inDocument:nil usingStyle:(UITextSearchFoundTextStyle)_UIFoundTextStyleFound];

    // Verify ranges work after re-decoration
    for (UITextRange *range in rangesAfterClear.get()) {
        __block bool didReceiveRect = false;
        __block CGRect receivedRect = CGRectZero;
        [webView _requestRectForFoundTextRange:range completionHandler:^(CGRect rect) {
            receivedRect = rect;
            didReceiveRect = true;
        }];
        TestWebKitAPI::Util::run(&didReceiveRect);
        EXPECT_FALSE(CGRectIsEmpty(receivedRect));
    }
}

TEST(SiteIsolation, RequestRectForFoundTextRangeIOS)
{
    HTTPServer server({
        { "/mainframe"_s, { "<iframe src='https://domain2.com/subframe'></iframe>"_s } },
        { "/subframe"_s, { "<p>Hello world</p>"_s } },
    }, HTTPServer::Protocol::HttpsProxy);
    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegate(server);

    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://domain1.com/mainframe"]]];
    [navigationDelegate waitForDidFinishNavigation];

    auto ranges = textRangesForQueryString(webView.get(), @"world");

    EXPECT_EQ([ranges count], (NSUInteger)1);
    UITextRange *range = [ranges objectAtIndex:0];

    __block bool didReceiveRect = false;
    __block CGRect receivedRect = CGRectZero;
    [webView _requestRectForFoundTextRange:range completionHandler:^(CGRect rect) {
        receivedRect = rect;
        didReceiveRect = true;
    }];

    TestWebKitAPI::Util::run(&didReceiveRect);

    // Verify we got a non-zero rect
    EXPECT_FALSE(CGRectIsEmpty(receivedRect));
    EXPECT_GT(CGRectGetWidth(receivedRect), 0);
    EXPECT_GT(CGRectGetHeight(receivedRect), 0);
}

static CGRect loadAndRequestRectForFoundTextRange(TestWKWebView *webView, TestNavigationDelegate *navigationDelegate, NSString *url, void (^prepare)(TestWKWebView *, WKFrameInfo *))
{
    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:url]]];
    [navigationDelegate waitForDidFinishNavigation];

    if (prepare)
        prepare(webView, [webView firstChildFrame]);

    auto ranges = textRangesForQueryString(webView, @"world");
    EXPECT_EQ([ranges count], (NSUInteger)1);

    __block bool didReceiveRect = false;
    __block CGRect receivedRect = CGRectNull;
    [webView _requestRectForFoundTextRange:[ranges firstObject] completionHandler:^(CGRect rect) {
        receivedRect = rect;
        didReceiveRect = true;
    }];
    TestWebKitAPI::Util::run(&didReceiveRect);
    return receivedRect;
}

static void checkRectForFoundTextRangeInCrossOriginIframe(const String& mainframeHTML, const String& subframeHTML, void (^prepare)(TestWKWebView *, WKFrameInfo *) = nil)
{
    HTTPServer server({
        { "/control"_s, { makeStringByReplacingAll(mainframeHTML, "domain2.com"_s, "domain1.com"_s) } },
        { "/mainframe"_s, { mainframeHTML } },
        { "/subframe"_s, { subframeHTML } },
    }, HTTPServer::Protocol::HttpsProxy);
    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegate(server, CGRectMake(0, 0, 800, 600));

    // The control page uses a same-origin iframe, which is in the main frame's process.
    CGRect controlRect = loadAndRequestRectForFoundTextRange(webView.get(), navigationDelegate.get(), @"https://domain1.com/control", prepare);
    EXPECT_FALSE(CGRectIsEmpty(controlRect));

    CGRect rect = loadAndRequestRectForFoundTextRange(webView.get(), navigationDelegate.get(), @"https://domain1.com/mainframe", prepare);

    // If the rect were left in the iframe's local root-view coordinates instead of being
    // converted to main-frame view coordinates, this would not match the control's rect.
    EXPECT_NEAR(CGRectGetMinX(rect), CGRectGetMinX(controlRect), 1);
    EXPECT_NEAR(CGRectGetMinY(rect), CGRectGetMinY(controlRect), 1);
    EXPECT_NEAR(CGRectGetWidth(rect), CGRectGetWidth(controlRect), 1);
    EXPECT_NEAR(CGRectGetHeight(rect), CGRectGetHeight(controlRect), 1);
}

static ASCIILiteral foundTextRangeSubframeHTML = "<body style='margin: 0; font-family: monospace; font-size: 24px;'><p style='margin: 0'>Hello world</p></body>"_s;

static ASCIILiteral tallFoundTextRangeSubframeHTML = "<body style='margin: 0; padding-top: 500px; min-height: 1000px; font-family: monospace; font-size: 24px;'><p style='margin: 0'>Hello world</p></body>"_s;

TEST(SiteIsolation, RequestRectForFoundTextRangeInCrossOriginIframeIOS)
{
    checkRectForFoundTextRangeInCrossOriginIframe(
        "<body style='margin: 0'><iframe style='margin: 100px; width: 500px; height: 300px; border: none;' src='https://domain2.com/subframe'></iframe></body>"_s,
        foundTextRangeSubframeHTML
    );
}

TEST(SiteIsolation, RequestRectForFoundTextRangeInCrossOriginIframeWithScrolledMainFrameIOS)
{
    checkRectForFoundTextRangeInCrossOriginIframe(
        "<body style='margin: 0; height: 2000px'><iframe style='display: block; margin-left: 100px; margin-top: 500px; width: 500px; height: 300px; border: none;' src='https://domain2.com/subframe'></iframe></body>"_s,
        foundTextRangeSubframeHTML,
        ^(TestWKWebView *webView, WKFrameInfo *) {
            [webView objectByEvaluatingJavaScript:@"window.scrollTo(0, 400)"];
            EXPECT_TRUE(TestWebKitAPI::Util::waitFor([&] {
                return [[webView objectByEvaluatingJavaScript:@"window.scrollY"] intValue] == 400;
            }));
            [webView waitForNextPresentationUpdate];
        }
    );
}

TEST(SiteIsolation, RequestRectForFoundTextRangeInScrolledCrossOriginIframeIOS)
{
    checkRectForFoundTextRangeInCrossOriginIframe(
        "<body style='margin: 0'><iframe style='margin: 100px; width: 500px; height: 300px; border: none;' src='https://domain2.com/subframe'></iframe></body>"_s,
        tallFoundTextRangeSubframeHTML,
        ^(TestWKWebView *webView, WKFrameInfo *childFrameInfo) {
            [webView objectByEvaluatingJavaScript:@"window.scrollTo(0, 500)" inFrame:childFrameInfo];
            EXPECT_TRUE(TestWebKitAPI::Util::waitFor([&] {
                return [[webView objectByEvaluatingJavaScript:@"window.scrollY" inFrame:childFrameInfo] intValue] == 500;
            }));
            [webView waitForNextPresentationUpdate];
        }
    );
}

} // namespace TestWebKitAPI
#endif

namespace TestWebKitAPI {

TEST(SiteIsolation, PasteboardReading)
{
    auto iframehtml = "<script>function doPasteboardStuff() {"
    "navigator.clipboard.writeText('hello');"
    "navigator.clipboard.readText()"
    "    .then(text => alert(text))"
    "    .catch(()=> alert('fail'))"
    "}</script>"
    "<button onclick='doPasteboardStuff()' id='testbutton'>Click</button>"_s;

    HTTPServer server({
        { "/example"_s, { "<iframe src='https://webkit.org/iframe'></iframe>"_s } },
        { "/iframe"_s, { iframehtml } },
    }, HTTPServer::Protocol::HttpsProxy);

    auto [webView, delegate] = siteIsolatedViewAndDelegate(server.httpsProxyConfiguration());
    [webView loadURL:[NSURL URLWithString:@"https://example.com/example"]];
    [delegate waitForDidFinishNavigation];

    [webView evaluateJavaScript:@"document.getElementById('testbutton').click();" inFrame:[webView firstChildFrame] inContentWorld:WKContentWorld.pageWorld completionHandler:nil];

    EXPECT_WK_STREQ([webView _test_waitForAlert], "hello");
}

TEST(SiteIsolation, DOMPasteAccessGrantedInCrossOriginFrame)
{
    auto subframeMarkup = "<script>function tryToReadPasteboard() {"
        "navigator.clipboard.readText()"
        "    .then(text => { window.readTextResult = 'PASS: ' + text; })"
        "    .catch(error => { window.readTextResult = 'FAIL: ' + error; })"
        "}</script>"
        "<button onclick='tryToReadPasteboard()' id='testbutton'>Click</button>"_s;

    HTTPServer server({
        { "/example"_s, { "<iframe src='https://webkit.org/iframe'></iframe>"_s } },
        { "/iframe"_s, { subframeMarkup } },
    }, HTTPServer::Protocol::HttpsProxy);

#if PLATFORM(MAC)
    [NSPasteboard.generalPasteboard declareTypes:@[NSPasteboardTypeString] owner:nil];
    [NSPasteboard.generalPasteboard setString:@"hello" forType:NSPasteboardTypeString];
#else
    [UIPasteboard generalPasteboard].string = @"hello";
#endif

    auto [webView, delegate] = siteIsolatedViewAndDelegate(server.httpsProxyConfiguration());
#if PLATFORM(MAC)
    [[webView window] orderFrontRegardless];
#endif
    [webView loadURL:[NSURL URLWithString:@"https://example.com/example"]];
    [delegate waitForDidFinishNavigation];
    [webView evaluateJavaScript:@"document.getElementById('testbutton').click();" inFrame:[webView firstChildFrame] inContentWorld:WKContentWorld.pageWorld completionHandler:nil];

#if PLATFORM(MAC)
    bool selectedPasteItem = false;
    BlockPtr allowPasteHandler = makeBlockPtr([webView, &selectedPasteItem](NSTimer *timer) {
        RetainPtr activeMenu = [webView _activeMenu];
        if (!activeMenu)
            return;

        for (NSMenuItem *item in [activeMenu itemArray]) {
            if ([item.title isEqualToString:@"Paste"]) {
                [activeMenu performActionForItemAtIndex:[activeMenu indexOfItem:item]];
                [activeMenu cancelTracking];
                [timer invalidate];
                selectedPasteItem = true;
                break;
            }
        }
    });

    RetainPtr selectPasteItemTimer = [NSTimer timerWithTimeInterval:0.1 repeats:YES block:allowPasteHandler.get()];
    [NSRunLoop.mainRunLoop addTimer:selectPasteItemTimer forMode:NSEventTrackingRunLoopMode];
    Util::run(&selectedPasteItem);
#else
    __block bool shownMenu = false;
    ALLOW_DEPRECATED_DECLARATIONS_BEGIN
    InstanceMethodSwizzler showMenuSwizzler {
        UIMenuController.class,
        @selector(showMenuFromView:rect:),
        imp_implementationWithBlock(^(UIMenuController *, UIView *, CGRect) {
            shownMenu = true;
        })
    };
    Util::run(&shownMenu);

    [[webView textInputContentView] paste:UIMenuController.sharedMenuController];
    ALLOW_DEPRECATED_DECLARATIONS_END
#endif

    TestWebKitAPI::Util::waitForConditionWithLogging([&] {
        RetainPtr readTextResult = [webView stringByEvaluatingJavaScript:@"window.readTextResult" inFrame:[webView firstChildFrame]];
        return [readTextResult isEqualToString:@"PASS: hello"];
    }, 5, @"Timed out waiting for subframe to finish paste.");
}

} // namespace TestWebKitAPI

#if PLATFORM(MAC)
namespace TestWebKitAPI {

TEST(SiteIsolation, ContextMenuPasteInCrossOriginFrame)
{
    HTTPServer server({
        { "/example"_s, { "<iframe src='https://webkit.org/iframe'></iframe>"_s } },
        { "/iframe"_s, { "<div id='editor' contenteditable style='width: 200px; height: 100px'></div>"_s } },
    }, HTTPServer::Protocol::HttpsProxy);

    [NSPasteboard.generalPasteboard declareTypes:@[NSPasteboardTypeString] owner:nil];
    [NSPasteboard.generalPasteboard setString:@"hello" forType:NSPasteboardTypeString];

    auto [webView, delegate] = siteIsolatedViewAndDelegate(server, CGRectMake(0, 0, 400, 400));
    [webView loadURL:[NSURL URLWithString:@"https://example.com/example"]];
    [delegate waitForDidFinishNavigation];

    [webView sendClickAtPoint:NSMakePoint(50, 350)];
    [webView rightClick:NSMakePoint(50, 350) andSelectItemMatching:^BOOL(NSMenuItem *item) {
        return [item.title isEqualToString:@"Paste"];
    }];

    EXPECT_TRUE(Util::waitFor([&] {
        return [[webView stringByEvaluatingJavaScript:@"document.getElementById('editor').textContent" inFrame:[webView firstChildFrame]] isEqualToString:@"hello"];
    }));
}

TEST(SiteIsolation, ContextMenuCopyInUnfocusedCrossOriginFrame)
{
    HTTPServer server({
        { "/example"_s, { "<iframe src='https://webkit.org/iframe'></iframe><input id='input'>"_s } },
        { "/iframe"_s, { "<body style='margin: 0; font-size: 100px'>hello<script>addEventListener('mousedown', event => event.preventDefault())</script></body>"_s } },
    }, HTTPServer::Protocol::HttpsProxy);

    auto [webView, delegate] = siteIsolatedViewAndDelegate(server, CGRectMake(0, 0, 400, 400));
    [webView loadURL:[NSURL URLWithString:@"https://example.com/example"]];
    [delegate waitForDidFinishNavigation];
    [webView objectByEvaluatingJavaScript:@"document.getElementById('input').focus(); true"];

    [NSPasteboard.generalPasteboard clearContents];
    [webView rightClick:NSMakePoint(50, 350) andSelectItemMatching:^BOOL(NSMenuItem *item) {
        return [item.title isEqualToString:@"Copy"];
    }];

    EXPECT_TRUE(Util::waitFor([&] {
        return [[NSPasteboard.generalPasteboard stringForType:NSPasteboardTypeString] isEqualToString:@"hello"];
    }));
    EXPECT_WK_STREQ("input", [webView stringByEvaluatingJavaScript:@"document.activeElement.id"]);
}

} // namespace TestWebKitAPI
#endif

namespace TestWebKitAPI {

static void insertTextInFrame(TestWKWebView *webView, WKFrameInfo *frame, NSString *editableElement, NSString *text)
{
    [webView objectByEvaluatingJavaScriptWithUserGesture:[NSString stringWithFormat:@"%@.focus(); document.execCommand('insertText', false, '%@')", editableElement, text] inFrame:frame];

    // Give the platform undo manager a chance to close the group it opened for this edit, so that consecutive edits are undone one at a time.
    [webView waitForNextPresentationUpdate];
}

static bool waitForTextContentInFrame(TestWKWebView *webView, WKFrameInfo *frame, NSString *editableElement, NSString *text)
{
    return Util::waitFor([&] {
        return [[webView stringByEvaluatingJavaScript:[NSString stringWithFormat:@"%@.textContent", editableElement] inFrame:frame] isEqualToString:text];
    });
}

TEST(SiteIsolation, UndoAndRedoEditInCrossOriginIframeFromMainFrame)
{
    HTTPServer server({
        { "/mainframe"_s, { "<iframe id='iframe' src='https://domain2.com/subframe'></iframe>"_s } },
        { "/subframe"_s, { "<body contenteditable></body>"_s } }
    }, HTTPServer::Protocol::HttpsProxy);

    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegate(server, CGRectMake(0, 0, 800, 600));

    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/mainframe"]]];
    [navigationDelegate waitForDidFinishNavigation];
    [webView waitForNextPresentationUpdate];

    RetainPtr childFrame = [webView firstChildFrame];
    insertTextInFrame(webView.get(), childFrame.get(), @"document.body", @"hello");
    EXPECT_WK_STREQ("hello", [webView stringByEvaluatingJavaScript:@"document.body.textContent" inFrame:childFrame.get()]);

    EXPECT_TRUE(Util::waitFor([&] {
        return [[webView objectByEvaluatingJavaScript:@"document.queryCommandEnabled('undo')"] boolValue];
    }));

    EXPECT_TRUE([[webView objectByEvaluatingJavaScript:@"document.execCommand('undo')"] boolValue]);
    EXPECT_TRUE(waitForTextContentInFrame(webView.get(), childFrame.get(), @"document.body", @""));

    EXPECT_TRUE(Util::waitFor([&] {
        return [[webView objectByEvaluatingJavaScript:@"document.queryCommandEnabled('redo')"] boolValue];
    }));

    EXPECT_TRUE([[webView objectByEvaluatingJavaScript:@"document.execCommand('redo')"] boolValue]);
    EXPECT_TRUE(waitForTextContentInFrame(webView.get(), childFrame.get(), @"document.body", @"hello"));
}

} // namespace TestWebKitAPI

#if PLATFORM(MAC)
namespace TestWebKitAPI {

TEST(SiteIsolation, UndoAndRedoEditInCrossOriginIframeFromPlatformUndoManager)
{
    HTTPServer server({
        { "/mainframe"_s, { "<iframe id='iframe' src='https://domain2.com/subframe'></iframe>"_s } },
        { "/subframe"_s, { "<body contenteditable></body>"_s } }
    }, HTTPServer::Protocol::HttpsProxy);

    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegate(server, CGRectMake(0, 0, 800, 600));

    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/mainframe"]]];
    [navigationDelegate waitForDidFinishNavigation];
    [webView waitForNextPresentationUpdate];

    RetainPtr childFrame = [webView firstChildFrame];
    insertTextInFrame(webView.get(), childFrame.get(), @"document.body", @"hello");
    EXPECT_WK_STREQ("hello", [webView stringByEvaluatingJavaScript:@"document.body.textContent" inFrame:childFrame.get()]);

    RetainPtr undoManager = [webView undoManager];
    EXPECT_TRUE(Util::waitFor([&] {
        return !![undoManager canUndo];
    }));

    [undoManager undo];
    EXPECT_TRUE(waitForTextContentInFrame(webView.get(), childFrame.get(), @"document.body", @""));

    EXPECT_TRUE(Util::waitFor([&] {
        return !![undoManager canRedo];
    }));

    [undoManager redo];
    EXPECT_TRUE(waitForTextContentInFrame(webView.get(), childFrame.get(), @"document.body", @"hello"));
}

TEST(SiteIsolation, UndoAfterCrossOriginIframeProcessCrashesDoesNotOfferRedo)
{
    HTTPServer server({
        { "/mainframe"_s, { "<iframe id='iframe' src='https://domain2.com/subframe'></iframe>"_s } },
        { "/subframe"_s, { "<body contenteditable></body>"_s } }
    }, HTTPServer::Protocol::HttpsProxy);

    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegate(server, CGRectMake(0, 0, 800, 600));

    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/mainframe"]]];
    [navigationDelegate waitForDidFinishNavigation];
    [webView waitForNextPresentationUpdate];

    insertTextInFrame(webView.get(), [webView firstChildFrame], @"document.body", @"hello");

    RetainPtr undoManager = [webView undoManager];
    EXPECT_TRUE(Util::waitFor([&] {
        return !![undoManager canUndo];
    }));

    pid_t iframePID = findFramePID(frameTrees(webView.get()).get(), FrameType::Remote);
    kill(iframePID, SIGKILL);
    while (processStillRunning(iframePID))
        Util::spinRunLoop();

    // The step lives only in the process that just died, so the undo cannot happen. The command must not
    // move to the redo stack and enable Redo for an operation that would silently do nothing.
    [undoManager undo];
    EXPECT_FALSE([undoManager canRedo]);
}

} // namespace TestWebKitAPI
#endif

namespace TestWebKitAPI {

TEST(SiteIsolation, UndoEditsRegisteredByMultipleProcesses)
{
    HTTPServer server({
        { "/mainframe"_s, { "<div id='editor' contenteditable></div><iframe id='iframe' src='https://domain2.com/subframe'></iframe>"_s } },
        { "/subframe"_s, { "<body contenteditable></body>"_s } }
    }, HTTPServer::Protocol::HttpsProxy);

    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegate(server, CGRectMake(0, 0, 800, 600));

    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/mainframe"]]];
    [navigationDelegate waitForDidFinishNavigation];
    [webView waitForNextPresentationUpdate];

    insertTextInFrame(webView.get(), nil, @"editor", @"main");
    EXPECT_WK_STREQ("main", [webView stringByEvaluatingJavaScript:@"editor.textContent"]);

    EXPECT_TRUE(Util::waitFor([&] {
        return [[webView objectByEvaluatingJavaScript:@"document.queryCommandEnabled('undo')"] boolValue];
    }));

    RetainPtr childFrame = [webView firstChildFrame];
    insertTextInFrame(webView.get(), childFrame.get(), @"document.body", @"sub");
    EXPECT_WK_STREQ("sub", [webView stringByEvaluatingJavaScript:@"document.body.textContent" inFrame:childFrame.get()]);

    EXPECT_TRUE([[webView objectByEvaluatingJavaScript:@"document.execCommand('undo')"] boolValue]);
    EXPECT_TRUE(waitForTextContentInFrame(webView.get(), childFrame.get(), @"document.body", @""));
    EXPECT_WK_STREQ("main", [webView stringByEvaluatingJavaScript:@"editor.textContent"]);

    EXPECT_TRUE([[webView objectByEvaluatingJavaScript:@"document.execCommand('undo')"] boolValue]);
    EXPECT_TRUE(waitForTextContentInFrame(webView.get(), nil, @"editor", @""));
    EXPECT_WK_STREQ("", [webView stringByEvaluatingJavaScript:@"document.body.textContent" inFrame:childFrame.get()]);
}

} // namespace TestWebKitAPI
