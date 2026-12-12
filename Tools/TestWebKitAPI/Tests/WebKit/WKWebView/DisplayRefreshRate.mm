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

#if PLATFORM(MAC)

#import "Helpers/PlatformUtilities.h"
#import "Helpers/cocoa/TestWKWebView.h"
#import <WebKit/WKWebViewPrivateForTesting.h>
#import <wtf/RetainPtr.h>
#import <wtf/Scope.h>
#import <wtf/Vector.h>

static Vector<double> preferredRenderingUpdateIntervals(TestWKWebView *webView)
{
    __block Vector<double> result;
    __block bool done = false;
    [webView _preferredRenderingUpdateIntervalsForTesting:^(NSArray<NSNumber *> *intervals) {
        for (NSNumber *interval in intervals)
            result.append(interval.doubleValue);
        done = true;
    }];
    TestWebKitAPI::Util::run(&done);
    return result;
}

TEST(DisplayRefreshRate, PageFollowsRefreshRateChanges)
{
    RetainPtr webView = adoptNS([[TestWKWebView alloc] initWithFrame:NSMakeRect(0, 0, 800, 600)]);
    [webView synchronouslyLoadHTMLString:@"<body>Hello</body>"];

    auto restoreRefreshRate = makeScopeExit([&] {
        [webView _simulateDisplayRefreshRateChangeForTesting:0];
    });

    auto initialIntervals = preferredRenderingUpdateIntervals(webView.get());
    ASSERT_EQ(initialIntervals.size(), 1u);

    [webView _simulateDisplayRefreshRateChangeForTesting:50];
    auto intervals = preferredRenderingUpdateIntervals(webView.get());
    ASSERT_EQ(intervals.size(), 1u);
    EXPECT_NEAR(intervals[0], 1000. / 50, 0.01);

    [webView _simulateDisplayRefreshRateChangeForTesting:30];
    intervals = preferredRenderingUpdateIntervals(webView.get());
    ASSERT_EQ(intervals.size(), 1u);
    EXPECT_NEAR(intervals[0], 1000. / 30, 0.01);

    [webView _simulateDisplayRefreshRateChangeForTesting:0];
    intervals = preferredRenderingUpdateIntervals(webView.get());
    ASSERT_EQ(intervals.size(), 1u);
    EXPECT_EQ(intervals[0], initialIntervals[0]);
}

#endif // PLATFORM(MAC)
