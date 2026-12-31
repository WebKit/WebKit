/*
 * Copyright (C) 2022 Apple Inc. All rights reserved.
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
#import "WKPrinting.h"

#import "Helpers/PlatformUtilities.h"
#import "Helpers/Test.h"
#import "Helpers/cocoa/PrintingTestUtilities.h"
#import "Helpers/cocoa/TestCocoa.h"
#import "Helpers/cocoa/TestNavigationDelegate.h"
#import "Helpers/cocoa/TestPDFDocument.h"
#import "Helpers/cocoa/TestWKWebView.h"
#import "Helpers/Utilities.h"
#import <WebKit/WKFrameInfoPrivate.h>
#import <WebKit/WKPreferencesPrivate.h>
#import <WebKit/WKUIDelegate.h>
#import <WebKit/WKUIDelegatePrivate.h>
#import <WebKit/WKWebViewPrivateForTesting.h>
#import <WebKit/WKWebpagePreferences.h>
#import <WebKit/_WKFeature.h>
#import <WebKit/_WKFrameHandle.h>
#import <WebKit/_WKFrameTreeNode.h>
#import <wtf/BlockPtr.h>
#import <wtf/RetainPtr.h>
#import <wtf/darwin/DispatchExtras.h>

typedef void (^CallCompletionBlock)();

@interface PrintWithSimulatedPageComputationUIDelegate : NSObject <WKUIDelegate>

- (void)waitForPagination;

@end

@implementation PrintWithSimulatedPageComputationUIDelegate {
    bool _isDone;
}

- (void)callBlockAsync:(CallCompletionBlock)callCompletionBlock
{
    dispatch_async(mainDispatchQueueSingleton(), ^{
        callCompletionBlock();
    });
}

- (void)_webView:(WKWebView *)webView printFrame:(_WKFrameHandle *)frame pdfFirstPageSize:(CGSize)size completionHandler:(void (^)(void))completionHandler
{
    _isDone = false;
    CallCompletionBlock callCompletionBlock = ^{
        [webView _computePagesForPrinting:frame completionHandler:^{
            _isDone = true;
            completionHandler();
        }];
    };

    // Dispatch the completion handler asynchronously to ensure we don't block IPC in the web process in the unbounded sync IPC case.
    [self callBlockAsync:callCompletionBlock];
}

- (void)waitForPagination
{
    TestWebKitAPI::Util::run(&_isDone);
}

@end

@implementation DeferredPrintUIDelegate {
    RetainPtr<_WKFrameHandle> _frame;
    BlockPtr<void()> _completionHandler;
}

- (void)_webView:(WKWebView *)webView printFrame:(_WKFrameHandle *)frame pdfFirstPageSize:(CGSize)size completionHandler:(void (^)(void))completionHandler
{
    _frame = frame;
    _completionHandler = makeBlockPtr(completionHandler);
}

- (_WKFrameHandle *)waitForPrintFrame
{
    while (!_frame)
        TestWebKitAPI::Util::spinRunLoop();
    return _frame.get();
}

- (void)finishPrinting
{
    std::exchange(_completionHandler, nullptr)();
    _frame = nil;
}

@end

TEST(Printing, PrintWithDelayedCompletion)
{
    RetainPtr configuration = adoptNS([WKWebViewConfiguration new]);
    RetainPtr webView = adoptNS([[TestWKWebView alloc] initWithFrame:NSMakeRect(0, 0, 800, 600) configuration:configuration.get()]);
    RetainPtr delegate = adoptNS([PrintWithSimulatedPageComputationUIDelegate new]);
    [webView setUIDelegate:delegate.get()];

    NSURLRequest *request = [NSURLRequest requestWithURL:[NSBundle.test_resourcesBundle URLForResource:@"simple" withExtension:@"html"]];
    [webView loadRequest:request];
    [webView _test_waitForDidFinishNavigation];

    [webView evaluateJavaScript:@"window.print()" completionHandler:nil];
    [delegate waitForPagination];
}

TEST(Printing, DrawPagesToPDFSynchronously)
{
    RetainPtr webView = adoptNS([[TestWKWebView alloc] initWithFrame:NSMakeRect(0, 0, 800, 600)]);
    [webView synchronouslyLoadHTMLString:@"<body>Hello</body>"];

    RetainPtr data = TestWebKitAPI::drawPagesToPDF(webView.get(), [webView mainFrame].info._handle, 1);
    ASSERT_NOT_NULL(data.get());
    EXPECT_TRUE([data length]);
}

TEST(Printing, DrawPagesToPDFSynchronouslyDuringDOMPrint)
{
    RetainPtr webView = adoptNS([[TestWKWebView alloc] initWithFrame:NSMakeRect(0, 0, 800, 600)]);
    RetainPtr delegate = adoptNS([DeferredPrintUIDelegate new]);
    [webView setUIDelegate:delegate.get()];
    [webView synchronouslyLoadHTMLString:@"<body>Hello</body>"];

    [webView evaluateJavaScript:@"window.print()" completionHandler:nil];
    RetainPtr<_WKFrameHandle> frame = [delegate waitForPrintFrame];

    RetainPtr data = TestWebKitAPI::drawPagesToPDF(webView.get(), frame.get(), 1);
    [delegate finishPrinting];
    ASSERT_NOT_NULL(data.get());
    EXPECT_TRUE([data length]);
}

#if PLATFORM(MAC)
@interface WKPrintPageBordersWebView : TestWKWebView
@end

@implementation WKPrintPageBordersWebView {
    bool _didDrawPageBorder;
}

- (void)drawPageBorderWithSize:(NSSize)borderSize
{
    _didDrawPageBorder = true;
}

- (void)_waitUntilPageBorderDrawn
{
    TestWebKitAPI::Util::run(&_didDrawPageBorder);
}

@end

@interface PrintShowingPrintPanelUIDelegate : NSObject <WKUIDelegate>

@end

@implementation PrintShowingPrintPanelUIDelegate

- (void)_webView:(WKWebView *)webView printFrame:(_WKFrameHandle *)frame pdfFirstPageSize:(CGSize)size completionHandler:(void (^)(void))completionHandler
{
    RetainPtr printInfo = adoptNS([[NSPrintInfo alloc] init]);

    NSPrintOperation *operation = [webView _printOperationWithPrintInfo:printInfo.get() forFrame:frame];

    operation.showsPrintPanel = YES;
    NSPrintPanel *printPanel = operation.printPanel;
    printPanel.options = printPanel.options | NSPrintPanelShowsPaperSize | NSPrintPanelShowsOrientation | NSPrintPanelShowsScaling | NSPrintPanelShowsPreview;

    [operation runOperationModalForWindow:webView.window delegate:nil didRunSelector:nil contextInfo:nil];

    if (completionHandler)
        completionHandler();
}

@end

TEST(Printing, PrintPageBorders)
{
    RetainPtr configuration = adoptNS([WKWebViewConfiguration new]);
    RetainPtr webView = adoptNS([[WKPrintPageBordersWebView alloc] initWithFrame:NSMakeRect(0, 0, 800, 600) configuration:configuration.get()]);
    RetainPtr delegate = adoptNS([PrintShowingPrintPanelUIDelegate new]);
    [webView setUIDelegate:delegate.get()];

    NSURLRequest *request = [NSURLRequest requestWithURL:[NSBundle.test_resourcesBundle URLForResource:@"simple" withExtension:@"html"]];
    [webView loadRequest:request];
    [webView _test_waitForDidFinishNavigation];

    [webView evaluateJavaScript:@"window.print()" completionHandler:nil];
    [webView _waitUntilPageBorderDrawn];
}

static NSRect firstPageInPreview(NSPrintOperation *operation, NSPaperOrientation orientation)
{
    RetainPtr view = [operation view];
    [view endDocument];
    [operation printInfo].orientation = orientation;
    NSRange pageRange { 0, NSIntegerMax };
    EXPECT_TRUE(TestWebKitAPI::Util::waitFor([&] {
        [view knowsPageRange:&pageRange];
        return pageRange.length != NSIntegerMax;
    }));
    NSRect page = [view rectForPage:1];
    return { [view locationOfPrintRect:page], page.size };
}

TEST(Printing, PreviewPageDoesNotDependOnPreviousOrientation)
{
    RetainPtr webView = adoptNS([[TestWKWebView alloc] initWithFrame:NSMakeRect(0, 0, 800, 600)]);
    [webView synchronouslyLoadHTMLString:@"<style>@page { margin: 1in }</style>Hello"];

    RetainPtr printInfo = adoptNS([[NSPrintInfo alloc] init]);
    [printInfo setPaperSize:TestWebKitAPI::usLetterPaperSizeInPoints];
    [printInfo setTopMargin:36];
    [printInfo setBottomMargin:36];
    [printInfo setLeftMargin:18];
    [printInfo setRightMargin:18];
    RetainPtr operation = [webView printOperationWithPrintInfo:printInfo];
    [NSPrintOperation setCurrentOperation:operation];

    auto portraitPage = firstPageInPreview(operation, NSPaperOrientationPortrait);
    firstPageInPreview(operation, NSPaperOrientationLandscape);
    auto portraitPageAfterLandscape = firstPageInPreview(operation, NSPaperOrientationPortrait);
    [NSPrintOperation setCurrentOperation:nil];

    EXPECT_EQ(portraitPage, NSMakeRect(72, 72, 468, 648));
    EXPECT_EQ(portraitPageAfterLandscape, portraitPage);
}

@interface PrintHeaderAndFooterUIDelegate : NSObject <WKUIDelegatePrivate>
@end

@implementation PrintHeaderAndFooterUIDelegate
- (CGFloat)_webViewHeaderHeight:(WKWebView *)webView
{
    return 30;
}

- (CGFloat)_webViewFooterHeight:(WKWebView *)webView
{
    return 30;
}
@end

struct HeaderAndFooterMargins {
    const char* name;
    NSString *styleSheet;
    std::optional<CGFloat> topMargin;
    std::optional<CGFloat> bottomMargin;
};

class PageMarginsLeaveRoomForHeaderAndFooter : public testing::TestWithParam<HeaderAndFooterMargins> { };

INSTANTIATE_TEST_SUITE_P(Printing, PageMarginsLeaveRoomForHeaderAndFooter, testing::Values(
    HeaderAndFooterMargins { "NoPageRule", @"", 66, 66 },
    HeaderAndFooterMargins { "NarrowMargins", @"@page { margin: 0.25in }", std::nullopt, std::nullopt },
    HeaderAndFooterMargins { "NarrowTopMargin", @"@page { margin-top: 0 }", std::nullopt, 66 },
    HeaderAndFooterMargins { "WideMargins", @"@page { margin: 1.5in }", 108, 108 }
), [](auto& info) {
    return std::string { info.param.name };
});

TEST_P(PageMarginsLeaveRoomForHeaderAndFooter, PrintInfoMargins)
{
    auto [name, styleSheet, topMargin, bottomMargin] = GetParam();
    RetainPtr delegate = adoptNS([PrintHeaderAndFooterUIDelegate new]);
    RetainPtr printInfo = adoptNS([[NSPrintInfo alloc] init]);
    [printInfo setPaperSize:TestWebKitAPI::usLetterPaperSizeInPoints];
    [printInfo setTopMargin:36];
    [printInfo setBottomMargin:36];
    NSRect imageableBounds = [printInfo imageablePageBounds];

    RetainPtr webView = adoptNS([[TestWKWebView alloc] initWithFrame:NSMakeRect(0, 0, 800, 600)]);
    [webView setUIDelegate:delegate];
    [webView synchronouslyLoadHTMLString:[NSString stringWithFormat:@"<style>%@</style>Hello", styleSheet]];
    RetainPtr operation = [webView printOperationWithPrintInfo:printInfo];
    [NSPrintOperation setCurrentOperation:operation];
    firstPageInPreview(operation, NSPaperOrientationPortrait);
    [NSPrintOperation setCurrentOperation:nil];

    EXPECT_FLOAT_EQ([[operation printInfo] topMargin], topMargin.value_or(TestWebKitAPI::usLetterPaperSizeInPoints.height - NSMaxY(imageableBounds) + 30));
    EXPECT_FLOAT_EQ([[operation printInfo] bottomMargin], bottomMargin.value_or(NSMinY(imageableBounds) + 30));
}

#if HAVE(PDFKIT)
static RetainPtr<TestPDFDocument> printToPDF(NSString *html, void (^configurePrintInfo)(NSPrintInfo *) = nil)
{
    RetainPtr webView = adoptNS([[TestWKWebView alloc] initWithFrame:NSMakeRect(0, 0, 800, 600)]);
    [webView synchronouslyLoadHTMLString:html];

    return TestWebKitAPI::printToPDF(^(NSPrintInfo *printInfo) {
        if (configurePrintInfo)
            configurePrintInfo(printInfo);
        return [webView printOperationWithPrintInfo:printInfo];
    }, [webView hostWindow]);
}

static CGPoint firstCharacterPosition(NSString *styleSheet)
{
    return TestWebKitAPI::firstCharacterPosition(printToPDF([NSString stringWithFormat:@"<style>%@ body { margin: 0 }</style><div>Hello</div>", styleSheet]).get());
}

static void expectFirstCharacterOffset(NSString *styleSheet, NSString *referenceStyleSheet, CGFloat left, CGFloat top)
{
    auto position = firstCharacterPosition(styleSheet);
    auto referencePosition = firstCharacterPosition(referenceStyleSheet);
    EXPECT_NEAR(position.x - referencePosition.x, left, 0.05);
    EXPECT_NEAR(position.y - referencePosition.y, top, 0.05);
}

TEST(Printing, PrintedContentUsesCSSUnits)
{
    // 1in = 96px = 72pt.
    auto oneInch = TestWebKitAPI::pointsFromCSSPixels(96);
    expectFirstCharacterOffset(@"@page { margin: 0 } div { margin-left: 1in; padding-top: 1in }", @"@page { margin: 0 }", oneInch, oneInch);
}

TEST(Printing, PercentagePageMarginsUsePaperSize)
{
    auto paperSize = TestWebKitAPI::usLetterPaperSizeInPoints;
    expectFirstCharacterOffset(@"@page { margin: 25% }", @"@page { margin: 0 }", paperSize.width / 4, paperSize.height / 4);
    expectFirstCharacterOffset(@"@page { margin: 50% }", @"", 0, 0);
}

TEST(Printing, ViewportUnitsUsePageArea)
{
    NSString *cases[] = {
        @"<div style='width: 1000px'></div>",
        @"<script>matchMedia('print').addEventListener('change', () => document.body.offsetHeight)</script>",
    };
    for (NSString *content : cases) {
        RetainPtr document = printToPDF([NSString stringWithFormat:@"<body style='margin: 0'>%@<div style='height: 100vh'></div>Next page</body>", content]);
        EXPECT_EQ([document pageCount], 2) << content.UTF8String;
        if ([document pageCount] == 2)
            EXPECT_TRUE([[[document pageAtIndex:1] text] containsString:@"Next page"]) << content.UTF8String;
    }
}

TEST(Printing, InternalLinksToPercentEncodedFragments)
{
    RetainPtr document = printToPDF(@"<meta charset='utf-8'>"
        "<a href='#plain'>plain</a> <a href='#caf%C3%A9'>encoded id</a> <a href='#na%C3%AFve'>encoded name</a> <a href='#%72aw'>raw first</a>"
        "<div style='break-before: page'><h2 id='plain'>Plain</h2><h2 id='café'>Café</h2><h2><a name='naïve'></a>Naïve</h2><h2 id='raw'>Decoded</h2></div>"
        "<div style='break-before: page'><h2 id='%72aw'>Raw</h2></div>");
    ASSERT_EQ([document pageCount], 3);

    RetainPtr annotations = [[document pageAtIndex:0] annotations];
    std::array<NSInteger, 4> expectedPageIndices { 1, 1, 1, 2 };
    ASSERT_EQ([annotations count], expectedPageIndices.size());
    for (size_t i = 0; i < expectedPageIndices.size(); ++i) {
        TestPDFAnnotation *annotation = [annotations objectAtIndex:i];
        EXPECT_EQ(annotation.linkDestinationPageIndex, expectedPageIndices[i]) << i << " " << annotation.linkURL.absoluteString.UTF8String;
    }
}

static CGSize drawnPDFPageSize(NSString *html)
{
    RetainPtr webView = adoptNS([[TestWKWebView alloc] initWithFrame:NSMakeRect(0, 0, 800, 600)]);
    [webView synchronouslyLoadHTMLString:html];

    RetainPtr data = TestWebKitAPI::drawPagesToPDF(webView.get(), [webView mainFrame].info._handle, 1);
    EXPECT_NOT_NULL(data.get());
    if (!data)
        return CGSizeZero;
    RetainPtr document = adoptNS([[TestPDFDocument alloc] initFromData:data.get()]);
    EXPECT_EQ([document pageCount], 1);
    return [[document pageAtIndex:0] bounds].size;
}

TEST(Printing, DrawnPDFPagesArePaperSized)
{
    // The testing SPI prints on US Letter paper. The wide page is shrunk to fit.
    for (NSString *html in @[ @"<body>Hello</body>", @"<body style='margin: 0'><div style='width: 1000px'>Hello</div></body>" ]) {
        auto size = drawnPDFPageSize(html);
        EXPECT_NEAR(size.width, TestWebKitAPI::usLetterPaperSizeInPoints.width, 1);
        EXPECT_NEAR(size.height, TestWebKitAPI::usLetterPaperSizeInPoints.height, 1);
    }
}

// The print margins are 36pt at the top and bottom and 18pt on the sides.
static Vector<CGPoint> printedFirstCharacterPositions(NSString *styleSheet, NSUInteger pageCount, NSPaperOrientation orientation)
{
    RetainPtr html = adoptNS([[NSMutableString alloc] initWithFormat:@"<style>%@ body { margin: 0 } div { break-after: page }</style>", styleSheet]);
    for (NSUInteger i = 0; i < pageCount; ++i)
        [html appendString:@"<div>Page</div>"];
    RetainPtr document = printToPDF(html.get(), ^(NSPrintInfo *printInfo) {
        printInfo.topMargin = 36;
        printInfo.bottomMargin = 36;
        printInfo.leftMargin = 18;
        printInfo.rightMargin = 18;
        printInfo.orientation = orientation;
    });
    return TestWebKitAPI::firstCharacterPositions(document.get());
}

TEST(Printing, PageMarginsReplacePrintInfoMargins)
{
    struct Case {
        NSString *styleSheet;
        CGFloat left;
        CGFloat top;
        NSUInteger pageCount { 1 };
        NSPaperOrientation orientation { NSPaperOrientationPortrait };
    } cases[] = {
        { @"", 18, 36 },
        { @"@page { margin: 1in }", 72, 72 },
        { @"@page { margin: 4em }", 48, 48 },
        { @"@page { margin: 1.5in 1in 0.5in 2in }", 144, 108 },
        { @"@page { margin-top: 1in }", 18, 72 },
        { @"@page { margin: 1in }", 72, 72, 3 },
        { @"@page { margin: 1in 0.5in }", 36, 72, 1, NSPaperOrientationLandscape },
    };
    for (auto& [styleSheet, left, top, pageCount, orientation] : cases) {
        auto positions = printedFirstCharacterPositions(styleSheet, pageCount, orientation);
        auto zeroMarginPositions = printedFirstCharacterPositions([styleSheet stringByAppendingString:@" @page { margin: 0 }"], pageCount, orientation);
        ASSERT_EQ(positions.size(), pageCount) << styleSheet.UTF8String;
        ASSERT_EQ(zeroMarginPositions.size(), pageCount) << styleSheet.UTF8String;
        for (size_t i = 0; i < pageCount; ++i) {
            EXPECT_DOUBLE_EQ(positions[i].x - zeroMarginPositions[i].x, left) << styleSheet.UTF8String << " page " << i;
            EXPECT_DOUBLE_EQ(positions[i].y - zeroMarginPositions[i].y, top) << styleSheet.UTF8String << " page " << i;
        }
    }
}

// Canvas text reaches the PDF only when the canvas is printed from its drawing commands.
static NSString *printedCanvasText(NSString *redraw, NSString *trigger = @"addEventListener('beforeprint', redraw)", NSString *url = @"https://docs.google.com/document/d/1/edit")
{
    RetainPtr configuration = adoptNS([WKWebViewConfiguration new]);
    for (_WKFeature *feature in [WKPreferences _features]) {
        if ([feature.key isEqualToString:@"CanvasLayersEnabled"])
            [[configuration preferences] _setEnabled:YES forFeature:feature];
    }
    RetainPtr webView = adoptNS([[TestWKWebView alloc] initWithFrame:NSMakeRect(0, 0, 800, 600) configuration:configuration.get()]);
    RetainPtr html = [NSString stringWithFormat:@"<body style='margin: 0'><canvas width='300' height='50'></canvas><script>"
        "const context = document.querySelector('canvas').getContext('2d');"
        "context.font = '20px sans-serif';"
        "context.fillText('Bitmap', 10, 30);"
        "function redraw() { %@; context.fillText('Recorded', 10, 30); }"
        "%@;"
        "</script></body>", redraw, trigger];
    [webView synchronouslyLoadHTMLString:html.get() baseURL:[NSURL URLWithString:url]];

    RetainPtr data = TestWebKitAPI::drawPagesToPDF(webView.get(), [webView mainFrame].info._handle, 1);
    RetainPtr document = adoptNS([[TestPDFDocument alloc] initFromData:data.get()]);
    if ([document pageCount] != 1)
        return @"";
    return [[document pageAtIndex:0] text];
}

TEST(Printing, CanvasRedrawnFromClearBeforePrintingIsPrintedFromDrawingCommands)
{
    NSString *cases[] = {
        @"context.clearRect(0, 0, 300, 50)",
        @"context.reset(); context.font = '20px sans-serif'",
        @"context.canvas.width = 300; context.font = '20px sans-serif'",
        @"context.save(); context.translate(10, 10); context.clearRect(-10, -10, 300, 50); context.restore()",
        @"context.clearRect(0, 0, 300, 50); context.beginLayer(); context.canvas.width = 300; context.font = '20px sans-serif'",
    };
    for (NSString *redraw : cases)
        EXPECT_TRUE([printedCanvasText(redraw) containsString:@"Recorded"]) << redraw.UTF8String;

    EXPECT_TRUE([printedCanvasText(@"context.clearRect(0, 0, 300, 50)", @"matchMedia('print').addEventListener('change', event => event.matches && redraw())") containsString:@"Recorded"]);
}

TEST(Printing, CanvasNotFullyRedrawnBeforePrintingIsPrintedFromBitmap)
{
    NSString *cases[] = {
        @"context.clearRect(0, 0, 100, 50)",
        @"context.rect(0, 0, 300, 50); context.clip(); context.clearRect(0, 0, 300, 50)",
        @"context.clearRect(0, 0, 300, 50); context.putImageData(context.createImageData(1, 1), 0, 0)",
        @"context.canvas.style.imageRendering = 'pixelated'; context.clearRect(0, 0, 300, 50)",
        @"context.clearRect(0, 0, 300, 50); context.beginLayer(); context.endLayer()",
    };
    for (NSString *redraw : cases)
        EXPECT_FALSE([printedCanvasText(redraw) containsString:@"Recorded"]) << redraw.UTF8String;

    EXPECT_FALSE([printedCanvasText(@"context.clearRect(0, 0, 300, 50)", @"addEventListener('beforeprint', redraw)", @"https://example.com/") containsString:@"Recorded"]);
}
#endif // HAVE(PDFKIT)

@implementation TestPDFPrintDelegate {
    NSUInteger _printFrameCallCount;
}

- (void)_webView:(WKWebView *)webView printFrame:(_WKFrameHandle *)frame pdfFirstPageSize:(CGSize)size completionHandler:(void (^)(void))completionHandler
{
    completionHandler();
    ++_printFrameCallCount;
}

- (void)waitForPrintFrameCall
{
    while (!_printFrameCallCount)
        TestWebKitAPI::Util::spinRunLoop();
}

- (NSUInteger)printFrameCallCount
{
    return _printFrameCallCount;
}

@end

using namespace TestWebKitAPI;

NSURLRequest *PrintWithJSExecutionOptionTests::namedPDFRequest(NSString *resourceName)
{
    return [NSURLRequest requestWithURL:[NSBundle.test_resourcesBundle URLForResource:resourceName withExtension:@"pdf"]];
}

NSURLRequest *PrintWithJSExecutionOptionTests::pdfRequest()
{
    return namedPDFRequest(@"test_print");
}

NSURLRequest *PrintWithJSExecutionOptionTests::openActionPDFRequest()
{
    return namedPDFRequest(@"test_print_openaction");
}

std::string PrintWithJSExecutionOptionTests::testNameGenerator(testing::TestParamInfo<bool> info)
{
    return std::string { "allowsContentJavascript_is_" } + (info.param ? "true" : "false");
}

void PrintWithJSExecutionOptionTests::runTest(WKWebView *webView, NSURLRequest *request)
{
    RetainPtr delegate = adoptNS([TestPDFPrintDelegate new]);
    [webView setUIDelegate:delegate];

    RetainPtr preferences = adoptNS([[WKWebpagePreferences alloc] init]);
    [preferences setAllowsContentJavaScript:allowsContentJavascript()];

    [webView synchronouslyLoadRequest:request preferences:preferences];

    [delegate waitForPrintFrameCall];
}

void PrintWithJSExecutionOptionTests::runNonPrintingOpenActionTest(WKWebView *webView)
{
    RetainPtr delegate = adoptNS([TestPDFPrintDelegate new]);
    [webView setUIDelegate:delegate];

    RetainPtr preferences = adoptNS([[WKWebpagePreferences alloc] init]);
    [preferences setAllowsContentJavaScript:allowsContentJavascript()];

    for (NSString *resourceName in @[ @"test_openaction_destination", @"test_openaction_goto", @"test_openaction_nonprint" ])
        [webView synchronouslyLoadRequest:namedPDFRequest(resourceName) preferences:preferences];

    [webView synchronouslyLoadRequest:openActionPDFRequest() preferences:preferences];
    [delegate waitForPrintFrameCall];

    EXPECT_EQ([delegate printFrameCallCount], 1u);
}

TEST_P(PrintWithJSExecutionOptionTests, PDFWithWindowPrintEmbeddedJS)
{
    RetainPtr webView = adoptNS([[TestWKWebView alloc] initWithFrame:NSMakeRect(0, 0, 400, 400)]);
    runTest(webView, pdfRequest());
}

TEST_P(PrintWithJSExecutionOptionTests, PDFWithOpenActionPrintEmbeddedJS)
{
    RetainPtr webView = adoptNS([[TestWKWebView alloc] initWithFrame:NSMakeRect(0, 0, 400, 400)]);
    runTest(webView, openActionPDFRequest());
}

TEST_P(PrintWithJSExecutionOptionTests, PDFWithNonPrintingOpenActionDoesNotPrint)
{
    RetainPtr webView = adoptNS([[TestWKWebView alloc] initWithFrame:NSMakeRect(0, 0, 400, 400)]);
    runNonPrintingOpenActionTest(webView);
}

INSTANTIATE_TEST_SUITE_P(Printing, PrintWithJSExecutionOptionTests, testing::Bool(), &TestWebKitAPI::PrintWithJSExecutionOptionTests::testNameGenerator);
#endif // PLATFORM(MAC)
