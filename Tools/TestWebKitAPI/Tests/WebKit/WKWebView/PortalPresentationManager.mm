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

#if ENABLE(MODEL_CONTEXT)

#import "Helpers/PlatformUtilities.h"
#import "Helpers/Test.h"
#import "Helpers/cocoa/TestWKWebView.h"
#import <WebCore/ModelContext.h>
#import <WebKit/WKWebViewPrivateForTesting.h>
#import <wtf/RetainPtr.h>
#import <wtf/Vector.h>

@interface PortalPresentationTestObserver : NSObject
- (const Vector<WebCore::ModelRenderingStrategy>&)changes;
- (void)renderingStrategyDidChange:(WebCore::ModelRenderingStrategy)renderingStrategy;
@end

@implementation PortalPresentationTestObserver {
    Vector<WebCore::ModelRenderingStrategy> _changes;
}

- (const Vector<WebCore::ModelRenderingStrategy>&)changes
{
    return _changes;
}

- (void)renderingStrategyDidChange:(WebCore::ModelRenderingStrategy)renderingStrategy
{
    _changes.append(renderingStrategy);
}

@end

namespace TestWebKitAPI {

static RetainPtr<TestWKWebView> createWebViewWithPage()
{
    RetainPtr webView = adoptNS([[TestWKWebView alloc] initWithFrame:CGRectMake(0, 0, 100, 100)]);
    [webView synchronouslyLoadHTMLString:@"<body></body>"];
    return webView;
}

TEST(PortalPresentationManager, DefaultRenderingStrategy)
{
    RetainPtr webView = createWebViewWithPage();
#if PLATFORM(VISION)
    EXPECT_WK_STREQ([webView _modelRenderingStrategyForTesting], "hosted");
#else
    EXPECT_WK_STREQ([webView _modelRenderingStrategyForTesting], "composited");
#endif
}

TEST(PortalPresentationManager, SetRenderingStrategy)
{
    RetainPtr webView = createWebViewWithPage();
    [webView _setModelRenderingStrategyForTesting:@"hosted"];
    EXPECT_WK_STREQ([webView _modelRenderingStrategyForTesting], "hosted");
    [webView _setModelRenderingStrategyForTesting:@"composited"];
    EXPECT_WK_STREQ([webView _modelRenderingStrategyForTesting], "composited");
    [webView _setModelRenderingStrategyForTesting:@"unknown"];
    EXPECT_WK_STREQ([webView _modelRenderingStrategyForTesting], "composited");
}

TEST(PortalPresentationManager, ObserversReceiveTheRenderingStrategy)
{
    RetainPtr webView = createWebViewWithPage();
    [webView _setModelRenderingStrategyForTesting:@"composited"];

    RetainPtr first = adoptNS([[PortalPresentationTestObserver alloc] init]);
    RetainPtr second = adoptNS([[PortalPresentationTestObserver alloc] init]);
    [webView _addModelRenderingStrategyObserverForTesting:first.get()];
    [webView _addModelRenderingStrategyObserverForTesting:second.get()];

    [webView _setModelRenderingStrategyForTesting:@"composited"];
    EXPECT_TRUE([first changes].isEmpty());
    EXPECT_TRUE([second changes].isEmpty());

    [webView _setModelRenderingStrategyForTesting:@"hosted"];
    EXPECT_EQ([first changes], Vector { WebCore::ModelRenderingStrategy::Hosted });
    EXPECT_EQ([second changes], Vector { WebCore::ModelRenderingStrategy::Hosted });

    [webView _removeModelRenderingStrategyObserverForTesting:second.get()];
    [webView _setModelRenderingStrategyForTesting:@"composited"];
    EXPECT_EQ([first changes], (Vector { WebCore::ModelRenderingStrategy::Hosted, WebCore::ModelRenderingStrategy::Composited }));
    EXPECT_EQ([second changes], Vector { WebCore::ModelRenderingStrategy::Hosted });
}

} // namespace TestWebKitAPI

#endif // ENABLE(MODEL_CONTEXT)
