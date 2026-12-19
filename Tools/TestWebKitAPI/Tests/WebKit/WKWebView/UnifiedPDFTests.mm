/*
 * Copyright (C) 2024 Apple Inc. All rights reserved.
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

#if ENABLE(UNIFIED_PDF)

#import "Helpers/mac/AppKitSPI.h"
#import "Helpers/cocoa/CGImagePixelReader.h"
#import "Helpers/cocoa/HTTPServer.h"
#import "Helpers/ios/IOSMouseEventTestHarness.h"
#import "InstanceMethodSwizzler.h"
#import "Helpers/cocoa/MouseSupportUIDelegate.h"
#import "Helpers/cocoa/PDFTestHelpers.h"
#import "Helpers/PlatformUtilities.h"
#import "Helpers/Test.h"
#import "Helpers/cocoa/SiteIsolationTestUtilities.h"
#import "Helpers/cocoa/TestCocoa.h"
#import "Helpers/cocoa/TestNavigationDelegate.h"
#import "Helpers/cocoa/TestPDFDocument.h"
#import "Helpers/cocoa/TestUIDelegate.h"
#import "TestURLSchemeHandler.h"
#import "Helpers/cocoa/TestWKWebView.h"
#import "UIKitSPIForTesting.h"
#import "WKPrinting.h"
#import "Helpers/cocoa/WKWebViewConfigurationExtras.h"
#import "Helpers/mac/WKWebViewForTestingImmediateActions.h"
#import <WebCore/Color.h>
#import <WebCore/ColorSerialization.h>
#import <WebCore/IntPoint.h>
#import <WebCore/WebEvent.h>
#import <WebKit/WKNavigationDelegatePrivate.h>
#import <WebKit/WKPreferencesPrivate.h>
#import <WebKit/WKWebViewConfigurationPrivate.h>
#import <WebKit/WKWebViewPrivate.h>
#import <WebKit/WKWebViewPrivateForTesting.h>
#import <WebKit/WKWebpagePreferencesPrivate.h>
#import <WebKit/_WKFeature.h>
#import <WebKit/_WKFrameTreeNode.h>
#import <pal/cocoa/TranslationUIServicesSoftLink.h>
#import <wtf/RetainPtr.h>
#import <wtf/Scope.h>
#import <wtf/cocoa/TypeCastsCocoa.h>
#import <wtf/darwin/DispatchExtras.h>
#import <wtf/text/MakeString.h>

#if PLATFORM(MAC)
#import "Helpers/mac/DataDetectorHighlightTestUtilities.h"
#endif

#if PLATFORM(IOS_FAMILY)
@interface UIPrintInteractionController ()
- (BOOL)_setupPrintPanel:(void (^)(UIPrintInteractionController *printInteractionController, BOOL completed, NSError *error))completion;
- (void)_generatePrintPreview:(void (^)(NSURL *previewPDF, BOOL shouldRenderOnChosenPaper))completionHandler;
- (void)_cleanPrintState;
@end

@interface WKApplicationStateTrackingView : UIView
- (BOOL)isBackground;
@end
#endif

@interface ObserveWebContentCrashNavigationDelegate : NSObject <WKNavigationDelegate>
@end

@implementation ObserveWebContentCrashNavigationDelegate {
    bool _webProcessCrashed;
    bool _navigationFinished;
}

- (void)_webView:(WKWebView *)webView webContentProcessDidTerminateWithReason:(_WKProcessTerminationReason)reason
{
    _webProcessCrashed = true;
}

- (void)webView:(WKWebView *)webView didFinishNavigation:(WKNavigation *)navigation
{
    _navigationFinished = true;
}

- (bool)webProcessCrashed
{
    return _webProcessCrashed;
}

- (bool)navigationFinished
{
    return _navigationFinished;
}

@end

namespace TestWebKitAPI {

#if PLATFORM(MAC)

class UnifiedPDFWithKeyboardScrolling : public testing::Test {
public:
    RetainPtr<TestWKWebView> webView;

    void SetUp() final
    {
        webView = adoptNS([[TestWKWebView alloc] initWithFrame:CGRectMake(0, 0, 600, 600) configuration:configurationForWebViewTestingUnifiedPDF().get() addToWindow:YES]);
        [webView setForceWindowToBecomeKey:YES];
    }

    void synchronouslyLoadPDFDocument(String documentName)
    {
        RetainPtr request = adoptNS([[NSURLRequest alloc] initWithURL:[NSBundle.test_resourcesBundle URLForResource:documentName.createNSString().get() withExtension:@"pdf"]]);
        [webView synchronouslyLoadRequest:request.get()];
        [[webView window] makeFirstResponder:webView.get()];
        [[webView window] makeKeyAndOrderFront:nil];
        [[webView window] orderFrontRegardless];
        [webView waitForNextPresentationUpdate];
    }

    void scrollDown(Seconds duration = 200_ms)
    {
        pressKey(NSDownArrowFunctionKey, DownArrowKeyCode, duration);
    }

    void scrollRight(Seconds duration = 200_ms)
    {
        pressKey(NSRightArrowFunctionKey, RightArrowKeyCode, duration);
    }

private:
    static constexpr unsigned short DownArrowKeyCode { 0x7D };
    static constexpr unsigned short RightArrowKeyCode { 0x7C };

    void pressKey(auto key, unsigned short code, Seconds duration = 200_ms)
    {
        NSString *keyString = [NSString stringWithFormat:@"%C", static_cast<unichar>(key)];
        [webView sendKey:keyString code:code isDown:YES modifiers:0];
        Util::runFor(duration);
        [webView sendKey:keyString code:code isDown:NO modifiers:0];
        Util::runFor(50_ms);
    }
};

TEST_F(UnifiedPDFWithKeyboardScrolling, KeyboardScrollingInSinglePageMode)
{
    if constexpr (!unifiedPDFForTestingEnabled)
        return;

    synchronouslyLoadPDFDocument("multiple-pages"_s);

    [webView objectByEvaluatingJavaScript:@"internals.setPDFDisplayModeForTesting(document.querySelector('embed'), 'SinglePageDiscrete')"];
    [webView waitForNextPresentationUpdate];
    [webView setMagnification:2];

    auto colorsBeforeScrolling = [webView sampleColors];
    Vector<WebCore::Color> colorsAfterScrollingDown;
    while (true) {
        scrollDown();
        colorsAfterScrollingDown = [webView sampleColors];
        if (colorsBeforeScrolling != colorsAfterScrollingDown)
            break;
    }

    Vector<WebCore::Color> colorsAfterScrollingRight;
    while (true) {
        scrollRight();
        colorsAfterScrollingRight = [webView sampleColors];
        if (colorsAfterScrollingDown != colorsAfterScrollingRight)
            break;
    }
}

TEST_F(UnifiedPDFWithKeyboardScrolling, DisplayModeTransitionLandingPage)
{
    if constexpr (!unifiedPDFForTestingEnabled)
        return;

    synchronouslyLoadPDFDocument("multiple-pages-colored"_s);

    auto colorsBefore = [webView sampleColors];

    scrollDown(800_ms);
    [webView objectByEvaluatingJavaScript:@"internals.setPDFDisplayModeForTesting(document.querySelector('embed'), 'SinglePageDiscrete')"];
    [webView waitForNextPresentationUpdate];

    auto colorsAfter = [webView sampleColors];

    EXPECT_NE(colorsBefore, colorsAfter);
}

UNIFIED_PDF_TEST(CopyEditingCommandOnEmptySelectionShouldNotCrash)
{
    RetainPtr webView = adoptNS([[TestWKWebView alloc] initWithFrame:CGRectMake(0, 0, 600, 600) configuration:configurationForWebViewTestingUnifiedPDF().get() addToWindow:YES]);
    [webView setForceWindowToBecomeKey:YES];

    RetainPtr request = [NSURLRequest requestWithURL:[NSBundle.test_resourcesBundle URLForResource:@"multiple-pages" withExtension:@"pdf"]];
    [webView synchronouslyLoadRequest:request.get()];
    [[webView window] makeFirstResponder:webView.get()];
    [[webView window] makeKeyAndOrderFront:nil];
    [[webView window] orderFrontRegardless];

    [webView sendClickAtPoint:NSMakePoint(200, 200)];
    [webView objectByEvaluatingJavaScript:@"internals.sendEditingCommandToPDFForTesting(document.querySelector('embed'), 'copy')"];
}

class UnifiedPDFPrintWithJSExecutionOptionTests : public PrintWithJSExecutionOptionTests { };

TEST_P(UnifiedPDFPrintWithJSExecutionOptionTests, PDFWithWindowPrintEmbeddedJS)
{
    RetainPtr webView = adoptNS([[TestWKWebView alloc] initWithFrame:CGRectMake(0, 0, 400, 400) configuration:configurationForWebViewTestingUnifiedPDF().get() addToWindow:YES]);
    runTest(webView, pdfRequest());
}

TEST_P(UnifiedPDFPrintWithJSExecutionOptionTests, PDFWithOpenActionPrintEmbeddedJS)
{
    RetainPtr webView = adoptNS([[TestWKWebView alloc] initWithFrame:CGRectMake(0, 0, 400, 400) configuration:configurationForWebViewTestingUnifiedPDF().get() addToWindow:YES]);
    runTest(webView, openActionPDFRequest());
}

TEST_P(UnifiedPDFPrintWithJSExecutionOptionTests, PDFWithNonPrintingOpenActionDoesNotPrint)
{
    RetainPtr webView = adoptNS([[TestWKWebView alloc] initWithFrame:CGRectMake(0, 0, 400, 400) configuration:configurationForWebViewTestingUnifiedPDF().get() addToWindow:YES]);
    runNonPrintingOpenActionTest(webView);
}

INSTANTIATE_TEST_SUITE_P(UnifiedPDF, UnifiedPDFPrintWithJSExecutionOptionTests, testing::Bool(), &PrintWithJSExecutionOptionTests::testNameGenerator);

UNIFIED_PDF_TEST(DictionaryLookupDoesNotAssertOnEmptyRange)
{
    RetainPtr webView = adoptNS([[WKWebViewForTestingImmediateActions alloc] initWithFrame:CGRectMake(0, 0, 600, 600) configuration:configurationForWebViewTestingUnifiedPDF().get()]);
    [webView synchronouslyLoadHTMLString:@"<embed src='metalSpecTOC.pdf' width='600' height='600'>"];
    [webView waitForNextPresentationUpdate];
    [webView simulateImmediateAction:NSMakePoint(200, 200)];
}

UNIFIED_PDF_TEST(TabKeyOnPDFTextFieldShouldNotCrash)
{
    RetainPtr webView = adoptNS([[TestWKWebView alloc] initWithFrame:CGRectMake(0, 0, 600, 600) configuration:configurationForWebViewTestingUnifiedPDF().get() addToWindow:YES]);
    RetainPtr delegate = adoptNS([[ObserveWebContentCrashNavigationDelegate alloc] init]);
    [webView setNavigationDelegate:delegate.get()];

    RetainPtr request = [NSURLRequest requestWithURL:[NSBundle.test_resourcesBundle URLForResource:@"test_form" withExtension:@"pdf"]];
    [webView loadRequest:request.get()];

    Util::waitFor([delegate] {
        return [delegate webProcessCrashed] || [delegate navigationFinished];
    });
    EXPECT_FALSE([delegate webProcessCrashed]);

    auto pressTabKey = [&](auto completionHandler) {
        [webView sendKey:@"\t" code:0x30 isDown:YES modifiers:0];
        [webView sendKey:@"\t" code:0x30 isDown:NO modifiers:0];
        completionHandler();
    };

    auto testTabKeysAtPoint = [&](NSPoint point) {
        [webView sendClickAtPoint:point];
        [webView waitForNextPresentationUpdate];

        bool doneWaiting = false;
        pressTabKey([&doneWaiting] {
            doneWaiting = true;
        });
        Util::run(&doneWaiting);
        EXPECT_FALSE([delegate webProcessCrashed]);
    };

    testTabKeysAtPoint(NSMakePoint(220, 300));
}

// FIXME when rdar://168769459 is resolved.
#if PLATFORM(MAC) && __MAC_OS_X_VERSION_MIN_REQUIRED < 260000
UNIFIED_PDF_TEST(DISABLED_PrintSize)
#else
UNIFIED_PDF_TEST(PrintSize)
#endif
{
    RetainPtr configuration = configurationForWebViewTestingUnifiedPDF();
    RetainPtr schemeHandler = adoptNS([TestURLSchemeHandler new]);
    [configuration setURLSchemeHandler:schemeHandler.get() forURLScheme:@"test"];
    RetainPtr webView = adoptNS([[TestWKWebView alloc] initWithFrame:NSMakeRect(0, 0, 800, 600) configuration:configuration.get()]);
    RetainPtr delegate = adoptNS([PDFPrintUIDelegate new]);
    [webView setUIDelegate:delegate.get()];

    [schemeHandler setStartURLSchemeTaskHandler:^(WKWebView *, id<WKURLSchemeTask> task) {
        auto url = task.request.URL;
        NSData *data;
        NSString *mimeType;
        if ([url.path isEqualToString:@"/main.html"]) {
            mimeType = @"text/html";
            const char* html = "<br/><iframe src='test.pdf' id='pdfframe'></iframe>";
            data = [NSData dataWithBytes:html length:strlen(html)];
        } else if ([url.path isEqualToString:@"/test.pdf"]) {
            mimeType = @"application/pdf";
            data = testPDFData().get();
        } else {
            EXPECT_WK_STREQ(url.path, "/test_print.pdf");
            mimeType = @"application/pdf";
            data = [NSData dataWithContentsOfURL:[NSBundle.test_resourcesBundle URLForResource:@"test_print" withExtension:@"pdf"]];
        }
        RetainPtr response = adoptNS([[NSURLResponse alloc] initWithURL:url MIMEType:mimeType expectedContentLength:data.length textEncodingName:nil]);
        [task didReceiveResponse:response.get()];
        [task didReceiveData:data];
        [task didFinish];
    }];

    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"test:///test_print.pdf"]]];
    auto size = [delegate waitForPageSize];
    EXPECT_EQ(size.height, 792.0);
    EXPECT_EQ(size.width, 612.0);

    __block bool receivedSize = false;
    [webView _getPDFFirstPageSizeInFrame:[webView _mainFrame] completionHandler:^(CGSize requestedSize) {
        EXPECT_EQ(requestedSize.height, 792.0);
        EXPECT_EQ(requestedSize.width, 612.0);
        receivedSize = true;
    }];
    TestWebKitAPI::Util::run(&receivedSize);

    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"test:///main.html"]]];
    [webView _test_waitForDidFinishNavigation];
    [webView evaluateJavaScript:@"window.print()" completionHandler:nil];
    auto mainFrameSize = [delegate waitForPageSize];
    EXPECT_EQ(mainFrameSize.height, 0.0);
    EXPECT_EQ(mainFrameSize.width, 0.0);

    receivedSize = false;
    [webView _getPDFFirstPageSizeInFrame:[webView _mainFrame] completionHandler:^(CGSize requestedSize) {
        EXPECT_EQ(requestedSize.height, 0.0);
        EXPECT_EQ(requestedSize.width, 0.0);
        receivedSize = true;
    }];
    TestWebKitAPI::Util::run(&receivedSize);

    [webView evaluateJavaScript:@"pdfframe.contentWindow.print()" completionHandler:nil];
    auto pdfFrameSize = [delegate waitForPageSize];
    EXPECT_NEAR(pdfFrameSize.height, 28.799999, .00001);
    EXPECT_NEAR(pdfFrameSize.width, 129.600006, .00001);

    receivedSize = false;
    [webView _getPDFFirstPageSizeInFrame:[delegate lastPrintedFrame] completionHandler:^(CGSize requestedSize) {
        EXPECT_NEAR(requestedSize.height, 28.799999, .00001);
        EXPECT_NEAR(requestedSize.width, 129.600006, .00001);
        receivedSize = true;
    }];
    TestWebKitAPI::Util::run(&receivedSize);
}

UNIFIED_PDF_TEST(TextAnnotationHoverEffect)
{
    RetainPtr webView = adoptNS([[TestWKWebView alloc] initWithFrame:CGRectMake(0, 0, 600, 600) configuration:configurationForWebViewTestingUnifiedPDF().get() addToWindow:YES]);
    RetainPtr request = [NSURLRequest requestWithURL:[NSBundle.test_resourcesBundle URLForResource:@"textInput" withExtension:@"pdf"]];
    [webView synchronouslyLoadRequest:request.get()];
    [[webView window] makeFirstResponder:webView.get()];
    [[webView window] makeKeyAndOrderFront:nil];
    [[webView window] orderFrontRegardless];

    auto colorsBeforeHover = [webView sampleColors];

    [webView mouseMoveToPoint:NSMakePoint(200, 200) withFlags:0];
    [webView waitForPendingMouseEvents];
    [webView waitForNextPresentationUpdate];
    auto colorsDuringHover = [webView sampleColors];
    EXPECT_NE(colorsBeforeHover, colorsDuringHover);

    [webView mouseMoveToPoint:NSMakePoint(50, 50) withFlags:0];
    [webView waitForPendingMouseEvents];
    [webView waitForNextPresentationUpdate];
    auto colorsAfterHover = [webView sampleColors];
    EXPECT_EQ(colorsBeforeHover, colorsAfterHover);
}

UNIFIED_PDF_TEST(TextAnnotationBackgroundColorDoesNotAdaptToColorScheme)
{
    RetainPtr webView = adoptNS([[TestWKWebView alloc] initWithFrame:CGRectMake(0, 0, 600, 600) configuration:configurationForWebViewTestingUnifiedPDF().get() addToWindow:YES]);
    RetainPtr request = [NSURLRequest requestWithURL:[NSBundle.test_resourcesBundle URLForResource:@"textInput" withExtension:@"pdf"]];
    [webView synchronouslyLoadRequest:request.get()];
    [[webView window] makeFirstResponder:webView.get()];
    [[webView window] makeKeyAndOrderFront:nil];
    [[webView window] orderFrontRegardless];

    auto evaluateAnnotationBackgroundColor = [&webView] {
        static constexpr WebCore::IntPoint annotationPoint { 200, 200 };
        [webView mouseMoveToPoint:annotationPoint withFlags:0];
        [webView sendClickAtPoint:annotationPoint];
        [webView waitForPendingMouseEvents];
        [webView waitForNextPresentationUpdate];

        RetainPtr backgroundColor = [webView stringByEvaluatingJavaScript:@"getComputedStyle(document.querySelector('#annotationContainer > input')).backgroundColor"];

        static constexpr WebCore::IntPoint blankPoint { 50, 50 };
        [webView mouseMoveToPoint:blankPoint withFlags:0];
        [webView sendClickAtPoint:blankPoint];
        [webView waitForPendingMouseEvents];
        [webView waitForNextPresentationUpdate];

        return backgroundColor;
    };

    [webView forceLightMode];
    [webView waitForNextPresentationUpdate];

    RetainPtr lightModeColor = evaluateAnnotationBackgroundColor();

    [webView forceDarkMode];
    [webView waitForNextPresentationUpdate];

    RetainPtr darkModeColor = evaluateAnnotationBackgroundColor();

    EXPECT_WK_STREQ(lightModeColor, darkModeColor);
}

UNIFIED_PDF_TEST(SelectionHighlightColorDoesNotAdaptToColorScheme)
{
    RetainPtr webView = adoptNS([[TestWKWebView alloc] initWithFrame:CGRectMake(0, 0, 600, 600) configuration:configurationForWebViewTestingUnifiedPDF().get() addToWindow:YES]);
    [webView synchronouslyLoadRequest:[NSURLRequest requestWithURL:[NSBundle.test_resourcesBundle URLForResource:@"test" withExtension:@"pdf"]]];
    [[webView window] makeFirstResponder:webView.get()];
    [[webView window] makeKeyAndOrderFront:nil];
    [[webView window] orderFrontRegardless];

    CGRect webViewBounds = [webView bounds];
    auto webViewWidth = CGRectGetWidth(webViewBounds);
    auto webViewHeight = CGRectGetHeight(webViewBounds);

    // We sample the inner 20% of the web view since
    // the plugin background does adapt to color scheme.
    CGRect snapshotRect = CGRectMake(webViewWidth * .4, webViewHeight * .4, webViewWidth * .2, webViewHeight * .2);

    [webView forceLightMode];
    [webView waitForNextPresentationUpdate];

    [webView sendClickAtPoint:NSMakePoint(100, 100)];
    [webView selectAll:nil];
    [webView waitForNextPresentationUpdate];
    auto lightModeColors = [webView sampleColorsInRect:snapshotRect];

    [webView sendClickAtPoint:NSMakePoint(50, 50)];
    [webView waitForNextPresentationUpdate];
    [webView forceDarkMode];
    [webView waitForNextPresentationUpdate];

    [webView sendClickAtPoint:NSMakePoint(100, 100)];
    [webView selectAll:nil];
    [webView waitForNextPresentationUpdate];
    auto darkModeColors = [webView sampleColorsInRect:snapshotRect];

    EXPECT_EQ(lightModeColors, darkModeColors);
}

#endif // PLATFORM(MAC)

enum class PDFEmbedElement : uint8_t { IFrame, Embed, Object };

static std::string testName(PDFEmbedElement embedElement)
{
    switch (embedElement) {
    case PDFEmbedElement::IFrame:
        return "IFrame";
    case PDFEmbedElement::Embed:
        return "Embed";
    case PDFEmbedElement::Object:
        return "Object";
    }
    ASSERT_NOT_REACHED();
    return "";
}

template<typename Params, typename SiteIsolationRange> static std::vector<Params> withEachPDFEmbedElement(const SiteIsolationRange& siteIsolationRange)
{
    std::vector<Params> params;
    for (auto embedElement : { PDFEmbedElement::IFrame, PDFEmbedElement::Embed, PDFEmbedElement::Object }) {
        for (auto& siteIsolationParameters : siteIsolationRange)
            params.push_back(Params { embedElement, siteIsolationParameters });
    }
    return params;
}

template<typename Params> static std::vector<Params> withEachPDFEmbedElement()
{
    return withEachPDFEmbedElement<Params>(siteIsolationParams);
}

#if PLATFORM(MAC)

static constexpr std::array pinchZoomParams {
    SiteIsolationParams { .crossOrigin = true, .siteIsolationEnabled = false, .sharedProcessEnabled = false, .unifiedMacZoomEnabled = true },
    SiteIsolationParams { .crossOrigin = true, .siteIsolationEnabled = true, .sharedProcessEnabled = false, .unifiedMacZoomEnabled = true },
    SiteIsolationParams { .crossOrigin = true, .siteIsolationEnabled = false, .sharedProcessEnabled = false, .unifiedMacZoomEnabled = false },
    SiteIsolationParams { .crossOrigin = true, .siteIsolationEnabled = true, .sharedProcessEnabled = false, .unifiedMacZoomEnabled = false },
};

static double pinchZoom(TestWKWebView *webView, NSPoint pointInWebView)
{
    auto resetAllowsMagnification = makeScopeExit([webView, originalValue = [webView allowsMagnification]] {
        [webView setAllowsMagnification:originalValue];
    });
    [webView setAllowsMagnification:YES];

    auto pointInWindow = [webView convertPoint:pointInWebView toView:nil];
    [webView magnifyAtPoint:pointInWindow phase:NSEventPhaseBegan magnification:0];
    for (unsigned i = 0; i < 20 && [webView magnification] < 1.4; ++i)
        [webView magnifyAtPoint:pointInWindow phase:NSEventPhaseChanged magnification:0.1];
    [webView magnifyAtPoint:pointInWindow phase:NSEventPhaseEnded magnification:0];

    double previous = 0;
    unsigned matchingReads = 0;
    TestWebKitAPI::Util::waitFor([&] {
        [webView waitForNextPresentationUpdate];
        double current = [webView magnification];
        matchingReads = current == previous ? matchingReads + 1 : 1;
        previous = current;
        return matchingReads >= 3;
    });
    return previous;
}

#endif // PLATFORM(MAC)

struct EmbeddedPDFFitsToFrameParams {
    PDFEmbedElement embedElement;
    SiteIsolationParams siteIsolationParameters;
};

class EmbeddedPDFFitsToFrame : public testing::TestWithParam<EmbeddedPDFFitsToFrameParams> {
public:
    PDFEmbedElement embedElement() const { return GetParam().embedElement; }

    void SetUp() override
    {
        server = makeUnique<HTTPServer>(std::initializer_list<std::pair<String, HTTPResponse>> {
            { "/test.pdf"_s, HTTPResponse { { { "Content-Type"_s, "application/pdf"_s } }, testPDFDataWithLink() } },
        }, HTTPServer::Protocol::HttpsProxy);

        configuration = configurationForWebViewTestingUnifiedPDF();
        [configuration setWebsiteDataStore:[server->httpsProxyConfiguration() websiteDataStore]];
        GetParam().siteIsolationParameters.applyTo(configuration);

        navigationDelegate = adoptNS([TestNavigationDelegate new]);
        [navigationDelegate allowAnyTLSCertificate];
        webView = adoptNS([[TestWKWebView alloc] initWithFrame:CGRectMake(0, 0, 800, 600) configuration:configuration addToWindow:YES]);
        [webView setNavigationDelegate:navigationDelegate];
    }

    static std::string testNameGenerator(testing::TestParamInfo<EmbeddedPDFFitsToFrameParams> info)
    {
        return testName(info.param.embedElement) + "_" + info.param.siteIsolationParameters.testName();
    }

    std::unique_ptr<HTTPServer> server;
    RetainPtr<WKWebViewConfiguration> configuration;
    RetainPtr<TestNavigationDelegate> navigationDelegate;
    RetainPtr<TestWKWebView> webView;
};

TEST_P(EmbeddedPDFFitsToFrame, Test)
{
    // FIXME: Replace with GTEST_SKIP() after webkit.org/b/321271 is resolved.
#if PLATFORM(IOS_FAMILY)
        if (embedElement() == PDFEmbedElement::IFrame)
            return;
#endif

    auto mainHTML = [pdfURL = GetParam().siteIsolationParameters.subframeURL("/test.pdf"_s), embedElement = embedElement()] {
        auto layout = "style='position:absolute; left:0; top:0; border:0; width:600px; height:0'"_s;
        switch (embedElement) {
        case PDFEmbedElement::IFrame:
            return makeString("<iframe id='pdf' "_s, layout, " src='"_s, pdfURL, "'></iframe>"_s);
        case PDFEmbedElement::Embed:
            return makeString("<embed id='pdf' "_s, layout, " src='"_s, pdfURL, "'>"_s);
        case PDFEmbedElement::Object:
            return makeString("<object id='pdf' "_s, layout, " type='application/pdf' data='"_s, pdfURL, "'></object>"_s);
        }
        ASSERT_NOT_REACHED();
        return String { };
    }();
    server->addResponse("/main"_s, HTTPResponse { { { "Content-Type"_s, "text/html"_s } }, mainHTML });

    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/main"]]];
    [navigationDelegate waitForDidFinishNavigation];

    static constexpr double pluginWidth = 120;
    static constexpr double tolerance = 4;

    bool inSubframe = embedElement() == PDFEmbedElement::IFrame;
    RetainPtr<NSString> pluginSelector = inSubframe ? @"document.querySelector('embed')" : @"document.getElementById('pdf')";
    RetainPtr<NSString> readStateJS = adoptNS([[NSString alloc] initWithFormat:@"(() => {"
        "  const plugin = %@;"
        "  if (!plugin) return { count: -1 };"
        "  const box = plugin.getBoundingClientRect();"
        "  const rects = internals.pdfAnnotationRectsForTesting(plugin);"
        "  if (!rects || !rects.length) return { count: 0, innerWidth: window.innerWidth, elementWidth: box.width };"
        "  let maxX = 0;"
        "  for (const r of rects) maxX = Math.max(maxX, r.x + r.width);"
        "  return { count: rects.length, innerWidth: window.innerWidth, elementWidth: box.width, maxX };"
        "})()", pluginSelector.get()]);

    auto readState = [webView = RetainPtr { this->webView }, readStateJS, inSubframe] {
        return dynamic_objc_cast<NSDictionary>([webView objectByEvaluatingJavaScript:readStateJS inFrame:(inSubframe ? [webView firstChildFrame] : nil)]);
    };

    // The PDF installed and fit against the provisional (wide) size.
    bool installedWhileWide = TestWebKitAPI::Util::waitFor([&readState] {
        RetainPtr result = readState();
        return result
            && [[result objectForKey:@"count"] intValue] > 0
            && [[result objectForKey:@"elementWidth"] doubleValue] > 400;
    });
    EXPECT_TRUE(installedWhileWide);

    [webView objectByEvaluatingJavaScript:@"const pdf = document.getElementById('pdf'); pdf.style.width = '120px'; pdf.style.height = '90px';"];

    // Wait until the resize reaches the plugin's frame (true whether or not the PDF re-fits, so the
    // failing case doesn't burn a fit-timeout), then assert the PDF re-fit to the new width.
    bool narrowed = TestWebKitAPI::Util::waitFor([&readState] {
        RetainPtr result = readState();
        if (!result || [[result objectForKey:@"count"] intValue] <= 0)
            return false;

        return [[result objectForKey:@"innerWidth"] doubleValue] < 200
            || [[result objectForKey:@"elementWidth"] doubleValue] < 200
            || [[result objectForKey:@"maxX"] doubleValue] <= pluginWidth + tolerance;
    });
    EXPECT_TRUE(narrowed);
    [webView waitForNextPresentationUpdate];

    RetainPtr finalState = readState();
    EXPECT_GT([[finalState objectForKey:@"count"] intValue], 0);

    // Ensure that the annotation bounds are within the plugin frame.
    EXPECT_LE([[finalState objectForKey:@"maxX"] doubleValue], pluginWidth + tolerance);
}

INSTANTIATE_TEST_SUITE_P(UnifiedPDF, EmbeddedPDFFitsToFrame, testing::ValuesIn(withEachPDFEmbedElement<EmbeddedPDFFitsToFrameParams>()), &EmbeddedPDFFitsToFrame::testNameGenerator);

#if PLATFORM(MAC)

// ContextMenuItemTag::DictionaryLookup. The title is localized, so match the tag.
static constexpr NSInteger dictionaryLookupContextMenuItemTag = 2;

class EmbeddedPDFLookUp : public testing::TestWithParam<SiteIsolationParams> {
public:
    // Large enough that a skipped conversion is unmissable.
    static constexpr int iframeLeft = 100;
    static constexpr int iframeTop = 120;
    static constexpr int iframeWidth = 400;
    static constexpr int iframeHeight = 300;
    static constexpr NSRect iframeFrame { { iframeLeft, iframeTop }, { iframeWidth, iframeHeight } };

    // The spacer makes the main frame scrollable.
    virtual String spacerHTML() const { return "<div style='height:2000px'></div>"_s; }

    void SetUp() override
    {
        auto mainHTML = makeString("<body style='margin:0'><iframe style='position:absolute; left:"_s, iframeLeft,
            "px; top:"_s, iframeTop, "px; width:"_s, iframeWidth, "px; height:"_s, iframeHeight,
            "px; border:0' src='"_s, GetParam().subframeURL("/test.pdf"_s), "'></iframe>"_s, spacerHTML());

        server = makeUnique<HTTPServer>(std::initializer_list<std::pair<String, HTTPResponse>> {
            { "/main"_s, HTTPResponse { { { "Content-Type"_s, "text/html"_s } }, mainHTML } },
            { "/test.pdf"_s, HTTPResponse { { { "Content-Type"_s, "application/pdf"_s } }, testPDFDataWithLink() } },
        }, HTTPServer::Protocol::HttpsProxy);

        configuration = configurationForWebViewTestingUnifiedPDF();
        [configuration setWebsiteDataStore:[server->httpsProxyConfiguration() websiteDataStore]];
        GetParam().applyTo(configuration);

        navigationDelegate = adoptNS([TestNavigationDelegate new]);
        [navigationDelegate allowAnyTLSCertificate];
        webView = adoptNS([[TestWKWebView alloc] initWithFrame:NSMakeRect(0, 0, 800, 600) configuration:configuration addToWindow:YES]);
        [webView setNavigationDelegate:navigationDelegate];
        [[webView window] makeKeyAndOrderFront:nil];
        [[webView window] orderFrontRegardless];
    }

    NSRect loadAndFindLinkRect()
    {
        [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/main"]]];
        [navigationDelegate waitForDidFinishNavigation];

        RetainPtr<NSArray> rect;
        bool foundAnnotation = TestWebKitAPI::Util::waitFor([&] {
            rect = dynamic_objc_cast<NSArray>([webView objectByEvaluatingJavaScript:@"(() => {"
                "  const plugin = document.querySelector('embed');"
                "  const rects = plugin ? internals.pdfAnnotationRectsForTesting(plugin) : [];"
                "  if (!rects.length) return null;"
                "  const box = plugin.getBoundingClientRect();"
                "  return [box.x + rects[0].x, box.y + rects[0].y, rects[0].width, rects[0].height];"
                "})()" inFrame:[webView firstChildFrame]]);
            return !!rect;
        });
        EXPECT_TRUE(foundAnnotation);
        if (!foundAnnotation)
            return NSZeroRect;

        [webView waitForNextPresentationUpdate];
        return NSMakeRect(iframeLeft + [[rect objectAtIndex:0] doubleValue], iframeTop + [[rect objectAtIndex:1] doubleValue], [[rect objectAtIndex:2] doubleValue], [[rect objectAtIndex:3] doubleValue]);
    }

    // The link's center is on text whatever the layout.
    NSPoint loadAndFindPointOverPDFText()
    {
        auto linkRect = loadAndFindLinkRect();
        return NSMakePoint(NSMidX(linkRect), NSMidY(linkRect));
    }

    struct LookUpResult {
        RetainPtr<NSString> text;
        NSRect textBoundingRect;
    };

    // Right-clicks and picks Look Up. The menu is a plain NSMenu, so swizzling is the only way in.
    LookUpResult lookUpAtPoint(NSPoint pointInWebView)
    {
        __block bool lookedUp = false;
        __block RetainPtr<NSString> lookedUpText;
        __block NSRect textBoundingRect = NSZeroRect;
        [webView _setDidPerformDictionaryLookupHandlerForTesting:^(NSString *text, CGRect rect) {
            lookedUpText = text;
            textBoundingRect = rect;
            lookedUp = true;
        }];

        __block bool selectedLookUp = false;
        InstanceMethodSwizzler popUpSwizzler {
            object_getClass([NSMenu class]),
            @selector(popUpContextMenu:withEvent:forView:),
            imp_implementationWithBlock(^(id, NSMenu *menu, NSEvent *, NSView *) {
                NSInteger index = [menu indexOfItemWithTag:dictionaryLookupContextMenuItemTag];
                if (index == -1)
                    return;
                [menu performActionForItemAtIndex:index];
                selectedLookUp = true;
            })
        };

        // Right-clicking selects the word under the cursor, putting Look Up in the menu.
        [webView rightClickAtPoint:[webView convertPoint:pointInWebView toView:nil]];
        bool didLookUp = TestWebKitAPI::Util::runFor(&lookedUp, 5_s);
        [webView _setDidPerformDictionaryLookupHandlerForTesting:nil];

        EXPECT_TRUE(selectedLookUp);
        EXPECT_TRUE(didLookUp);
        EXPECT_GT([lookedUpText length], 0u);
        return { lookedUpText, textBoundingRect };
    }

    static std::string testNameGenerator(testing::TestParamInfo<SiteIsolationParams> info)
    {
        return info.param.testName();
    }

    std::unique_ptr<HTTPServer> server;
    RetainPtr<WKWebViewConfiguration> configuration;
    RetainPtr<TestNavigationDelegate> navigationDelegate;
    RetainPtr<TestWKWebView> webView;
};

TEST_P(EmbeddedPDFLookUp, ContextMenuIsPositionedAtTheClick)
{
    auto pointInWindow = [webView convertPoint:loadAndFindPointOverPDFText() toView:nil];

    __block bool poppedUpMenu = false;
    __block NSPoint menuLocationInWindow = NSZeroPoint;
    InstanceMethodSwizzler popUpSwizzler {
        object_getClass([NSMenu class]),
        @selector(popUpContextMenu:withEvent:forView:),
        imp_implementationWithBlock(^(id, NSMenu *, NSEvent *event, NSView *) {
            menuLocationInWindow = [event locationInWindow];
            poppedUpMenu = true;
        })
    };

    [webView rightClickAtPoint:pointInWindow];
    EXPECT_TRUE(TestWebKitAPI::Util::runFor(&poppedUpMenu, 10_s));

    // Round-trips through root view, screen and window conversions, each rounding.
    EXPECT_NEAR(menuLocationInWindow.x, pointInWindow.x, 2);
    EXPECT_NEAR(menuLocationInWindow.y, pointInWindow.y, 2);
}

TEST_P(EmbeddedPDFLookUp, TextIndicatorRectCoversTheLookedUpWord)
{
    auto pointInWebView = loadAndFindPointOverPDFText();
    auto textBoundingRect = lookUpAtPoint(pointInWebView).textBoundingRect;

    EXPECT_FALSE(NSIsEmptyRect(textBoundingRect));
    // Containment alone is not enough: the iframe is exactly the plugin's size, so an unconverted
    // rect is still inside it and only misses the click.
    EXPECT_TRUE(NSPointInRect(pointInWebView, textBoundingRect));
    EXPECT_TRUE(NSContainsRect(iframeFrame, textBoundingRect));
}

TEST_P(EmbeddedPDFLookUp, TextIndicatorRectAccountsForMainFrameScroll)
{
    auto pointInWebView = loadAndFindPointOverPDFText();

    static constexpr int scrollOffset = 40;
    bool scrolled = TestWebKitAPI::Util::waitFor([&] {
        [webView objectByEvaluatingJavaScript:@"window.scrollTo(0, 40)"];
        return [[webView objectByEvaluatingJavaScript:@"window.scrollY"] intValue] == scrollOffset;
    });
    EXPECT_TRUE(scrolled);
    [webView waitForNextPresentationUpdate];

    pointInWebView.y -= scrollOffset;
    auto textBoundingRect = lookUpAtPoint(pointInWebView).textBoundingRect;

    // Under site isolation the plugin's transform does not move, so the offset must come from the
    // conversion; a sign error moves the highlight off the word.
    EXPECT_FALSE(NSIsEmptyRect(textBoundingRect));
    EXPECT_TRUE(NSPointInRect(pointInWebView, textBoundingRect));
    EXPECT_TRUE(NSContainsRect(NSOffsetRect(iframeFrame, 0, -scrollOffset), textBoundingRect));
}

TEST_P(EmbeddedPDFLookUp, BoundsOnScreenMatchTheIFrame)
{
    loadAndFindPointOverPDFText();

    // Accessibility reports these as the PDF's frame.
    RetainPtr<NSArray> bounds = dynamic_objc_cast<NSArray>([webView objectByEvaluatingJavaScript:@"(() => {"
        "  const bounds = internals.pdfBoundsOnScreenForTesting(document.querySelector('embed'));"
        "  return [bounds.x, bounds.y, bounds.width, bounds.height];"
        "})()" inFrame:[webView firstChildFrame]]);
    ASSERT_EQ([bounds count], 4u);

    auto expectedBounds = [[webView window] convertRectToScreen:[webView convertRect:iframeFrame toView:nil]];
    EXPECT_NEAR([[bounds objectAtIndex:0] doubleValue], NSMinX(expectedBounds), 1);
    EXPECT_NEAR([[bounds objectAtIndex:1] doubleValue], NSMinY(expectedBounds), 1);
    EXPECT_NEAR([[bounds objectAtIndex:2] doubleValue], NSWidth(expectedBounds), 1);
    EXPECT_NEAR([[bounds objectAtIndex:3] doubleValue], NSHeight(expectedBounds), 1);
}

// ContextMenuItemTag::Translate.
static constexpr NSInteger translateContextMenuItemTag = 3;

TEST_P(EmbeddedPDFLookUp, TranslatePopoverIsAnchoredToTheSelectedWord)
{
    auto pointInWebView = loadAndFindPointOverPDFText();

    InstanceMethodSwizzler translationAvailabilitySwizzler {
        object_getClass(PAL::getLTUITranslationViewControllerClassSingleton()),
        @selector(isAvailable),
        imp_implementationWithBlock(^BOOL {
            return YES;
        })
    };

    __block bool selectedTranslate = false;
    InstanceMethodSwizzler popUpSwizzler {
        object_getClass([NSMenu class]),
        @selector(popUpContextMenu:withEvent:forView:),
        imp_implementationWithBlock(^(id, NSMenu *menu, NSEvent *, NSView *) {
            NSInteger index = [menu indexOfItemWithTag:translateContextMenuItemTag];
            if (index == -1)
                return;
            [menu performActionForItemAtIndex:index];
            selectedTranslate = true;
        })
    };

    __block bool showedPopover = false;
    __block NSRect popoverRect = NSZeroRect;
    __block RetainPtr<NSView> popoverView;
    InstanceMethodSwizzler popoverSwizzler {
        NSPopover.class,
        @selector(showRelativeToRect:ofView:preferredEdge:),
        imp_implementationWithBlock(^(NSPopover *, NSRect rect, NSView *view, NSRectEdge) {
            popoverRect = rect;
            popoverView = view;
            showedPopover = true;
        })
    };

    // Right-clicking selects the word under the cursor, putting Translate in the menu.
    [webView rightClickAtPoint:[webView convertPoint:pointInWebView toView:nil]];
    EXPECT_TRUE(TestWebKitAPI::Util::runFor(&showedPopover, 5_s));
    EXPECT_TRUE(selectedTranslate);

    EXPECT_EQ(popoverView, webView);
    EXPECT_TRUE(NSPointInRect(pointInWebView, popoverRect));
    EXPECT_TRUE(NSContainsRect(iframeFrame, popoverRect));
}

INSTANTIATE_TEST_SUITE_P(UnifiedPDF, EmbeddedPDFLookUp, testing::ValuesIn(siteIsolationParams), &EmbeddedPDFLookUp::testNameGenerator);

#if ENABLE(UNIFIED_PDF_DATA_DETECTION) && ENABLE(REVEAL)

struct PDFWithPhoneNumber {
    RetainPtr<NSData> data;
    CGRect phoneNumberRect;
    CGRect linkRect;
};

static PDFWithPhoneNumber pdfWithPhoneNumber()
{
    RetainPtr data = adoptNS([[NSMutableData alloc] init]);
    RetainPtr consumer = adoptCF(CGDataConsumerCreateWithCFData(bridge_cast(data.get())));
    CGRect mediaBox = CGRectMake(0, 0, 400, 200);
    RetainPtr context = adoptCF(CGPDFContextCreate(consumer.get(), &mediaBox, nullptr));
    CGPDFContextBeginPage(context.get(), nullptr);

    RetainPtr font = adoptCF(CTFontCreateWithName(CFSTR("Helvetica"), 18, nullptr));
    RetainPtr text = adoptNS([[NSAttributedString alloc] initWithString:@"Call 408-996-1010 or visit our website" attributes:@{ bridge_cast(kCTFontAttributeName): (__bridge id)font.get() }]);
    RetainPtr line = adoptCF(CTLineCreateWithAttributedString(bridge_cast(text.get())));

    static constexpr CGFloat baselineX = 20;
    static constexpr CGFloat baselineY = 100;
    CGContextSetTextPosition(context.get(), baselineX, baselineY);
    CTLineDraw(line.get(), context.get());

    auto lineBounds = CTLineGetBoundsWithOptions(line.get(), 0);
    auto rectForRange = [&](CFIndex start, CFIndex end) {
        auto startX = baselineX + CTLineGetOffsetForStringIndex(line.get(), start, nullptr);
        auto endX = baselineX + CTLineGetOffsetForStringIndex(line.get(), end, nullptr);
        return CGRectMake(startX, baselineY + CGRectGetMinY(lineBounds), endX - startX, CGRectGetHeight(lineBounds));
    };

    auto phoneNumberRect = rectForRange(5, 17);
    auto linkRect = rectForRange(27, 38);
    CGPDFContextSetURLForRect(context.get(), bridge_cast([NSURL URLWithString:@"https://www.example.com/"]), linkRect);

    CGPDFContextEndPage(context.get());
    CGPDFContextClose(context.get());
    return { WTF::move(data), phoneNumberRect, linkRect };
}

static constexpr CGFloat rectTolerance = 4;

class EmbeddedPDFDataDetection : public testing::TestWithParam<SiteIsolationParams> {
public:
    static constexpr int iframeLeft = 100;
    static constexpr int iframeTop = 120;
    static constexpr int iframeWidth = 400;
    static constexpr int iframeHeight = 300;
    static constexpr int iframeBorder = 3;
    static constexpr int iframePadding = 5;
    static constexpr int iframeBorderAndPadding = iframeBorder + iframePadding;
    static constexpr NSRect iframeContentBox { { iframeLeft + iframeBorderAndPadding, iframeTop + iframeBorderAndPadding }, { iframeWidth, iframeHeight } };
    static constexpr int nestedFrameLeft = 30;
    static constexpr int nestedFrameTop = 40;

    void SetUp() override
    {
        pdf = pdfWithPhoneNumber();

        auto iframeHTML = [](const String& iframeURL) {
            return makeString("<iframe style='position:absolute; left:"_s, iframeLeft, "px; top:"_s, iframeTop,
                "px; width:"_s, iframeWidth, "px; height:"_s, iframeHeight, "px; border:"_s, iframeBorder, "px solid black; padding:"_s, iframePadding, "px' src='"_s, iframeURL,
                "'></iframe>"_s);
        };
        auto mainHTML = [&](const String& iframeURL) {
            return makeString("<body style='margin:0'>"_s, iframeHTML(iframeURL), "<div style='height:2000px'></div>"_s);
        };
        String mainHTMLWithoutScrollBars { makeString("<html style='overflow:hidden'><body style='margin:0'>"_s, iframeHTML(GetParam().subframeURL("/test.pdf"_s)), "</body></html>"_s) };
        auto nestedFrameHTML = makeString("<body style='margin:0'><iframe style='position:absolute; left:"_s, nestedFrameLeft, "px; top:"_s, nestedFrameTop,
            "px; width:300px; height:200px; border:0' src='test.pdf'></iframe></body>"_s);
        auto nestedFrameURL = GetParam().subframeURL("/nested.html"_s);

        server = makeUnique<HTTPServer>(std::initializer_list<std::pair<String, HTTPResponse>> {
            { "/main"_s, HTTPResponse { { { "Content-Type"_s, "text/html"_s } }, mainHTML(GetParam().subframeURL("/test.pdf"_s)) } },
            { "/main-with-nested-frame"_s, HTTPResponse { { { "Content-Type"_s, "text/html"_s } }, mainHTML(nestedFrameURL) } },
            { "/main-without-scroll-bars"_s, HTTPResponse { { { "Content-Type"_s, "text/html"_s } }, mainHTMLWithoutScrollBars } },
            { "/nested.html"_s, HTTPResponse { { { "Content-Type"_s, "text/html"_s } }, nestedFrameHTML } },
            { "/test.pdf"_s, HTTPResponse { { { "Content-Type"_s, "application/pdf"_s } }, pdf.data.get() } },
        }, HTTPServer::Protocol::HttpsProxy);

        configuration = configurationForWebViewTestingUnifiedPDF();
        [configuration setWebsiteDataStore:[server->httpsProxyConfiguration() websiteDataStore]];
        GetParam().applyTo(configuration);

        navigationDelegate = adoptNS([TestNavigationDelegate new]);
        [navigationDelegate allowAnyTLSCertificate];
        webView = adoptNS([[TestWKWebView alloc] initWithFrame:NSMakeRect(0, 0, 800, 600) configuration:configuration addToWindow:YES]);
        [webView setNavigationDelegate:navigationDelegate];
        [[webView window] makeKeyAndOrderFront:nil];
        [[webView window] orderFrontRegardless];
    }

    enum class PDFFrame : bool { IFrame, NestedFrame };

    RetainPtr<WKFrameInfo> load(NSString *path, PDFFrame pdfFrame = PDFFrame::IFrame)
    {
        [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:[@"https://example.com" stringByAppendingString:path]]]];
        [navigationDelegate waitForDidFinishNavigation];

        RetainPtr<WKFrameInfo> frame;
        bool foundFrame = TestWebKitAPI::Util::waitFor([&] {
            RetainPtr<_WKFrameTreeNode> iframe = [webView mainFrame].childFrames.firstObject;
            frame = pdfFrame == PDFFrame::NestedFrame ? iframe.get().childFrames.firstObject.info : iframe.get().info;
            return !!frame;
        });
        EXPECT_TRUE(foundFrame);
        return frame;
    }

    CGRect loadAndFindPhoneNumber(PDFFrame pdfFrame = PDFFrame::IFrame)
    {
        RetainPtr frame { load(pdfFrame == PDFFrame::NestedFrame ? @"/main-with-nested-frame" : @"/main", pdfFrame) };
        auto frameOrigin = iframeContentBox.origin;
        if (pdfFrame == PDFFrame::NestedFrame)
            frameOrigin = NSMakePoint(frameOrigin.x + nestedFrameLeft, frameOrigin.y + nestedFrameTop);
        return findPhoneNumber(frame.get(), frameOrigin);
    }

    CGRect findPhoneNumber(WKFrameInfo *frame, CGPoint frameContentOrigin)
    {
        if (!frame)
            return CGRectNull;

        RetainPtr<NSArray> linkRect;
        bool foundLink = TestWebKitAPI::Util::waitFor([&] {
            linkRect = dynamic_objc_cast<NSArray>([webView objectByEvaluatingJavaScript:@"(() => {"
                "  const plugin = document.querySelector('embed');"
                "  const rects = plugin ? internals.pdfAnnotationRectsForTesting(plugin) : [];"
                "  if (!rects.length) return null;"
                "  const box = plugin.getBoundingClientRect();"
                "  return [box.x + rects[0].x, box.y + rects[0].y, rects[0].width];"
                "})()" inFrame:frame]);
            return !!linkRect;
        });
        EXPECT_TRUE(foundLink);
        if (!foundLink)
            return CGRectNull;

        [webView waitForNextPresentationUpdate];

        auto linkLeft = frameContentOrigin.x + [[linkRect objectAtIndex:0] doubleValue];
        auto linkTop = frameContentOrigin.y + [[linkRect objectAtIndex:1] doubleValue];
        auto scale = [[linkRect objectAtIndex:2] doubleValue] / CGRectGetWidth(pdf.linkRect);
        return CGRectMake(linkLeft + scale * (CGRectGetMinX(pdf.phoneNumberRect) - CGRectGetMinX(pdf.linkRect)),
            linkTop + scale * (CGRectGetMaxY(pdf.linkRect) - CGRectGetMaxY(pdf.phoneNumberRect)),
            scale * CGRectGetWidth(pdf.phoneNumberRect), scale * CGRectGetHeight(pdf.phoneNumberRect));
    }

    void moveMouse(CGPoint pointInWebView)
    {
        [webView mouseMoveToPoint:[webView convertPoint:pointInWebView toView:nil] withFlags:0];
        [webView waitForPendingMouseEvents];
    }

    CGRect rootViewVisibleRect(int mainFrameScrollOffset = 0)
    {
        if (GetParam().isCrossOriginWithSiteIsolation())
            return CGRectIntersection(NSOffsetRect(iframeContentBox, 0, -mainFrameScrollOffset), [webView bounds]);
        return [webView bounds];
    }

    struct Menu {
        CGRect elementBounds { CGRectNull };
        CGPoint location { CGPointZero };
    };

    std::optional<Menu> clickButton(CGPoint buttonCenter)
    {
        __block bool didShowMenu = false;
        __block Menu menu;
        InstanceMethodSwizzler showContextMenuSwizzler {
            NSClassFromString(@"WKRevealItemPresenter"),
            NSSelectorFromString(@"showContextMenu"),
            imp_implementationWithBlock(^(NSObject *presenter) {
                menu.elementBounds = [checked_objc_cast<NSValue>([presenter valueForKey:@"frameInView"]) rectValue];
                menu.location = [checked_objc_cast<NSValue>([presenter valueForKey:@"menuLocationInView"]) pointValue];
                didShowMenu = true;
            })
        };

        moveMouse(buttonCenter);
        [webView sendClickAtPoint:[webView convertPoint:buttonCenter toView:nil]];
        if (!TestWebKitAPI::Util::runFor(&didShowMenu, 5_s))
            return std::nullopt;
        return menu;
    }

    void showHighlightAndMenu(CGRect phoneNumberRect, CGRect visibleRect)
    {
        auto highlight = dataDetectorHighlightGeometry(phoneNumberRect, visibleRect);
        ASSERT_TRUE(hoverUntilHighlightIsShown(webView.get(), phoneNumberRect, highlight.boundingRect, rectTolerance));

        auto menu = clickButton(highlight.buttonCenter);
        ASSERT_TRUE(menu.has_value());

        EXPECT_TRUE(rectsAreNear(menu->elementBounds, phoneNumberRect, rectTolerance)) << "Expected " << NSStringFromRect(phoneNumberRect).UTF8String << ", got " << NSStringFromRect(menu->elementBounds).UTF8String;
        EXPECT_NEAR(menu->location.x, highlight.buttonCenter.x, 1);
        EXPECT_NEAR(menu->location.y, highlight.buttonCenter.y, 1);
    }

    static std::string testNameGenerator(testing::TestParamInfo<SiteIsolationParams> info)
    {
        return info.param.testName();
    }

    PDFWithPhoneNumber pdf;
    std::unique_ptr<HTTPServer> server;
    RetainPtr<WKWebViewConfiguration> configuration;
    RetainPtr<TestNavigationDelegate> navigationDelegate;
    RetainPtr<TestWKWebView> webView;
};

TEST_P(EmbeddedPDFDataDetection, HighlightAndMenuAreAtThePhoneNumber)
{
    auto phoneNumberRect = loadAndFindPhoneNumber();
    showHighlightAndMenu(phoneNumberRect, rootViewVisibleRect());
}

TEST_P(EmbeddedPDFDataDetection, HighlightAndMenuAccountForMainFrameScroll)
{
    auto phoneNumberRect = loadAndFindPhoneNumber();

    static constexpr int scrollOffset = 40;
    bool scrolled = TestWebKitAPI::Util::waitFor([&] {
        [webView objectByEvaluatingJavaScript:[NSString stringWithFormat:@"window.scrollTo(0, %d)", scrollOffset]];
        return [[webView objectByEvaluatingJavaScript:@"window.scrollY"] intValue] == scrollOffset;
    });
    EXPECT_TRUE(scrolled);
    [webView waitForNextPresentationUpdate];

    phoneNumberRect.origin.y -= scrollOffset;
    showHighlightAndMenu(phoneNumberRect, rootViewVisibleRect(scrollOffset));
}

TEST_P(EmbeddedPDFDataDetection, HighlightAndMenuAreAtThePhoneNumberInNestedFrame)
{
    auto phoneNumberRect = loadAndFindPhoneNumber(PDFFrame::NestedFrame);
    showHighlightAndMenu(phoneNumberRect, rootViewVisibleRect());
}

TEST_P(EmbeddedPDFDataDetection, HighlightButtonStaysInViewWhenFrameIsPartlyOutOfView)
{
    RetainPtr frame { load(@"/main-without-scroll-bars") };
    CGRect phoneNumberRect { findPhoneNumber(frame.get(), iframeContentBox.origin) };
    ASSERT_FALSE(CGRectIsNull(phoneNumberRect));

    CGRect visibleRect { [webView bounds] };
    int offset { static_cast<int>(std::round(CGRectGetMaxX(visibleRect) - 10 - CGRectGetMaxX(phoneNumberRect))) };
    [webView objectByEvaluatingJavaScript:[NSString stringWithFormat:@"document.querySelector('iframe').style.left = '%dpx'", iframeLeft + offset]];
    CGRect contentBox { NSOffsetRect(iframeContentBox, offset, 0) };
    ASSERT_TRUE(waitUntilWindowClipRectWidthIs(webView.get(), frame.get(), static_cast<int>(CGRectGetMaxX(visibleRect) - CGRectGetMinX(contentBox))));
    phoneNumberRect = findPhoneNumber(frame.get(), contentBox.origin);
    ASSERT_FALSE(CGRectIsNull(phoneNumberRect));

    auto highlight { dataDetectorHighlightGeometry(phoneNumberRect, visibleRect) };
    ASSERT_FALSE(rectsAreNear(highlight.boundingRect, dataDetectorHighlightGeometry(phoneNumberRect, contentBox).boundingRect, rectTolerance));
    ASSERT_TRUE(rectsAreNear(highlight.boundingRect, dataDetectorHighlightGeometry(phoneNumberRect, CGRectIntersection(contentBox, visibleRect)).boundingRect, rectTolerance));

    showHighlightAndMenu(phoneNumberRect, visibleRect);
}

INSTANTIATE_TEST_SUITE_P(UnifiedPDF, EmbeddedPDFDataDetection, testing::ValuesIn(siteIsolationParams), &EmbeddedPDFDataDetection::testNameGenerator);

#endif // ENABLE(UNIFIED_PDF_DATA_DETECTION) && ENABLE(REVEAL)

class EmbeddedPDFLookUpAfterPinch : public EmbeddedPDFLookUp {
public:
    String spacerHTML() const override { return "<div style='width:2000px; height:2000px'></div>"_s; }
};

TEST_P(EmbeddedPDFLookUpAfterPinch, LookUpTargetsTheSameWordAfterPinchZoom)
{
    auto linkRect = loadAndFindLinkRect();
    NSPoint pointBeforeZoom = NSMakePoint(NSMidX(linkRect), NSMidY(linkRect));
    auto wordBeforeZoom = lookUpAtPoint(pointBeforeZoom).text;

    // A different word, so a reused selection cannot pass.
    auto otherWord = lookUpAtPoint(NSMakePoint(NSMinX(linkRect) + 3, NSMidY(linkRect))).text;
    EXPECT_FALSE([otherWord isEqualToString:wordBeforeZoom.get()]);

    double pinchedScale = pinchZoom(webView.get(), NSMakePoint(50, 60));
    EXPECT_GT(pinchedScale, 1.3);
    EXPECT_LT(pinchedScale, 2);

    bool iframeReceivedScale = TestWebKitAPI::Util::waitFor([&] {
        RetainPtr iframeScale = dynamic_objc_cast<NSNumber>([webView objectByEvaluatingJavaScript:@"internals.pageScaleFactor()" inFrame:[webView firstChildFrame]]);
        return iframeScale && std::abs([iframeScale doubleValue] - pinchedScale) < 0.01;
    });
    EXPECT_TRUE(iframeReceivedScale);

    // Resizing recomputes the iframe plugin's geometry.
    [webView objectByEvaluatingJavaScript:[NSString stringWithFormat:@"document.querySelector('iframe').style.height = '%dpx'", iframeHeight + 1]];
    bool iframeResized = TestWebKitAPI::Util::waitFor([&] {
        return [[webView objectByEvaluatingJavaScript:@"window.innerHeight" inFrame:[webView firstChildFrame]] intValue] == iframeHeight + 1;
    });
    EXPECT_TRUE(iframeResized);
    [webView waitForNextPresentationUpdate];
    [webView waitForNextPresentationUpdate];

    RetainPtr visualViewport = dynamic_objc_cast<NSArray>([webView objectByEvaluatingJavaScript:@"[visualViewport.pageLeft, visualViewport.pageTop, visualViewport.scale]"]);
    double pageLeft = [[visualViewport objectAtIndex:0] doubleValue];
    double pageTop = [[visualViewport objectAtIndex:1] doubleValue];
    double viewportScale = [[visualViewport objectAtIndex:2] doubleValue];

    NSPoint pointAfterZoom = NSMakePoint((pointBeforeZoom.x - pageLeft) * viewportScale, (pointBeforeZoom.y - pageTop) * viewportScale);
    auto lookUp = lookUpAtPoint(pointAfterZoom);
    EXPECT_TRUE([lookUp.text isEqualToString:wordBeforeZoom.get()]);

    EXPECT_TRUE(NSPointInRect(pointAfterZoom, lookUp.textBoundingRect));
    NSRect zoomedIframeFrame = NSMakeRect((iframeLeft - pageLeft) * viewportScale, (iframeTop - pageTop) * viewportScale, iframeWidth * viewportScale, (iframeHeight + 1) * viewportScale);
    EXPECT_TRUE(NSContainsRect(NSInsetRect(zoomedIframeFrame, -2, -2), lookUp.textBoundingRect));
}

INSTANTIATE_TEST_SUITE_P(UnifiedPDF, EmbeddedPDFLookUpAfterPinch, testing::ValuesIn(pinchZoomParams), &EmbeddedPDFLookUpAfterPinch::testNameGenerator);

using ZoomSetter = void (^)(WKWebView *);

static void testZoomBeyondPluginMaximum(ZoomSetter setZoom)
{
    RetainPtr webView = adoptNS([[TestWKWebView alloc] initWithFrame:NSMakeRect(0, 0, 800, 600) configuration:configurationForWebViewTestingUnifiedPDF().get()]);
    [webView loadData:testPDFData().get() MIMEType:@"application/pdf" characterEncodingName:@"" baseURL:[NSURL URLWithString:@"https://www.apple.com/testPath"]];
    [webView _test_waitForDidFinishNavigation];

    __block bool done = false;
    __block bool webProcessTerminated = false;
    RetainPtr navigationDelegate = adoptNS([[TestNavigationDelegate alloc] init]);
    navigationDelegate.get().webContentProcessDidTerminate = ^(WKWebView *, _WKProcessTerminationReason) {
        webProcessTerminated = true;
        done = true;
    };
    [webView setNavigationDelegate:navigationDelegate.get()];

    setZoom(webView.get());
    [webView _doAfterNextPresentationUpdate:^{
        done = true;
    }];
    TestWebKitAPI::Util::run(&done);

    EXPECT_FALSE(webProcessTerminated);
    EXPECT_DOUBLE_EQ([webView pageZoom], 6);
}

UNIFIED_PDF_TEST(PageZoomBeyondPluginMaximumDoesNotTerminateWebProcess)
{
    testZoomBeyondPluginMaximum(^(WKWebView *webView) {
        webView.pageZoom = 101;
    });
}

UNIFIED_PDF_TEST(TextZoomBeyondPluginMaximumDoesNotTerminateWebProcess)
{
    testZoomBeyondPluginMaximum(^(WKWebView *webView) {
        webView._textZoomFactor = 101;
    });
}

#endif // PLATFORM(MAC)

#if ENABLE(PDF_HUD)

UNIFIED_PDF_TEST(SetPageZoomFactorDoesNotBailIncorrectly)
{
    RetainPtr webView = adoptNS([[TestWKWebView alloc] initWithFrame:NSMakeRect(0, 0, 800, 600) configuration:configurationForWebViewTestingUnifiedPDF(true).get()]);
    [webView loadData:testPDFData().get() MIMEType:@"application/pdf" characterEncodingName:@"" baseURL:[NSURL URLWithString:@"https://www.apple.com/testPath"]];
    [webView _test_waitForDidFinishNavigation];

    double scaleBeforeZooming = [webView _pageZoomFactor];

    EXPECT_EQ([webView _pdfHUDs].count, 1u);
    [[webView _pdfHUDs].anyObject performSelector:NSSelectorFromString(@"_performActionForControl:") withObject:@"plus.magnifyingglass"];
    [webView waitForNextPresentationUpdate];

    double scaleAfterZooming = [webView _pageZoomFactor];
    EXPECT_GT(scaleAfterZooming, scaleBeforeZooming);

    [webView _setPageZoomFactor:1];
    [webView waitForNextPresentationUpdate];

    double scaleAfterResetting = [webView _pageZoomFactor];
    EXPECT_LT(scaleAfterResetting, scaleAfterZooming);
    EXPECT_EQ(scaleAfterResetting, 1.0);
}

UNIFIED_PDF_TEST(PDFHUDMultiplePluginsDoNotInterceptHitTesting)
{
    RetainPtr handler = adoptNS([TestURLSchemeHandler new]);
    [handler setStartURLSchemeTaskHandler:^(WKWebView *, id<WKURLSchemeTask> task) {
        if ([task.request.URL.path isEqualToString:@"/main.html"]) {
            RetainPtr response = adoptNS([[NSURLResponse alloc] initWithURL:task.request.URL MIMEType:@"text/html" expectedContentLength:0 textEncodingName:nil]);
            const char* html = "<embed src='test.pdf' width='300' height='200'><embed src='test.pdf' width='300' height='200'>";
            [task didReceiveResponse:response];
            [task didReceiveData:[NSData dataWithBytes:html length:strlen(html)]];
            [task didFinish];
        } else {
            EXPECT_WK_STREQ(task.request.URL.path, "/test.pdf");
            RetainPtr data = testPDFData();
            RetainPtr response = adoptNS([[NSURLResponse alloc] initWithURL:task.request.URL MIMEType:@"application/pdf" expectedContentLength:[data length] textEncodingName:nil]);
            [task didReceiveResponse:response];
            [task didReceiveData:data];
            [task didFinish];
        }
    }];

    RetainPtr configuration = configurationForWebViewTestingUnifiedPDF(true);
    [configuration setURLSchemeHandler:handler forURLScheme:@"test"];
    RetainPtr webView = adoptNS([[TestWKWebView alloc] initWithFrame:NSMakeRect(0, 0, 800, 600) configuration:configuration]);
    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"test:///main.html"]]];
    [webView _test_waitForDidFinishNavigation];
    [webView waitForNextPresentationUpdate];

    // HUDs for <embed> plugins are created asynchronously after navigation, so wait for both to appear.
    bool hudsReady = TestWebKitAPI::Util::waitFor([webView] {
        [webView waitForNextPresentationUpdate];
        RetainPtr currentHUDs = [[webView _pdfHUDs] allObjects];
        if ([currentHUDs count] < 2)
            return false;
        for (NSView *hud in currentHUDs.get()) {
            RetainPtr bar = [[hud subviews] firstObject];
            if (!bar || NSIsEmptyRect([bar frame]))
                return false;
        }
        return true;
    });
    EXPECT_TRUE(hudsReady);

    RetainPtr huds = [[webView _pdfHUDs] allObjects];

    for (NSView *hud in huds.get()) {
        RetainPtr bar = [[hud subviews] firstObject];
        NSRect barInSuperview = [bar convertRect:[bar bounds] toView:[hud superview]];
        NSPoint barCenter = NSMakePoint(NSMidX(barInSuperview), NSMidY(barInSuperview));

        // The HUD claims a point on its own bar.
        EXPECT_NOT_NULL([hud hitTest:barCenter]);

        // No other HUD intercepts it (the front-most HUD must not swallow siblings' bar clicks).
        for (NSView *otherHUD in huds.get()) {
            if (otherHUD == hud)
                continue;
            EXPECT_NULL([otherHUD hitTest:barCenter]);
        }
    }
}

UNIFIED_PDF_TEST(PDFHUDDoesNotInterceptMouseMovesOutsideControls)
{
    RetainPtr webView = adoptNS([[TestWKWebView alloc] initWithFrame:NSMakeRect(0, 0, 800, 600) configuration:configurationForWebViewTestingUnifiedPDF(true).get() addToWindow:YES]);
    [webView loadData:testPDFData().get() MIMEType:@"application/pdf" characterEncodingName:@"" baseURL:[NSURL URLWithString:@"https://www.apple.com/testPath"]];
    [webView _test_waitForDidFinishNavigation];
    EXPECT_EQ([webView _pdfHUDs].count, 1u);

    [webView objectByEvaluatingJavaScript:@"window.mouseMoveCount = 0; document.addEventListener('mousemove', () => ++window.mouseMoveCount)"];

    // Near the top of the PDF, far from the HUD controls along the bottom edge.
    [webView mouseMoveToPoint:NSMakePoint(400, 500) withFlags:0];
    [webView waitForPendingMouseEvents];

    EXPECT_GT([[webView objectByEvaluatingJavaScript:@"window.mouseMoveCount"] intValue], 0);
}

static void checkFrame(NSRect frame, CGFloat x, CGFloat y, CGFloat width, CGFloat height, std::optional<CGFloat> frameOriginTolerance = { }, std::optional<CGFloat> frameSizeTolerance = { })
{
    if (frameOriginTolerance) {
        auto tolerance = *frameOriginTolerance;
        EXPECT_TRUE(std::abs(frame.origin.x - x) <= tolerance) << "Expected frameOrigin.x to be around " << x << ", got " << frame.origin.x;
        EXPECT_TRUE(std::abs(frame.origin.y - y) <= tolerance) << "Expected frameOrigin.y to be around " << y << ", got " << frame.origin.y;
    } else {
        EXPECT_EQ(frame.origin.x, x);
        EXPECT_EQ(frame.origin.y, y);
    }
    if (frameSizeTolerance) {
        auto tolerance = *frameSizeTolerance;
        EXPECT_TRUE(std::abs(frame.size.width - width) <= tolerance) << "Expected frameSize.width to be around " << width << ", got " << frame.size.width;
        EXPECT_TRUE(std::abs(frame.size.height - height) <= tolerance) << "Expected frameSize.height to be around " << height << ", got " << frame.size.height;
    } else {
        EXPECT_EQ(frame.size.width, width);
        EXPECT_EQ(frame.size.height, height);
    }
}

static void waitForHUDFrame(TestWKWebView *webView, CGFloat x, CGFloat y, CGFloat width, CGFloat height, std::optional<CGFloat> frameOriginTolerance = { }, std::optional<CGFloat> frameSizeTolerance = { })
{
    auto originTolerance = frameOriginTolerance.value_or(0);
    auto sizeTolerance = frameSizeTolerance.value_or(0);
    EXPECT_TRUE(TestWebKitAPI::Util::waitFor([&] {
        [webView waitForNextPresentationUpdate];
        RetainPtr<NSView> hud = [webView _pdfHUDs].anyObject;
        if (!hud)
            return false;
        auto frame = [hud frame];
        bool originMatches = std::abs(frame.origin.x - x) <= originTolerance && std::abs(frame.origin.y - y) <= originTolerance;
        bool sizeMatches = std::abs(frame.size.width - width) <= sizeTolerance && std::abs(frame.size.height - height) <= sizeTolerance;
        return originMatches && sizeMatches;
    }));
    checkFrame([webView _pdfHUDs].anyObject.frame, x, y, width, height, frameOriginTolerance, frameSizeTolerance);
}

UNIFIED_PDF_TEST(PDFHUDMainResourcePDF)
{
    RetainPtr webView = adoptNS([[TestWKWebView alloc] initWithFrame:NSMakeRect(0, 0, 800, 600) configuration:configurationForWebViewTestingUnifiedPDF(true).get()]);
    [webView loadData:testPDFData().get() MIMEType:@"application/pdf" characterEncodingName:@"" baseURL:[NSURL URLWithString:@"https://www.apple.com/testPath"]];
    EXPECT_EQ([webView _pdfHUDs].count, 0u);
    [webView _test_waitForDidFinishNavigation];
    EXPECT_EQ([webView _pdfHUDs].count, 1u);
    checkFrame([webView _pdfHUDs].anyObject.frame, 0, 0, 800, 600);

    RetainPtr delegate = adoptNS([TestUIDelegate new]);
    [webView setUIDelegate:delegate.get()];
    __block bool saveRequestReceived = false;
    [delegate setSaveDataToFile:^(WKWebView *webViewFromDelegate, NSData *data, NSString *suggestedFilename, NSString *mimeType, NSURL *originatingURL) {
        EXPECT_EQ(webView.get(), webViewFromDelegate);
        EXPECT_TRUE([data isEqualToData:testPDFData().get()]);
        EXPECT_WK_STREQ(suggestedFilename, "testPath.pdf");
        EXPECT_WK_STREQ(mimeType, "application/pdf");
        saveRequestReceived = true;
    }];
    [[webView _pdfHUDs].anyObject performSelector:NSSelectorFromString(@"_performActionForControl:") withObject:@"arrow.down.circle"];
    TestWebKitAPI::Util::run(&saveRequestReceived);

    EXPECT_EQ([webView _pdfHUDs].count, 1u);
    [webView _killWebContentProcess];
    while ([webView _pdfHUDs].count)
        TestWebKitAPI::Util::spinRunLoop();
}

UNIFIED_PDF_TEST(PDFHUDMoveIFrame)
{
    RetainPtr handler = adoptNS([TestURLSchemeHandler new]);
    [handler setStartURLSchemeTaskHandler:^(WKWebView *, id<WKURLSchemeTask> task) {
        if ([task.request.URL.path isEqualToString:@"/main.html"]) {
            RetainPtr response = adoptNS([[NSURLResponse alloc] initWithURL:task.request.URL MIMEType:@"text/html" expectedContentLength:0 textEncodingName:nil]);
            const char* html = "<br/><iframe src='test.pdf' id='pdfframe'></iframe>";
            [task didReceiveResponse:response.get()];
            [task didReceiveData:[NSData dataWithBytes:html length:strlen(html)]];
            [task didFinish];
        } else {
            EXPECT_WK_STREQ(task.request.URL.path, "/test.pdf");
            RetainPtr data = testPDFData();
            RetainPtr response = adoptNS([[NSURLResponse alloc] initWithURL:task.request.URL MIMEType:@"application/pdf" expectedContentLength:[data length] textEncodingName:nil]);
            [task didReceiveResponse:response.get()];
            [task didReceiveData:data.get()];
            [task didFinish];
        }
    }];

    RetainPtr configuration = configurationForWebViewTestingUnifiedPDF(true);
    [configuration setURLSchemeHandler:handler.get() forURLScheme:@"test"];
    RetainPtr webView = adoptNS([[TestWKWebView alloc] initWithFrame:NSMakeRect(0, 0, 800, 600) configuration:configuration.get()]);
    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"test:///main.html"]]];
    EXPECT_EQ([webView _pdfHUDs].count, 0u);
    [webView _test_waitForDidFinishNavigation];

    waitForHUDFrame(webView, 10, 28, 300, 150);
    ASSERT_EQ([webView _pdfHUDs].count, 1u);

    [webView evaluateJavaScript:@"pdfframe.width=400" completionHandler:nil];
    waitForHUDFrame(webView, 10, 28, 400, 150);

    [webView evaluateJavaScript:@"var frameReference = pdfframe; document.body.removeChild(pdfframe)" completionHandler:nil];
    EXPECT_TRUE(TestWebKitAPI::Util::waitFor([webView] {
        return ![webView _pdfHUDs].count;
    }));
    [webView evaluateJavaScript:@"document.body.appendChild(frameReference)" completionHandler:nil];
    waitForHUDFrame(webView, 10, 28, 400, 150);
    EXPECT_EQ([webView _pdfHUDs].count, 1u);

    [webView setPageZoom:1.4];
    waitForHUDFrame(webView, 13, 40, 560, 210, 1);
    EXPECT_EQ([webView _pdfHUDs].count, 1u);
}

UNIFIED_PDF_TEST(PDFHUDNestedIFrames)
{
    RetainPtr handler = adoptNS([TestURLSchemeHandler new]);
    [handler setStartURLSchemeTaskHandler:^(WKWebView *, id<WKURLSchemeTask> task) {
        RetainPtr htmlResponse = adoptNS([[NSURLResponse alloc] initWithURL:task.request.URL MIMEType:@"text/html" expectedContentLength:0 textEncodingName:nil]);
        if ([task.request.URL.path isEqualToString:@"/main.html"]) {
            const char* html = "<iframe src='frame.html' id='parentframe'></iframe>";
            [task didReceiveResponse:htmlResponse.get()];
            [task didReceiveData:[NSData dataWithBytes:html length:strlen(html)]];
            [task didFinish];
        } else if ([task.request.URL.path isEqualToString:@"/frame.html"]) {
            const char* html = "<iframe src='test.pdf'></iframe>";
            [task didReceiveResponse:htmlResponse.get()];
            [task didReceiveData:[NSData dataWithBytes:html length:strlen(html)]];
            [task didFinish];
        } else {
            EXPECT_WK_STREQ(task.request.URL.path, "/test.pdf");
            RetainPtr data = testPDFData();
            RetainPtr response = adoptNS([[NSURLResponse alloc] initWithURL:task.request.URL MIMEType:@"application/pdf" expectedContentLength:[data length] textEncodingName:nil]);
            [task didReceiveResponse:response.get()];
            [task didReceiveData:data.get()];
            [task didFinish];
        }
    }];

    RetainPtr configuration = configurationForWebViewTestingUnifiedPDF(true);
    [configuration setURLSchemeHandler:handler.get() forURLScheme:@"test"];
    RetainPtr webView = adoptNS([[TestWKWebView alloc] initWithFrame:NSMakeRect(0, 0, 800, 600) configuration:configuration.get()]);
    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"test:///main.html"]]];
    EXPECT_EQ([webView _pdfHUDs].count, 0u);
    [webView _test_waitForDidFinishNavigation];
    EXPECT_EQ([webView _pdfHUDs].count, 1u);
    checkFrame([webView _pdfHUDs].anyObject.frame, 20, 20, 300, 150);

    [webView evaluateJavaScript:@"document.body.removeChild(parentframe)" completionHandler:nil];
    while ([webView _pdfHUDs].count)
        TestWebKitAPI::Util::spinRunLoop();
}

UNIFIED_PDF_TEST(PDFHUDIFrame3DTransform)
{
    RetainPtr handler = adoptNS([TestURLSchemeHandler new]);
    [handler setStartURLSchemeTaskHandler:^(WKWebView *, id<WKURLSchemeTask> task) {
        RetainPtr htmlResponse = adoptNS([[NSURLResponse alloc] initWithURL:task.request.URL MIMEType:@"text/html" expectedContentLength:0 textEncodingName:nil]);
        if ([task.request.URL.path isEqualToString:@"/main.html"]) {
            const char* html = "<iframe src='test.pdf' height=500 width=500 style='transform:rotateY(235deg);'></iframe>";
            [task didReceiveResponse:htmlResponse.get()];
            [task didReceiveData:[NSData dataWithBytes:html length:strlen(html)]];
            [task didFinish];
        } else {
            EXPECT_WK_STREQ(task.request.URL.path, "/test.pdf");
            RetainPtr data = testPDFData();
            RetainPtr response = adoptNS([[NSURLResponse alloc] initWithURL:task.request.URL MIMEType:@"application/pdf" expectedContentLength:[data length] textEncodingName:nil]);
            [task didReceiveResponse:response.get()];
            [task didReceiveData:data.get()];
            [task didFinish];
        }
    }];

    RetainPtr configuration = configurationForWebViewTestingUnifiedPDF(true);
    [configuration setURLSchemeHandler:handler.get() forURLScheme:@"test"];
    RetainPtr webView = adoptNS([[TestWKWebView alloc] initWithFrame:NSMakeRect(0, 0, 800, 600) configuration:configuration.get()]);
    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"test:///main.html"]]];
    EXPECT_EQ([webView _pdfHUDs].count, 0u);
    [webView _test_waitForDidFinishNavigation];
    EXPECT_EQ([webView _pdfHUDs].count, 1u);
    checkFrame([webView _pdfHUDs].anyObject.frame, 403, 10, 500, 500);
}

UNIFIED_PDF_TEST(PDFHUDMultipleIFrames)
{
    RetainPtr handler = adoptNS([TestURLSchemeHandler new]);
    [handler setStartURLSchemeTaskHandler:^(WKWebView *, id<WKURLSchemeTask> task) {
        RetainPtr htmlResponse = adoptNS([[NSURLResponse alloc] initWithURL:task.request.URL MIMEType:@"text/html" expectedContentLength:0 textEncodingName:nil]);
        if ([task.request.URL.path isEqualToString:@"/main.html"]) {
            const char* html = "<iframe src='test.pdf' height=100 width=150></iframe><iframe src='test.pdf' height=123 width=134></iframe>";
            [task didReceiveResponse:htmlResponse.get()];
            [task didReceiveData:[NSData dataWithBytes:html length:strlen(html)]];
            [task didFinish];
        } else {
            EXPECT_WK_STREQ(task.request.URL.path, "/test.pdf");
            RetainPtr data = testPDFData();
            RetainPtr response = adoptNS([[NSURLResponse alloc] initWithURL:task.request.URL MIMEType:@"application/pdf" expectedContentLength:[data length] textEncodingName:nil]);
            [task didReceiveResponse:response.get()];
            [task didReceiveData:data.get()];
            [task didFinish];
        }
    }];

    RetainPtr configuration = configurationForWebViewTestingUnifiedPDF(true);
    [configuration setURLSchemeHandler:handler.get() forURLScheme:@"test"];
    RetainPtr webView = adoptNS([[TestWKWebView alloc] initWithFrame:NSMakeRect(0, 0, 800, 600) configuration:configuration.get()]);
    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"test:///main.html"]]];
    EXPECT_EQ([webView _pdfHUDs].count, 0u);
    [webView _test_waitForDidFinishNavigation];
    EXPECT_EQ([webView _pdfHUDs].count, 2u);
    bool hadLeftFrame = false;
    bool hadRightFrame = false;
    for (NSView *hud in [webView _pdfHUDs]) {
        if (hud.frame.origin.x == 10) {
            checkFrame(hud.frame, 10, 33, 150, 100);
            hadLeftFrame = true;
        } else {
            checkFrame(hud.frame, 164, 10, 134, 123);
            hadRightFrame = true;
        }
    }
    EXPECT_TRUE(hadLeftFrame);
    EXPECT_TRUE(hadRightFrame);
}

struct EmbeddedPDFHUDSiteIsolationParams {
    PDFEmbedElement embedElement;
    SiteIsolationParams siteIsolationParameters;
};

class EmbeddedPDFHUDSiteIsolation : public testing::TestWithParam<EmbeddedPDFHUDSiteIsolationParams> {
public:
    PDFEmbedElement embedElement() const { return GetParam().embedElement; }

    String embeddedPDFHTML(ASCIILiteral position) const
    {
        auto pdfURL = GetParam().siteIsolationParameters.subframeURL("/test.pdf"_s);
        auto layout = makeString("width='300' height='150' style='position:absolute; "_s, position, "; border:0'"_s);
        switch (embedElement()) {
        case PDFEmbedElement::IFrame:
            return makeString("<iframe "_s, layout, " src='"_s, pdfURL, "'></iframe>"_s);
        case PDFEmbedElement::Embed:
            return makeString("<embed "_s, layout, " src='"_s, pdfURL, "'>"_s);
        case PDFEmbedElement::Object:
            return makeString("<object "_s, layout, " type='application/pdf' data='"_s, pdfURL, "'></object>"_s);
        }
        ASSERT_NOT_REACHED();
        return { };
    }

    String mainHTML() const
    {
        return embeddedPDFHTML("left:10px; top:28px"_s);
    }

    String scrollableMainHTML() const
    {
        // Same embedded PDF, but tall enough that the main frame actually scrolls.
        return makeString(mainHTML(), "<div style='height:2000px'></div>"_s);
    }

    String mainHTMLWithIframe() const
    {
        return makeString("<iframe src='"_s, GetParam().siteIsolationParameters.subframeURL("/frame"_s), "' style='position:absolute; left:10px; top:28px; width:400px; height:300px; border:0'></iframe>"_s);
    }

    String scrollableFrameHTML() const
    {
        return makeString("<body style='margin:0'>"_s, embeddedPDFHTML("left:0; top:100px"_s), "<div style='height:2000px'></div></body>"_s);
    }

    void SetUp() override
    {
        server = makeUnique<HTTPServer>(std::initializer_list<std::pair<String, HTTPResponse>> {
            { "/main"_s, HTTPResponse { { { "Content-Type"_s, "text/html"_s } }, mainHTML() } },
            { "/test.pdf"_s, HTTPResponse { { { "Content-Type"_s, "application/pdf"_s } }, testPDFData() } },
        }, HTTPServer::Protocol::HttpsProxy);

        configuration = server->httpsProxyConfiguration();
        for (_WKFeature *feature in [WKPreferences _features]) {
            if ([feature.key isEqualToString:@"UnifiedPDFEnabled"] || [feature.key isEqualToString:@"PDFPluginHUDEnabled"])
                [[configuration preferences] _setEnabled:YES forFeature:feature];
        }
        GetParam().siteIsolationParameters.applyTo(configuration);

        navigationDelegate = adoptNS([TestNavigationDelegate new]);
        [navigationDelegate allowAnyTLSCertificate];
        webView = adoptNS([[TestWKWebView alloc] initWithFrame:NSMakeRect(0, 0, 800, 600) configuration:configuration addToWindow:YES]);
        [[webView window] makeKeyAndOrderFront:nil];
        [[webView window] orderFrontRegardless];
        [webView setNavigationDelegate:navigationDelegate];
    }

    void loadAndWaitForHUDFrame(CGFloat x, CGFloat y, CGFloat width, CGFloat height)
    {
        [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/main"]]];
        [navigationDelegate waitForDidFinishNavigation];
        waitForHUDFrame(webView, x, y, width, height);
    }

    static std::string testNameGenerator(testing::TestParamInfo<EmbeddedPDFHUDSiteIsolationParams> info)
    {
        return testName(info.param.embedElement) + "_" + info.param.siteIsolationParameters.testName();
    }

    std::unique_ptr<HTTPServer> server;
    RetainPtr<WKWebViewConfiguration> configuration;
    RetainPtr<TestNavigationDelegate> navigationDelegate;
    RetainPtr<TestWKWebView> webView;
};

TEST_P(EmbeddedPDFHUDSiteIsolation, HUDMatchesOffset)
{
    loadAndWaitForHUDFrame(10, 28, 300, 150);
}

TEST_P(EmbeddedPDFHUDSiteIsolation, HUDTracksMainFrameScroll)
{
    server->setResponse("/main"_s, HTTPResponse { { { "Content-Type"_s, "text/html"_s } }, scrollableMainHTML() });

    loadAndWaitForHUDFrame(10, 28, 300, 150);

    bool scrolled = TestWebKitAPI::Util::waitFor([this] {
        [webView objectByEvaluatingJavaScript:@"window.scrollTo(0, 20)"];
        return [[webView objectByEvaluatingJavaScript:@"window.scrollY"] integerValue] == 20;
    });
    EXPECT_TRUE(scrolled);

    waitForHUDFrame(webView, 10, 8, 300, 150, 1);
}

TEST_P(EmbeddedPDFHUDSiteIsolation, HUDTracksScrolledIframe)
{
    server->setResponse("/main"_s, HTTPResponse { { { "Content-Type"_s, "text/html"_s } }, mainHTMLWithIframe() });
    server->addResponse("/frame"_s, HTTPResponse { { { "Content-Type"_s, "text/html"_s } }, scrollableFrameHTML() });

    loadAndWaitForHUDFrame(10, 128, 300, 150);

    bool scrolled = TestWebKitAPI::Util::waitFor([this] {
        RetainPtr frame = [webView firstChildFrame];
        [webView objectByEvaluatingJavaScript:@"window.scrollTo(0, 50)" inFrame:frame.get()];
        return [[webView objectByEvaluatingJavaScript:@"window.scrollY" inFrame:frame.get()] integerValue] == 50;
    });
    EXPECT_TRUE(scrolled);

    waitForHUDFrame(webView, 10, 78, 300, 150, 1);
}

INSTANTIATE_TEST_SUITE_P(UnifiedPDF, EmbeddedPDFHUDSiteIsolation, testing::ValuesIn(withEachPDFEmbedElement<EmbeddedPDFHUDSiteIsolationParams>()), &EmbeddedPDFHUDSiteIsolation::testNameGenerator);

#if PLATFORM(MAC)

class EmbeddedPDFHUDAfterPinch : public EmbeddedPDFHUDSiteIsolation {
public:
    String zoomMainHTML() const { return makeString(mainHTML(), "<div style='width:2000px; height:2000px'></div>"_s); }
};

TEST_P(EmbeddedPDFHUDAfterPinch, HUDScalesWithPinchZoom)
{
    server->setResponse("/main"_s, HTTPResponse { { { "Content-Type"_s, "text/html"_s } }, zoomMainHTML() });

    loadAndWaitForHUDFrame(10, 28, 300, 150);

    double scale = pinchZoom(webView.get(), NSMakePoint(0.5, 0.5));
    EXPECT_GT(scale, 1.3);
    EXPECT_LT(scale, 2);
    EXPECT_EQ([[webView objectByEvaluatingJavaScript:@"window.scrollX"] intValue], 0);
    EXPECT_EQ([[webView objectByEvaluatingJavaScript:@"window.scrollY"] intValue], 0);

    static constexpr CGFloat tolerance = 2;
    waitForHUDFrame(webView, 10 * scale, 28 * scale, 300 * scale, 150 * scale, tolerance, tolerance);
}

INSTANTIATE_TEST_SUITE_P(UnifiedPDF, EmbeddedPDFHUDAfterPinch, testing::ValuesIn(withEachPDFEmbedElement<EmbeddedPDFHUDSiteIsolationParams>(pinchZoomParams)), &EmbeddedPDFHUDAfterPinch::testNameGenerator);

#endif // PLATFORM(MAC)

UNIFIED_PDF_TEST(PDFHUDLoadPDFTypeWithPluginsBlocked)
{
    RetainPtr configuration = configurationForWebViewTestingUnifiedPDF(true);
    [configuration _setOverrideContentSecurityPolicy:@"object-src 'none'"];
    RetainPtr webView = adoptNS([[TestWKWebView alloc] initWithFrame:NSMakeRect(0, 0, 800, 600) configuration:configuration.get()]);
    [webView loadData:testPDFData().get() MIMEType:@"application/pdf" characterEncodingName:@"" baseURL:[NSURL URLWithString:@"https://www.apple.com/testPath"]];
    EXPECT_EQ([webView _pdfHUDs].count, 0u);
    [webView _test_waitForDidFinishNavigation];
    EXPECT_EQ([webView _pdfHUDs].count, 1u);
    checkFrame([webView _pdfHUDs].anyObject.frame, 0, 0, 800, 600);
}

#endif // ENABLE(PDF_HUD)

#if PLATFORM(IOS_FAMILY)

struct EmbeddedPDFSelectionAfterZoomParams {
    PDFEmbedElement embedElement;
    SiteIsolationParams siteIsolationParameters;
};

static std::vector<EmbeddedPDFSelectionAfterZoomParams> selectionAfterZoomParams()
{
    std::vector<EmbeddedPDFSelectionAfterZoomParams> params;
    for (auto embedElement : { PDFEmbedElement::Embed, PDFEmbedElement::Object }) {
        for (bool siteIsolationEnabled : { false, true })
            params.push_back({ embedElement, { .crossOrigin = true, .siteIsolationEnabled = siteIsolationEnabled, .sharedProcessEnabled = false } });
    }
    return params;
}

class EmbeddedPDFSelectionAfterZoom : public testing::TestWithParam<EmbeddedPDFSelectionAfterZoomParams> {
public:
    static constexpr int pdfLeft = 100;
    static constexpr int pdfTop = 120;

    String mainHTML() const
    {
        auto pdfURL = GetParam().siteIsolationParameters.subframeURL("/test.pdf"_s);
        auto layout = makeString("id='pdf' style='position:absolute; left:"_s, pdfLeft, "px; top:"_s, pdfTop, "px; width:400px; height:300px; border:0'"_s);
        auto plugin = GetParam().embedElement == PDFEmbedElement::Object
            ? makeString("<object "_s, layout, " type='application/pdf' data='"_s, pdfURL, "'></object>"_s)
            : makeString("<embed "_s, layout, " src='"_s, pdfURL, "'>"_s);
        return makeString("<meta name='viewport' content='width=device-width, initial-scale=1, maximum-scale=5'><body style='margin:0'>"_s, plugin, "<div style='width:2000px; height:2000px'></div>"_s);
    }

    void SetUp() override
    {
        server = makeUnique<HTTPServer>(std::initializer_list<std::pair<String, HTTPResponse>> {
            { "/main"_s, HTTPResponse { { { "Content-Type"_s, "text/html"_s } }, mainHTML() } },
            { "/test.pdf"_s, HTTPResponse { { { "Content-Type"_s, "application/pdf"_s } }, testPDFDataWithLink() } },
        }, HTTPServer::Protocol::HttpsProxy);

        configuration = configurationForWebViewTestingUnifiedPDF();
        [configuration setWebsiteDataStore:[server->httpsProxyConfiguration() websiteDataStore]];
        GetParam().siteIsolationParameters.applyTo(configuration.get());

        navigationDelegate = adoptNS([TestNavigationDelegate new]);
        [navigationDelegate allowAnyTLSCertificate];
        webView = adoptNS([[TestWKWebView alloc] initWithFrame:CGRectMake(0, 0, 800, 600) configuration:configuration.get() addToWindow:YES]);
        [webView setNavigationDelegate:navigationDelegate.get()];
    }

    static std::string testNameGenerator(testing::TestParamInfo<EmbeddedPDFSelectionAfterZoomParams> info)
    {
        return testName(info.param.embedElement) + "_" + info.param.siteIsolationParameters.testName();
    }

    std::unique_ptr<HTTPServer> server;
    RetainPtr<WKWebViewConfiguration> configuration;
    RetainPtr<TestNavigationDelegate> navigationDelegate;
    RetainPtr<TestWKWebView> webView;
};

TEST_P(EmbeddedPDFSelectionAfterZoom, SelectionTargetsTheSameWordAfterZoom)
{
    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/main"]]];
    [navigationDelegate waitForDidFinishNavigation];
    [webView becomeFirstResponder];

    RetainPtr<NSArray> linkRect;
    bool foundAnnotation = TestWebKitAPI::Util::waitFor([&] {
        linkRect = dynamic_objc_cast<NSArray>([webView objectByEvaluatingJavaScript:@"(() => {"
            "  const plugin = document.getElementById('pdf');"
            "  const rects = internals.pdfAnnotationRectsForTesting(plugin);"
            "  if (!rects || !rects.length) return null;"
            "  const box = plugin.getBoundingClientRect();"
            "  return [box.x + rects[0].x, box.y + rects[0].y, rects[0].width, rects[0].height];"
            "})()"]);
        return !!linkRect;
    });
    ASSERT_TRUE(foundAnnotation);

    double linkX = [[linkRect objectAtIndex:0] doubleValue];
    double linkY = [[linkRect objectAtIndex:1] doubleValue];
    double linkWidth = [[linkRect objectAtIndex:2] doubleValue];
    double linkHeight = [[linkRect objectAtIndex:3] doubleValue];
    CGPoint wordPoint = CGPointMake(linkX + linkWidth / 2, linkY + linkHeight / 2);
    CGPoint otherWordPoint = CGPointMake(linkX + 3, linkY + linkHeight / 2);

    auto selectAndWaitUntil = [&](CGPoint point, auto&& isExpected) {
        [webView selectTextInGranularity:UITextGranularityWord atPoint:point];
        return TestWebKitAPI::Util::waitFor([&] {
            return isExpected(RetainPtr<NSString> { [[webView textInputContentView] selectedText] }.get());
        });
    };

    RetainPtr<NSString> word;
    EXPECT_TRUE(selectAndWaitUntil(wordPoint, [&](NSString *text) {
        word = text;
        return text.length > 0;
    }));

    // A different word, so an ignored selection cannot pass.
    EXPECT_TRUE(selectAndWaitUntil(otherWordPoint, [&](NSString *text) {
        return text.length > 0 && ![text isEqualToString:word.get()];
    }));

    [webView setZoomScaleSimulatingUserTriggeredZoom:2];
    [webView waitForNextVisibleContentRectUpdate];

    double zoomScale = [[webView scrollView] zoomScale];
    EXPECT_GT(zoomScale, 1.5);

    bool pageScaleUpdated = TestWebKitAPI::Util::waitFor([&] {
        RetainPtr pageScale = dynamic_objc_cast<NSNumber>([webView objectByEvaluatingJavaScript:@"internals.pageScaleFactor()"]);
        return pageScale && std::abs([pageScale doubleValue] - zoomScale) < 0.01;
    });
    EXPECT_TRUE(pageScaleUpdated);

    EXPECT_TRUE(selectAndWaitUntil(wordPoint, [&](NSString *text) {
        return [text isEqualToString:word.get()];
    }));
}

INSTANTIATE_TEST_SUITE_P(UnifiedPDF, EmbeddedPDFSelectionAfterZoom, testing::ValuesIn(selectionAfterZoomParams()), &EmbeddedPDFSelectionAfterZoom::testNameGenerator);

#endif // PLATFORM(IOS_FAMILY)

UNIFIED_PDF_TEST(SnapshotsPaintPageContent)
{
    RetainPtr webView = adoptNS([[TestWKWebView alloc] initWithFrame:CGRectMake(0, 0, 600, 600) configuration:configurationForWebViewTestingUnifiedPDF().get() addToWindow:YES]);

    [webView synchronouslyLoadHTMLString:@"<embed src='multiple-pages.pdf' width='600' height='600'>"];
    [webView waitForNextPresentationUpdate];

    RetainPtr snapshotConfiguration = adoptNS([[WKSnapshotConfiguration alloc] init]);
    [snapshotConfiguration setRect:NSMakeRect(100, 100, 100, 100)];

    bool foundNonWhitePixel = false;

    Util::waitFor([&] {
        __block bool snapshotDone = false;
        __block bool foundNonWhitePixelInSnapshot = false;

        [webView takeSnapshotWithConfiguration:snapshotConfiguration.get() completionHandler:^(Util::PlatformImage *snapshotImage, NSError *error) {
            if (error) {
                snapshotDone = true;
                return;
            }

            RetainPtr cgImage = Util::convertToCGImage(snapshotImage);
            CGImagePixelReader reader { cgImage.get() };

            for (unsigned x = 0; x < reader.width() && !foundNonWhitePixelInSnapshot; x++) {
                for (unsigned y = 0; y < reader.height(); y++) {
                    if (reader.at(x, y) != WebCore::Color::white) {
                        foundNonWhitePixelInSnapshot = true;
                        break;
                    }
                }
            }

            snapshotDone = true;
        }];

        Util::run(&snapshotDone);
        foundNonWhitePixel = foundNonWhitePixel | foundNonWhitePixelInSnapshot;
        return foundNonWhitePixel;
    });

    EXPECT_TRUE(foundNonWhitePixel);
}

#if PLATFORM(IOS) || PLATFORM(VISION)

UNIFIED_PDF_TEST(StablePresentationUpdateCallback)
{
    RetainPtr webView = adoptNS([[TestWKWebView alloc] initWithFrame:NSMakeRect(0, 0, 800, 600) configuration:TestWebKitAPI::configurationForWebViewTestingUnifiedPDF().get()]);

    RetainPtr request = [NSURLRequest requestWithURL:[NSBundle.test_resourcesBundle URLForResource:@"test" withExtension:@"pdf"]];
    [webView loadRequest:request.get()];
    [webView _test_waitForDidFinishNavigation];

    __block bool finished;
    [webView _doAfterNextStablePresentationUpdate:^{
        finished = true;
    }];

    TestWebKitAPI::Util::run(&finished);
}

#endif

UNIFIED_PDF_TEST(PasswordFormShouldDismissAfterNavigation)
{
    RetainPtr webView = adoptNS([[TestWKWebView alloc] initWithFrame:CGRectMake(0, 0, 600, 600) configuration:configurationForWebViewTestingUnifiedPDF().get() addToWindow:YES]);

    [webView synchronouslyLoadRequest:[NSURLRequest requestWithURL:[NSBundle.test_resourcesBundle URLForResource:@"notEncrypted" withExtension:@"pdf"]]];
    auto colorsBefore = [webView sampleColorsWithInterval:2];

    RetainPtr request = [NSURLRequest requestWithURL:[NSBundle.test_resourcesBundle URLForResource:@"encrypted" withExtension:@"pdf"]];
    [webView synchronouslyLoadRequest:request.get()];

    [webView synchronouslyGoBack];
    [webView synchronouslyGoForward];
    // FIXME: Perform the document unlock after detecting the plugin element, either through MutationObserver scripting or some TestWKWebView hook.
    Util::runFor(50_ms);

    [webView objectByEvaluatingJavaScript:@"internals.unlockPDFDocumentForTesting(document.querySelector('embed'), 'test')"];
    auto colorsAfter = [webView sampleColorsWithInterval:2];

    EXPECT_EQ(colorsBefore, colorsAfter);
}

static void runSelectAllAndVerifySelectedTextMatches(NSString *expected, void (^loadContent)(TestWKWebView *webView))
{
    RetainPtr webView = adoptNS([[TestWKWebView alloc] initWithFrame:CGRectMake(0, 0, 800, 600) configuration:configurationForWebViewTestingUnifiedPDF().get()]);
    loadContent(webView.get());
    [webView waitForNextPresentationUpdate];

#if PLATFORM(IOS_FAMILY)
    [webView selectTextInGranularity:UITextGranularityDocument atPoint:CGPointMake(100, 100)];
    [webView waitForNextPresentationUpdate];

    RetainPtr selectedText = [[webView textInputContentView] selectedText];
#else
    [[NSPasteboard generalPasteboard] clearContents];

    [[webView window] makeFirstResponder:webView.get()];
    [[webView window] makeKeyAndOrderFront:nil];
    [[webView window] orderFrontRegardless];

    [webView sendClickAtPoint:NSMakePoint(100, 100)];
    [webView selectAll:nil];
    [webView waitForNextPresentationUpdate];
    [webView copy:nil];
    [webView waitForNextPresentationUpdate];

    RetainPtr selectedText = [[NSPasteboard generalPasteboard] stringForType:NSPasteboardTypeString];
#endif

    EXPECT_WK_STREQ(expected, selectedText.get());
}

UNIFIED_PDF_TEST(SelectAllText)
{
    runSelectAllAndVerifySelectedTextMatches(@"Test PDF Content\n555-555-1234", ^(TestWKWebView *webView) {
        [webView synchronouslyLoadRequest:[NSURLRequest requestWithURL:[NSBundle.test_resourcesBundle URLForResource:@"test" withExtension:@"pdf"]]];
    });
}

#if PLATFORM(MAC)

UNIFIED_PDF_TEST(SelectAllTextInEmbedHostedPDF)
{
    runSelectAllAndVerifySelectedTextMatches(@"Test PDF Content\n555-555-1234", ^(TestWKWebView *webView) {
        [webView synchronouslyLoadHTMLString:@"<embed src='test.pdf' width='600' height='600'>"];
    });
}

UNIFIED_PDF_TEST(SelectAllTextInObjectHostedPDF)
{
    runSelectAllAndVerifySelectedTextMatches(@"Test PDF Content\n555-555-1234", ^(TestWKWebView *webView) {
        [webView synchronouslyLoadHTMLString:@"<object type='application/pdf' data='test.pdf' width='600' height='600'></object>"];
    });
}

UNIFIED_PDF_TEST(TripleClickSelectsLineInPDF)
{
    RetainPtr webView = adoptNS([[TestWKWebView alloc] initWithFrame:CGRectMake(0, 0, 600, 600) configuration:configurationForWebViewTestingUnifiedPDF().get()]);
    [webView synchronouslyLoadRequest:[NSURLRequest requestWithURL:[NSBundle.test_resourcesBundle URLForResource:@"test" withExtension:@"pdf"]]];
    [webView waitForNextPresentationUpdate];

    [[webView window] makeFirstResponder:webView.get()];
    [[webView window] makeKeyAndOrderFront:nil];
    [[webView window] orderFrontRegardless];

    [[NSPasteboard generalPasteboard] clearContents];

    [webView sendClicksAtPoint:NSMakePoint(100, 500) numberOfClicks:3];
    [webView waitForPendingMouseEvents];
    [webView waitForNextPresentationUpdate];
    [webView copy:nil];
    [webView waitForNextPresentationUpdate];

    EXPECT_WK_STREQ("Test PDF Content", [[NSPasteboard generalPasteboard] stringForType:NSPasteboardTypeString]);
}

#endif // PLATFORM(MAC)

#if PLATFORM(IOS_FAMILY)

UNIFIED_PDF_TEST(SpeakSelection)
{
    RetainPtr webView = adoptNS([[TestWKWebView alloc] initWithFrame:CGRectMake(0, 0, 600, 600) configuration:configurationForWebViewTestingUnifiedPDF().get()]);
    [webView synchronouslyLoadRequest:[NSURLRequest requestWithURL:[NSBundle.test_resourcesBundle URLForResource:@"test" withExtension:@"pdf"]]];

    EXPECT_WK_STREQ(@"Test PDF Content\n555-555-1234", [webView textForSpeakSelection]);
}

UNIFIED_PDF_TEST(CopySelectedText)
{
    RetainPtr webView = adoptNS([[TestWKWebView alloc] initWithFrame:CGRectMake(0, 0, 600, 600) configuration:configurationForWebViewTestingUnifiedPDF().get()]);
    [webView synchronouslyLoadRequest:[NSURLRequest requestWithURL:[NSBundle.test_resourcesBundle URLForResource:@"test" withExtension:@"pdf"]]];

    [webView selectTextInGranularity:UITextGranularityWord atPoint:CGPointMake(100, 100)];
    [webView copy:nil];
    [webView waitForNextPresentationUpdate];

    EXPECT_WK_STREQ(@"Test", [[UIPasteboard generalPasteboard] string]);
}

static void doCopyEditActionTest(String resourceName, bool copyAllowed)
{
    RetainPtr webView = adoptNS([[TestWKWebView alloc] initWithFrame:CGRectMake(0, 0, 600, 600) configuration:configurationForWebViewTestingUnifiedPDF()]);
    [webView synchronouslyLoadRequest:[NSURLRequest requestWithURL:[NSBundle.test_resourcesBundle URLForResource:resourceName.createNSString() withExtension:@"pdf"]]];
    [webView waitForNextPresentationUpdate];

    [webView selectTextInGranularity:UITextGranularityDocument atPoint:CGPointMake(100, 100)];
    [webView waitForNextPresentationUpdate];

    EXPECT_EQ([webView canPerformAction:@selector(copy:) withSender:nil], copyAllowed);
}

UNIFIED_PDF_TEST(CopyEditActionOnRegularContent)
{
    doCopyEditActionTest("test"_s, true);
}

UNIFIED_PDF_TEST(CopyEditActionOnDisallowedContent)
{
    doCopyEditActionTest("copying-disabled"_s, false);
}

UNIFIED_PDF_TEST(SelectTextInRotatedPage)
{
    RetainPtr webView = adoptNS([[TestWKWebView alloc] initWithFrame:CGRectMake(0, 0, 600, 600) configuration:configurationForWebViewTestingUnifiedPDF().get()]);
    [webView synchronouslyLoadRequest:[NSURLRequest requestWithURL:[NSBundle.test_resourcesBundle URLForResource:@"test-rotated-cw-90" withExtension:@"pdf"]]];
    [webView becomeFirstResponder];
    [webView waitForNextPresentationUpdate];

    [webView selectTextInGranularity:UITextGranularityWord atPoint:CGPointMake(350, 200)];
    [webView waitForNextPresentationUpdate];

    RetainPtr contentView = [webView textInputContentView];
    RetainPtr selectionRects = [contentView selectionRectsForRange:[contentView selectedTextRange]];
    auto firstSelectionRect = [[selectionRects firstObject] rect];

    EXPECT_EQ(1U, [selectionRects count]);
    EXPECT_GT(firstSelectionRect.size.height, firstSelectionRect.size.width); // Final selection rect should run vertically.
    EXPECT_WK_STREQ("Test", [contentView selectedText]);
}

UNIFIED_PDF_TEST(LookUpSelectedText)
{
    RetainPtr webView = adoptNS([[TestWKWebView alloc] initWithFrame:CGRectMake(0, 0, 600, 600) configuration:configurationForWebViewTestingUnifiedPDF().get()]);
    [webView synchronouslyLoadRequest:[NSURLRequest requestWithURL:[NSBundle.test_resourcesBundle URLForResource:@"test" withExtension:@"pdf"]]];
    [webView selectTextInGranularity:UITextGranularityWord atPoint:CGPointMake(150, 100)];

#if HAVE(UI_WK_DOCUMENT_CONTEXT)
    RetainPtr request = adoptNS([[UIWKDocumentRequest alloc] init]);
    [request setFlags:UIWKDocumentRequestText];

    RetainPtr context = [webView synchronouslyRequestDocumentContext:request.get()];
    EXPECT_WK_STREQ(@"PDF", dynamic_objc_cast<NSString>([context selectedText]));
#endif

    bool done = false;
    RetainPtr<NSString> lookupContext;
    NSRange selectedRangeInLookupContext;

    auto lookupBlock = makeBlockPtr([&](id, NSString *context, NSRange range, CGRect) {
        lookupContext = context;
        selectedRangeInLookupContext = range;
        done = true;
    });

    InstanceMethodSwizzler lookupSwizzler {
#if USE(BROWSERENGINEKIT)
        [BETextInteraction class],
        @selector(showDictionaryForTextInContext:definingTextInRange:fromRect:),
#else
        [UIWKTextInteractionAssistant class],
        @selector(lookup:withRange:fromRect:),
#endif
        imp_implementationWithBlock(lookupBlock.get())
    };

    [webView defineSelection];
    TestWebKitAPI::Util::run(&done);

    EXPECT_WK_STREQ(@"Test PDF Content\n555-555-1234", lookupContext.get());
    EXPECT_EQ(selectedRangeInLookupContext.location, 5U);
    EXPECT_EQ(selectedRangeInLookupContext.length, 3U);
}

UNIFIED_PDF_TEST(PrintPDFUsingPrintInteractionController)
{
    RetainPtr webView = adoptNS([[TestWKWebView alloc] initWithFrame:NSMakeRect(0, 0, 800, 600) configuration:configurationForWebViewTestingUnifiedPDF().get()]);

    RetainPtr request = [NSURLRequest requestWithURL:[NSBundle.test_resourcesBundle URLForResource:@"multiple-pages" withExtension:@"pdf"]];
    [webView synchronouslyLoadRequest:request.get()];
    [webView waitForNextPresentationUpdate];

    RetainPtr printPageRenderer = adoptNS([[UIPrintPageRenderer alloc] init]);
    [printPageRenderer addPrintFormatter:[webView viewPrintFormatter] startingAtPageAtIndex:0];

    RetainPtr printInteractionController = adoptNS([[UIPrintInteractionController alloc] init]);
    [printInteractionController setPrintPageRenderer:printPageRenderer.get()];

    __block bool done = false;
    __block RetainPtr<NSData> pdfData;

    [printInteractionController _setupPrintPanel:nil];
    [printInteractionController _generatePrintPreview:^(NSURL *pdfURL, BOOL shouldRenderOnChosenPaper) {
        dispatch_async(mainDispatchQueueSingleton(), ^{
            pdfData = adoptNS([[NSData alloc] initWithContentsOfURL:pdfURL]);
            [printInteractionController _cleanPrintState];
            done = true;
        });
    }];

    TestWebKitAPI::Util::run(&done);
    EXPECT_NE([pdfData length], 0UL);

    RetainPtr pdf = adoptNS([[TestPDFDocument alloc] initFromData:pdfData.get()]);
    EXPECT_EQ([pdf pageCount], 16);
}

UNIFIED_PDF_TEST(ShouldNotRespectSetViewScale)
{
    RetainPtr webView = adoptNS([[TestWKWebView alloc] initWithFrame:NSMakeRect(0, 0, 800, 600) configuration:configurationForWebViewTestingUnifiedPDF().get()]);

    RetainPtr request = [NSURLRequest requestWithURL:[NSBundle.test_resourcesBundle URLForResource:@"test" withExtension:@"pdf"]];
    [webView synchronouslyLoadRequest:request.get()];
    [webView waitForNextPresentationUpdate];
    auto colorsBefore = [webView sampleColors];

    [webView _setViewScale:1.5];
    [webView waitForNextPresentationUpdate];
    auto colorsAfter = [webView sampleColors];

    EXPECT_EQ(colorsBefore, colorsAfter);
}

UNIFIED_PDF_TEST(KeepScrollPositionAtOriginAfterAnimatedResize)
{
    RetainPtr webView = adoptNS([[TestWKWebView alloc] initWithFrame:CGRectMake(0, 0, 600, 800) configuration:configurationForWebViewTestingUnifiedPDF().get()]);
    RetainPtr request = [NSURLRequest requestWithURL:[NSBundle.test_resourcesBundle URLForResource:@"multiple-pages" withExtension:@"pdf"]];
    [webView synchronouslyLoadRequest:request.get()];
    [webView waitForNextPresentationUpdate];

    [[webView scrollView] setContentOffset:CGPointMake(0, 400)];
    [webView waitForNextVisibleContentRectUpdate];
    [webView waitForNextPresentationUpdate];

    auto contentOffsetAfterResizing = [webView](CGFloat width, CGFloat height) {
        [webView _beginAnimatedResizeWithUpdates:^{
            [webView setFrame:CGRectMake(0, 0, width, height)];
        }];
        [webView _endAnimatedResize];
        [webView waitForNextVisibleContentRectUpdate];
        [webView waitForNextPresentationUpdate];
        return [[webView scrollView] contentOffset];
    };

    auto checkOffsetsAreApproximatelyEqual = [](CGPoint offset, CGPoint otherOffset) {
        static constexpr auto epsilon = 3;

        EXPECT_LT(std::abs(offset.x - otherOffset.x), epsilon);
        EXPECT_LT(std::abs(offset.y - otherOffset.y), epsilon);
    };

    Vector<CGPoint, 4> offsetsAfterResizing;
    offsetsAfterResizing.append(contentOffsetAfterResizing(800, 600));
    offsetsAfterResizing.append(contentOffsetAfterResizing(600, 800));
    offsetsAfterResizing.append(contentOffsetAfterResizing(800, 600));
    offsetsAfterResizing.append(contentOffsetAfterResizing(600, 800));

    checkOffsetsAreApproximatelyEqual(offsetsAfterResizing[0], offsetsAfterResizing[2]);
    checkOffsetsAreApproximatelyEqual(offsetsAfterResizing[1], offsetsAfterResizing[3]);
}

UNIFIED_PDF_TEST(KeepRelativeScrollPositionAfterAnimatedResize)
{
    RetainPtr webView = adoptNS([[TestWKWebView alloc] initWithFrame:CGRectMake(0, 0, 600, 800) configuration:configurationForWebViewTestingUnifiedPDF().get()]);
    RetainPtr request = [NSURLRequest requestWithURL:[NSBundle.test_resourcesBundle URLForResource:@"multiple-pages" withExtension:@"pdf"]];
    [webView synchronouslyLoadRequest:request.get()];
    [webView waitForNextPresentationUpdate];

    [[webView scrollView] setContentOffset:CGPointMake(0, 4000)];
    [webView waitForNextVisibleContentRectUpdate];
    [webView waitForNextPresentationUpdate];

    [webView _beginAnimatedResizeWithUpdates:^{
        [webView setFrame:CGRectMake(0, 0, 400, 800)];
    }];
    [webView _endAnimatedResize];
    [webView waitForNextVisibleContentRectUpdate];
    [webView waitForNextPresentationUpdate];

    EXPECT_EQ([webView scrollView].contentOffset, CGPointMake(0, 2533));
}

UNIFIED_PDF_TEST(KeepRelativeScrollPositionAfterZoomingAndViewportUpdate)
{
    RetainPtr webView = adoptNS([[TestWKWebView alloc] initWithFrame:CGRectMake(0, 0, 600, 800) configuration:configurationForWebViewTestingUnifiedPDF().get()]);

    RetainPtr scrollView = [webView scrollView];

    RetainPtr request = [NSURLRequest requestWithURL:[NSBundle.test_resourcesBundle URLForResource:@"multiple-pages" withExtension:@"pdf"]];
    [webView synchronouslyLoadRequest:request.get()];

    [webView waitForNextVisibleContentRectUpdate];
    [webView waitForNextPresentationUpdate];

    [webView setZoomScaleSimulatingUserTriggeredZoom:3];

    [scrollView setContentOffset:CGPointMake([scrollView contentSize].width - [scrollView frame].size.width, 12000)];
    [webView waitForNextVisibleContentRectUpdate];
    [webView waitForNextPresentationUpdate];

    CGSize originalSize = [webView frame].size;
    CGSize layoutSize = CGSizeMake(originalSize.width - 200, originalSize.height);
    [webView _overrideLayoutParametersWithMinimumLayoutSize:layoutSize minimumUnobscuredSizeOverride:layoutSize maximumUnobscuredSizeOverride:layoutSize];

    [webView waitForNextVisibleContentRectUpdate];
    [webView waitForNextPresentationUpdate];

    // The PDF is hosted in a PluginDocument whose <embed> is an inline replaced
    // element, so the document's scrollable height carries a sub-pixel dependency
    // on the surrounding line box's font-metric descent. Round away that fraction
    // (magnified here by the 3x zoom) so the check stays metric-independent.
    CGPoint contentOffset = [webView scrollView].contentOffset;
    EXPECT_EQ(contentOffset.x, 600);
    EXPECT_EQ(std::lround(contentOffset.y), 8002);
}

UNIFIED_PDF_TEST(ScrollOffsetResetWhenChangingPDF)
{
    RetainPtr webView = adoptNS([[TestWKWebView alloc] initWithFrame:CGRectMake(0, 0, 600, 800) configuration:configurationForWebViewTestingUnifiedPDF().get()]);
    RetainPtr request = [NSURLRequest requestWithURL:[NSBundle.test_resourcesBundle URLForResource:@"multiple-pages" withExtension:@"pdf"]];
    [webView synchronouslyLoadRequest:request.get()];
    [webView waitForNextPresentationUpdate];

    [[webView scrollView] setContentOffset:CGPointMake(0, 4000)];
    [webView waitForNextVisibleContentRectUpdate];
    [webView waitForNextPresentationUpdate];

    request = [NSURLRequest requestWithURL:[NSBundle.test_resourcesBundle URLForResource:@"multiple-pages-colored" withExtension:@"pdf"]];
    [webView synchronouslyLoadRequest:request.get()];

    [webView waitForNextVisibleContentRectUpdate];
    [webView waitForNextPresentationUpdate];

    EXPECT_EQ([webView scrollView].contentOffset, CGPointZero);
}

UNIFIED_PDF_TEST(ScrollOffsetUnchangedWithZeroSizeViewportUpdate)
{
    RetainPtr webView = adoptNS([[TestWKWebView alloc] initWithFrame:CGRectMake(0, 0, 600, 800) configuration:configurationForWebViewTestingUnifiedPDF().get()]);
    RetainPtr request = [NSURLRequest requestWithURL:[NSBundle.test_resourcesBundle URLForResource:@"multiple-pages" withExtension:@"pdf"]];
    [webView synchronouslyLoadRequest:request.get()];
    [webView waitForNextPresentationUpdate];

    auto expectedScrollOffset = CGPointMake(0, 400);
    [[webView scrollView] setContentOffset:expectedScrollOffset];
    [webView waitForNextVisibleContentRectUpdate];
    [webView waitForNextPresentationUpdate];

    EXPECT_EQ([webView scrollView].contentOffset, expectedScrollOffset);

    auto previousLayoutSize = [webView scrollView].bounds.size;
    [webView _overrideLayoutParametersWithMinimumLayoutSize:CGSizeZero minimumUnobscuredSizeOverride:CGSizeZero maximumUnobscuredSizeOverride:CGSizeZero];
    [webView waitForNextVisibleContentRectUpdate];
    [webView waitForNextPresentationUpdate];

    EXPECT_EQ([webView scrollView].contentOffset, expectedScrollOffset);

    [webView _overrideLayoutParametersWithMinimumLayoutSize:previousLayoutSize minimumUnobscuredSizeOverride:previousLayoutSize maximumUnobscuredSizeOverride:previousLayoutSize];
    [webView waitForNextVisibleContentRectUpdate];
    [webView waitForNextPresentationUpdate];

    EXPECT_EQ([webView scrollView].contentOffset, expectedScrollOffset);
}

UNIFIED_PDF_TEST(WebViewResizeShouldNotCrash)
{
    RetainPtr webView = adoptNS([[TestWKWebView alloc] initWithFrame:NSMakeRect(0, 0, 800, 600) configuration:TestWebKitAPI::configurationForWebViewTestingUnifiedPDF().get() addToWindow:YES]);

    NSURLRequest *request = [NSURLRequest requestWithURL:[NSBundle.test_resourcesBundle URLForResource:@"test" withExtension:@"pdf"]];
    [webView loadRequest:request];
    [webView _test_waitForDidFinishNavigation];

    [webView setFrame:NSMakeRect(0, 0, 100, 100)];
    webView = nil;

    __block bool finishedDispatch = false;
    dispatch_async(mainDispatchQueueSingleton(), ^{
        finishedDispatch = true;
    });

    TestWebKitAPI::Util::run(&finishedDispatch);
}

static BOOL sIsBackground;
static BOOL isBackground(id self)
{
    return sIsBackground;
}

UNIFIED_PDF_TEST(WebViewLosesApplicationForegroundNotification)
{
    std::unique_ptr<InstanceMethodSwizzler> isInBackgroundSwizzler = makeUnique<InstanceMethodSwizzler>(NSClassFromString(@"WKApplicationStateTrackingView"), @selector(isBackground), reinterpret_cast<IMP>(isBackground));

    RetainPtr configuration = TestWebKitAPI::configurationForWebViewTestingUnifiedPDF();
    [configuration _setClientNavigationsRunAtForegroundPriority:YES];
    RetainPtr webView = adoptNS([[TestWKWebView alloc] initWithFrame:NSMakeRect(0, 0, 800, 600) configuration:configuration.get() addToWindow:YES]);
    [webView loadData:testPDFData().get() MIMEType:@"application/pdf" characterEncodingName:@"" baseURL:[NSURL URLWithString:@"https://www.apple.com/0"]];
    [webView _test_waitForDidFinishNavigation];

    sIsBackground = YES;
    RetainPtr uiWindow = adoptNS([[UIWindow alloc] initWithFrame:NSMakeRect(0, 0, 800, 600)]);
    [uiWindow addSubview:webView.get()];
    [webView removeFromSuperview];

    [webView loadHTMLString:@"<meta name='viewport' content='width=device-width'><h1>hello world</h1>" baseURL:[NSURL URLWithString:@"https://www.apple.com/1"]];
    [webView _test_waitForDidFinishNavigationWithoutPresentationUpdate];

    sIsBackground = NO;
    [uiWindow addSubview:webView.get()];

    __block bool finished = false;
    // If the bug reproduces, no stable presentation update will ever come,
    // so the test times out here.
    [webView _doAfterNextPresentationUpdate:^{
        finished = true;
    }];

    TestWebKitAPI::Util::run(&finished);
}

#if HAVE(UIFINDINTERACTION)

UNIFIED_PDF_TEST(WebViewFindAction)
{
    RetainPtr webView = adoptNS([[TestWKWebView alloc] initWithFrame:NSMakeRect(0, 0, 800, 600) configuration:TestWebKitAPI::configurationForWebViewTestingUnifiedPDF().get() addToWindow:YES]);

    NSURLRequest *request = [NSURLRequest requestWithURL:[NSBundle.test_resourcesBundle URLForResource:@"test" withExtension:@"pdf"]];
    [webView loadRequest:request];
    [webView _test_waitForDidFinishNavigation];

    EXPECT_FALSE([webView canPerformAction:@selector(find:) withSender:nil]);
    EXPECT_FALSE([webView canPerformAction:@selector(findNext:) withSender:nil]);
    EXPECT_FALSE([webView canPerformAction:@selector(findPrevious:) withSender:nil]);
    EXPECT_FALSE([webView canPerformAction:@selector(findAndReplace:) withSender:nil]);

    [webView setFindInteractionEnabled:YES];

    EXPECT_TRUE([webView canPerformAction:@selector(find:) withSender:nil]);
    EXPECT_TRUE([webView canPerformAction:@selector(findNext:) withSender:nil]);
    EXPECT_TRUE([webView canPerformAction:@selector(findPrevious:) withSender:nil]);
    EXPECT_FALSE([webView canPerformAction:@selector(findAndReplace:) withSender:nil]);
}

#endif

UNIFIED_PDF_TEST(WebViewBackgroundColor)
{
    RetainPtr sRGBColorSpace = adoptCF(CGColorSpaceCreateWithName(kCGColorSpaceSRGB));
    RetainPtr redColor = adoptCF(CGColorCreate(sRGBColorSpace.get(), redColorComponents));

    RetainPtr webView = adoptNS([[TestWKWebView alloc] initWithFrame:NSMakeRect(0, 0, 800, 600) configuration:TestWebKitAPI::configurationForWebViewTestingUnifiedPDF().get() addToWindow:YES]);

    [webView synchronouslyLoadRequest:[NSURLRequest requestWithURL:[NSBundle.test_resourcesBundle URLForResource:@"red" withExtension:@"html"]]];
    EXPECT_TRUE(CGColorEqualToColor([webView scrollView].backgroundColor.CGColor, redColor.get()));

    [webView synchronouslyLoadRequest:[NSURLRequest requestWithURL:[NSBundle.test_resourcesBundle URLForResource:@"test" withExtension:@"pdf"]]];
    EXPECT_FALSE(CGColorEqualToColor([webView scrollView].backgroundColor.CGColor, redColor.get()));

    [webView synchronouslyGoBack];
    EXPECT_TRUE(CGColorEqualToColor([webView scrollView].backgroundColor.CGColor, redColor.get()));
}

UNIFIED_PDF_TEST(ScrollPositionAfterChangeToTwoUpContinuous)
{
    RetainPtr webView = adoptNS([[TestWKWebView alloc] initWithFrame:CGRectMake(0, 0, 1024, 768) configuration:configurationForWebViewTestingUnifiedPDF().get()]);
    RetainPtr request = [NSURLRequest requestWithURL:[NSBundle.test_resourcesBundle URLForResource:@"multiple-pages" withExtension:@"pdf"]];
    [webView synchronouslyLoadRequest:request.get()];
    [webView waitForNextPresentationUpdate];

    EXPECT_EQ([webView scrollView].contentOffset, CGPointZero);

    [webView objectByEvaluatingJavaScript:@"internals.setPDFDisplayModeForTesting(document.querySelector('embed'), 'TwoUpContinuous')"];
    [webView waitForNextPresentationUpdate];

    EXPECT_EQ([webView scrollView].contentOffset, CGPointZero);
}

UNIFIED_PDF_TEST(PluginScrollViewIsNotHorizontallyScrollableForFullFramePDF)
{
    // Use width 391 specifically: for test.pdf (page width 129.6pt, contentWidth 161.6),
    // the layout scale 391/161.6 produces a scaled width of ~391.000031 in float32,
    // which expandedIntSize rounds up to 392 — a 1-pixel mismatch that makes the
    // plugin's UIScrollView horizontally scrollable without the fix.
    RetainPtr webView = adoptNS([[TestWKWebView alloc] initWithFrame:CGRectMake(0, 0, 391, 800) configuration:configurationForWebViewTestingUnifiedPDF().get()]);
    RetainPtr request = [NSURLRequest requestWithURL:[NSBundle.test_resourcesBundle URLForResource:@"test" withExtension:@"pdf"]];
    [webView synchronouslyLoadRequest:request.get()];

    __block bool stable = false;
    [webView _doAfterNextStablePresentationUpdate:^{
        stable = true;
    }];
    TestWebKitAPI::Util::run(&stable);

    RetainPtr childScrollView = dynamic_objc_cast<UIScrollView>([webView wkFirstSubviewWithClass:NSClassFromString(@"WKChildScrollView")]);
    ASSERT_NOT_NULL(childScrollView);

    CGSize contentSize = [childScrollView contentSize];
    CGRect bounds = [childScrollView bounds];
    EXPECT_GT(contentSize.width, 0);
    EXPECT_GT(bounds.size.width, 0);
    EXPECT_LE(contentSize.width, bounds.size.width);
}

#endif // PLATFORM(IOS_FAMILY)

#if HAVE(UIKIT_WITH_MOUSE_SUPPORT)

UNIFIED_PDF_TEST(MouseDidMoveOverPDF)
{
    TestWebKitAPI::Util::instantiateUIApplicationIfNeeded();

    RetainPtr webView = adoptNS([[TestWKWebView alloc] initWithFrame:NSMakeRect(0, 0, 800, 600) configuration:configurationForWebViewTestingUnifiedPDF().get()]);
    RetainPtr delegate = adoptNS([MouseSupportUIDelegate new]);

    __block bool done = false;
    [delegate setMouseDidMoveOverElementHandler:^(_WKHitTestResult *) {
        done = true;
    }];

    RetainPtr request = [NSURLRequest requestWithURL:[NSBundle.test_resourcesBundle URLForResource:@"test" withExtension:@"pdf"]];
    [webView synchronouslyLoadRequest:request.get()];
    [webView setUIDelegate:delegate.get()];

    TestWebKitAPI::MouseEventTestHarness { webView.get() }.mouseMove(50, 50);
    TestWebKitAPI::Util::run(&done);
}

#if ENABLE(IOS_TOUCH_EVENTS)
UNIFIED_PDF_TEST(SelectionClearsOnAnchorLinkTap)
{
    TestWebKitAPI::Util::instantiateUIApplicationIfNeeded();

    RetainPtr webView = adoptNS([[TestWKWebView alloc] initWithFrame:NSMakeRect(0, 0, 800, 600) configuration:configurationForWebViewTestingUnifiedPDF().get()]);
    RetainPtr preferences = adoptNS([[WKWebpagePreferences alloc] init]);
    [preferences _setMouseEventPolicy:_WKWebsiteMouseEventPolicySynthesizeTouchEvents];
    RetainPtr request = [NSURLRequest requestWithURL:[NSBundle.test_resourcesBundle URLForResource:@"anchorLink" withExtension:@"pdf"]];
    [webView synchronouslyLoadRequest:request.get()];
    RetainPtr contentView = [webView textInputContentView];

    [webView selectTextInGranularity:UITextGranularityWord atPoint:CGPointMake(224, 404)];
    [webView waitForNextPresentationUpdate];
    EXPECT_WK_STREQ("Bye", [contentView selectedText]);

    TestWebKitAPI::MouseEventTestHarness testHarness { webView.get() };
    testHarness.mouseMove(224, 50);
    testHarness.mouseDown();
    testHarness.mouseUp();
    [webView waitForPendingMouseEvents];
    [webView waitForNextPresentationUpdate];
    EXPECT_WK_STREQ("", [contentView selectedText]);
}
#endif

#endif

static HTTPServer pdfServerWithSandboxCSPDirective()
{
    RetainPtr pdfURL = [NSBundle.test_resourcesBundle URLForResource:@"test" withExtension:@"pdf"];
    HTTPResponse response { [NSData dataWithContentsOfURL:pdfURL.get()] };
    response.setHeaderField("Content-Security-Policy"_s, "sandbox allow-scripts;"_s);
    return { { { "/"_s, response } } };
}

UNIFIED_PDF_TEST(LoadPDFWithSandboxCSPDirective)
{
    RetainPtr webView = [[TestWKWebView alloc] initWithFrame:NSMakeRect(0, 0, 800, 600) configuration:configurationForWebViewTestingUnifiedPDF().get()];
    HTTPServer server { pdfServerWithSandboxCSPDirective() };

    [webView synchronouslyLoadRequest:[NSURLRequest requestWithURL:[NSBundle.test_resourcesBundle URLForResource:@"test" withExtension:@"pdf"]]];
    auto colorsWithPlainResponse = [webView sampleColors];

    [webView synchronouslyLoadRequest:server.request()];
    auto colorsWithCSPResponse = [webView sampleColors];

    EXPECT_EQ(colorsWithPlainResponse, colorsWithCSPResponse);
}

// FIXME: <https://webkit.org/b/287473> This test should be correct on iOS family, too.
#if PLATFORM(MAC)
UNIFIED_PDF_TEST(RespectsPageFragment)
#else
UNIFIED_PDF_TEST(DISABLED_RespectsPageFragment)
#endif
{
    static constexpr auto fileName = "multiple-pages-colored"_s;
    auto path = makeString('/', fileName, ".pdf"_s);
    auto pathWithFragment = makeString(path, "#page=2"_s);

    RetainPtr pdfURL = [NSBundle.test_resourcesBundle URLForResource:fileName.createNSString().get() withExtension:@"pdf"];
    HTTPResponse response { [NSData dataWithContentsOfURL:pdfURL.get()] };
    HTTPServer server { { { path, response }, { pathWithFragment, response } } };

    RetainPtr webView = adoptNS([[TestWKWebView alloc] initWithFrame:NSMakeRect(0, 0, 800, 600) configuration:configurationForWebViewTestingUnifiedPDF().get()]);

    [webView synchronouslyLoadRequest:[NSURLRequest requestWithURL:pdfURL.get()]];
    auto colorsWithoutFragment = [webView sampleColors];

    [webView synchronouslyLoadRequest:server.request(pathWithFragment)];
    auto colorsWithFragment = [webView sampleColors];

    EXPECT_NE(colorsWithoutFragment, colorsWithFragment);
}

#if PLATFORM(MAC)
UNIFIED_PDF_TEST(RemoteSnapshotPaintsPageContent)
{
    RetainPtr configuration = configurationForWebViewTestingUnifiedPDF();
    for (_WKFeature *feature in [WKPreferences _features]) {
        if ([feature.key isEqualToString:@"RemoteSnapshottingEnabled"]) {
            [[configuration preferences] _setEnabled:YES forFeature:feature];
            break;
        }
    }

    RetainPtr webView = adoptNS([[TestWKWebView alloc] initWithFrame:NSMakeRect(0, 0, 800, 600) configuration:configuration.get()]);
    [webView synchronouslyLoadRequest:[NSURLRequest requestWithURL:[NSBundle.test_resourcesBundle URLForResource:@"multiple-pages-colored" withExtension:@"pdf"]]];

    // The first page of this document is filled with green.
    auto colors = [webView sampleColors];
    bool foundPageContent = colors.containsIf([](auto& color) {
        auto [red, green, blue, alpha] = color.template toColorTypeLossy<WebCore::SRGBA<uint8_t>>().resolved();
        return green > 64 && red < 32 && blue < 32;
    });
    EXPECT_TRUE(foundPageContent);
}
#endif

#if HAVE(UISCROLLVIEW_ALLOWS_KEYBOARD_SCROLLING)

static void checkKeyboardScrollability(TestWKWebView *webView)
{
    auto pressSpacebar = ^(void(^completionHandler)(void)) {
        RetainPtr firstWebEvent = adoptNS([[WebEvent alloc] initWithKeyEventType:WebEventKeyDown timeStamp:CFAbsoluteTimeGetCurrent() characters:@" " charactersIgnoringModifiers:@" " modifiers:0 isRepeating:NO withFlags:0 withInputManagerHint:nil keyCode:0 isTabKey:NO]);

        RetainPtr secondWebEvent = adoptNS([[WebEvent alloc] initWithKeyEventType:WebEventKeyUp timeStamp:CFAbsoluteTimeGetCurrent() characters:@" " charactersIgnoringModifiers:@" " modifiers:0 isRepeating:NO withFlags:0 withInputManagerHint:nil keyCode:0 isTabKey:NO]);

        [webView handleKeyEvent:firstWebEvent.get() completion:^(WebEvent *theEvent, BOOL wasHandled) {
            dispatch_after(dispatch_time(DISPATCH_TIME_NOW, (int64_t)(0.1 * NSEC_PER_SEC)), mainDispatchQueueSingleton(), ^{
                [webView handleKeyEvent:secondWebEvent.get() completion:^(WebEvent *theEvent, BOOL wasHandled) {
                    completionHandler();
                }];
            });
        }];
    };

    NSInteger scrollY = [[webView stringByEvaluatingJavaScript:@"window.scrollY"] integerValue];
    EXPECT_EQ(scrollY, 0);

    __block bool doneWaiting = false;

    pressSpacebar(^{
        NSInteger scrollY = [[webView stringByEvaluatingJavaScript:@"window.scrollY"] integerValue];
        EXPECT_GT(scrollY, 0);
        doneWaiting = true;
    });

    TestWebKitAPI::Util::run(&doneWaiting);
}

UNIFIED_PDF_TEST(MainFramePDFIsKeyboardScrollable)
{
    RetainPtr webView = adoptNS([[TestWKWebView alloc] initWithFrame:CGRectMake(0, 0, 600, 800) configuration:configurationForWebViewTestingUnifiedPDF().get()]);
    RetainPtr request = [NSURLRequest requestWithURL:[NSBundle.test_resourcesBundle URLForResource:@"multiple-pages" withExtension:@"pdf"]];
    [webView synchronouslyLoadRequest:request.get()];
    [webView waitForNextPresentationUpdate];

    checkKeyboardScrollability(webView.get());
}

#if ENABLE(IOS_TOUCH_EVENTS)

UNIFIED_PDF_TEST(MainFramePDFIsKeyboardScrollableAfterTap)
{
    TestWebKitAPI::Util::instantiateUIApplicationIfNeeded();

    RetainPtr webView = adoptNS([[TestWKWebView alloc] initWithFrame:NSMakeRect(0, 0, 800, 600) configuration:configurationForWebViewTestingUnifiedPDF().get()]);
    RetainPtr preferences = adoptNS([[WKWebpagePreferences alloc] init]);
    [preferences _setMouseEventPolicy:_WKWebsiteMouseEventPolicySynthesizeTouchEvents];
    RetainPtr request = [NSURLRequest requestWithURL:[NSBundle.test_resourcesBundle URLForResource:@"multiple-pages" withExtension:@"pdf"]];
    [webView synchronouslyLoadRequest:request.get()];

    TestWebKitAPI::MouseEventTestHarness testHarness { webView.get() };
    testHarness.mouseMove(30, 30);
    testHarness.mouseDown();
    testHarness.mouseUp();
    [webView waitForPendingMouseEvents];
    [webView waitForNextPresentationUpdate];

    checkKeyboardScrollability(webView.get());
}

#endif

#endif

UNIFIED_PDF_TEST(WebViewIsDisplayingPDF)
{
    RetainPtr webView = adoptNS([[TestWKWebView alloc] initWithFrame:NSMakeRect(0, 0, 800, 600) configuration:configurationForWebViewTestingUnifiedPDF().get() addToWindow:YES]);

    [webView loadData:testPDFData().get() MIMEType:@"application/pdf" characterEncodingName:@"" baseURL:[NSURL URLWithString:@"https://www.apple.com/testPath"]];
    [webView _test_waitForDidFinishNavigation];
    EXPECT_TRUE([webView _isDisplayingPDF]);

    [webView loadHTMLString:@"<meta name='viewport' content='width=device-width'><h1>hello world</h1>" baseURL:[NSURL URLWithString:@"https://www.apple.com/1"]];
    [webView _test_waitForDidFinishNavigationWithoutPresentationUpdate];
    EXPECT_FALSE([webView _isDisplayingPDF]);
}

#if HAVE(LIQUID_GLASS)
UNIFIED_PDF_TEST(BackgroundAdaptsToColorScheme)
{
    RetainPtr webView = adoptNS([[TestWKWebView alloc] initWithFrame:NSMakeRect(0, 0, 800, 600) configuration:configurationForWebViewTestingUnifiedPDF().get() addToWindow:YES]);
    [webView forceLightMode];

    [webView synchronouslyLoadRequest:[NSURLRequest requestWithURL:[NSBundle.test_resourcesBundle URLForResource:@"test" withExtension:@"pdf"]]];
    [webView waitForNextPresentationUpdate];

    RetainPtr pluginRootLayer = [webView firstLayerWithNameContaining:@"UnifiedPDFPlugin root"];
    RetainPtr initialBackgroundColor = [pluginRootLayer backgroundColor];

    [webView forceDarkMode];
    [webView waitForNextPresentationUpdate];

    RetainPtr backgroundColorAferAppearanceChange = [pluginRootLayer backgroundColor];
    EXPECT_FALSE(CGColorEqualToColor(backgroundColorAferAppearanceChange.get(), initialBackgroundColor.get()));

    [webView forceLightMode];
    [webView waitForNextPresentationUpdate];

    RetainPtr finalBackgroundColor = [pluginRootLayer backgroundColor];
    EXPECT_FALSE(CGColorEqualToColor(finalBackgroundColor.get(), backgroundColorAferAppearanceChange.get()));
    EXPECT_TRUE(CGColorEqualToColor(finalBackgroundColor.get(), initialBackgroundColor.get()));
}

UNIFIED_PDF_TEST(BackgroundDoesNotAdaptToColorSchemeOnEmbeddedDocuments)
{
    RetainPtr webView = adoptNS([[TestWKWebView alloc] initWithFrame:CGRectMake(0, 0, 600, 600) configuration:configurationForWebViewTestingUnifiedPDF().get()]);
    [webView forceLightMode];

    [webView synchronouslyLoadHTMLString:@"<embed src='test.pdf' width='600' height='600'>"];
    [webView waitForNextPresentationUpdate];

    RetainPtr pluginRootLayer = [webView firstLayerWithNameContaining:@"UnifiedPDFPlugin root"];
    RetainPtr initialBackgroundColor = [pluginRootLayer backgroundColor];

    [webView forceDarkMode];
    [webView waitForNextPresentationUpdate];

    RetainPtr backgroundColorAferAppearanceChange = [pluginRootLayer backgroundColor];
    EXPECT_TRUE(CGColorEqualToColor(backgroundColorAferAppearanceChange.get(), initialBackgroundColor.get()));

    [webView forceLightMode];
    [webView waitForNextPresentationUpdate];

    RetainPtr finalBackgroundColor = [pluginRootLayer backgroundColor];
    EXPECT_TRUE(CGColorEqualToColor(finalBackgroundColor.get(), backgroundColorAferAppearanceChange.get()));
    EXPECT_TRUE(CGColorEqualToColor(finalBackgroundColor.get(), initialBackgroundColor.get()));
}
#endif

static RetainPtr<NSString> pluginScrollingNodeSubstring(NSString *tree)
{
    NSRange range = [tree rangeOfString:@"(Plugin scrolling node"];
    if (range.location == NSNotFound)
        return @"";
    return [tree substringFromIndex:range.location];
}

UNIFIED_PDF_TEST(MainFramePDFScrollbarAdaptsToDarkMode)
{
    RetainPtr webView = adoptNS([[TestWKWebView alloc] initWithFrame:CGRectMake(0, 0, 600, 600) configuration:configurationForWebViewTestingUnifiedPDF().get()]);
    [webView synchronouslyLoadRequest:[NSURLRequest requestWithURL:[NSBundle.test_resourcesBundle URLForResource:@"multiple-pages" withExtension:@"pdf"]]];
    [webView waitForNextPresentationUpdate];

    [webView forceLightMode];
    [webView waitForNextPresentationUpdate];

    RetainPtr lightModeTree = pluginScrollingNodeSubstring([webView stringByEvaluatingJavaScript:@"internals.scrollingStateTreeAsText()"]);
    EXPECT_FALSE([lightModeTree containsString:@"uses dark appearance for scrollbars"]);

    [webView forceDarkMode];
    [webView waitForNextPresentationUpdate];

    RetainPtr darkModeTree = pluginScrollingNodeSubstring([webView stringByEvaluatingJavaScript:@"internals.scrollingStateTreeAsText()"]);
    EXPECT_TRUE([darkModeTree containsString:@"uses dark appearance for scrollbars"]);
}

UNIFIED_PDF_TEST(EmbeddedPDFScrollbarDoesNotAdaptToDarkMode)
{
    RetainPtr webView = adoptNS([[TestWKWebView alloc] initWithFrame:CGRectMake(0, 0, 600, 600) configuration:configurationForWebViewTestingUnifiedPDF().get()]);
    [webView synchronouslyLoadHTMLString:@"<embed src='multiple-pages.pdf' width='600' height='600'>"];
    [webView waitForNextPresentationUpdate];

    [webView forceDarkMode];
    [webView waitForNextPresentationUpdate];

    RetainPtr pluginNode = pluginScrollingNodeSubstring([webView stringByEvaluatingJavaScript:@"internals.scrollingStateTreeAsText()"]);
    EXPECT_FALSE([pluginNode containsString:@"uses dark appearance for scrollbars"]);
}

UNIFIED_PDF_TEST(BackgroundColorAdaptsToAppearance)
{
    RetainPtr webView = adoptNS([[TestWKWebView alloc] initWithFrame:CGRectMake(0, 0, 600, 600) configuration:configurationForWebViewTestingUnifiedPDF().get() addToWindow:YES]);
    [webView synchronouslyLoadRequest:[NSURLRequest requestWithURL:[NSBundle.test_resourcesBundle URLForResource:@"test" withExtension:@"pdf"]]];

    [webView forceLightMode];
    [webView waitForNextPresentationUpdate];

    RetainPtr lightColor = [webView stringByEvaluatingJavaScript:@"document.body.style.backgroundColor"];

    [webView forceDarkMode];
    [webView waitForNextPresentationUpdate];

    RetainPtr darkColor = [webView stringByEvaluatingJavaScript:@"document.body.style.backgroundColor"];

    EXPECT_GT([lightColor length], 0u);
    EXPECT_GT([darkColor length], 0u);
#if HAVE(LIQUID_GLASS)
    EXPECT_WK_STRNE(lightColor.get(), darkColor.get());
#else
    EXPECT_WK_STREQ(lightColor.get(), darkColor.get());
#endif
}

} // namespace TestWebKitAPI

#endif // ENABLE(UNIFIED_PDF)
