/*
 * Copyright (C) 2025 Apple Inc. All rights reserved.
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

#if HAVE(PDFKIT)

#import "Helpers/PlatformUtilities.h"
#import "Helpers/Test.h"
#import "Helpers/cocoa/TestCocoaImageAndCocoaColor.h"
#import "Helpers/cocoa/TestPDFDocument.h"
#import "Helpers/cocoa/TestWKWebView.h"
#import <WebKit/WKPDFConfiguration.h>
#import <WebKit/WKPreferencesPrivate.h>
#import <WebKit/WKWebViewPrivateForTesting.h>
#import <WebKit/_WKFeature.h>

namespace TestWebKitAPI {

TEST(DrawingToPDF, GradientIntoPDF)
{
    static bool didTakeSnapshot;

    RetainPtr webView = adoptNS([[TestWKWebView alloc] initWithFrame:NSMakeRect(0, 0, 800, 600)]);

    [webView synchronouslyLoadHTMLString:@"<style>body { margin: 0 } div { width: 100px; height: 100px; border: 2px solid black; background: linear-gradient(blue, blue 90%, green); print-color-adjust: exact; }</style> <div></div>"];

    RetainPtr configuration = adoptNS([[WKPDFConfiguration alloc] init]);
    [configuration setRect:NSMakeRect(0, 0, 100, 100)];

    [webView createPDFWithConfiguration:configuration.get() completionHandler:^(NSData *pdfSnapshotData, NSError *error) {
        EXPECT_NULL(error);
        RetainPtr document = adoptNS([[TestPDFDocument alloc] initFromData:pdfSnapshotData]);
        EXPECT_EQ([document pageCount], 1);
        RetainPtr page = [document pageAtIndex:0];
        EXPECT_NE(page.get(), nil);

        EXPECT_TRUE(Util::compareColors([page colorAtPoint:CGPointMake(50, 50)], [CocoaColor blueColor]));

        didTakeSnapshot = true;
    }];

    Util::run(&didTakeSnapshot);
}

static void enableFeature(WKWebViewConfiguration *configuration, NSString *key)
{
    auto preferences = [configuration preferences];
    for (_WKFeature *feature in [WKPreferences _features]) {
        if ([feature.key isEqualToString:key]) {
            [preferences _setEnabled:YES forFeature:feature];
            break;
        }
    }
}

static void runCSSFilterInvertAppliedOnPDFTest(WKWebViewConfiguration *webViewConfiguration)
{
    __block bool didTakeSnapshot = false;

    RetainPtr webView = adoptNS([[TestWKWebView alloc] initWithFrame:NSMakeRect(0, 0, 200, 200) configuration:webViewConfiguration]);

    [webView synchronouslyLoadHTMLString:@"<style>body { margin: 0 } .box { width: 100px; height: 100px; background: black; filter: invert(1); print-color-adjust: exact; }</style><div class=\"box\"></div>"];

    RetainPtr configuration = adoptNS([[WKPDFConfiguration alloc] init]);
    [configuration setRect:NSMakeRect(0, 0, 100, 100)];

    [webView createPDFWithConfiguration:configuration.get() completionHandler:^(NSData *pdfSnapshotData, NSError *error) {
        EXPECT_NULL(error);
        RetainPtr document = adoptNS([[TestPDFDocument alloc] initFromData:pdfSnapshotData]);
        EXPECT_EQ([document pageCount], 1);
        RetainPtr page = [document pageAtIndex:0];
        EXPECT_NOT_NULL(page);

        EXPECT_TRUE(Util::compareColors([page colorAtPoint:CGPointMake(50, 50)], [CocoaColor whiteColor]));

        didTakeSnapshot = true;
    }];

    Util::run(&didTakeSnapshot);
}

TEST(DrawingToPDF, CSSFilterInvertAppliedOnPDF)
{
    runCSSFilterInvertAppliedOnPDFTest(adoptNS([[WKWebViewConfiguration alloc] init]).get());
}

TEST(DrawingToPDF, CSSFilterInvertAppliedOnPDFWithRemoteSnapshotting)
{
    RetainPtr configuration = adoptNS([[WKWebViewConfiguration alloc] init]);
    enableFeature(configuration, @"RemoteSnapshottingEnabled");
    runCSSFilterInvertAppliedOnPDFTest(configuration);
}

TEST(DrawingToPDF, FilterImage)
{
    __block bool didTakeSnapshot = false;

    // With DOM rendering in the GPU process, the filter() image is drawn into GPU process image buffers.
    RetainPtr webViewConfiguration = adoptNS([[WKWebViewConfiguration alloc] init]);
    enableFeature(webViewConfiguration, @"UseGPUProcessForDOMRenderingEnabled");

    RetainPtr webView = adoptNS([[TestWKWebView alloc] initWithFrame:NSMakeRect(0, 0, 200, 200) configuration:webViewConfiguration]);

    // The page is green, so a filter() image that is not drawn leaves green.
    [webView synchronouslyLoadHTMLString:@"<style>body { margin: 0; background: #00ff00; print-color-adjust: exact; } .box { width: 100px; height: 100px; background-image: filter(linear-gradient(black, black), invert(1)); print-color-adjust: exact; }</style><div class=\"box\"></div>"];

    RetainPtr configuration = adoptNS([[WKPDFConfiguration alloc] init]);
    [configuration setRect:NSMakeRect(0, 0, 100, 100)];

    [webView createPDFWithConfiguration:configuration completionHandler:^(NSData *pdfSnapshotData, NSError *error) {
        didTakeSnapshot = true;
        EXPECT_NULL(error);
        EXPECT_GT(pdfSnapshotData.length, 0u);
        if (!pdfSnapshotData.length)
            return;
        RetainPtr document = adoptNS([[TestPDFDocument alloc] initFromData:pdfSnapshotData]);
        EXPECT_EQ([document pageCount], 1);
        RetainPtr page = [document pageAtIndex:0];
        EXPECT_NOT_NULL(page);

        // The inverted black filter() image is white.
        EXPECT_TRUE(Util::compareColors([page colorAtPoint:CGPointMake(50, 50)], [CocoaColor whiteColor]));
    }];

    Util::run(&didTakeSnapshot);
}

static void runBackgroundClipTextTest(WKWebViewConfiguration *webViewConfiguration)
{
    __block bool didTakeSnapshot = false;

    RetainPtr webView = adoptNS([[TestWKWebView alloc] initWithFrame:NSMakeRect(0, 0, 800, 600) configuration:webViewConfiguration]);

    [webView synchronouslyLoadHTMLString:@"<style>@font-face { font-family: Ahem; src: url(Ahem.ttf); }"
        "body { margin: 0 }"
        "div { font-family: Ahem; font-size: 20px; padding: 10px; color: transparent; background: blue; background-clip: text; print-color-adjust: exact; }</style>"
        "<div>A</div>"];

    RetainPtr configuration = adoptNS([[WKPDFConfiguration alloc] init]);
    [configuration setRect:NSMakeRect(0, 0, 40, 40)];

    [webView createPDFWithConfiguration:configuration.get() completionHandler:^(NSData *pdfSnapshotData, NSError *error) {
        EXPECT_NULL(error);
        RetainPtr document = adoptNS([[TestPDFDocument alloc] initFromData:pdfSnapshotData]);
        EXPECT_EQ([document pageCount], 1);
        RetainPtr page = [document pageAtIndex:0];
        EXPECT_NE(page.get(), nil);

        EXPECT_TRUE(Util::compareColors([page colorAtPoint:CGPointMake(2, 2)], [CocoaColor whiteColor]));
        // We can't test for blue because the colors are affected by colorspace conversions.
        EXPECT_TRUE(!Util::compareColors([page colorAtPoint:CGPointMake(25, 25)], [CocoaColor whiteColor]));

        didTakeSnapshot = true;
    }];

    Util::run(&didTakeSnapshot);
}

TEST(DrawingToPDF, BackgroundClipText)
{
    runBackgroundClipTextTest(adoptNS([[WKWebViewConfiguration alloc] init]).get());
}

TEST(DrawingToPDF, BackgroundClipTextWithRemoteSnapshotting)
{
    RetainPtr configuration = adoptNS([[WKWebViewConfiguration alloc] init]);
    enableFeature(configuration, @"RemoteSnapshottingEnabled");
    runBackgroundClipTextTest(configuration);
}

TEST(DrawingToPDF, SiteIsolationFormControl)
{
    static bool didTakeSnapshot;

    RetainPtr configuration = adoptNS([[WKWebViewConfiguration alloc] init]);
    enableFeature(configuration, @"SiteIsolationEnabled");

    RetainPtr webView = adoptNS([[TestWKWebView alloc] initWithFrame:NSMakeRect(0, 0, 800, 600) configuration:configuration.get()]);
    [webView synchronouslyLoadHTMLString:@"<meta name='viewport' content='width=device-width'><body bgcolor=#00ff00><input type='checkbox'><label> Checkbox</label></body>"];

    [webView createPDFWithConfiguration:nil completionHandler:^(NSData *pdfSnapshotData, NSError *error) {
        EXPECT_NULL(error);
        RetainPtr document = adoptNS([[TestPDFDocument alloc] initFromData:pdfSnapshotData]);
        EXPECT_EQ([document pageCount], 1);
        RetainPtr page = [document pageAtIndex:0];
        EXPECT_NE(page.get(), nil);
        EXPECT_TRUE(CGRectEqualToRect([page bounds], CGRectMake(0, 0, 800, 600)));

        EXPECT_EQ([page characterCount], 8);
        EXPECT_EQ([[page text] characterAtIndex:0], 'C');
        EXPECT_EQ([[page text] characterAtIndex:7], 'x');

        // The entire page should be green. Pick a point in the middle to check.
        EXPECT_TRUE(Util::compareColors([page colorAtPoint:CGPointMake(400, 300)], [CocoaColor greenColor]));

        didTakeSnapshot = true;
    }];

    Util::run(&didTakeSnapshot);
}

TEST(DrawingToPDF, DisplayListData)
{
    RetainPtr webView = adoptNS([[TestWKWebView alloc] initWithFrame:NSMakeRect(0, 0, 100, 100)]);

    RetainPtr webFonts = @[
        [NSData dataWithContentsOfURL:[NSBundle.test_resourcesBundle URLForResource:@"Ahem" withExtension:@"ttf"]],
        [NSData dataWithContentsOfURL:[NSBundle.test_resourcesBundle URLForResource:@"Ahem-10000A" withExtension:@"ttf"]],
    ];

    __block bool done = false;
    [webView _runDisplayListDataTestsInGPUProcessWithWebFonts:webFonts.get() completionHandler:^(NSArray<NSString *> *failures) {
        for (NSString *failure in failures)
            ADD_FAILURE() << failure.UTF8String;
        done = true;
    }];
    Util::run(&done);
}

#if ENABLE(IPC_TESTING_API)

// This page stands in for a compromised WebContent process: it answers the UI-process-initiated
// DrawToPDF request with a PDF of its own choosing, using its connection to the UI process.
// The marker in that PDF must not reach the embedder.
static NSString *forgedDrawToPDFReplyMarkup()
{
    return @"<body bgcolor='#00ff00' style='margin: 0'>"
        "<style>body { print-color-adjust: exact; }</style>"
        "<script>"
        "window.installedForgedReplyListener = false;"
        "if (window.IPC) {"
        "    const pdf = '%PDF-1.4\\n"
            "1 0 obj<</Type/Catalog/Pages 2 0 R>>endobj\\n"
            "2 0 obj<</Type/Pages/Kids[3 0 R]/Count 1>>endobj\\n"
            "3 0 obj<</Type/Page/Parent 2 0 R/MediaBox[0 0 10 10]/Contents 4 0 R>>endobj\\n"
            "4 0 obj<</Length 41>>stream\\n"
            "1 0 0 RG WCPFORGEDPDFMARKER 0 0 10 10 re S\\n"
            "endstream endobj\\n"
            "trailer<</Root 1 0 R/Size 5>>\\n%%EOF\\n';"
        "    const bytes = new Uint8Array(pdf.length);"
        "    for (let i = 0; i < pdf.length; i++)"
        "        bytes[i] = pdf.charCodeAt(i);"
        // The wire format of the reply argument RefPtr<WebCore::SharedBuffer>: the engaged flag,
        // then FragmentedSharedBuffer::IPCData alternative 1, a Vector of one span.
        "    const replyArguments = ["
        "        { type: 'bool', value: 1 },"
        "        { type: 'uint8_t', value: 1 },"
        "        { type: 'uint64_t', value: 1 },"
        "        { type: 'uint64_t', value: bytes.length },"
        "        bytes,"
        "    ];"
        "    const drawToPDF = IPC.messages.WebPage_DrawToPDF.name;"
        "    const drawToPDFReply = IPC.messages.WebPage_DrawToPDFReply.name;"
        "    IPC.addIncomingMessageListener('UI', (message) => {"
        "        if (message.name == drawToPDF)"
        "            IPC.sendMessage('UI', message.listenerID, drawToPDFReply, replyArguments);"
        "    });"
        "    window.installedForgedReplyListener = true;"
        "}"
        "</script></body>";
}

TEST(DrawingToPDF, PDFDataIsNotAuthoredByTheWebContentProcess)
{
    RetainPtr webViewConfiguration = adoptNS([[WKWebViewConfiguration alloc] init]);
    enableFeature(webViewConfiguration.get(), @"IPCTestingAPIEnabled");
    enableFeature(webViewConfiguration.get(), @"IgnoreInvalidMessageWhenIPCTestingAPIEnabled");

    RetainPtr webView = adoptNS([[TestWKWebView alloc] initWithFrame:NSMakeRect(0, 0, 200, 200) configuration:webViewConfiguration.get()]);
    [webView synchronouslyLoadHTMLString:forgedDrawToPDFReplyMarkup()];

    // Without this the test would pass for the wrong reason, by never forging a reply at all.
    EXPECT_WK_STREQ("true", [webView stringByEvaluatingJavaScript:@"String(window.installedForgedReplyListener)"]);

    RetainPtr configuration = adoptNS([[WKPDFConfiguration alloc] init]);
    [configuration setRect:NSMakeRect(0, 0, 100, 100)];

    __block bool didTakeSnapshot = false;
    [webView createPDFWithConfiguration:configuration.get() completionHandler:^(NSData *pdfSnapshotData, NSError *error) {
        didTakeSnapshot = true;
        EXPECT_NULL(error);
        EXPECT_GT(pdfSnapshotData.length, 0u);
        if (!pdfSnapshotData.length)
            return;

        RetainPtr marker = [@"WCPFORGEDPDFMARKER" dataUsingEncoding:NSASCIIStringEncoding];
        EXPECT_EQ([pdfSnapshotData rangeOfData:marker.get() options:0 range:NSMakeRange(0, pdfSnapshotData.length)].location, static_cast<NSUInteger>(NSNotFound));

        RetainPtr document = adoptNS([[TestPDFDocument alloc] initFromData:pdfSnapshotData]);
        EXPECT_EQ([document pageCount], 1);
        RetainPtr page = [document pageAtIndex:0];
        EXPECT_NOT_NULL(page);
        if (!page)
            return;
        EXPECT_TRUE(CGRectEqualToRect([page bounds], CGRectMake(0, 0, 100, 100)));
        EXPECT_TRUE(Util::compareColors([page colorAtPoint:CGPointMake(50, 50)], [CocoaColor greenColor]));
    }];

    Util::run(&didTakeSnapshot);
}

#endif // ENABLE(IPC_TESTING_API)

} // namespace TestWebKitAPI

#endif // HAVE(PDFKIT)
