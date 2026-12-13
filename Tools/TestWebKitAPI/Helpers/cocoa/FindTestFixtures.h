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

#pragma once

#ifdef __cplusplus

#import "Helpers/cocoa/FindTestPage.h"
#import "Helpers/cocoa/SiteIsolationTestUtilities.h"
#import "Helpers/cocoa/TestNSBundleExtras.h"
#import <WebKit/WKWebViewConfiguration.h>
#import <wtf/text/MakeString.h>
#import <wtf/text/StringBuilder.h>

namespace TestWebKitAPI::FindTestFixtures {

inline FrameSpec singleFrame(const String& body)
{
    return { .body = body };
}

inline constexpr auto matchStyle { "<meta name='viewport' content='width=device-width, initial-scale=1'><style>body { margin: 0; background: white } p { position: absolute; margin: 0; font: 16px/20px monospace }</style>"_s };

inline FrameSpec mainAndChildFrame(const String& mainText, const String& childText)
{
    auto body { [](const String& text) {
        return makeString(matchStyle, "<p style='left: 20px; top: 20px'>"_s, text, "</p><p style='left: 20px; top: 60px'>"_s, text, "</p>"_s);
    } };
    return {
        .body = body(mainText),
        .children = { {
            .host = "b.com"_s,
            .body = body(childText),
            .iframeAttributes = "style='position: absolute; left: 100px; top: 150px; width: 400px; height: 300px; border: none'"_s,
        } },
    };
}

inline constexpr CGPoint mainDimPoint { 700, 100 };
inline constexpr CGPoint childDimPoint { 400, 350 };

// Internals' mock document overlay strokes a green rect 20 points wide whose left edge is centered 50 points in.
inline constexpr CGPoint documentOverlayStrokePoint { 50, 400 };

inline FrameSpec mainAndDisplayNoneChildFrame(const String& mainText, const String& childText)
{
    auto root { mainAndChildFrame(mainText, childText) };
    root.children[0].iframeAttributes = "style='display: none; position: absolute; left: 100px; top: 150px; width: 400px; height: 300px; border: none'"_s;
    return root;
}

// Courier advances 12 points at 20 pixels, so the match wraps after "matching".
inline constexpr auto wrappedMatchStyle { "<meta name='viewport' content='width=device-width, initial-scale=1'><style>body { margin: 0; background: white } p { position: absolute; margin: 0; font: 20px/25px Courier }</style>"_s };

inline String wrappedMatch(int left, int top)
{
    return makeString("<p style='left: "_s, left, "px; top: "_s, top, "px; width: 8ch'>matching text</p>"_s);
}

inline String wrappedMatchPage()
{
    return makeString(wrappedMatchStyle, wrappedMatch(40, 40), "<p style='left: 40px; top: 200px'>matching text</p>"_s);
}

inline FrameSpec wrappedMatchInChildFrame(const String& mainText = "nothing"_s)
{
    return {
        .body = makeString(matchStyle, "<p style='left: 20px; top: 20px'>"_s, mainText, "</p>"_s),
        .children = { {
            .host = "b.com"_s,
            .body = wrappedMatchPage(),
            .iframeAttributes = "style='position: absolute; left: 100px; top: 150px; width: 400px; height: 300px; border: none'"_s,
        } },
    };
}

inline FrameSpec wrappedMatchInMainAndChildFrame()
{
    auto root { wrappedMatchInChildFrame() };
    root.body = makeString(wrappedMatchStyle, wrappedMatch(40, 40));
    return root;
}

// At device scales 2 and 3, the tiles of the first three matches and of the child frame's match leave the tile coverage at a
// scroll to 4000.
inline FrameSpec matchesAtTopAndBottomOfTallPage()
{
    auto match { [](unsigned left, unsigned top) {
        return makeString("<p style='left: "_s, left, "px; top: "_s, top, "px'>hello</p>"_s);
    } };
    return {
        .body = makeString(matchStyle, match(20, 40), match(20, 400), match(20, 780), match(20, 5000), "<div style='height: 6000px'></div>"_s),
        .children = { {
            .host = "b.com"_s,
            .body = makeString(matchStyle, match(10, 20)),
            .iframeAttributes = "style='position: absolute; left: 420px; top: 200px; width: 300px; height: 100px; border: none'"_s,
        } },
    };
}

struct MatchGrid {
    CGPoint origin { 8, 8 };
    unsigned columns { 0 };
    unsigned rows { 0 };
    CGSize cellSize { 12, 14.5 };
    ASCIILiteral font { "5px Menlo"_s };
    ASCIILiteral token { "q"_s };
    unsigned columnStep { 1 };
    unsigned rowStep { 1 };
    String skipCell { "false"_s };
};

inline String matchGridMarkup(const MatchGrid& grid)
{
    return makeString("<div style='position: absolute; left: "_s, grid.origin.x, "px; top: "_s, grid.origin.y, "px; display: grid; grid-template-columns: repeat("_s, grid.columns, ", "_s, grid.cellSize.width, "px); grid-auto-rows: "_s, grid.cellSize.height, "px; font: "_s, grid.font, "; line-height: "_s, grid.cellSize.height, "px; white-space: pre'></div><script>(() => {"
        "    const grid = document.currentScript.previousElementSibling;"
        "    for (let row = 0; row < "_s, grid.rows, "; ++row) {"
        "        for (let column = 0; column < "_s, grid.columns, "; ++column) {"
        "            const x = "_s, grid.origin.x, " + column * "_s, grid.cellSize.width, ";"
        "            const y = "_s, grid.origin.y, " + row * "_s, grid.cellSize.height, ";"
        "            const keep = !(row % "_s, grid.rowStep, ") && !(column % "_s, grid.columnStep, ") && !("_s, grid.skipCell, ");"
        "            grid.appendChild(document.createElement('span')).textContent = keep ? '"_s, grid.token, "' : '';"
        "        }"
        "    }"
        "})()</script>"_s);
}

inline String gridPageMarkup(std::initializer_list<MatchGrid> grids, const String& otherMarkup = { })
{
    StringBuilder markup;
    markup.append("<meta name='viewport' content='width=device-width, initial-scale=1'><style>body { margin: 0; background: white } p { position: absolute; margin: 0; font: 16px/20px Menlo }</style>"_s, otherMarkup);
    for (auto& grid : grids)
        markup.append(matchGridMarkup(grid));
    return markup.toString();
}

using PathsAndMarkup = Vector<std::pair<String, String>>;

inline PathsAndMarkup rotatedChildFramePages()
{
    return {
        { "/main"_s, makeString(matchStyle, "<p style='left: 600px; top: 20px'>hello</p>"
            "<iframe src='https://b.com/child' style='position: absolute; left: 100.3px; top: 120.3px; width: 400px; height: 300px; border: 2px solid #545454; transform: rotate(8deg)'></iframe>"_s) },
        { "/child"_s, makeString(matchStyle, "<p id='first' style='left: 40px; top: 40px'>hello</p><p id='second' style='left: 200px; top: 200px'>hello</p>"_s) },
    };
}

// Layout puts the child frame's content box (40.3, 69.3) at (40, 69) while the child frame's layers are at (40.5, 69.5) at scale 2.
// Without site isolation, the child frame's text is also drawn at (40.5, 69.5), and only the holes are at (40, 69).
inline constexpr CGRect subpixelChildFrameContentBox { { 40.3, 69.3 }, { 460, 260 } };
inline constexpr CGPoint subpixelChildFrameBackgroundPoint { 390, 280 };
inline constexpr CGPoint subpixelMainFrameBackgroundPoint { 200, 30 };

inline PathsAndMarkup subpixelChildFramePages(bool hasGrandchildFrame)
{
    auto childMarkup { hasGrandchildFrame
        ? makeString(matchStyle, "<style>body { background: #ddeeff }</style>"
            "<iframe src='https://c.com/grandchild' style='position: absolute; left: 30.6px; top: 40.2px; width: 300px; height: 150px; border: 3px solid #3366cc'></iframe>"_s)
        : makeString(matchStyle, "<style>body { width: 1400px; height: 2000px }</style>"
            "<p style='left: 20px; top: 20px'>build</p><p style='left: 20px; top: 80px'>rebuild the build</p><p style='left: 200px; top: 1500px'>build below the fold</p>"
            "<p style='left: -24px; top: 140px'>build</p>"_s) };
    return {
        { "/main"_s, makeString(matchStyle, "<style>body { background: #ffeecc }</style><p style='left: 340px; top: 10px'>build</p>"
            "<iframe src='https://b.com/child' style='position: absolute; left: 20.3px; top: 49.3px; width: 460px; height: 260px; border: 8px solid #cc3333; padding: 12px; border-radius: 40px'></iframe>"_s) },
        { "/child"_s, WTF::move(childMarkup) },
        { "/grandchild"_s, makeString(matchStyle, "<p style='left: 10px; top: 10px'>build</p><p style='left: 10px; top: 60px'>build again</p>"_s) },
    };
}

// At a page scale of 1, a short document leaves the web process find overlay layer untiled.
inline String smallDocumentMarkup(int documentHeight, int secondRowTop)
{
    StringBuilder markup;
    markup.append(matchStyle, "<style>body { height: "_s, documentHeight, "px } p { font: 20px/21px Menlo; white-space: pre }</style>"_s);
    for (int top : { 100, secondRowTop }) {
        for (int left : { 60, 480 })
            markup.append("<p style='left: "_s, left, "px; top: "_s, top, "px'>hellohellohello\nhello\nhellohello\nhello\nhellohellohello\nhellohello</p>"_s);
    }
    return markup.toString();
}

// One paint rect has more than 20 match rects and another has fewer, so the painter draws in both of its modes.
inline String densePaintRectMarkup()
{
    return makeString(matchStyle, "<style>body { height: 3000px } p { font: 20px/21px Menlo; white-space: pre }</style>"
        "<p style='left: 40px; top: 40px'><script>document.currentScript.parentElement.textContent = Array.from({ length: 21 }, (_, line) => line % 2 ? 'hello' : 'hellohello').join('\\n')</script></p>"
        "<p style='left: 260px; top: 300px'>hellohellohello\nhello\nhellohello</p>"
        "<p style='left: 540px; top: 300px'>hellohellohello\nhello\nhellohello</p>"_s);
}

// Adding the class "pulsing" to #pulse causes a layer tree commit at every rendering update without changing what the find overlay draws.
inline FrameSpec pulsingGridInMainAndChildFrame(const MatchGrid& grid)
{
    static constexpr auto animationMarkup { "<style>@keyframes pulse { from { background: red } to { background: blue } } .pulsing { animation: pulse 100ms infinite alternate }</style>"
        "<div id='pulse' style='position: absolute; left: 300px; top: 20px; width: 20px; height: 20px'></div>"_s };
    return {
        .body = gridPageMarkup({ grid }, animationMarkup),
        .children = { { .host = "b.com"_s, .body = gridPageMarkup({ grid }, animationMarkup), .iframeAttributes = "style='position: absolute; left: 400px; top: 150px; width: 380px; height: 300px; border: none'"_s } },
    };
}

inline constexpr uint64_t maximumLayerQueriesPerRootUnderLock { 24 };

struct DecoratedChildFrame {
    ASCIILiteral mainMarkup;
    Vector<CGPoint> pointsInView;
    Vector<CGPoint> pointsInChildFrame;
};

inline DecoratedChildFrame decoratedChildFrame()
{
    return {
        "<style>body { margin: 0; background: white }"
            "#cover { position: absolute; left: 330px; top: 160px; width: 150px; height: 100px; background: #3366cc; z-index: 1 }</style><div id='cover'></div>"
            "<iframe src='https://b.com/child' style='position: absolute; left: 20px; top: 40px; width: 500px; height: 300px; border: 2px solid #545454'></iframe>"_s,
        { { 405, 210 }, { 21, 150 }, { 700, 400 } }, { { 150, 250 }, { 325, 175 } },
    };
}

inline PathsAndMarkup decoratedChildFramePages(const DecoratedChildFrame& childFrame)
{
    static constexpr auto viewportMarkup { "<meta name='viewport' content='width=device-width, initial-scale=1'>"_s };
    return {
        { "/main"_s, makeString(viewportMarkup, "<p style='position: absolute; left: 600px; top: 20px; margin: 0; font: 16px/20px monospace'>hello</p>"_s, childFrame.mainMarkup) },
        { "/child"_s, makeString(viewportMarkup, "<style>body { margin: 0; width: 1400px; height: 2000px; background: white }"
            "p { position: absolute; margin: 0; font: 16px/20px monospace }"
            "#fixed { position: fixed; left: 300px; top: 150px; width: 50px; height: 50px; background: #33aa33 }</style>"
            "<p style='left: 20px; top: 20px'>hello</p><p style='left: 20px; top: 80px'>hello</p><div id='fixed'></div>"_s) },
    };
}

inline FrameSpec sameOriginChild()
{
    return { .body = "<p>hello</p>"_s, .children = { { .body = "<p>hello</p>"_s } } };
}

inline FrameSpec crossOriginChild()
{
    return { .body = "<p>hello</p>"_s, .children = { { .host = "b.com"_s, .body = "<p>hello</p>"_s } } };
}

inline FrameSpec nestedABA()
{
    return {
        .body = "<p>hello</p>"_s,
        .children = { { .host = "b.com"_s, .body = "<p>hello</p>"_s, .children = { { .body = "<p>hello</p>"_s } } } },
    };
}

inline FrameSpec nestedABAWithViewport()
{
    auto body { makeString(matchStyle, "<p style='left: 20px; top: 20px'>hello</p>"_s) };
    return {
        .body = body,
        .children = { {
            .host = "b.com"_s,
            .body = body,
            .iframeAttributes = "style='position: absolute; left: 100px; top: 150px; width: 400px; height: 300px; border: none'"_s,
            .children = { { .body = body, .iframeAttributes = "style='position: absolute; left: 20px; top: 100px; width: 300px; height: 150px; border: none'"_s } },
        } },
    };
}

inline FrameSpec emptyChildFrames()
{
    return {
        .body = "<p>hello</p>"_s,
        .children = {
            { .host = "b.com"_s, .body = "<p>nothing here</p>"_s },
            { .host = "c.com"_s, .body = "<p>hello</p>"_s },
            { .host = "d.com"_s, .body = "<p>nothing here</p>"_s },
        },
    };
}

inline FrameSpec hiddenChildFrame()
{
    return { .body = "<p>hello</p>"_s, .children = { { .host = "b.com"_s, .body = "<p>hello</p>"_s, .iframeAttributes = "style='display: none'"_s } } };
}

inline FrameSpec childFrameInZeroHeightClipper()
{
    return { .body = "<p>hello</p>"_s, .children = { { .host = "b.com"_s, .body = "<p>hello</p>"_s, .iframeContainerStyle = "overflow: hidden; height: 0"_s } } };
}

inline FrameSpec absolutelyPositionedChildFrameInZeroHeightClipper()
{
    return { .body = "<p>hello</p>"_s, .children = { { .host = "b.com"_s, .body = "<p>hello</p>"_s, .iframeAttributes = "style='position: absolute'"_s, .iframeContainerStyle = "overflow: hidden; height: 0"_s } } };
}

inline FrameSpec grandchildOfChildFrameInZeroHeightClipper()
{
    return {
        .body = "<p>hello</p>"_s,
        .children = { { .host = "b.com"_s, .body = "<p>hello</p>"_s, .children = { { .host = "c.com"_s, .body = "<p>hello</p>"_s } }, .iframeContainerStyle = "overflow: hidden; height: 0"_s } },
    };
}

inline FrameSpec zeroSizeChildFrame()
{
    return { .body = "<p>hello</p>"_s, .children = { { .host = "b.com"_s, .body = "<p>hello</p>"_s, .iframeAttributes = "style='width: 0; height: 0'"_s } } };
}

inline FrameSpec grandchildOfHiddenChildFrame()
{
    return {
        .body = "<p>hello</p>"_s,
        .children = { { .host = "b.com"_s, .body = "<p>hello</p>"_s, .iframeAttributes = "style='display: none'"_s, .children = { { .host = "c.com"_s, .body = "<p>hello</p>"_s } } } },
    };
}

inline FrameSpec matchOnlyInChild()
{
    return { .body = "<p>nothing here</p>"_s, .children = { { .host = "b.com"_s, .body = "<p>hello</p>"_s } } };
}

inline FrameSpec matchesInEveryFrame()
{
    return {
        .body = "<p>hello</p>"_s,
        .children = {
            { .host = "b.com"_s, .body = "<p>hello</p>"_s },
            { .host = "c.com"_s, .body = "<p>hello</p>"_s },
            { .host = "d.com"_s, .body = "<p>hello</p>"_s },
        },
    };
}

inline FrameSpec shadowDOM()
{
    return singleFrame("<div id='host'></div><script>host.attachShadow({ mode: 'open' }).innerHTML = '<p>hello</p>';</script>"_s);
}

inline FrameSpec textControls()
{
    return singleFrame("<input value='hello'><textarea>hello</textarea>"_s);
}

inline FrameSpec contentEditable()
{
    return singleFrame("<div contenteditable>hello</div>"_s);
}

inline FrameSpec closedDetails()
{
    return singleFrame("<details><summary>summary</summary>hello</details>"_s);
}

inline FrameSpec hiddenUntilFound()
{
    return singleFrame("<div hidden='until-found'>hello</div>"_s);
}

inline FrameSpec userSelectNone()
{
    return singleFrame("<p style='user-select: none'>hello</p>"_s);
}

inline FrameSpec crossOriginChildWithCaptionedVideo()
{
    return {
        .body = "<p>hello</p>"_s,
        .children = { {
            .host = "b.com"_s,
            .body = "<video src='/test.mp4'></video><script>"
                "const track = document.querySelector('video').addTextTrack('captions', 'English', 'en');"
                "track.mode = 'showing';"
                "track.addCue(new VTTCue(2, 3, 'hello'));"
                "</script>"_s,
        } },
    };
}

inline HTTPServer::ResponseMap testBundleResource(NSString *extension, ASCIILiteral mimeType)
{
    HTTPResponse response { { { "Content-Type"_s, mimeType } }, [NSData dataWithContentsOfURL:[NSBundle.test_resourcesBundle URLForResource:@"test" withExtension:extension]] };
    HTTPServer::ResponseMap resources;
    resources.add(makeString("/test."_s, String(extension)), WTF::move(response));
    return resources;
}

inline HTTPServer::ResponseMap captionedVideoResources()
{
    return testBundleResource(@"mp4", "video/mp4"_s);
}

inline FrameSpec crossOriginChildPDF()
{
    return { .body = "<iframe src='https://b.com/test.pdf' style='width: 600px; height: 500px'></iframe>"_s };
}

inline HTTPServer::ResponseMap pdfResources()
{
    return testBundleResource(@"pdf", "application/pdf"_s);
}

inline RetainPtr<WKWebViewConfiguration> findInVideoConfiguration()
{
    RetainPtr configuration = adoptNS([WKWebViewConfiguration new]);
    setFeatureEnabled(configuration.get(), @"FindInVideoEnabled", true);
    return configuration;
}

inline FrameSpec positionedMatchInEachFrameWithTail()
{
    return {
        .body = "<body style='margin: 0'><p style='position: absolute; left: 20px; top: 40px; margin: 0'>hello</p><div id='tail' style='position: absolute; top: 3000px'>tail</div>"_s,
        .children = { {
            .host = "b.com"_s,
            .body = "<body style='margin: 0'><p style='position: absolute; left: 10px; top: 30px; margin: 0'>hello</p><div id='tail' style='position: absolute; top: 2000px'>tail</div>"_s,
            .iframeAttributes = "style='position: absolute; left: 100px; top: 200px; width: 400px; height: 300px; border: none'"_s,
        } },
    };
}

inline FrameSpec paragraphsInThreeCrossSiteFrames()
{
    static constexpr auto paragraphsScript { "<body style='margin: 0'><script>function addParagraphs(count) { for (let i = 0; i < count; ++i) document.body.appendChild(document.createElement('p')).textContent = 'hello'; } "_s };
    return {
        .body = "<p>nothing here</p>"_s,
        .children = {
            { .host = "b.com"_s, .body = makeString(paragraphsScript, "addParagraphs(3);</script>"_s), .iframeAttributes = "style='height: 300px'"_s },
            { .host = "c.com"_s, .body = makeString(paragraphsScript, "addParagraphs(4);</script>"_s), .iframeAttributes = "style='height: 300px'"_s },
            { .host = "d.com"_s, .body = makeString(paragraphsScript, "addParagraphs(5);</script>"_s), .iframeAttributes = "style='height: 300px'"_s },
        },
    };
}

inline FrameSpec sameSiteChildFrameInScrollablePage()
{
    return {
        .body = "<meta name='viewport' content='width=device-width, initial-scale=1'><body style='margin: 0; height: 3000px'><p style='position: absolute; left: 20px; top: 40px; margin: 0'>world</p>"_s,
        .children = { {
            .body = "<body style='margin: 0'><p style='position: absolute; left: 10px; top: 250px; margin: 0'>hello</p>"_s,
            .iframeAttributes = "style='position: absolute; left: 100px; top: 400px; width: 400px; height: 300px; border: none'"_s,
        } },
    };
}

} // namespace TestWebKitAPI::FindTestFixtures

#endif // __cplusplus
