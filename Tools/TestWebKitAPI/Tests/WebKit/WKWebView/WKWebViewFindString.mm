/*
 * Copyright (C) 2018 Apple Inc. All rights reserved.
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

#import "Helpers/PlatformUtilities.h"
#import "Helpers/cocoa/TestWKWebView.h"
#import "WKWebViewFindStringFindDelegate.h"
#import <WebKit/WKWebViewPrivate.h>
#import <WebKit/_WKInputDelegate.h>

#if PLATFORM(IOS_FAMILY)
#import "ClassMethodSwizzler.h"
#import "UIKitSPIForTesting.h"
#endif

static const NSUInteger maxCount = 100;

@interface WKWebViewFindStringInputDelegate : NSObject <_WKInputDelegate>
@property (nonatomic, readonly) BOOL didStartInputSession;
@end

@implementation WKWebViewFindStringInputDelegate

- (void)_webView:(WKWebView *)webView didStartInputSession:(id <_WKFormInputSession>)inputSession
{
    _didStartInputSession = YES;
}

@end

#if PLATFORM(IOS_FAMILY)
static BOOL returnNo()
{
    return NO;
}

static BOOL returnYes()
{
    return YES;
}

static BOOL viewIsFirstResponder(UIView *view)
{
    return [view isFirstResponder];
}
#else
static BOOL viewIsFirstResponder(NSView *view)
{
    return view.window.firstResponder == view;
}
#endif

namespace TestWebKitAPI {

TEST(WKWebViewFindString, DoNotFocusMatchWhenWebViewResignedAndHardwareKeyboardAttached)
{
#if PLATFORM(IOS_FAMILY)
    ClassMethodSwizzler swizzler([UIKeyboard class], @selector(isInHardwareKeyboardMode), reinterpret_cast<IMP>(returnYes));
#endif

    RetainPtr inputDelegate = adoptNS([[WKWebViewFindStringInputDelegate alloc] init]);
    RetainPtr findDelegate = adoptNS([[WKWebViewFindStringFindDelegate alloc] init]);
    RetainPtr configuration = adoptNS([[WKWebViewConfiguration alloc] init]);
    RetainPtr firstWebView = adoptNS([[TestWKWebView alloc] initWithFrame:CGRectMake(0, 0, 300, 200) configuration:configuration.get() addToWindow:YES]);
    [firstWebView synchronouslyLoadHTMLString:@"<input type='text' value='hello'>"];
    [firstWebView _setInputDelegate:inputDelegate.get()];
    [firstWebView _setFindDelegate:findDelegate.get()];

    RetainPtr secondWebView = adoptNS([[TestWKWebView alloc] initWithFrame:CGRectMake(300, 0, 300, 200) configuration:configuration.get() addToWindow:YES]);
    EXPECT_TRUE([secondWebView becomeFirstResponder]);
    EXPECT_FALSE(viewIsFirstResponder(firstWebView.get()));

    [firstWebView _findString:@"hello" options:0 maxCount:maxCount];
    [findDelegate waitForFindResult];

    EXPECT_FALSE(viewIsFirstResponder(firstWebView.get()));
    EXPECT_WK_STREQ("hello", [findDelegate findString]);
    EXPECT_FALSE([inputDelegate didStartInputSession]);
}

#if PLATFORM(IOS_FAMILY)
TEST(WKWebViewFindString, DoNotFocusMatchWhenWebViewResigned)
{
    ClassMethodSwizzler swizzler([UIKeyboard class], @selector(isInHardwareKeyboardMode), reinterpret_cast<IMP>(returnNo));

    RetainPtr inputDelegate = adoptNS([[WKWebViewFindStringInputDelegate alloc] init]);
    RetainPtr findDelegate = adoptNS([[WKWebViewFindStringFindDelegate alloc] init]);
    RetainPtr configuration = adoptNS([[WKWebViewConfiguration alloc] init]);
    RetainPtr firstWebView = adoptNS([[TestWKWebView alloc] initWithFrame:CGRectMake(0, 0, 300, 200) configuration:configuration.get() addToWindow:YES]);
    [firstWebView synchronouslyLoadHTMLString:@"<input type='text' value='hello'>"];
    [firstWebView _setInputDelegate:inputDelegate.get()];
    [firstWebView _setFindDelegate:findDelegate.get()];

    RetainPtr secondWebView = adoptNS([[TestWKWebView alloc] initWithFrame:CGRectMake(300, 0, 300, 200) configuration:configuration.get() addToWindow:YES]);
    EXPECT_TRUE([secondWebView becomeFirstResponder]);
    EXPECT_FALSE([firstWebView isFirstResponder]);

    [firstWebView _findString:@"hello" options:0 maxCount:maxCount];
    [findDelegate waitForFindResult];

    EXPECT_FALSE([firstWebView isFirstResponder]);
    EXPECT_WK_STREQ("hello", [findDelegate findString]);
    EXPECT_FALSE([inputDelegate didStartInputSession]);
}
#endif

TEST(WKWebViewFindString, DoNotUpdateMatchIndexWhenGivenNoIndexChangeOption)
{
    RetainPtr findDelegate = adoptNS([[WKWebViewFindStringFindDelegate alloc] init]);
    RetainPtr configuration = adoptNS([[WKWebViewConfiguration alloc] init]);
    RetainPtr webView = adoptNS([[TestWKWebView alloc] initWithFrame:CGRectMake(0, 0, 300, 200) configuration:configuration.get() addToWindow:YES]);
    [webView synchronouslyLoadHTMLString:@"<p>hello</p><p>hello</p><p>hello</p>"];
    [webView _setFindDelegate:findDelegate.get()];

    [webView _findString:@"hello" options:_WKFindOptionsDetermineMatchIndex maxCount:maxCount];
    [findDelegate waitForFindResult];
    EXPECT_EQ(0, [findDelegate matchIndex]);

    [webView _findString:@"hello" options:_WKFindOptionsDetermineMatchIndex maxCount:maxCount];
    [findDelegate waitForFindResult];
    EXPECT_EQ(1, [findDelegate matchIndex]);

    [webView _findString:@"hello" options:_WKFindOptionsDetermineMatchIndex | _WKFindOptionsNoIndexChange maxCount:maxCount];
    [findDelegate waitForFindResult];
    EXPECT_FALSE([findDelegate didFail]);
    EXPECT_EQ(1, [findDelegate matchIndex]);
}

TEST(WKWebViewFindString, MatchIndexIsCorrectWhenNavigatingForwardAndBackward)
{
    RetainPtr findDelegate = adoptNS([[WKWebViewFindStringFindDelegate alloc] init]);
    RetainPtr configuration = adoptNS([[WKWebViewConfiguration alloc] init]);
    RetainPtr webView = adoptNS([[TestWKWebView alloc] initWithFrame:CGRectMake(0, 0, 300, 200) configuration:configuration.get() addToWindow:YES]);
    [webView synchronouslyLoadHTMLString:@"<p>hello</p><p>hello</p><p>hello</p>"];
    [webView _setFindDelegate:findDelegate.get()];

    [webView _findString:@"hello" options:_WKFindOptionsDetermineMatchIndex maxCount:maxCount];
    [findDelegate waitForFindResult];
    EXPECT_EQ(0, [findDelegate matchIndex]);

    [webView _findString:@"hello" options:_WKFindOptionsDetermineMatchIndex maxCount:maxCount];
    [findDelegate waitForFindResult];
    EXPECT_EQ(1, [findDelegate matchIndex]);

    [webView _findString:@"hello" options:_WKFindOptionsDetermineMatchIndex maxCount:maxCount];
    [findDelegate waitForFindResult];
    EXPECT_EQ(2, [findDelegate matchIndex]);

    [webView _findString:@"hello" options:_WKFindOptionsBackwards | _WKFindOptionsDetermineMatchIndex  maxCount:maxCount];
    [findDelegate waitForFindResult];
    EXPECT_EQ(1, [findDelegate matchIndex]);
}

TEST(WKWebViewFindString, MatchIndexDoesNotUpdateWithoutDetermineMatchIndexOption)
{
    RetainPtr findDelegate = adoptNS([[WKWebViewFindStringFindDelegate alloc] init]);
    RetainPtr configuration = adoptNS([[WKWebViewConfiguration alloc] init]);
    RetainPtr webView = adoptNS([[TestWKWebView alloc] initWithFrame:CGRectMake(0, 0, 300, 200) configuration:configuration.get() addToWindow:YES]);
    [webView synchronouslyLoadHTMLString:@"<p>hello</p><p>hello</p><p>hello</p>"];
    [webView _setFindDelegate:findDelegate.get()];

    [webView _findString:@"hello" options:_WKFindOptionsDetermineMatchIndex maxCount:maxCount];
    [findDelegate waitForFindResult];
    EXPECT_EQ(0, [findDelegate matchIndex]);

    [webView _findString:@"hello" options:_WKFindOptionsDetermineMatchIndex maxCount:maxCount];
    [findDelegate waitForFindResult];
    EXPECT_EQ(1, [findDelegate matchIndex]);

    [webView _findString:@"hello" options:0 maxCount:maxCount];
    [findDelegate waitForFindResult];
    EXPECT_FALSE([findDelegate didFail]);
    EXPECT_EQ(1, [findDelegate matchIndex]);
}

TEST(WKWebViewFindString, MatchIndexIsCorrectNavigatingWrapAround)
{
    RetainPtr findDelegate = adoptNS([[WKWebViewFindStringFindDelegate alloc] init]);
    RetainPtr configuration = adoptNS([[WKWebViewConfiguration alloc] init]);
    RetainPtr webView = adoptNS([[TestWKWebView alloc] initWithFrame:CGRectMake(0, 0, 300, 200) configuration:configuration.get() addToWindow:YES]);
    [webView synchronouslyLoadHTMLString:@"<p>hello</p><p>hello</p><p>hello</p>"];
    [webView _setFindDelegate:findDelegate.get()];

    auto findOptions = _WKFindOptionsWrapAround | _WKFindOptionsDetermineMatchIndex;

    [webView _findString:@"hello" options:findOptions maxCount:maxCount];
    [findDelegate waitForFindResult];
    EXPECT_EQ(0, [findDelegate matchIndex]);

    [webView _findString:@"hello" options:findOptions maxCount:maxCount];
    [findDelegate waitForFindResult];
    EXPECT_EQ(1, [findDelegate matchIndex]);

    [webView _findString:@"hello" options:findOptions maxCount:maxCount];
    [findDelegate waitForFindResult];
    EXPECT_EQ(2, [findDelegate matchIndex]);

    [webView _findString:@"hello" options:findOptions maxCount:maxCount];
    [findDelegate waitForFindResult];
    EXPECT_EQ(0, [findDelegate matchIndex]);
}

TEST(WKWebViewFindString, MatchIndexIsCorrectNavigatingWrapAroundBackwards)
{
    RetainPtr findDelegate = adoptNS([[WKWebViewFindStringFindDelegate alloc] init]);
    RetainPtr configuration = adoptNS([[WKWebViewConfiguration alloc] init]);
    RetainPtr webView = adoptNS([[TestWKWebView alloc] initWithFrame:CGRectMake(0, 0, 300, 200) configuration:configuration.get() addToWindow:YES]);
    [webView synchronouslyLoadHTMLString:@"<p>hello</p><p>hello</p><p>hello</p>"];
    [webView _setFindDelegate:findDelegate.get()];

    auto findOptions = _WKFindOptionsWrapAround | _WKFindOptionsDetermineMatchIndex;
    auto findOptionsBackwards =  findOptions | _WKFindOptionsBackwards;

    [webView _findString:@"hello" options:findOptions maxCount:maxCount];
    [findDelegate waitForFindResult];
    EXPECT_EQ(0, [findDelegate matchIndex]);

    [webView _findString:@"hello" options:findOptionsBackwards maxCount:maxCount];
    [findDelegate waitForFindResult];
    EXPECT_EQ(2, [findDelegate matchIndex]);

    [webView _findString:@"hello" options:findOptionsBackwards maxCount:maxCount];
    [findDelegate waitForFindResult];
    EXPECT_EQ(1, [findDelegate matchIndex]);

    [webView _findString:@"hello" options:findOptionsBackwards maxCount:maxCount];
    [findDelegate waitForFindResult];
    EXPECT_EQ(0, [findDelegate matchIndex]);
}

TEST(WKWebViewFindString, MatchIndexResetsWhenSearchStringChanges)
{
    RetainPtr findDelegate = adoptNS([[WKWebViewFindStringFindDelegate alloc] init]);
    RetainPtr configuration = adoptNS([[WKWebViewConfiguration alloc] init]);
    RetainPtr webView = adoptNS([[TestWKWebView alloc] initWithFrame:CGRectMake(0, 0, 300, 200) configuration:configuration.get() addToWindow:YES]);
    [webView synchronouslyLoadHTMLString:@"<p>word word</p>>"];
    [webView _setFindDelegate:findDelegate.get()];

    [webView _findString:@"w" options:_WKFindOptionsDetermineMatchIndex maxCount:maxCount];
    [findDelegate waitForFindResult];
    EXPECT_EQ(0, [findDelegate matchIndex]);

    [webView _findString:@"wo" options:_WKFindOptionsDetermineMatchIndex maxCount:maxCount];
    [findDelegate waitForFindResult];
    EXPECT_EQ(0, [findDelegate matchIndex]);

    [webView _findString:@"wor" options:_WKFindOptionsDetermineMatchIndex maxCount:maxCount];
    [findDelegate waitForFindResult];
    EXPECT_EQ(0, [findDelegate matchIndex]);

    [webView _findString:@"word" options:_WKFindOptionsDetermineMatchIndex maxCount:maxCount];
    [findDelegate waitForFindResult];
    EXPECT_EQ(0, [findDelegate matchIndex]);
}

TEST(WKWebViewFindString, MatchIndexIsCorrectWhenMatchesAreInUnselectableText)
{
    RetainPtr findDelegate = adoptNS([[WKWebViewFindStringFindDelegate alloc] init]);
    RetainPtr configuration = adoptNS([[WKWebViewConfiguration alloc] init]);
    RetainPtr webView = adoptNS([[TestWKWebView alloc] initWithFrame:CGRectMake(0, 0, 400, 200) configuration:configuration.get() addToWindow:YES]);
    [webView synchronouslyLoadHTMLString:@"<style>.none { user-select: none; -webkit-user-select: none; }</style>"
        "<table><tr><td>hello<td class=none>hello<tr><td>hello<td class=none>hello</table>"];
    [webView _setFindDelegate:findDelegate.get()];

    static constexpr auto options = static_cast<_WKFindOptions>(_WKFindOptionsDetermineMatchIndex | _WKFindOptionsWrapAround);
    for (NSInteger expectedIndex : { 0, 1, 2, 3, 0, 1 }) {
        [webView _findString:@"hello" options:options maxCount:maxCount];
        [findDelegate waitForFindResult];
        EXPECT_FALSE([findDelegate didFail]);
        EXPECT_EQ(4u, [findDelegate matchesCount]);
        EXPECT_EQ(expectedIndex, [findDelegate matchIndex]);
    }
}

TEST(WKWebViewFindString, MatchIndexIsCorrectNavigatingBackwardsThroughUnselectableText)
{
    RetainPtr findDelegate = adoptNS([[WKWebViewFindStringFindDelegate alloc] init]);
    RetainPtr configuration = adoptNS([[WKWebViewConfiguration alloc] init]);
    RetainPtr webView = adoptNS([[TestWKWebView alloc] initWithFrame:CGRectMake(0, 0, 400, 200) configuration:configuration.get() addToWindow:YES]);
    [webView synchronouslyLoadHTMLString:@"<style>.none { user-select: none; -webkit-user-select: none; }</style>"
        "<table><tr><td>hello<td class=none>hello<tr><td>hello<td class=none>hello</table>"];
    [webView _setFindDelegate:findDelegate.get()];

    static constexpr auto forwards = static_cast<_WKFindOptions>(_WKFindOptionsDetermineMatchIndex | _WKFindOptionsWrapAround);
    static constexpr auto backwards = static_cast<_WKFindOptions>(_WKFindOptionsDetermineMatchIndex | _WKFindOptionsWrapAround | _WKFindOptionsBackwards);
    for (auto [options, expectedIndex] : { std::pair { forwards, 0 }, { forwards, 1 }, { backwards, 0 }, { backwards, 3 }, { backwards, 2 } }) {
        [webView _findString:@"hello" options:options maxCount:maxCount];
        [findDelegate waitForFindResult];
        EXPECT_FALSE([findDelegate didFail]);
        EXPECT_EQ(expectedIndex, [findDelegate matchIndex]);
    }
}

} // namespace TestWebKitAPI
