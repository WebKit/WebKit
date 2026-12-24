/*
 * Copyright (C) 2026 Apple Inc. All rights reserved.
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

// Only macOS is covered, as NSTextTableBlock is what the converter makes for a table cell there.
#if PLATFORM(MAC)

#import "Helpers/PlatformUtilities.h"
#import "Helpers/Test.h"
#import "Helpers/cocoa/TestWKWebView.h"
#import <WebKit/WKWebViewPrivate.h>
#import <WebKit/WKWebViewPrivateForTesting.h>
#import <wtf/RetainPtr.h>

namespace TestWebKitAPI {

// Converts the whole body.
static RetainPtr<NSAttributedString> attributedStringOfBody(TestWKWebView *webView)
{
    [webView stringByEvaluatingJavaScript:@"getSelection().selectAllChildren(document.body)"];

    __block RetainPtr<NSAttributedString> result;
    __block bool done = false;
    [webView _getSelectionAsAttributedStringForTesting:^(NSAttributedString *attributedString) {
        result = attributedString;
        done = true;
    }];
    Util::run(&done);
    return result;
}

// Returns the vertical alignment of the table cell that holds the text. A table is only converted if the conversion starts outside of it.
static NSTextBlockVerticalAlignment verticalAlignmentOfCell(NSAttributedString *attributedString, NSString *text)
{
    NSRange range = [attributedString.string rangeOfString:text];
    EXPECT_NE(range.location, static_cast<NSUInteger>(NSNotFound));
    if (range.location == NSNotFound)
        return NSTextBlockVerticalAlignmentTop;

    RetainPtr<NSParagraphStyle> paragraphStyle = [attributedString attribute:NSParagraphStyleAttributeName atIndex:range.location effectiveRange:nil];
    EXPECT_TRUE(paragraphStyle.get().textBlocks.count);
    return paragraphStyle.get().textBlocks.lastObject.verticalAlignment;
}

// `vertical-align` is a shorthand: `top` and `bottom` are values of `baseline-shift`, and `middle` and `baseline` are values of `alignment-baseline`.
TEST(NodeHTMLConverter, TableCellVerticalAlignment)
{
    RetainPtr webView = adoptNS([[TestWKWebView alloc] initWithFrame:NSMakeRect(0, 0, 800, 600)]);
    [webView synchronouslyLoadHTMLString:@"<table>"
        "<tr><td id='top' style='vertical-align: top'>top</td></tr>"
        "<tr><td id='middle' style='vertical-align: middle'>middle</td></tr>"
        "<tr><td id='bottom' style='vertical-align: bottom'>bottom</td></tr>"
        "<tr><td id='baseline' style='vertical-align: baseline'>baseline</td></tr>"
        "<tr><td id='default'>default</td></tr>"
        "<tr style='vertical-align: bottom'><td id='inherited'>inherited</td></tr>"
        "<tr><td id='bottomLonghand' style='baseline-shift: bottom'>bottom longhand</td></tr>"
        "<tr><td id='middleLonghand' style='alignment-baseline: middle'>middle longhand</td></tr>"
        "<tr><td id='middleWithShift' style='vertical-align: middle 5px'>middle with shift</td></tr>"
        "<tr><td id='shiftWins' style='vertical-align: middle bottom'>shift wins</td></tr>"
        "<tr><td id='sub' style='vertical-align: sub'>sub</td></tr>"
        "<tr><td id='length' style='vertical-align: 10px'>length</td></tr>"
        "</table>"];

    RetainPtr attributedString = attributedStringOfBody(webView.get());

    EXPECT_EQ(NSTextBlockVerticalAlignmentTop, verticalAlignmentOfCell(attributedString.get(), @"top"));
    EXPECT_EQ(NSTextBlockVerticalAlignmentMiddle, verticalAlignmentOfCell(attributedString.get(), @"middle"));
    EXPECT_EQ(NSTextBlockVerticalAlignmentBottom, verticalAlignmentOfCell(attributedString.get(), @"bottom"));
    EXPECT_EQ(NSTextBlockVerticalAlignmentBaseline, verticalAlignmentOfCell(attributedString.get(), @"baseline"));

    // The user agent style sheet makes the table body `middle`, and the cells inherit it, as they do from a row.
    EXPECT_EQ(NSTextBlockVerticalAlignmentMiddle, verticalAlignmentOfCell(attributedString.get(), @"default"));
    EXPECT_EQ(NSTextBlockVerticalAlignmentBottom, verticalAlignmentOfCell(attributedString.get(), @"inherited"));

    // The longhands on their own.
    EXPECT_EQ(NSTextBlockVerticalAlignmentBottom, verticalAlignmentOfCell(attributedString.get(), @"bottom longhand"));
    EXPECT_EQ(NSTextBlockVerticalAlignmentMiddle, verticalAlignmentOfCell(attributedString.get(), @"middle longhand"));

    // Combinations of both longhands. `top` and `bottom` win over `middle`, as they do when the cell is laid out.
    EXPECT_EQ(NSTextBlockVerticalAlignmentMiddle, verticalAlignmentOfCell(attributedString.get(), @"middle with shift"));
    EXPECT_EQ(NSTextBlockVerticalAlignmentBottom, verticalAlignmentOfCell(attributedString.get(), @"shift wins"));

    // The other values align the cell's content with the baseline.
    EXPECT_EQ(NSTextBlockVerticalAlignmentBaseline, verticalAlignmentOfCell(attributedString.get(), @"sub"));
    EXPECT_EQ(NSTextBlockVerticalAlignmentBaseline, verticalAlignmentOfCell(attributedString.get(), @"length"));
}

} // namespace TestWebKitAPI

#endif // PLATFORM(MAC)
