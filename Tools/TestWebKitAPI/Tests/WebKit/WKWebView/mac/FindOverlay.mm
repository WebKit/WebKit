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

#import "Helpers/Test.h"
#import "Helpers/Utilities.h"
#import "Helpers/cocoa/CGImagePixelReader.h"
#import "Helpers/cocoa/FindTestFixtures.h"
#import "Helpers/cocoa/PrivateFindSPITester.h"
#import "Helpers/cocoa/TestWKWebView.h"
#import <WebCore/Color.h>
#import <WebKit/WKWebViewPrivate.h>
#import <wtf/RetainPtr.h>

namespace TestWebKitAPI {

class FindOverlay : public ::testing::TestWithParam<SiteIsolation> {
protected:
    enum class Expected : uint8_t { Dim, White, Shadow };
    struct PixelSample {
        ASCIILiteral description;
        CGPoint point;
        Expected expected;
    };

    static constexpr auto safariFindOptions { static_cast<_WKFindOptions>(_WKFindOptionsCaseInsensitive | _WKFindOptionsWrapAround | _WKFindOptionsShowFindIndicator | _WKFindOptionsDetermineMatchIndex | _WKFindOptionsShowOverlay) };

    // The overlay fills with SRGBA(26, 26, 26, 64), which reads 255 - 229 * 64 / 255 in every channel over white, so on a white page the red channel stands for the whole pixel.
    static constexpr int dimOverWhite { 198 };

    static RetainPtr<CGImageRef> windowSnapshot(TestWKWebView *webView)
    {
        NSWindow *window { [webView window] };
        CGFloat scale { [window backingScaleFactor] };
        RetainPtr<CGImageRef> image;
        // The first capture of a window that just appeared can be larger than the window, which would offset every point.
        bool hasWindowSize { Util::waitFor([&] {
            [webView waitForWindowRendering];
            RetainPtr snapshot { adoptNS([webView _windowSnapshotInRect:CGRectNull withOptions:kCGWindowImageBoundsIgnoreFraming]) };
            image = [snapshot CGImageForProposedRect:nil context:nil hints:nil];
            return image
                && CGImageGetWidth(image.get()) == static_cast<size_t>(NSWidth([window frame]) * scale)
                && CGImageGetHeight(image.get()) == static_cast<size_t>(NSHeight([window frame]) * scale);
        }, 20) };
        return hasWindowSize ? image : nullptr;
    }

    // Averaged over the device pixels of a one point square, so that values hold at device scales 1 and 2.
    static Vector<int> windowRedValues(TestWKWebView *webView, const Vector<CGPoint>& pointsInView)
    {
        RetainPtr image { windowSnapshot(webView) };
        if (!image)
            return { };

        CGImagePixelReader reader { image.get() };
        long scale { std::lround([[webView window] backingScaleFactor]) };
        CGFloat windowHeight { NSHeight([[webView window] frame]) };
        return WTF::map(pointsInView, [&](CGPoint pointInView) {
            NSPoint pointInWindow { [webView convertPoint:pointInView toView:nil] };
            long left { std::lround(pointInWindow.x * scale) };
            long top { std::lround((windowHeight - pointInWindow.y) * scale) };
            if (left < 0 || top < 0 || left + scale > static_cast<long>(reader.width()) || top + scale > static_cast<long>(reader.height()))
                return -1;

            long sum { 0 };
            for (long y = top; y < top + scale; ++y) {
                for (long x = left; x < left + scale; ++x) {
                    auto color { reader.at(static_cast<unsigned>(x), static_cast<unsigned>(y)).tryGetAsSRGBABytes() };
                    sum += color ? color->resolved().red : 0;
                }
            }
            return static_cast<int>(std::lround(static_cast<double>(sum) / (scale * scale)));
        });
    }
};

INSTANTIATE_TEST_SUITE_P(FindInPage, FindOverlay, testing::Values(SiteIsolation::Off, SiteIsolation::On), [](auto& info) {
    return std::string { info.param == SiteIsolation::On ? "SiteIsolation" : "NoSiteIsolation" };
});

TEST_P(FindOverlay, SingleFrameDimsPageAndRingsMatches)
{
    // Enough matches below the fold that painting every rect, not only those near the dirty rect, rounds the cluster differently.
    FindTestPage page { FindTestFixtures::singleFrame("<style>"
        "body { margin: 0; height: 3000px; background: white; }"
        "p { position: absolute; margin: 0; font: 20px/25px monospace; }"
        "</style>"
        "<p style='left: 40px; top: 40px'>hello</p>"
        "<p style='left: 40px; top: 200px'>hello</p>"
        "<p style='left: 200px; top: 300px; line-height: 21px'>hellohellohello<br>hello<br>hellohello</p>"
        "<p style='left: 40px; top: 2000px; width: 720px'>hello hello hello hello hello hello hello hello hello hello hello hello "
        "hello hello hello hello hello hello hello hello hello hello hello hello</p>"_s), GetParam() };
    TestWKWebView *webView { page.webView() };
    PrivateFindSPITester find { webView };

    // Rings are opaque white and holes show the white page. The shadow is black at half alpha, so it darkens the dim
    // next to each ring, and where a rounded corner leaves no ring, but by at most half.
    static constexpr std::array samples {
        PixelSample { "dim over white"_s, { 600, 100 }, Expected::Dim },
        PixelSample { "hole"_s, { 60, 205 }, Expected::White },
        PixelSample { "ring above the hole"_s, { 60, 200 }, Expected::White },
        PixelSample { "shadow above the hole"_s, { 60, 199 }, Expected::Shadow },
        PixelSample { "dim above the shadow"_s, { 60, 198 }, Expected::Dim },
        PixelSample { "ring left of the hole"_s, { 39, 206 }, Expected::White },
        PixelSample { "shadow left of the hole"_s, { 38, 206 }, Expected::Shadow },
        PixelSample { "dim left of the shadow"_s, { 37, 206 }, Expected::Dim },
        PixelSample { "rounded corner above the hole"_s, { 40, 200 }, Expected::Shadow },
        PixelSample { "rounded corner left of the hole"_s, { 39, 201 }, Expected::Shadow },
        PixelSample { "ring left of where the first and second lines of the cluster overlap"_s, { 199, 322 }, Expected::White },
        PixelSample { "ring left of where the second and third lines of the cluster overlap"_s, { 199, 343 }, Expected::White },
        PixelSample { "between the first and second lines of the cluster"_s, { 205, 322 }, Expected::White },
        PixelSample { "ring below the first line of the cluster"_s, { 300, 322 }, Expected::White },
        PixelSample { "shadow below the first line of the cluster"_s, { 300, 323 }, Expected::Shadow },
        PixelSample { "shadow in the concave corner of the cluster"_s, { 262, 323 }, Expected::Shadow },
        PixelSample { "shadow below the concave corner of the cluster"_s, { 261, 324 }, Expected::Shadow },
        PixelSample { "shadow right of the second line of the cluster"_s, { 261, 332 }, Expected::Shadow },
        PixelSample { "dim right of the second line of the cluster"_s, { 300, 332 }, Expected::Dim },
    };

    NSArray<NSNumber *> *viewportWidths { [webView objectByEvaluatingJavaScript:@"[innerWidth, document.documentElement.clientWidth]"] };
    CGFloat clientWidth { [viewportWidths[1] doubleValue] };
    CGFloat scrollbarWidth { [viewportWidths[0] doubleValue] - clientWidth };
    ASSERT_GT(scrollbarWidth, 0);
    CGFloat scrollbarX { clientWidth + scrollbarWidth / 2 };

    auto points { WTF::map(samples, [](auto& sample) {
        return sample.point;
    }) };
    points.appendList({ CGPoint { scrollbarX, 40 }, CGPoint { scrollbarX, 300 } });

    // Two equal captures in a row, so that nothing is read while the page draws or the overlay fades in.
    auto stableValues { [webView, &points](NOESCAPE const Function<bool(const Vector<int>&)>& showsExpectedState) {
        Vector<int> values;
        Vector<int> previousValues;
        EXPECT_TRUE(Util::waitFor([&] {
            previousValues = std::exchange(values, windowRedValues(webView, points));
            return values.size() == points.size() && values == previousValues && showsExpectedState(values);
        }));
        return values;
    } };

    auto valuesBeforeFind { stableValues([](auto& capturedValues) {
        return capturedValues[0] == 255;
    }) };
    ASSERT_EQ(valuesBeforeFind.size(), points.size());

    EXPECT_EQ(find.findString(@"hello", safariFindOptions).matchCount, 32u);

    auto values { stableValues([&](auto& capturedValues) {
        return capturedValues[0] <= dimOverWhite + 2;
    }) };
    ASSERT_EQ(values.size(), points.size());
    int dim { values[0] };
    for (size_t i = 0; i < samples.size(); ++i) {
        auto& sample { samples[i] };
        switch (sample.expected) {
        case Expected::Dim:
            EXPECT_NEAR(values[i], dimOverWhite, 2) << sample.description.characters() << " at (" << sample.point.x << ", " << sample.point.y << ")";
            break;
        case Expected::White:
            EXPECT_GE(values[i], 253) << sample.description.characters() << " at (" << sample.point.x << ", " << sample.point.y << ")";
            break;
        case Expected::Shadow:
            EXPECT_LE(values[i], dim - 3) << sample.description.characters() << " at (" << sample.point.x << ", " << sample.point.y << ")";
            EXPECT_GE(values[i], dim / 2) << sample.description.characters() << " at (" << sample.point.x << ", " << sample.point.y << ")";
            break;
        }
    }
    for (size_t i = samples.size(); i < points.size(); ++i)
        EXPECT_EQ(values[i], valuesBeforeFind[i]) << "scrollbar at (" << points[i].x << ", " << points[i].y << ")";
}

TEST_P(FindOverlay, CrossOriginChildFrameMatchHasHole)
{
    FrameSpec spec {
        .body = "<style>body { margin: 0; background: white; }</style><p style='position: absolute; left: 600px; top: 20px; margin: 0'>hello</p>"_s,
        .children = { {
            .host = "b.com"_s,
            .body = "<style>body { margin: 0; background: white; }"
                "p { position: absolute; margin: 0; left: 20px; top: 30px; font: 20px/25px monospace; }</style><p>hello</p>"_s,
            .iframeAttributes = "style='position: absolute; left: 100px; top: 100px; width: 400px; height: 200px; border: 0'"_s,
        } },
    };
    FindTestPage page { spec, GetParam() };
    TestWKWebView *webView { page.webView() };
    PrivateFindSPITester find { webView };

    constexpr CGPoint outsideIFrame { 600, 200 };
    constexpr CGPoint insideIFrameAwayFromMatch { 400, 250 };
    constexpr CGPoint insideMatchAboveGlyphs { 150, 132 };
    Vector<CGPoint> points { outsideIFrame, insideIFrameAwayFromMatch, insideMatchAboveGlyphs };

    auto stableValues { [webView, &points](NOESCAPE const Function<bool(const Vector<int>&)>& showsExpectedState) {
        Vector<int> values;
        Vector<int> previousValues;
        EXPECT_TRUE(Util::waitFor([&] {
            previousValues = std::exchange(values, windowRedValues(webView, points));
            return values.size() == points.size() && values == previousValues && showsExpectedState(values);
        }));
        return values;
    } };

    EXPECT_EQ(find.findString(@"hello", safariFindOptions).matchCount, 2u);

    auto values { stableValues([&](auto& capturedValues) {
        return capturedValues[0] <= dimOverWhite + 2;
    }) };
    ASSERT_EQ(values.size(), points.size());
    EXPECT_NEAR(values[0], dimOverWhite, 2) << "dim over the main frame";
    EXPECT_NEAR(values[1], dimOverWhite, 2) << "dim over the child frame away from the match";
    EXPECT_GE(values[2], 253) << "hole over the match in the cross-origin child frame";
}

} // namespace TestWebKitAPI

#endif // PLATFORM(MAC)
