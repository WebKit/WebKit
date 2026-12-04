/*
 * Copyright (C) 2021 Apple Inc. All rights reserved.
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

#import "InstanceMethodSwizzler.h"
#import "Helpers/PlatformUtilities.h"
#import "Helpers/Test.h"
#import "Helpers/cocoa/TestWKWebView.h"
#import "Helpers/cocoa/WKWebViewConfigurationExtras.h"
#import "Helpers/mac/WKWebViewForTestingImmediateActions.h"
#import <QuartzCore/QuartzCore.h>
#import <WebKit/WKPreferencesRefPrivate.h>
#import <WebKit/WKString.h>
#import <WebKit/WKWebViewPrivate.h>
#import <WebKit/_WKHitTestResult.h>
#import <pal/spi/cocoa/RevealSPI.h>
#import <pal/spi/mac/NSImmediateActionGestureRecognizerSPI.h>
#import <wtf/RetainPtr.h>

@interface RVPresentingContext (Internal)
@property (nonatomic, readonly, weak) id<RVPresenterHighlightDelegate> highlightDelegate;
@end

static RetainPtr<RVPresentingContext> lastPresentingContext;

@implementation RVPresentingContext (ImmediateActionTests)

- (instancetype)swizzled_initWithPointerLocationInView:(NSPoint)location inView:(NSView *)view highlightDelegate:(id<RVPresenterHighlightDelegate>)delegate
{
    lastPresentingContext = [self swizzled_initWithPointerLocationInView:location inView:view highlightDelegate:delegate];
    return lastPresentingContext.get();
}

@end

namespace TestWebKitAPI {

static void swizzlePresentingContextInitialization()
{
    auto originalMethod = class_getInstanceMethod(RVPresentingContext.class, @selector(initWithPointerLocationInView:inView:highlightDelegate:));
    auto swizzledMethod = class_getInstanceMethod(RVPresentingContext.class, @selector(swizzled_initWithPointerLocationInView:inView:highlightDelegate:));
    auto originalImplementation = method_getImplementation(originalMethod);
    auto swizzledImplementation = method_getImplementation(swizzledMethod);
    class_replaceMethod(RVPresentingContext.class, @selector(swizzled_initWithPointerLocationInView:inView:highlightDelegate:), originalImplementation, method_getTypeEncoding(originalMethod));
    class_replaceMethod(RVPresentingContext.class, @selector(initWithPointerLocationInView:inView:highlightDelegate:), swizzledImplementation, method_getTypeEncoding(swizzledMethod));
}

TEST(ImmediateActionTests, ImmediateActionOverText)
{
    swizzlePresentingContextInitialization();

    RetainPtr webView = adoptNS([[WKWebViewForTestingImmediateActions alloc] initWithFrame:NSMakeRect(0, 0, 500, 500)]);
    [webView synchronouslyLoadHTMLString:@"<div style='font-size: 32px;'>Foobar</div>"];

    auto [hitTestResult, actionType] = [webView simulateImmediateAction:NSMakePoint(16, 16)];
    EXPECT_NOT_NULL([webView immediateActionGesture].animationController);
    EXPECT_EQ(actionType, _WKImmediateActionLookupText);
    EXPECT_WK_STREQ([hitTestResult lookupText], "Foobar");
    EXPECT_NOT_NULL([lastPresentingContext highlightDelegate]);
}

TEST(ImmediateActionTests, ImmediateActionOverBody)
{
    RetainPtr webView = adoptNS([[WKWebViewForTestingImmediateActions alloc] initWithFrame:NSMakeRect(0, 0, 500, 500)]);
    [webView synchronouslyLoadHTMLString:@"<div style='font-size: 32px;'>Foobar</div>"];

    auto [hitTestResult, actionType] = [webView simulateImmediateAction:NSMakePoint(490, 490)];
    EXPECT_NULL([webView immediateActionGesture].animationController);
    EXPECT_EQ(actionType, _WKImmediateActionNone);
    EXPECT_EQ([hitTestResult lookupText].length, 0U);
}

#if ENABLE(IMAGE_ANALYSIS)

TEST(ImmediateActionTests, ImmediateActionOverImageOverlay)
{
    auto configuration = [WKWebViewConfiguration _test_configurationWithTestPlugInClassName:@"WebProcessPlugInWithInternals" configureJSCForTesting:YES];
    RetainPtr webView = adoptNS([[WKWebViewForTestingImmediateActions alloc] initWithFrame:NSMakeRect(0, 0, 500, 500) configuration:configuration]);
    [webView synchronouslyLoadTestPageNamed:@"simple-image-overlay"];

    auto [hitTestResult, actionType] = [webView simulateImmediateAction:NSMakePoint(50, 50)];
    EXPECT_NOT_NULL([webView immediateActionGesture].animationController);
    EXPECT_EQ(actionType, _WKImmediateActionLookupText);
    EXPECT_WK_STREQ([hitTestResult lookupText], "foobar");
}

#endif // ENABLE(IMAGE_ANALYSIS)

#if ENABLE(SPATIAL_PORTAL)

static CALayer *findLayerByClassName(CALayer *root, NSString *className)
{
    if ([NSStringFromClass([root class]) isEqualToString:className])
        return root;
    for (CALayer *sublayer in root.sublayers) {
        if (CALayer *found = findLayerByClassName(sublayer, className))
            return found;
    }
    return nil;
}

static bool cgImageHasVisiblePixels(CGImageRef image)
{
    if (!image)
        return false;
    size_t width = CGImageGetWidth(image);
    size_t height = CGImageGetHeight(image);
    if (!width || !height)
        return false;
    std::vector<uint8_t> pixels(width * height * 4, 0);
    RetainPtr colorSpace = adoptCF(CGColorSpaceCreateDeviceRGB());
    RetainPtr context = adoptCF(CGBitmapContextCreate(pixels.data(), width, height, 8, width * 4, colorSpace.get(), kCGImageAlphaPremultipliedLast));
    CGContextDrawImage(context.get(), CGRectMake(0, 0, width, height), image);
    for (size_t i = 3; i < pixels.size(); i += 4) {
        if (pixels[i] > 0)
            return true;
    }
    return false;
}

TEST(ImmediateActionTests, ImmediateActionOverPromotedPortalLink)
{
    auto *configuration = [WKWebViewConfiguration _test_configurationWithTestPlugInClassName:@"WebProcessPlugInWithInternals" configureJSCForTesting:YES];
    WKPreferencesSetBoolValueForKeyForTesting((WKPreferencesRef)configuration.preferences, true, adoptWK(WKStringCreateWithUTF8CString("ModelElementEnabled")).get());
    WKPreferencesSetBoolValueForKeyForTesting((WKPreferencesRef)configuration.preferences, true, adoptWK(WKStringCreateWithUTF8CString("SpatialPortalEnabled")).get());

    RetainPtr webView = adoptNS([[WKWebViewForTestingImmediateActions alloc] initWithFrame:NSMakeRect(0, 0, 500, 500) configuration:configuration]);
    [webView synchronouslyLoadHTMLString:@
        "<style>"
        "body { margin: 0; font: 16px/20px -apple-system, sans-serif; }"
        ".portal { spatial: portal; transform-style: preserve-3d; position: relative; width: 400px; height: 300px; }"
        ".card { position: absolute; inset: 0; transform-style: preserve-3d; transform: translateZ(-300px) rotateY(-45deg); }"
        "#shop { position: absolute; left: 280px; top: 200px; padding: 6px 16px; border-radius: 999px; background: #0071e3; color: white; text-decoration: none; }"
        "</style>"
        "<div class='portal'><div class='card'><a id='shop' href='https://www.apple.com'>Shop</a></div></div>"
    ];

    TestWebKitAPI::Util::waitFor([&] {
        NSNumber *count = [webView objectByEvaluatingJavaScript:@"internals.numberOfHostedPromotedChildrenInSpatialPortal(document.querySelector('.portal'))"];
        return [count intValue] == 1;
    });

    NSDictionary *rect = [webView objectByEvaluatingJavaScript:@"(() => { const r = document.getElementById('shop').getBoundingClientRect(); return { x: r.left, y: r.top, width: r.width, height: r.height }; })()"];
    CGFloat x = [rect[@"x"] doubleValue];
    CGFloat y = [rect[@"y"] doubleValue];
    CGFloat width = [rect[@"width"] doubleValue];
    CGFloat height = [rect[@"height"] doubleValue];

    // With translateZ(-300px) rotateY(-45deg), the link projects substantially inward toward the portal center (200, 150).
    EXPECT_LT(x, 270.0);
    EXPECT_LT(y, 198.0);

    NSPoint projectedCenter = NSMakePoint(x + width / 2.0, y + height / 2.0);
    auto [hitTestResult, actionType] = [webView simulateImmediateAction:projectedCenter];
    EXPECT_EQ(actionType, _WKImmediateActionLinkPreview);
    EXPECT_WK_STREQ([hitTestResult absoluteLinkURL].absoluteString, "https://www.apple.com/");

    NSRect elementBox = [hitTestResult elementBoundingBox];
    EXPECT_NEAR(CGRectGetMidX(elementBox), projectedCenter.x, 2.0);
    EXPECT_NEAR(CGRectGetMidY(elementBox), projectedCenter.y, 2.0);

    CALayer *indicatorLayer = findLayerByClassName([webView layer], @"WebTextIndicatorLayer");
    EXPECT_NOT_NULL(indicatorLayer);
    if (indicatorLayer) {
        EXPECT_TRUE(CGRectContainsRect(CGRectInset(elementBox, -3, -3), indicatorLayer.frame));
        CALayer *bounceLayer = indicatorLayer.sublayers.firstObject;
        CALayer *textLayer = [bounceLayer valueForKey:@"TextLayer"];
        EXPECT_NOT_NULL(textLayer);
        EXPECT_TRUE(cgImageHasVisiblePixels((CGImageRef)textLayer.contents));
    }
}

#endif // ENABLE(SPATIAL_PORTAL)

} // namespace TestWebKitAPI

#endif // PLATFORM(MAC)
