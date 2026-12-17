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

// Overflown from SiteIsolation.mm. This file is unified with SiteIsolation.mm
// and its neighbors, so it must not rely on their file-scope helpers or reuse their names.
// Helpers shared between these files live in Helpers/cocoa/SiteIsolationTestUtilities.h.

#import "config.h"

#import "Helpers/PlatformUtilities.h"
#import "Helpers/Test.h"
#import "Helpers/Utilities.h"
#import "Helpers/cocoa/CGImagePixelReader.h"
#import "Helpers/cocoa/HTTPServer.h"
#import "Helpers/cocoa/SiteIsolationTestUtilities.h"
#import "Helpers/cocoa/TestCocoa.h"
#import "Helpers/cocoa/TestNavigationDelegate.h"
#import "Helpers/cocoa/TestResourceLoadDelegate.h"
#import "Helpers/cocoa/TestUIDelegate.h"
#import "Helpers/cocoa/TestWKWebView.h"
#import "Helpers/cocoa/WKWebViewConfigurationExtras.h"
#import "InstanceMethodSwizzler.h"
#import "WKWebViewFindStringFindDelegate.h"
#import <UniformTypeIdentifiers/UniformTypeIdentifiers.h>
#import <WebCore/Color.h>
#import <WebCore/FontCocoa.h>
#import <WebKit/WKContentWorldPrivate.h>
#import <WebKit/WKData.h>
#import <WebKit/WKFrame.h>
#import <WebKit/WKFrameInfoPrivate.h>
#import <WebKit/WKHitTestResult.h>
#import <WebKit/WKJSHandle.h>
#import <WebKit/WKMenuItemIdentifiersPrivate.h>
#import <WebKit/WKNavigationActionPrivate.h>
#import <WebKit/WKPage.h>
#import <WebKit/WKPageFindMatchesClient.h>
#import <WebKit/WKPreferencesPrivate.h>
#import <WebKit/WKProcessPoolPrivate.h>
#import <WebKit/WKSnapshotConfigurationPrivate.h>
#import <WebKit/WKStringCF.h>
#import <WebKit/WKUIDelegatePrivate.h>
#import <WebKit/WKURL.h>
#import <WebKit/WKWebViewConfigurationPrivate.h>
#import <WebKit/WKWebViewPrivate.h>
#import <WebKit/WKWebViewPrivateForTesting.h>
#import <WebKit/WKWebpagePreferencesPrivate.h>
#import <WebKit/WKWebsiteDataStorePrivate.h>
#import <WebKit/_WKAppHighlight.h>
#import <WebKit/_WKAppHighlightDelegate.h>
#import <WebKit/_WKAttachment.h>
#import <WebKit/_WKContentWorldConfiguration.h>
#import <WebKit/_WKFrameHandle.h>
#import <WebKit/_WKFrameTreeNode.h>
#import <WebKit/_WKOverlayScrollbarStyle.h>
#import <WebKit/_WKResourceLoadInfo.h>
#import <WebKit/_WKTargetedElementInfo.h>
#import <WebKit/_WKTargetedElementRequest.h>
#import <WebKit/_WKTextPreview.h>
#import <WebKit/_WKWebsiteDataStoreConfiguration.h>
#if PLATFORM(MAC)
#import <pal/spi/mac/NSTextInputContextSPI.h>
#endif
#import <pal/spi/cocoa/WritingToolsSPI.h>
#import <wtf/BlockPtr.h>
#import <wtf/Function.h>
#import <wtf/RetainPtr.h>
#import <wtf/cocoa/TypeCastsCocoa.h>
#import <wtf/darwin/DispatchExtras.h>
#import <wtf/text/MakeString.h>

#import <pal/cocoa/AVFoundationSoftLink.h>

#if PLATFORM(IOS_FAMILY)
#import "Helpers/cocoa/PasteboardUtilities.h"
#import "Helpers/ios/TestUIMenuBuilder.h"
#import "TestInputDelegate.h"
#import "UIKitSPIForTesting.h"
#import <WebCore/LocalizedStrings.h>
#import <WebKit/_WKTextInputContext.h>

@interface WKContentView (SiteIsolationTapRedispatch)
- (void)_singleTapIdentified:(UITapGestureRecognizer *)gestureRecognizer;
- (void)_singleTapRecognized:(UITapGestureRecognizer *)gestureRecognizer;
- (void)_enableInspectorNodeSearch;
- (void)_disableInspectorNodeSearch;
- (void)_inspectorNodeSearchRecognized:(UIGestureRecognizer *)gestureRecognizer;
@end

@interface SiteIsolationInspectorNodeSearchGestureRecognizer : UIGestureRecognizer
@property (nonatomic) CGPoint testLocation;
@property (nonatomic) UIGestureRecognizerState testState;
@end

@implementation SiteIsolationInspectorNodeSearchGestureRecognizer

- (CGPoint)locationInView:(UIView *)view
{
    return _testLocation;
}

- (UIGestureRecognizerState)state
{
    return _testState;
}

@end

@interface UIView (SiteIsolationAccessibilitySelectionRects)
- (void)_accessibilityRetrieveRectsEnclosingSelectionOffset:(NSInteger)offset withGranularity:(UITextGranularity)granularity;
- (void)_accessibilityDidGetSelectionRects:(NSArray *)selectionRects withGranularity:(UITextGranularity)granularity atOffset:(NSInteger)offset;
@end

#if ENABLE(DRAG_SUPPORT) && !PLATFORM(MACCATALYST)
#import "Helpers/cocoa/DragAndDropSimulator.h"
#endif
#endif

#if ENABLE(MULTI_REPRESENTATION_HEIC)
#import <UIFoundation/NSAdaptiveImageGlyph.h>
#endif

#if PLATFORM(MAC)
#import "ClassMethodSwizzler.h"
#import "Helpers/mac/AppKitSPI.h"
#import "Helpers/mac/LocalEventMonitorSwizzler.h"
#import "Helpers/mac/WKWebViewForTestingImmediateActions.h"
#import <WebCore/LegacyNSPasteboardTypes.h>
#import <WebCore/WebAVPlayerLayer.h>
#import <WebKit/_WKHitTestResult.h>
#import <pal/spi/mac/NSImmediateActionGestureRecognizerSPI.h>
#import <pal/spi/mac/NSSpellCheckerSPI.h>
#import <pal/cocoa/TranslationUIServicesSoftLink.h>

// Stands in for the font panel's attribute converter, and always adds a single underline.
@interface SiteIsolationUnderlineAttributeConverter : NSObject
- (NSDictionary *)convertAttributes:(NSDictionary *)attributes;
@end

@implementation SiteIsolationUnderlineAttributeConverter
- (NSDictionary *)convertAttributes:(NSDictionary *)attributes
{
    RetainPtr convertedAttributes = adoptNS([attributes mutableCopy]);
    [convertedAttributes setObject:@(NSUnderlineStyleSingle) forKey:NSUnderlineStyleAttributeName];
    return convertedAttributes.autorelease();
}
@end

@interface SiteIsolationMouseMoveOverElementDelegate : NSObject <WKUIDelegatePrivate>
@property (nonatomic, copy) void (^mouseDidMoveOverElement)(_WKHitTestResult *, NSEventModifierFlags);
@end

@implementation SiteIsolationMouseMoveOverElementDelegate
- (void)_webView:(WKWebView *)webView mouseDidMoveOverElement:(_WKHitTestResult *)hitTestResult withFlags:(NSEventModifierFlags)flags userInfo:(id<NSSecureCoding>)userInfo
{
    if (_mouseDidMoveOverElement)
        _mouseDidMoveOverElement(hitTestResult, flags);
}
@end
#endif // PLATFORM(MAC)

#if PLATFORM(IOS_FAMILY)
@interface UIView (SiteIsolationDictationStreamingOpacity)
- (void)_setDictationStreamingOpacity:(CGFloat)opacity forHypothesisText:(NSString *)hypothesisText streamingRange:(NSRange)streamingRange;
- (void)_clearDictationStreamingOpacity;
@end

// UIWKGestureType stands in for WKBEGestureType, which is BEGestureType with BrowserEngineKit and
// UIWKGestureType without; both are NSInteger-backed, and these handlers ignore the value.
@interface UIView (SiteIsolationPointBasedSelection)
- (void)changeSelectionWithGestureAt:(CGPoint)point withGesture:(UIWKGestureType)gestureType withState:(UIGestureRecognizerState)state;
- (void)changeSelectionWithTouchesFrom:(CGPoint)from to:(CGPoint)to withGesture:(UIWKGestureType)gestureType withState:(UIGestureRecognizerState)gestureState;
- (void)selectPositionAtBoundary:(UITextGranularity)granularity inDirection:(UITextDirection)direction fromPoint:(CGPoint)point completionHandler:(void (^)(void))completionHandler;
@end

@interface WKWebView (SiteIsolationAnimatedResizeCompletion)
- (void)_didCompleteAnimatedResize;
@end

@interface SiteIsolationAnimatedResizeWebView : TestWKWebView
@property (nonatomic, readonly) double animatedResizeCompletionTime;
@end

@implementation SiteIsolationAnimatedResizeWebView

- (void)_didCompleteAnimatedResize
{
    if (!_animatedResizeCompletionTime)
        _animatedResizeCompletionTime = NSDate.date.timeIntervalSince1970 * 1000;
    [super _didCompleteAnimatedResize];
}

@end
#endif

@interface SiteIsolationFontAttributesListener : NSObject <WKUIDelegatePrivate>
- (NSDictionary<NSString *, id> *)lastFontAttributes;
@end

@implementation SiteIsolationFontAttributesListener {
    RetainPtr<NSDictionary> _lastFontAttributes;
}

- (void)_webView:(WKWebView *)webView didChangeFontAttributes:(NSDictionary<NSString *, id> *)fontAttributes
{
    _lastFontAttributes = fontAttributes;
}

- (NSDictionary<NSString *, id> *)lastFontAttributes
{
    return _lastFontAttributes.get();
}

@end

#if ENABLE(ATTACHMENT_ELEMENT)
@interface SiteIsolationAttachmentObserver : NSObject <WKUIDelegatePrivate>
- (NSArray<_WKAttachment *> *)insertedAttachments;
@end

@implementation SiteIsolationAttachmentObserver {
    RetainPtr<NSMutableArray<_WKAttachment *>> _insertedAttachments;
}

- (instancetype)init
{
    if (!(self = [super init]))
        return nil;
    _insertedAttachments = adoptNS([[NSMutableArray alloc] init]);
    return self;
}

- (void)_webView:(WKWebView *)webView didInsertAttachment:(_WKAttachment *)attachment withSource:(NSString *)source
{
    [_insertedAttachments addObject:attachment];
}

- (NSArray<_WKAttachment *> *)insertedAttachments
{
    return _insertedAttachments.get();
}

@end
#endif // ENABLE(ATTACHMENT_ELEMENT)

#if ENABLE(APP_HIGHLIGHTS)
@interface SiteIsolationAppHighlightDelegate : NSObject <_WKAppHighlightDelegate>
- (NSArray<_WKAppHighlight *> *)storedHighlights;
@end

@implementation SiteIsolationAppHighlightDelegate {
    RetainPtr<NSMutableArray<_WKAppHighlight *>> _storedHighlights;
}

- (instancetype)init
{
    if (!(self = [super init]))
        return nil;
    _storedHighlights = adoptNS([[NSMutableArray alloc] init]);
    return self;
}

- (void)_webView:(WKWebView *)webView storeAppHighlight:(_WKAppHighlight *)highlight inNewGroup:(BOOL)inNewGroup requestOriginatedInApp:(BOOL)requestOriginatedInApp
{
    [_storedHighlights addObject:highlight];
}

- (NSArray<_WKAppHighlight *> *)storedHighlights
{
    return _storedHighlights.get();
}

@end
#endif // ENABLE(APP_HIGHLIGHTS)

#if ENABLE(WRITING_TOOLS)
@interface SiteIsolationProofreadingDetailsObserver : NSObject <WTTextViewDelegate>
- (std::optional<CGRect>)detailsRect;
@end

@implementation SiteIsolationProofreadingDetailsObserver {
    std::optional<CGRect> _detailsRect;
}

- (void)proofreadingSessionWithUUID:(NSUUID *)sessionUUID updateState:(WTTextSuggestionState)state forSuggestionWithUUID:(NSUUID *)suggestionUUID
{
}

#if PLATFORM(MAC)
- (void)proofreadingSessionWithUUID:(NSUUID *)sessionUUID showDetailsForSuggestionWithUUID:(NSUUID *)suggestionUUID relativeToRect:(CGRect)rect inView:(NSView *)sourceView
#else
- (void)proofreadingSessionWithUUID:(NSUUID *)sessionUUID showDetailsForSuggestionWithUUID:(NSUUID *)suggestionUUID relativeToRect:(CGRect)rect inView:(UIView *)sourceView
#endif
{
    _detailsRect = rect;
}

- (void)textSystemWillBeginEditingDuringSessionWithUUID:(NSUUID *)sessionUUID
{
}

- (std::optional<CGRect>)detailsRect
{
    return _detailsRect;
}

@end

@interface NSObject (SiteIsolationWritingToolsTesting)
- (void)willBeginWritingToolsSession:(WTSession *)session forProofreadingReview:(BOOL)proofreadingReview requestContexts:(void (^)(NSArray<WTContext *> *contexts))completion;
@end

#endif // ENABLE(WRITING_TOOLS)

@interface SiteIsolationBeforeUnloadPanelCounter : BeforeUnloadUIDelegate
@property (nonatomic, readonly) unsigned panelCount;
@end

@implementation SiteIsolationBeforeUnloadPanelCounter

- (void)_webView:(WKWebView *)webView runBeforeUnloadConfirmPanelWithMessage:(NSString *)message initiatedByFrame:(WKFrameInfo *)frame completionHandler:(void (^)(BOOL result))completionHandler
{
    ++_panelCount;
    completionHandler(YES);
}

@end

namespace TestWebKitAPI {

// Editing, font, and spelling commands act on the focused frame's selection, so they must be sent to
// the process containing the focused frame. These tests put the selection in a cross-origin iframe and
// check that each command takes effect there (or that its reply describes the iframe). If the command is
// sent to the main frame's process instead, it finds the main frame's empty selection and does nothing.
// SiteIsolationEditingTests.swift has more tests like these.

#if PLATFORM(MAC)

TEST(SiteIsolation, ValidateMenuItemInCrossOriginIframe)
{
    HTTPServer server({
        { "/mainframe"_s, { mainFrameTextWithCrossOriginIframe } },
        { "/iframe"_s, { "<body contenteditable>subframe text</body>"_s } }
    }, HTTPServer::Protocol::HttpsProxy);

    auto [webView, navigationDelegate, childFrame] = webViewWithFocusedCrossOriginIframe(server);
    setSelectionInFrame(webView.get(), childFrame.get(), @"getSelection().selectAllChildren(document.body)", _WKSelectionAttributeIsRange);

    // The item starts out disabled and can only become enabled when the web process that validates the
    // command replies. The main frame has no selection, so its process would report Copy as disabled.
    RetainPtr menu = adoptNS([NSMenu new]);
    [menu setAutoenablesItems:NO];
    RetainPtr item = adoptNS([NSMenuItem new]);
    [item setTarget:webView.get()];
    [item setAction:@selector(copy:)];
    [item setEnabled:NO];
    [menu addItem:item.get()];

    [webView validateUserInterfaceItem:item.get()];
    EXPECT_TRUE(Util::waitFor([&] {
        return [item isEnabled];
    }));
}

TEST(SiteIsolation, ChangeFontAttributesInCrossOriginIframe)
{
    HTTPServer server({
        { "/mainframe"_s, { mainFrameTextWithCrossOriginIframe } },
        { "/iframe"_s, { "<body contenteditable>subframe text</body>"_s } }
    }, HTTPServer::Protocol::HttpsProxy);

    auto [webView, navigationDelegate, childFrame] = webViewWithFocusedCrossOriginIframe(server);
    setSelectionInFrame(webView.get(), childFrame.get(), @"getSelection().selectAllChildren(document.body)", _WKSelectionAttributeIsRange);

    RetainPtr converter = adoptNS([SiteIsolationUnderlineAttributeConverter new]);
    [webView changeAttributes:converter.get()];
    EXPECT_TRUE(Util::waitFor([&] {
        return [[webView objectByEvaluatingJavaScript:@"document.queryCommandState('underline')" inFrame:childFrame.get()] boolValue];
    }));
}

TEST(SiteIsolation, TypingAttributesInCrossOriginIframe)
{
    HTTPServer server({
        { "/mainframe"_s, { mainFrameTextWithCrossOriginIframe } },
        { "/iframe"_s, { "<body contenteditable style='font-size: 37px'>subframe text</body>"_s } }
    }, HTTPServer::Protocol::HttpsProxy);

    auto [webView, navigationDelegate, childFrame] = webViewWithFocusedCrossOriginIframe(server);
    setSelectionInFrame(webView.get(), childFrame.get(), @"getSelection().setPosition(document.body.firstChild, 3)", _WKSelectionAttributeIsCaret);

    __block bool done = false;
    __block RetainPtr<NSDictionary> typingAttributes;
    [static_cast<id<NSTextInputClient_Async_Staging_44648564>>(webView.get()) typingAttributesWithCompletionHandler:^(NSDictionary<NSString *, id> *attributes) {
        typingAttributes = attributes;
        done = true;
    }];
    Util::run(&done);

    NSFont *font = [typingAttributes objectForKey:NSFontAttributeName];
    EXPECT_NOT_NULL(font);
    EXPECT_EQ(37, font.pointSize);
}

TEST(SiteIsolation, AttributedSubstringInCrossOriginIframe)
{
    HTTPServer server({
        { "/mainframe"_s, { mainFrameTextWithCrossOriginIframe } },
        { "/iframe"_s, { "<body contenteditable>subframe text</body>"_s } }
    }, HTTPServer::Protocol::HttpsProxy);

    auto [webView, navigationDelegate, childFrame] = webViewWithFocusedCrossOriginIframe(server);
    setSelectionInFrame(webView.get(), childFrame.get(), @"getSelection().setPosition(document.body.firstChild, 0)", _WKSelectionAttributeIsCaret);

    __block bool done = false;
    __block RetainPtr<NSString> substring;
    [static_cast<id<NSTextInputClient_Async>>(webView.get()) attributedSubstringForProposedRange:NSMakeRange(0, 8) completionHandler:^(NSAttributedString *string, NSRange) {
        substring = string.string;
        done = true;
    }];
    Util::run(&done);

    EXPECT_WK_STREQ("subframe", substring.get());
}

TEST(SiteIsolation, SelectionGeometryInCrossOriginIframeUsesMainFrameCoordinates)
{
    HTTPServer server({
        { "/mainframe"_s, { "<body style='margin: 0; height: 2000px'><iframe id='iframe' style='position: absolute; left: 100px; top: 150px; width: 400px; height: 200px; border: none;' src='https://webkit.org/iframe'></iframe></body>"_s } },
        { "/iframe"_s, { "<body contenteditable style='margin: 0'>subframe text</body>"_s } }
    }, HTTPServer::Protocol::HttpsProxy);

    auto [webView, navigationDelegate, childFrame] = webViewWithFocusedCrossOriginIframe(server);

    // The iframe is at (100, 150) in the main frame, so rects left relative to the iframe would be near the origin.
    setSelectionInFrame(webView.get(), childFrame.get(), @"getSelection().setPosition(document.body.firstChild, 0)", _WKSelectionAttributeIsCaret);
    NSRect caretRect = NSZeroRect;
    EXPECT_TRUE(Util::waitFor([&] {
        caretRect = [webView _caretRectForTesting];
        return !NSIsEmptyRect(caretRect);
    }));
    EXPECT_NEAR(NSMinX(caretRect), 100, 2);
    EXPECT_NEAR(NSMinY(caretRect), 150, 2);

    auto selectTextAndWaitForSelectionBounds = [&] {
        [webView objectByEvaluatingJavaScript:@"getSelection().removeAllRanges()" inFrame:childFrame.get()];
        EXPECT_TRUE(Util::waitFor([&] {
            return ![webView _selectionRectsForTesting].count;
        }));
        [webView objectByEvaluatingJavaScript:@"getSelection().selectAllChildren(document.body)" inFrame:childFrame.get()];
        NSRect bounds = NSZeroRect;
        EXPECT_TRUE(Util::waitFor([&] {
            bounds = NSZeroRect;
            RetainPtr<NSArray<NSValue *>> rects = [webView _selectionRectsForTesting];
            for (NSValue *rect in rects.get())
                bounds = NSUnionRect(bounds, rect.rectValue);
            return !NSIsEmptyRect(bounds);
        }));
        return bounds;
    };

    auto selectionBounds = selectTextAndWaitForSelectionBounds();
    EXPECT_NEAR(NSMinX(selectionBounds), 100, 2);
    EXPECT_NEAR(NSMinY(selectionBounds), 150, 2);

    [webView objectByEvaluatingJavaScript:@"window.scrollTo(0, 100)"];
    EXPECT_TRUE(Util::waitFor([&] {
        return [[webView objectByEvaluatingJavaScript:@"window.scrollY"] intValue] == 100;
    }));
    [webView waitForNextPresentationUpdate];

    selectionBounds = selectTextAndWaitForSelectionBounds();
    EXPECT_NEAR(NSMinX(selectionBounds), 100, 2);
    EXPECT_NEAR(NSMinY(selectionBounds), 50, 2);
}

TEST(SiteIsolation, ChangeSpellingInCrossOriginIframe)
{
    HTTPServer server({
        { "/mainframe"_s, { mainFrameTextWithCrossOriginIframe } },
        { "/iframe"_s, { "<body contenteditable>teh</body>"_s } }
    }, HTTPServer::Protocol::HttpsProxy);

    auto [webView, navigationDelegate, childFrame] = webViewWithFocusedCrossOriginIframe(server);
    setSelectionInFrame(webView.get(), childFrame.get(), @"getSelection().selectAllChildren(document.body)", _WKSelectionAttributeIsRange);

    // changeSpelling: reads the replacement from the sender's selected cell, like the spelling panel's guess list.
    [webView changeSpelling:[NSTextField labelWithString:@"the"]];
    EXPECT_TRUE(Util::waitFor([&] {
        return [[webView stringByEvaluatingJavaScript:@"document.body.textContent" inFrame:childFrame.get()] isEqualToString:@"the"];
    }));
}

static NSArray<NSTextCheckingResult *> *swizzledCheckStringReportingMisspelledWord(id, SEL, NSString *stringToCheck, NSRange, NSTextCheckingTypes types, NSDictionary *, NSInteger, NSOrthography **, NSInteger *)
{
    if (!(types & NSTextCheckingTypeSpelling))
        return @[ ];

    NSRange misspelledRange = [stringToCheck rangeOfString:@"teh"];
    if (misspelledRange.location == NSNotFound)
        return @[ ];

    return @[ [NSTextCheckingResult spellCheckingResultWithRange:misspelledRange] ];
}

TEST(SiteIsolation, CheckSpellingInCrossOriginIframe)
{
    HTTPServer server({
        { "/mainframe"_s, { mainFrameTextWithCrossOriginIframe } },
        { "/iframe"_s, { "<body contenteditable>hello teh world</body>"_s } }
    }, HTTPServer::Protocol::HttpsProxy);

    InstanceMethodSwizzler checkStringSwizzler {
        NSSpellChecker.sharedSpellChecker.class,
        @selector(checkString:range:types:options:inSpellDocumentWithTag:orthography:wordCount:),
        reinterpret_cast<IMP>(swizzledCheckStringReportingMisspelledWord)
    };

    auto [webView, navigationDelegate, childFrame] = webViewWithFocusedCrossOriginIframe(server);
    setSelectionInFrame(webView.get(), childFrame.get(), @"getSelection().setPosition(document.body.firstChild, 0)", _WKSelectionAttributeIsCaret);

    // Check Spelling selects the next misspelled word after the selection.
    [webView checkSpelling:nil];
    EXPECT_TRUE(Util::waitFor([&] {
        return [[webView stringByEvaluatingJavaScript:@"getSelection().toString()" inFrame:childFrame.get()] isEqualToString:@"teh"];
    }));
}

TEST(SiteIsolation, CenterSelectionInVisibleAreaInCrossOriginIframe)
{
    HTTPServer server({
        { "/mainframe"_s, { mainFrameTextWithCrossOriginIframe } },
        { "/iframe"_s, { "<body contenteditable style='margin: 0'><div style='height: 2000px'></div><span id='target'>target</span></body>"_s } }
    }, HTTPServer::Protocol::HttpsProxy);

    auto [webView, navigationDelegate, childFrame] = webViewWithFocusedCrossOriginIframe(server);
    setSelectionInFrame(webView.get(), childFrame.get(), @"getSelection().setPosition(target.firstChild, 0)", _WKSelectionAttributeIsCaret);
    EXPECT_EQ(0, [[webView objectByEvaluatingJavaScript:@"window.scrollY" inFrame:childFrame.get()] intValue]);

    // Only the iframe's own scroll position is checked; revealing the selection in ancestor frames that
    // live in other processes is a separate concern.
    [webView centerSelectionInVisibleArea:nil];
    EXPECT_TRUE(Util::waitFor([&] {
        return [[webView objectByEvaluatingJavaScript:@"window.scrollY" inFrame:childFrame.get()] intValue] > 0;
    }));
}

TEST(SiteIsolation, CandidateRectInCrossOriginIframe)
{
    HTTPServer server({
        { "/mainframe"_s, { "<body style='margin: 0; height: 2000px'><iframe id='iframe' style='display: block; margin: 300px 0 0 100px; width: 400px; height: 200px; border: none;' src='https://webkit.org/iframe'></iframe></body>"_s } },
        { "/iframe"_s, { "<body style='margin: 0'>subframe text</body>"_s } }
    }, HTTPServer::Protocol::HttpsProxy);

    auto [webView, navigationDelegate, childFrame] = webViewWithFocusedCrossOriginIframe(server);

    auto selectTextAndWaitForCandidateRect = [&] {
        [webView objectByEvaluatingJavaScript:@"getSelection().removeAllRanges()" inFrame:childFrame.get()];
        EXPECT_TRUE(Util::waitFor([&] {
            return NSIsEmptyRect([webView _candidateRect]);
        }));
        [webView objectByEvaluatingJavaScript:@"getSelection().selectAllChildren(document.body)" inFrame:childFrame.get()];
        NSRect rect = NSZeroRect;
        EXPECT_TRUE(Util::waitFor([&] {
            rect = [webView _candidateRect];
            return !NSIsEmptyRect(rect);
        }));
        [webView waitForNextPresentationUpdate];
        return rect;
    };

    auto selectionRectInView = [&] {
        auto rectInWindow = [[webView window] convertRectFromScreen:[(id<NSTextInputClient>)webView.get() unionRectInVisibleSelectedRange]];
        return [webView convertRect:rectInWindow fromView:nil];
    };

    // The iframe is at (100, 300) in the main frame, so rects left relative to the iframe would be near the origin.
    auto candidateRect = selectTextAndWaitForCandidateRect();
    EXPECT_NEAR(NSMinX(candidateRect), 100, 2);
    EXPECT_NEAR(NSMinY(candidateRect), 300, 2);
    EXPECT_NEAR(NSMinY(selectionRectInView()), 300, 2);

    [webView objectByEvaluatingJavaScript:@"window.scrollTo(0, 200)"];
    EXPECT_TRUE(Util::waitFor([&] {
        return [[webView objectByEvaluatingJavaScript:@"window.scrollY"] intValue] == 200;
    }));
    [webView waitForNextPresentationUpdate];
    EXPECT_NEAR(NSMinY(selectionRectInView()), 100, 2);

    candidateRect = selectTextAndWaitForCandidateRect();
    EXPECT_NEAR(NSMinX(candidateRect), 100, 2);
    EXPECT_NEAR(NSMinY(candidateRect), 100, 2);
    EXPECT_NEAR(NSMinY(selectionRectInView()), 100, 2);
}

#endif // PLATFORM(MAC)

#if PLATFORM(IOS_FAMILY)

TEST(SiteIsolation, BaseWritingDirectionInCrossOriginIframe)
{
    HTTPServer server({
        { "/mainframe"_s, { mainFrameTextWithCrossOriginIframe } },
        { "/iframe"_s, { "<body contenteditable><p id='paragraph'>Hello world</p></body>"_s } }
    }, HTTPServer::Protocol::HttpsProxy);

    auto [webView, navigationDelegate, childFrame] = webViewWithFocusedCrossOriginIframe(server);
    setSelectionInFrame(webView.get(), childFrame.get(), @"getSelection().setPosition(paragraph.firstChild, 0)", _WKSelectionAttributeIsCaret);

    [webView makeTextWritingDirectionRightToLeft:nil];
    EXPECT_TRUE(Util::waitFor([&] {
        return [[webView stringByEvaluatingJavaScript:@"getComputedStyle(paragraph).direction" inFrame:childFrame.get()] isEqualToString:@"rtl"];
    }));
}

TEST(SiteIsolation, ChangeFontSizeInCrossOriginIframe)
{
    HTTPServer server({
        { "/mainframe"_s, { mainFrameTextWithCrossOriginIframe } },
        { "/iframe"_s, { "<body contenteditable><span id='target'>subframe</span></body>"_s } }
    }, HTTPServer::Protocol::HttpsProxy);

    auto [webView, navigationDelegate, childFrame] = webViewWithFocusedCrossOriginIframe(server);
    setSelectionInFrame(webView.get(), childFrame.get(), @"getSelection().setBaseAndExtent(target.firstChild, 0, target.firstChild, 8)", _WKSelectionAttributeIsRange);

    [webView _setFontSize:20 sender:nil];
    EXPECT_TRUE(Util::waitFor([&] {
        return [[webView stringByEvaluatingJavaScript:@"getComputedStyle(getSelection().getRangeAt(0).startContainer.parentElement).fontSize" inFrame:childFrame.get()] isEqualToString:@"20px"];
    }));
}

TEST(SiteIsolation, SpeakSelectionInCrossOriginIframe)
{
    HTTPServer server({
        { "/mainframe"_s, { mainFrameTextWithCrossOriginIframe } },
        { "/iframe"_s, { "<body>subframe text</body>"_s } }
    }, HTTPServer::Protocol::HttpsProxy);

    auto [webView, navigationDelegate, childFrame] = webViewWithFocusedCrossOriginIframe(server);
    setSelectionInFrame(webView.get(), childFrame.get(), @"getSelection().selectAllChildren(document.body)", _WKSelectionAttributeIsRange);

    // If the request reaches the main frame's process, it finds no selection there and returns the main
    // frame's contents ("main frame text") instead.
    EXPECT_WK_STREQ("subframe text", [webView textForSpeakSelection]);
}

#endif // PLATFORM(IOS_FAMILY)

TEST(SiteIsolation, SelectionAsAttributedStringInCrossOriginIframe)
{
    HTTPServer server({
        { "/mainframe"_s, { mainFrameTextWithCrossOriginIframe } },
        { "/iframe"_s, { "<body>subframe text</body>"_s } }
    }, HTTPServer::Protocol::HttpsProxy);

    auto [webView, navigationDelegate, childFrame] = webViewWithFocusedCrossOriginIframe(server);
    setSelectionInFrame(webView.get(), childFrame.get(), @"getSelection().selectAllChildren(document.body)", _WKSelectionAttributeIsRange);

    __block RetainPtr<NSAttributedString> result;
    __block bool done = false;
    [webView _getSelectionAsAttributedStringForTesting:^(NSAttributedString *attributedString) {
        result = attributedString;
        done = true;
    }];
    Util::run(&done);
    EXPECT_WK_STREQ("subframe text", [result string]);
}

TEST(SiteIsolation, ContentsAsAttributedStringIncludesCrossOriginIframe)
{
    HTTPServer server({
        { "/mainframe"_s, { "<body style='font-size: 20px; -webkit-text-size-adjust: none'><p>a</p><iframe src='https://webkit.org/iframe'></iframe><p>z</p></body>"_s } },
        { "/iframe"_s, { "<body style='font-size: 30px'>subframe text</body>"_s } }
    }, HTTPServer::Protocol::HttpsProxy);

    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegate(server, CGRectMake(0, 0, 800, 600));
    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/mainframe"]]];
    [navigationDelegate waitForDidFinishNavigationAndLoadInSubframe];

    __block RetainPtr<NSAttributedString> result;
    __block bool done = false;
    [webView _getContentsAsAttributedStringWithCompletionHandler:^(NSAttributedString *attributedString, NSDictionary<NSAttributedStringDocumentAttributeKey, id> *, NSError *) {
        result = attributedString;
        done = true;
    }];
    Util::run(&done);

    RetainPtr string = [result string];
    EXPECT_WK_STREQ("a\nsubframe text\nz\n", string.get());
    EXPECT_EQ(dynamic_objc_cast<WebCore::CocoaFont>([result attribute:NSFontAttributeName atIndex:0 effectiveRange:nil]).pointSize, 20);
    EXPECT_EQ(dynamic_objc_cast<WebCore::CocoaFont>([result attribute:NSFontAttributeName atIndex:[string rangeOfString:@"subframe text"].location effectiveRange:nil]).pointSize, 30);
    EXPECT_EQ(dynamic_objc_cast<WebCore::CocoaFont>([result attribute:NSFontAttributeName atIndex:[string length] - 1 effectiveRange:nil]).pointSize, 20);
}

// Page-wide state set on the web view after load must reach every web content process, not just the
// main frame's. A cross-origin iframe's process that already exists never hears about the change, even
// though a process created later would get it from the page's creation parameters.

TEST(SiteIsolation, SetEditableAfterCrossOriginIframeLoads)
{
    HTTPServer server({
        { "/mainframe"_s, { mainFrameTextWithCrossOriginIframe } },
        { "/iframe"_s, { "<body>subframe text</body>"_s } }
    }, HTTPServer::Protocol::HttpsProxy);

    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegate(server, CGRectMake(0, 0, 800, 600));
    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/mainframe"]]];
    [navigationDelegate waitForDidFinishNavigation];

    RetainPtr childFrame = [webView firstChildFrame];
    auto mainFrameIsEditable = [&] {
        return [[webView objectByEvaluatingJavaScript:@"document.body.isContentEditable"] boolValue];
    };
    auto childFrameIsEditable = [&] {
        return [[webView objectByEvaluatingJavaScript:@"document.body.isContentEditable" inFrame:childFrame.get()] boolValue];
    };
    EXPECT_FALSE(mainFrameIsEditable());
    EXPECT_FALSE(childFrameIsEditable());

    [webView _setEditable:YES];
    EXPECT_TRUE(Util::waitFor([&] {
        return mainFrameIsEditable();
    }));
    EXPECT_TRUE(Util::waitFor([&] {
        return childFrameIsEditable();
    }));

    [webView _setEditable:NO];
    EXPECT_TRUE(Util::waitFor([&] {
        return !mainFrameIsEditable() && !childFrameIsEditable();
    }));
}

TEST(SiteIsolation, SetMediaTypeAfterCrossOriginIframeLoads)
{
    HTTPServer server({
        { "/mainframe"_s, { mainFrameTextWithCrossOriginIframe } },
        { "/iframe"_s, { "<body>subframe text</body>"_s } }
    }, HTTPServer::Protocol::HttpsProxy);

    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegate(server, CGRectMake(0, 0, 800, 600));
    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/mainframe"]]];
    [navigationDelegate waitForDidFinishNavigation];

    RetainPtr childFrame = [webView firstChildFrame];
    auto mainFrameMatchesPrint = [&] {
        return [[webView objectByEvaluatingJavaScript:@"matchMedia('print').matches"] boolValue];
    };
    auto childFrameMatchesPrint = [&] {
        return [[webView objectByEvaluatingJavaScript:@"matchMedia('print').matches" inFrame:childFrame.get()] boolValue];
    };
    EXPECT_FALSE(mainFrameMatchesPrint());
    EXPECT_FALSE(childFrameMatchesPrint());

    webView.get().mediaType = @"print";
    EXPECT_TRUE(Util::waitFor([&] {
        return mainFrameMatchesPrint();
    }));
    EXPECT_TRUE(Util::waitFor([&] {
        return childFrameMatchesPrint();
    }));

    webView.get().mediaType = nil;
    EXPECT_TRUE(Util::waitFor([&] {
        return !mainFrameMatchesPrint() && !childFrameMatchesPrint();
    }));
}

TEST(SiteIsolation, SetResourceLoadDelegateAfterCrossOriginIframeLoads)
{
    HTTPServer server({
        { "/mainframe"_s, { mainFrameTextWithCrossOriginIframe } },
        { "/iframe"_s, { "<body>subframe text</body>"_s } },
        { "/subresource"_s, { "subresource"_s } }
    }, HTTPServer::Protocol::HttpsProxy);

    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegate(server, CGRectMake(0, 0, 800, 600));
    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/mainframe"]]];
    [navigationDelegate waitForDidFinishNavigation];

    RetainPtr childFrame = [webView firstChildFrame];

    // The subresource load below happens after the cross-origin iframe's process already exists, so the
    // delegate reaches it only if setResourceLoadClient() is sent to every content process, not just the
    // main frame's.
    RetainPtr resourceLoadDelegate = adoptNS([TestResourceLoadDelegate new]);
    __block bool sawSubresourceRequest = false;
    [resourceLoadDelegate setDidSendRequest:^(WKWebView *, _WKResourceLoadInfo *, NSURLRequest *request) {
        if ([request.URL.path isEqualToString:@"/subresource"])
            sawSubresourceRequest = true;
    }];
    webView.get()._resourceLoadDelegate = resourceLoadDelegate.get();

    [webView objectByEvaluatingJavaScript:@"fetch('/subresource'); true" inFrame:childFrame.get()];
    EXPECT_TRUE(Util::runFor(&sawSubresourceRequest, 5_s));

    webView.get()._resourceLoadDelegate = nil;
}

#if ENABLE(ADVANCED_PRIVACY_PROTECTIONS)

static constexpr auto crossOriginIframeThatCopiesURLWithTrackingQueryParameters = "<body>subframe text<script>"
    "document.addEventListener('copy', event => {"
    "    event.clipboardData.setData('text/plain', 'https://example.org/?foo=hello&bar=hello&garply=hello');"
    "    event.preventDefault();"
    "});"
    "</script></body>"_s;

static RetainPtr<WKWebViewConfiguration> linkDecorationFilteringConfiguration(const HTTPServer& server)
{
    RetainPtr configuration = server.httpsProxyConfiguration();
    [configuration websiteDataStore]._resourceLoadStatisticsEnabled = YES;
    RetainPtr preferences = adoptNS([WKWebpagePreferences new]);
    [preferences _setNetworkConnectionIntegrityPolicy:_WKWebsiteNetworkConnectionIntegrityPolicySanitizeLookalikeCharacters];
    [configuration setDefaultWebpagePreferences:preferences.get()];
    return configuration;
}

static void setLinkDecorationFilteringQueryParameters(WKWebsiteDataStore *dataStore, NSArray<NSString *> *queryParameters)
{
    __block bool done = false;
    [dataStore _setLinkDecorationFilteringDataForTesting:queryParameters completionHandler:^{
        done = true;
    }];
    Util::run(&done);
}

static RetainPtr<NSString> copyStringFromFocusedFrame(TestWKWebView *webView)
{
#if PLATFORM(MAC)
    [NSPasteboard.generalPasteboard clearContents];
#else
    UIPasteboard.generalPasteboard.items = @[ ];
#endif

    [webView copy:nil];

    RetainPtr<NSString> copiedString;
    Util::waitFor([&] {
#if PLATFORM(MAC)
        copiedString = [NSPasteboard.generalPasteboard stringForType:NSPasteboardTypeString];
#else
        copiedString = UIPasteboard.generalPasteboard.string;
#endif
        return !!copiedString;
    });
    return copiedString;
}

TEST(SiteIsolation, CopyURLInCrossOriginIframeRemovesTrackingQueryParameters)
{
    HTTPServer server({
        { "/mainframe"_s, { mainFrameTextWithCrossOriginIframe } },
        { "/iframe"_s, { crossOriginIframeThatCopiesURLWithTrackingQueryParameters } }
    }, HTTPServer::Protocol::HttpsProxy);

    RetainPtr configuration = linkDecorationFilteringConfiguration(server);
    setLinkDecorationFilteringQueryParameters([configuration websiteDataStore], @[ @"foo", @"bar" ]);

    auto [webView, navigationDelegate, childFrame] = webViewWithFocusedCrossOriginIframe(server, configuration.get());
    setSelectionInFrame(webView.get(), childFrame.get(), @"getSelection().selectAllChildren(document.body)", _WKSelectionAttributeIsRange);

    EXPECT_WK_STREQ("https://example.org/?garply=hello", copyStringFromFocusedFrame(webView.get()).get());
}

TEST(SiteIsolation, UpdateLinkDecorationFilteringDataAfterCrossOriginIframeLoads)
{
    HTTPServer server({
        { "/mainframe"_s, { mainFrameTextWithCrossOriginIframe } },
        { "/iframe"_s, { crossOriginIframeThatCopiesURLWithTrackingQueryParameters } }
    }, HTTPServer::Protocol::HttpsProxy);

    RetainPtr configuration = linkDecorationFilteringConfiguration(server);
    setLinkDecorationFilteringQueryParameters([configuration websiteDataStore], @[ @"foo" ]);

    auto [webView, navigationDelegate, childFrame] = webViewWithFocusedCrossOriginIframe(server, configuration.get());
    setSelectionInFrame(webView.get(), childFrame.get(), @"getSelection().selectAllChildren(document.body)", _WKSelectionAttributeIsRange);
    EXPECT_WK_STREQ("https://example.org/?bar=hello&garply=hello", copyStringFromFocusedFrame(webView.get()).get());

    // The iframe's process already exists, so it only gets the new data if the update goes to every process.
    setLinkDecorationFilteringQueryParameters([configuration websiteDataStore], @[ @"foo", @"bar" ]);
    EXPECT_WK_STREQ("https://example.org/?garply=hello", copyStringFromFocusedFrame(webView.get()).get());
}

#endif // ENABLE(ADVANCED_PRIVACY_PROTECTIONS)

#if ENABLE(ACCESSIBILITY_ANIMATION_CONTROL)

TEST(SiteIsolation, PauseAllAnimationsAfterCrossOriginIframeLoads)
{
    RetainPtr<NSData> videoData = [NSData dataWithContentsOfFile:[NSBundle.test_resourcesBundle pathForResource:@"test-mse" ofType:@"mp4"] options:0 error:NULL];
    HTTPResponse videoResponse { videoData.get() };
    videoResponse.setHeaderField("Content-Type"_s, "video/mp4"_s);

    HTTPServer server({
        { "/mainframe"_s, { mainFrameTextWithCrossOriginIframe } },
        { "/iframe"_s, { "<body><img id='img' src='/test-mse.mp4'></body>"_s } },
        { "/test-mse.mp4"_s, videoResponse }
    }, HTTPServer::Protocol::HttpsProxy);

    // Use the internals-enabled plug-in to observe image animation state inside the cross-origin iframe, and
    // point the data store at the test HTTPS proxy, since _test_configurationWithTestPlugInClassName: doesn't set one up.
    RetainPtr configuration = [WKWebViewConfiguration _test_configurationWithTestPlugInClassName:@"WebProcessPlugInWithInternals" configureJSCForTesting:YES];
    RetainPtr storeConfiguration = adoptNS([[_WKWebsiteDataStoreConfiguration alloc] initNonPersistentConfiguration]);
    [storeConfiguration setHTTPSProxy:[NSURL URLWithString:[NSString stringWithFormat:@"https://127.0.0.1:%d/", server.port()]]];
    [configuration setWebsiteDataStore:adoptNS([[WKWebsiteDataStore alloc] _initWithConfiguration:storeConfiguration.get()]).get()];

    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegate(configuration, CGRectMake(0, 0, 800, 600));
    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/mainframe"]]];
    [navigationDelegate waitForDidFinishNavigation];

    RetainPtr childFrame = [webView firstChildFrame];
    auto childFrameImageIsAnimating = [&] {
        return [[webView objectByEvaluatingJavaScript:@"window.internals.isImageAnimating(document.getElementById('img'))" inFrame:childFrame.get()] boolValue];
    };
    EXPECT_TRUE(Util::waitFor([&] {
        return childFrameImageIsAnimating();
    }));

    // Pausing only takes effect when the system allows animation controls, so turn that on in the iframe's process.
    [webView objectByEvaluatingJavaScript:@"window.internals.setImageAnimationEnabled(false); true" inFrame:childFrame.get()];
    EXPECT_TRUE(Util::waitFor([&] {
        return !childFrameImageIsAnimating();
    }));

    __block bool done = false;
    [webView _playAllAnimationsWithCompletionHandler:^{
        done = true;
    }];
    EXPECT_TRUE(Util::runFor(&done, 5_s));
    EXPECT_TRUE(Util::waitFor([&] {
        return childFrameImageIsAnimating();
    }));

    done = false;
    [webView _pauseAllAnimationsWithCompletionHandler:^{
        done = true;
    }];
    EXPECT_TRUE(Util::runFor(&done, 5_s));
    EXPECT_TRUE(Util::waitFor([&] {
        return !childFrameImageIsAnimating();
    }));
}


#endif // ENABLE(ACCESSIBILITY_ANIMATION_CONTROL)

TEST(SiteIsolation, FontAttributesDelegateSetAfterFocusingCrossOriginIframe)
{
    HTTPServer server({
        { "/mainframe"_s, { mainFrameTextWithCrossOriginIframe } },
        { "/iframe"_s, { "<body contenteditable style='font-size: 37px'>subframe text</body>"_s } }
    }, HTTPServer::Protocol::HttpsProxy);

    auto [webView, navigationDelegate, childFrame] = webViewWithFocusedCrossOriginIframe(server);
    setSelectionInFrame(webView.get(), childFrame.get(), @"getSelection().setPosition(document.body.firstChild, 3)", _WKSelectionAttributeIsCaret);

    // Let any editor state updates for the new selection arrive before the delegate is set, so that the
    // only thing that can report font attributes is the web process learning that they are now needed.
    [webView waitForNextPresentationUpdate];

    // Setting a delegate that wants font attributes tells the web processes to start computing them and
    // to send a fresh editor state. Only the focused iframe's process can report its font.
    RetainPtr listener = adoptNS([SiteIsolationFontAttributesListener new]);
    [webView setUIDelegate:listener.get()];
    EXPECT_TRUE(Util::waitFor([&] {
#if PLATFORM(MAC)
        NSFont *font = [listener lastFontAttributes][NSFontAttributeName];
#else
        UIFont *font = [listener lastFontAttributes][NSFontAttributeName];
#endif
        return font.pointSize == 37;
    }));
}

#if PLATFORM(IOS_FAMILY)

TEST(SiteIsolation, SelectionChangesInCrossOriginIframeAreIgnoredDuringTextInteraction)
{
    HTTPServer server({
        { "/mainframe"_s, { "<body style='margin: 0'><textarea style='display: block; width: 200px; height: 50px;'></textarea><iframe id='iframe' style='width: 400px; height: 300px; border: none;' src='https://webkit.org/iframe'></iframe></body>"_s } },
        { "/iframe"_s, { "<body contenteditable>subframe text</body>"_s } }
    }, HTTPServer::Protocol::HttpsProxy);

    auto [webView, navigationDelegate, childFrame] = webViewWithFocusedCrossOriginIframe(server);
    setSelectionInFrame(webView.get(), childFrame.get(), @"getSelection().setPosition(document.body.firstChild, 3)", _WKSelectionAttributeIsCaret);

    RetainPtr contexts = [webView synchronouslyRequestTextInputContextsInRect:[webView bounds]];
    ASSERT_GE([contexts count], 1U);
    RetainPtr context = [contexts firstObject];

    // While a text interaction is in progress, every web process must report its selection changes as
    // ignorable, so the UI process doesn't update its selection UI in the middle of the interaction.
    [webView _willBeginTextInteractionInTextInputContext:context.get()];
    [webView objectByEvaluatingJavaScript:@"getSelection().selectAllChildren(document.body)" inFrame:childFrame.get()];
    [webView waitForNextPresentationUpdate];
    EXPECT_EQ(_WKSelectionAttributeIsCaret, [webView _selectionAttributes]);

    // Finishing the interaction makes the web processes report their current selection again.
    [webView _didFinishTextInteractionInTextInputContext:context.get()];
    EXPECT_TRUE(Util::waitFor([&] {
        return [webView _selectionAttributes] == _WKSelectionAttributeIsRange;
    }));
}

#endif // PLATFORM(IOS_FAMILY)

// Pasteboard, Services, and content insertion act on the focused frame's selection, so they must be sent to
// the process containing the focused frame, and any pasteboard access must be granted to that process.

#if PLATFORM(MAC)

TEST(SiteIsolation, WriteSelectionToPasteboardInCrossOriginIframe)
{
    HTTPServer server({
        { "/mainframe"_s, { mainFrameTextWithCrossOriginIframe } },
        { "/iframe"_s, { "<body>subframe text</body>"_s } }
    }, HTTPServer::Protocol::HttpsProxy);

    auto [webView, navigationDelegate, childFrame] = webViewWithFocusedCrossOriginIframe(server);
    setSelectionInFrame(webView.get(), childFrame.get(), @"getSelection().selectAllChildren(document.body)", _WKSelectionAttributeIsRange);

    // Services ask for the selection with a synchronous request per type. Plain text and web archive data
    // come from different messages, so check both. The main frame has no selection, so its process would
    // return nothing for either.
    RetainPtr stringPasteboard = [NSPasteboard pasteboardWithUniqueName];
    [webView writeSelectionToPasteboard:stringPasteboard.get() types:@[ WebCore::legacyStringPasteboardTypeSingleton() ]];
    EXPECT_WK_STREQ("subframe text", [stringPasteboard stringForType:WebCore::legacyStringPasteboardTypeSingleton()]);

    RetainPtr dataPasteboard = [NSPasteboard pasteboardWithUniqueName];
    [webView writeSelectionToPasteboard:dataPasteboard.get() types:@[ UTTypeWebArchive.identifier ]];
    EXPECT_GT([dataPasteboard dataForType:UTTypeWebArchive.identifier].length, 0U);

    [stringPasteboard releaseGlobally];
    [dataPasteboard releaseGlobally];
}

TEST(SiteIsolation, ReadSelectionFromPasteboardInCrossOriginIframe)
{
    HTTPServer server({
        { "/mainframe"_s, { mainFrameTextWithCrossOriginIframe } },
        { "/iframe"_s, { "<body contenteditable>original text</body>"_s } }
    }, HTTPServer::Protocol::HttpsProxy);

    auto [webView, navigationDelegate, childFrame] = webViewWithFocusedCrossOriginIframe(server);
    setSelectionInFrame(webView.get(), childFrame.get(), @"getSelection().selectAllChildren(document.body)", _WKSelectionAttributeIsRange);

    RetainPtr pasteboard = [NSPasteboard pasteboardWithUniqueName];
    [pasteboard clearContents];
    [pasteboard setString:@"pasted text" forType:NSPasteboardTypeString];

    // This fails if the request goes to the main frame's process, which has no selection. It also fails if
    // the iframe's process isn't granted access to the pasteboard, in which case it reads nothing.
    EXPECT_TRUE([webView readSelectionFromPasteboard:pasteboard.get()]);
    EXPECT_TRUE(Util::waitFor([&] {
        return [[webView stringByEvaluatingJavaScript:@"document.body.textContent" inFrame:childFrame.get()] isEqualToString:@"pasted text"];
    }));

    [pasteboard releaseGlobally];
}

#endif // PLATFORM(MAC)

#if PLATFORM(IOS_FAMILY)

TEST(SiteIsolation, CopyLinkWithHighlightInCrossOriginIframe)
{
    HTTPServer server({
        { "/mainframe"_s, { mainFrameTextWithCrossOriginIframe } },
        { "/iframe"_s, { "<body>subframe text</body>"_s } }
    }, HTTPServer::Protocol::HttpsProxy);

    auto [webView, navigationDelegate, childFrame] = webViewWithFocusedCrossOriginIframe(server);
    setSelectionInFrame(webView.get(), childFrame.get(), @"getSelection().selectAllChildren(document.body)", _WKSelectionAttributeIsRange);

    RetainPtr menuBuilder = adoptNS([TestUIMenuBuilder new]);
    [webView buildMenuWithBuilder:menuBuilder];
    RetainPtr<UIAction> copyLinkWithHighlightAction = [menuBuilder actionWithTitle:WebCore::contextMenuItemTagCopyLinkWithHighlight().createNSString()];
    ASSERT_NOT_NULL(copyLinkWithHighlightAction.get());

    clearPasteboard();
    [copyLinkWithHighlightAction performWithSender:nil target:nil];
    EXPECT_TRUE(Util::waitFor([] {
        return !!readURLFromPasteboard();
    }));
    RetainPtr<NSString> copiedURL = readURLFromPasteboard();
    EXPECT_TRUE([copiedURL hasPrefix:@"https://webkit.org/iframe#:~:text="]);
    EXPECT_TRUE([copiedURL containsString:@"subframe"]);
}

#endif // PLATFORM(IOS_FAMILY)

#if PLATFORM(MAC)

TEST(SiteIsolation, WindowFrameChangeUpdatesCrossOriginIframe)
{
    HTTPServer server({
        { "/example"_s, { "<iframe src='https://webkit.org/iframe'></iframe>"_s } },
        { "/iframe"_s, { "<body>iframe</body>"_s } }
    }, HTTPServer::Protocol::HttpsProxy);

    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegate(server, CGRectMake(0, 0, 320, 240));
    [[webView hostWindow] setFrame:NSMakeRect(0, 0, 500, 400) display:YES];
    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/example"]]];
    [navigationDelegate waitForDidFinishNavigation];
    [webView waitForNextPresentationUpdate];

    RetainPtr childFrame = [webView firstChildFrame];
    EXPECT_EQ(500, [[webView objectByEvaluatingJavaScript:@"outerWidth" inFrame:childFrame.get()] intValue]);

    [[webView hostWindow] setFrame:NSMakeRect(50, 50, 600, 400) display:YES];
    EXPECT_TRUE(Util::waitFor([&] {
        return [[webView objectByEvaluatingJavaScript:@"outerWidth"] intValue] == 600;
    }));

    EXPECT_EQ(600, [[webView objectByEvaluatingJavaScript:@"outerWidth" inFrame:childFrame.get()] intValue]);
    EXPECT_EQ([[webView objectByEvaluatingJavaScript:@"screenX"] intValue], [[webView objectByEvaluatingJavaScript:@"screenX" inFrame:childFrame.get()] intValue]);
}

#endif // PLATFORM(MAC)

#if ENABLE(MULTI_REPRESENTATION_HEIC)

TEST(SiteIsolation, InsertAdaptiveImageGlyphInCrossOriginIframe)
{
    HTTPServer server({
        { "/mainframe"_s, { mainFrameTextWithCrossOriginIframe } },
        { "/iframe"_s, { "<body contenteditable>subframe text</body>"_s } }
    }, HTTPServer::Protocol::HttpsProxy);

    auto [webView, navigationDelegate, childFrame] = webViewWithFocusedCrossOriginIframe(server);
    setSelectionInFrame(webView.get(), childFrame.get(), @"getSelection().setPosition(document.body.firstChild, 8)", _WKSelectionAttributeIsCaret);

    RetainPtr data = [NSData dataWithContentsOfURL:[NSBundle.test_resourcesBundle URLForResource:@"adaptive-image-glyph" withExtension:@"heic"]];
    RetainPtr adaptiveImageGlyph = adoptNS([[NSAdaptiveImageGlyph alloc] initWithImageContent:data.get()]);
#if PLATFORM(MAC)
    [(id<NSTextInputClient>)webView.get() insertAdaptiveImageGlyph:adaptiveImageGlyph.get() replacementRange:NSMakeRange(0, 0)];
#else
    RetainPtr range = adoptNS([[UITextRange alloc] init]);
    [[webView textInputContentView] insertAdaptiveImageGlyph:adaptiveImageGlyph.get() replacementRange:range.get()];
#endif

    EXPECT_TRUE(Util::waitFor([&] {
        return [[webView objectByEvaluatingJavaScript:@"!!document.querySelector('picture')" inFrame:childFrame.get()] boolValue];
    }));
}

#endif // ENABLE(MULTI_REPRESENTATION_HEIC)

// Dictation acts on the focused frame's selection, so it must be sent to the process containing the focused frame.
// A text placeholder must be removed by the process whose document contains it, even if focus has moved since.

TEST(SiteIsolation, TextPlaceholderInCrossOriginIframe)
{
    HTTPServer server({
        { "/mainframe"_s, { "<body style='margin: 0'><input id='input'><iframe id='iframe' style='width: 400px; height: 300px; border: none;' src='https://webkit.org/iframe'></iframe></body>"_s } },
        { "/iframe"_s, { "<body contenteditable>subframe text</body>"_s } }
    }, HTTPServer::Protocol::HttpsProxy);

    auto [webView, navigationDelegate, childFrame] = webViewWithFocusedCrossOriginIframe(server);
    setSelectionInFrame(webView.get(), childFrame.get(), @"getSelection().setPosition(document.body.firstChild, 8)", _WKSelectionAttributeIsCaret);

#if PLATFORM(MAC)
    using TextPlaceholder = NSTextPlaceholder;
    id<NSTextInputClient_Async> textInput = (id<NSTextInputClient_Async>)webView.get();
#else
    using TextPlaceholder = UITextPlaceholder;
    auto textInput = [webView textInputContentView];
#endif

    __block RetainPtr<TextPlaceholder> placeholder;
    __block bool done = false;
    [textInput insertTextPlaceholderWithSize:CGSizeMake(50, 100) completionHandler:^(TextPlaceholder *insertedPlaceholder) {
        placeholder = insertedPlaceholder;
        done = true;
    }];
    Util::run(&done);
    ASSERT_NOT_NULL(placeholder.get());
    EXPECT_TRUE([[webView objectByEvaluatingJavaScript:@"!!document.querySelector('div')" inFrame:childFrame.get()] boolValue]);

    [webView objectByEvaluatingJavaScript:@"input.focus()"];
    EXPECT_TRUE(Util::waitFor([&] {
        return ![[webView firstChildFrame] _isFocused];
    }));

    done = false;
    [textInput removeTextPlaceholder:placeholder.get() willInsertText:NO completionHandler:^{
        done = true;
    }];
    Util::run(&done);
    EXPECT_FALSE([[webView objectByEvaluatingJavaScript:@"!!document.querySelector('div')" inFrame:childFrame.get()] boolValue]);
}

TEST(SiteIsolation, TextPlaceholderRectInCrossOriginIframe)
{
    HTTPServer server({
        { "/mainframe"_s, { "<body style='margin: 0'><iframe id='iframe' style='position: absolute; left: 200px; top: 100px; width: 400px; height: 300px; border: none;' src='https://webkit.org/iframe'></iframe></body>"_s } },
        { "/iframe"_s, { "<body contenteditable style='margin: 0'>subframe text</body>"_s } }
    }, HTTPServer::Protocol::HttpsProxy);

    auto [webView, navigationDelegate, childFrame] = webViewWithFocusedCrossOriginIframe(server);
    setSelectionInFrame(webView.get(), childFrame.get(), @"getSelection().setPosition(document.body.firstChild, 8)", _WKSelectionAttributeIsCaret);

#if PLATFORM(MAC)
    using TextPlaceholder = NSTextPlaceholder;
    id<NSTextInputClient_Async> textInput = (id<NSTextInputClient_Async>)webView.get();
#else
    using TextPlaceholder = UITextPlaceholder;
    auto textInput = [webView textInputContentView];
#endif

    __block RetainPtr<TextPlaceholder> placeholder;
    __block bool done = false;
    [textInput insertTextPlaceholderWithSize:CGSizeMake(50, 100) completionHandler:^(TextPlaceholder *insertedPlaceholder) {
        placeholder = insertedPlaceholder;
        done = true;
    }];
    Util::run(&done);
    ASSERT_NOT_NULL(placeholder.get());
    ASSERT_EQ([placeholder rects].count, 1U);

    NSArray<NSNumber *> *placeholderRectInFrame = [webView objectByEvaluatingJavaScript:@"(() => { const rect = document.querySelector('div').getBoundingClientRect(); return [rect.x, rect.y, rect.width, rect.height]; })()" inFrame:childFrame.get()];

    CGRect placeholderRect = [[placeholder rects].firstObject rect];
    EXPECT_NEAR(placeholderRect.origin.x, 200 + placeholderRectInFrame[0].doubleValue, 1);
    EXPECT_NEAR(placeholderRect.origin.y, 100 + placeholderRectInFrame[1].doubleValue, 1);
    EXPECT_NEAR(placeholderRect.size.width, placeholderRectInFrame[2].doubleValue, 1);
    EXPECT_NEAR(placeholderRect.size.height, placeholderRectInFrame[3].doubleValue, 1);
}

static RetainPtr<WKWebViewConfiguration> configurationWithInternals(const HTTPServer& server)
{
    RetainPtr configuration = [WKWebViewConfiguration _test_configurationWithTestPlugInClassName:@"WebProcessPlugInWithInternals" configureJSCForTesting:YES];
    [configuration setWebsiteDataStore:[server.httpsProxyConfiguration() websiteDataStore]];
    return configuration;
}

TEST(SiteIsolation, CanUseCredentialStorageInCrossOriginIframe)
{
    HTTPServer server(HTTPServer::UseCoroutines::Yes, [](Connection connection) -> ConnectionTask {
        while (true) {
            auto request = co_await connection.awaitableReceiveHTTPRequest();
            auto path = HTTPServer::parsePath(request);
            if (path == "/mainframe"_s)
                co_await connection.awaitableSend(HTTPResponse(mainFrameTextWithCrossOriginIframe).serialize());
            else if (path == "/iframe"_s)
                co_await connection.awaitableSend(HTTPResponse("iframe"_s).serialize());
            else if (contains(request.span(), "Authorization: Basic"_span))
                co_await connection.awaitableSend(HTTPResponse("authorized"_s).serialize());
            else
                co_await connection.awaitableSend(HTTPResponse(401, { { "WWW-Authenticate"_s, "Basic realm=\"testrealm\""_s } }, "unauthorized"_s).serialize());
        }
    }, HTTPServer::Protocol::HttpsProxy);

    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegate(server);
    __block unsigned passwordChallenges = 0;
    navigationDelegate.get().didReceiveAuthenticationChallenge = ^(WKWebView *, NSURLAuthenticationChallenge *challenge, void (^callback)(NSURLSessionAuthChallengeDisposition, NSURLCredential *)) {
        if ([challenge.protectionSpace.authenticationMethod isEqualToString:NSURLAuthenticationMethodServerTrust])
            return callback(NSURLSessionAuthChallengeUseCredential, [NSURLCredential credentialForTrust:challenge.protectionSpace.serverTrust]);

        ++passwordChallenges;
        callback(NSURLSessionAuthChallengeUseCredential, [NSURLCredential credentialWithUser:@"user" password:@"pass" persistence:NSURLCredentialPersistenceForSession]);
    };

    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/mainframe"]]];
    [navigationDelegate waitForDidFinishNavigation];
    [webView _setCanUseCredentialStorage:NO];

    __block bool committedProtectedPage = false;
    navigationDelegate.get().didCommitLoadWithRequestInFrame = ^(WKWebView *, NSURLRequest *request, WKFrameInfo *frame) {
        if (!frame.isMainFrame && [request.URL.path hasPrefix:@"/protected/"])
            committedProtectedPage = true;
    };

    // With credential storage, the credential from the first challenge would be reused for the second navigation.
    RetainPtr childFrame = [webView firstChildFrame];
    for (NSString *path in @[ @"/protected/first", @"/protected/second" ]) {
        committedProtectedPage = false;
        [webView objectByEvaluatingJavaScript:[NSString stringWithFormat:@"location.href = '%@'; true", path] inFrame:childFrame.get()];
        Util::run(&committedProtectedPage);
    }
    EXPECT_EQ(passwordChallenges, 2u);
}

TEST(SiteIsolation, UserInterfaceLayoutDirectionInCrossOriginIframe)
{
    RetainPtr<NSData> videoData = [NSData dataWithContentsOfFile:[NSBundle.test_resourcesBundle pathForResource:@"test-mse" ofType:@"mp4"] options:0 error:NULL];
    HTTPResponse videoResponse { videoData.get() };
    videoResponse.setHeaderField("Content-Type"_s, "video/mp4"_s);

    HTTPServer server({
        { "/mainframe"_s, { "<body><video controls src='/test-mse.mp4'></video><iframe src='https://webkit.org/iframe'></iframe></body>"_s } },
        { "/iframe"_s, { "<body><video controls src='/test-mse.mp4'></video></body>"_s } },
        { "/test-mse.mp4"_s, videoResponse }
    }, HTTPServer::Protocol::HttpsProxy);

    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegate(configurationWithInternals(server), CGRectMake(0, 0, 800, 600));
    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/mainframe"]]];
    [navigationDelegate waitForDidFinishNavigation];
    RetainPtr childFrame = [webView firstChildFrame];

    // Media controls mark themselves with this class when the page's user interface layout direction is left to right.
    auto controlsDirection = [&](WKFrameInfo *frame) -> String {
        return [webView stringByEvaluatingJavaScript:@"(() => { const controls = internals.shadowRoot(document.querySelector('video'))?.querySelector('.media-controls'); return controls ? (controls.classList.contains('uses-ltr-user-interface-layout-direction') ? 'ltr' : 'rtl') : 'none' })()" inFrame:frame];
    };

    EXPECT_TRUE(Util::waitFor([&] {
        return controlsDirection(nil) == "ltr"_s && controlsDirection(childFrame.get()) == "ltr"_s;
    }));

#if PLATFORM(MAC)
    [webView setUserInterfaceLayoutDirection:NSUserInterfaceLayoutDirectionRightToLeft];
#else
    [webView setSemanticContentAttribute:UISemanticContentAttributeForceRightToLeft];
#endif
    EXPECT_TRUE(Util::waitFor([&] {
        return controlsDirection(nil) == "rtl"_s;
    }));
    EXPECT_TRUE(Util::waitFor([&] {
        return controlsDirection(childFrame.get()) == "rtl"_s;
    }));
}

TEST(SiteIsolation, ConsumingHistoryActionActivationInCrossOriginIframeConsumesItInMainFrame)
{
    HTTPServer server({
        { "/mainframe"_s, { "<body><iframe src='https://webkit.org/iframe'></iframe></body>"_s } },
        { "/iframe"_s, { "<body>iframe</body>"_s } },
    }, HTTPServer::Protocol::HttpsProxy);

    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegate(configurationWithInternals(server));
    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/mainframe"]]];
    [navigationDelegate waitForDidFinishNavigation];
    RetainPtr childFrame = [webView firstChildFrame];

    NSString *hasHistoryActionActivation = @"internals.hasHistoryActionActivation()";
    EXPECT_FALSE([[webView objectByEvaluatingJavaScript:hasHistoryActionActivation] boolValue]);
    [webView objectByEvaluatingJavaScriptWithUserGesture:@"true" inFrame:childFrame.get()];
    EXPECT_TRUE([[webView objectByEvaluatingJavaScript:hasHistoryActionActivation inFrame:childFrame.get()] boolValue]);
    EXPECT_TRUE(Util::waitFor([&] {
        return [[webView objectByEvaluatingJavaScript:hasHistoryActionActivation] boolValue];
    }));

    EXPECT_TRUE([[webView objectByEvaluatingJavaScript:@"internals.consumeHistoryActionUserActivation()" inFrame:childFrame.get()] boolValue]);
    EXPECT_FALSE([[webView objectByEvaluatingJavaScript:hasHistoryActionActivation inFrame:childFrame.get()] boolValue]);
    EXPECT_FALSE([[webView objectByEvaluatingJavaScript:hasHistoryActionActivation] boolValue]);
}

TEST(SiteIsolation, FrameAncestorsBlocksServiceWorkerResponseInCrossOriginIframe)
{
    static constexpr auto serviceWorkerScript = "self.addEventListener('install', () => self.skipWaiting());"
        "self.addEventListener('activate', (event) => event.waitUntil(self.clients.claim()));"
        "self.addEventListener('fetch', (event) => {"
        "    if (event.request.url.endsWith('/framed'))"
        "        event.respondWith(new Response('<body>served by service worker</body>', { headers: { 'Content-Type': 'text/html', 'Content-Security-Policy': \"frame-ancestors 'self'\" } }));"
        "});"_s;
    HTTPServer server({
        { "/mainframe"_s, { "<body><iframe src='https://webkit.org/register'></iframe></body>"_s } },
        { "/register"_s, { "<script>navigator.serviceWorker.register('/sw.js').then(() => navigator.serviceWorker.ready).then(() => alert('ready'))</script>"_s } },
        { "/sw.js"_s, { { { "Content-Type"_s, "application/javascript"_s } }, serviceWorkerScript } },
        { "/framed"_s, { "<body>served by network</body>"_s } },
    }, HTTPServer::Protocol::HttpsProxy);

    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegate(server);
    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/mainframe"]]];
    EXPECT_WK_STREQ([webView _test_waitForAlert], "ready");

    [webView objectByEvaluatingJavaScript:@"window.iframeLoadCount = 0; document.querySelector('iframe').onload = () => { window.iframeLoadCount++ }; true"];
    RetainPtr childFrame = [webView firstChildFrame];
    [webView evaluateJavaScript:@"location.href = '/framed'" inFrame:childFrame.get() completionHandler:nil];
    EXPECT_TRUE(Util::waitFor([&] {
        return [[webView objectByEvaluatingJavaScript:@"window.iframeLoadCount"] intValue] == 1;
    }));

    NSString *bodyText = [webView stringByEvaluatingJavaScript:@"document.body ? document.body.innerText : ''" inFrame:[webView firstChildFrame]];
    EXPECT_FALSE([bodyText containsString:@"served by network"]);
    EXPECT_FALSE([bodyText containsString:@"served by service worker"]);
}


TEST(SiteIsolation, MediaDocumentInCrossOriginIframeRequiresUserGestureToPlay)
{
    RetainPtr<NSData> videoData = [NSData dataWithContentsOfFile:[NSBundle.test_resourcesBundle pathForResource:@"test-mse" ofType:@"mp4"] options:0 error:NULL];
    HTTPResponse videoResponse { videoData.get() };
    videoResponse.setHeaderField("Content-Type"_s, "video/mp4"_s);

    HTTPServer server({
        { "/mainframe"_s, { "<iframe src='https://webkit.org/test-mse.mp4'></iframe>"_s } },
        { "/test-mse.mp4"_s, videoResponse }
    }, HTTPServer::Protocol::HttpsProxy);

    RetainPtr configuration = server.httpsProxyConfiguration();
    configuration.get().mediaTypesRequiringUserActionForPlayback = WKAudiovisualMediaTypeAll;
    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegate(configuration, CGRectMake(0, 0, 800, 600));
    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/mainframe"]]];
    [navigationDelegate waitForDidFinishNavigation];
    RetainPtr childFrame = [webView firstChildFrame];

#if !PLATFORM(IOS_FAMILY)
    // The media document's video downloads automatically but on iOS, a user gesture is needed to download it.
    // On Mac, we wait for enough data to be downloaded to check autoplay is blocked.
    EXPECT_TRUE(Util::waitFor([&] {
        return [[webView objectByEvaluatingJavaScript:@"document.querySelector('video')?.readyState ?? 0" inFrame:childFrame.get()] intValue] == 4;
    }));
    EXPECT_TRUE([[webView objectByEvaluatingJavaScript:@"document.querySelector('video').paused" inFrame:childFrame.get()] boolValue]);
#endif

    __block RetainPtr<id> playResult;
    __block bool done = false;
    [webView _callAsyncJavaScript:@"try { await document.querySelector('video').play(); return 'played'; } catch (error) { return error.name; }" arguments:nil inFrame:childFrame.get() inContentWorld:WKContentWorld.pageWorld withUserGesture:NO completionHandler:^(id result, NSError *error) {
        EXPECT_NULL(error);
        playResult = result;
        done = true;
    }];
    Util::run(&done);
    EXPECT_WK_STREQ(playResult.get(), "NotAllowedError");
    EXPECT_TRUE([[webView objectByEvaluatingJavaScript:@"document.querySelector('video').paused" inFrame:childFrame.get()] boolValue]);
}

TEST(SiteIsolation, CrossOriginObjectWithHTTPErrorRendersFallbackContent)
{
    HTTPServer server({
        { "/mainframe"_s, { "<body><object data='https://webkit.org/missing' type='text/html'><p id='fallback'>fallback</p></object></body>"_s } },
        { "/missing"_s, { 404, { { "Content-Type"_s, "text/html"_s } }, "<body>not found</body>"_s } },
    }, HTTPServer::Protocol::HttpsProxy);

    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegate(server);
    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/mainframe"]]];
    [navigationDelegate waitForDidFinishNavigation];

    // Fallback content is only rendered once the object element gives up on its content frame.
    EXPECT_TRUE(Util::waitFor([&] {
        return [[webView objectByEvaluatingJavaScript:@"document.getElementById('fallback').offsetHeight > 0"] boolValue];
    }));
}

TEST(SiteIsolation, CrossOriginObjectWithNetworkErrorRendersFallbackContent)
{
    HTTPServer server({
        { "/mainframe"_s, { "<body><object data='https://webkit.org/terminate' type='text/html'><p id='fallback'>fallback</p></object></body>"_s } },
        { "/terminate"_s, { HTTPResponse::Behavior::TerminateConnectionAfterReceivingRequest } },
    }, HTTPServer::Protocol::HttpsProxy);

    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegate(server);
    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/mainframe"]]];
    [navigationDelegate waitForDidFinishNavigation];

    EXPECT_TRUE(Util::waitFor([&] {
        return [[webView objectByEvaluatingJavaScript:@"document.getElementById('fallback').offsetHeight > 0"] boolValue];
    }));
}

TEST(SiteIsolation, BackgroundExtendsBeyondPageInCrossOriginIframe)
{
    HTTPServer server({
        { "/mainframe"_s, { "<body><div style='height: 2000px'></div><iframe src='https://webkit.org/iframe'></iframe></body>"_s } },
        { "/iframe"_s, { "<body><div style='height: 2000px'></div></body>"_s } }
    }, HTTPServer::Protocol::HttpsProxy);

    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegate(configurationWithInternals(server), CGRectMake(0, 0, 800, 600));
    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/mainframe"]]];
    [navigationDelegate waitForDidFinishNavigation];
    RetainPtr childFrame = [webView firstChildFrame];

    // A frame's scrolling node rereads the setting when its geometry changes, so each check grows the page.
    auto behaviorForFixedElements = [&](WKFrameInfo *frame) -> String {
        return [webView stringByEvaluatingJavaScript:@"(() => { const div = document.querySelector('div'); div.style.height = `${div.offsetHeight + 100}px`;"
            "return internals.scrollingStateTreeAsText().match(/behavior for fixed (\\d)/)?.[1] ?? '' })()" inFrame:frame];
    };

    EXPECT_TRUE(Util::waitFor([&] {
        return behaviorForFixedElements(nil) == "1"_s && behaviorForFixedElements(childFrame.get()) == "1"_s;
    }));

    [webView _setBackgroundExtendsBeyondPage:NO];
    EXPECT_TRUE(Util::waitFor([&] {
        return behaviorForFixedElements(nil) == "0"_s;
    }));
    EXPECT_TRUE(Util::waitFor([&] {
        return behaviorForFixedElements(childFrame.get()) == "0"_s;
    }));
}

#if PLATFORM(IOS_FAMILY)

TEST(SiteIsolation, TintColorChangeReachesCrossOriginIframe)
{
    HTTPServer server({
        { "/mainframe"_s, { "<body>main frame text<iframe src='https://webkit.org/iframe'></iframe></body>"_s } },
        { "/iframe"_s, { "<body>subframe text</body>"_s } }
    }, HTTPServer::Protocol::HttpsProxy);

    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegate(configurationWithInternals(server), CGRectMake(0, 0, 800, 600));
    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/mainframe"]]];
    [navigationDelegate waitForDidFinishNavigation];
    RetainPtr childFrame = [webView firstChildFrame];
    EXPECT_NE(childFrame.get()._processIdentifier, [webView _webProcessIdentifier]);

    // Without a caret-color, autocorrection markers take their color from the web view's tint.
    auto markerColor = [&](WKFrameInfo *frame) -> String {
        return [webView stringByEvaluatingJavaScript:@"internals.autocorrectionReplacementMarkerColor(document.body.firstChild)" inFrame:frame];
    };
    auto originalMarkerColor = markerColor(nil);
    EXPECT_FALSE(originalMarkerColor.isEmpty());
    EXPECT_WK_STREQ(markerColor(childFrame.get()), originalMarkerColor);

    [webView setTintColor:UIColor.greenColor];
    String newMarkerColor;
    EXPECT_TRUE(Util::waitFor([&] {
        newMarkerColor = markerColor(nil);
        return newMarkerColor != originalMarkerColor;
    }));
    EXPECT_TRUE(Util::waitFor([&] {
        return markerColor(childFrame.get()) == newMarkerColor;
    }));
}

#endif // PLATFORM(IOS_FAMILY)

#if PLATFORM(MAC)

TEST(SiteIsolation, ToggleSmartInsertDeleteInCrossOriginIframe)
{
    HTTPServer server({
        { "/mainframe"_s, { "<body style='margin: 0; font-size: 40px'><iframe style='display: block; width: 400px; height: 100px; border: none' src='https://webkit.org/iframe'></iframe>hello world</body>"_s } },
        { "/iframe"_s, { "<body style='margin: 0; font-size: 40px'>hello world</body>"_s } }
    }, HTTPServer::Protocol::HttpsProxy);

    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegate(server, CGRectMake(0, 0, 800, 600));
    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/mainframe"]]];
    [navigationDelegate waitForDidFinishNavigation];
    RetainPtr childFrame = [webView firstChildFrame];

    // Smart insert and delete decides whether double-clicking a word also selects its trailing space.
    auto selectionAfterDoubleClick = [&](NSPoint point, WKFrameInfo *frame) {
        [webView objectByEvaluatingJavaScript:@"getSelection().removeAllRanges(); true" inFrame:frame];
        [webView sendClicksAtPoint:point numberOfClicks:2];
        String selection;
        EXPECT_TRUE(Util::waitFor([&] {
            selection = [webView stringByEvaluatingJavaScript:@"getSelection().toString()" inFrame:frame];
            return !selection.isEmpty();
        }));
        return selection;
    };
    auto mainFrameWord = NSMakePoint(40, 477);
    auto childFrameWord = NSMakePoint(40, 577);

    auto mainFrameSelectionBeforeToggle = selectionAfterDoubleClick(mainFrameWord, nil);
    EXPECT_WK_STREQ(selectionAfterDoubleClick(childFrameWord, childFrame.get()), mainFrameSelectionBeforeToggle);

    [webView performSelector:@selector(toggleSmartInsertDelete:) withObject:nil];
    auto mainFrameSelectionAfterToggle = selectionAfterDoubleClick(mainFrameWord, nil);
    EXPECT_FALSE(mainFrameSelectionAfterToggle == mainFrameSelectionBeforeToggle);
    EXPECT_WK_STREQ(selectionAfterDoubleClick(childFrameWord, childFrame.get()), mainFrameSelectionAfterToggle);

    [webView performSelector:@selector(toggleSmartInsertDelete:) withObject:nil];
}

TEST(SiteIsolation, KeyboardActivatedClickScreenPositionInCrossOriginIframe)
{
    HTTPServer server({
        { "/mainframe"_s, { "<body>"
            "<iframe id='iframe' style='position: absolute; left: 400px; top: 100px; width: 300px; height: 200px; border: none;' src='https://webkit.org/iframe'></iframe>"
            "<iframe style='position: absolute; left: 50px; top: 100px; width: 300px; height: 200px; border: none;' src='https://example.com/iframe'></iframe>"
            "</body>"_s } },
        { "/iframe"_s, { "<body style='margin: 0'><button style='position: absolute; left: 10px; top: 10px; width: 50px; height: 20px'>button</button>"
            "<script>var clickScreenOffset; document.querySelector('button').addEventListener('click', event => clickScreenOffset = [event.screenX - event.clientX, event.screenY - event.clientY]);</script></body>"_s } }
    }, HTTPServer::Protocol::HttpsProxy);

    auto activateButtonWithSpaceBar = [](TestWKWebView *webView, WKFrameInfo *frame) {
        [webView objectByEvaluatingJavaScriptWithUserGesture:@"document.querySelector('button').focus()" inFrame:frame];
        [webView typeCharacter:' '];
        RetainPtr<NSArray<NSNumber *>> offset;
        EXPECT_TRUE(Util::waitFor([&] {
            id result = [webView objectByEvaluatingJavaScript:@"clickScreenOffset ?? null" inFrame:frame];
            offset = [result isKindOfClass:NSArray.class] ? result : nil;
            return !!offset;
        }));
        return offset;
    };

    auto [webView, navigationDelegate, crossOriginFrame] = webViewWithFocusedCrossOriginIframe(server);
    RetainPtr crossOriginOffset = activateButtonWithSpaceBar(webView.get(), crossOriginFrame.get());
    ASSERT_NOT_NULL(crossOriginOffset.get());

    RetainPtr<WKFrameInfo> sameOriginFrame = [webView mainFrame].childFrames[1].info;
    [webView objectByEvaluatingJavaScript:@"document.querySelector('button').focus()" inFrame:sameOriginFrame.get()];
    EXPECT_TRUE(Util::waitFor([&] {
        return ![[webView firstChildFrame] _isFocused];
    }));
    RetainPtr sameOriginOffset = activateButtonWithSpaceBar(webView.get(), sameOriginFrame.get());
    ASSERT_NOT_NULL(sameOriginOffset.get());

    EXPECT_EQ([crossOriginOffset objectAtIndex:0].intValue - [sameOriginOffset objectAtIndex:0].intValue, 350);
    EXPECT_EQ([crossOriginOffset objectAtIndex:1].intValue, [sameOriginOffset objectAtIndex:1].intValue);
}

TEST(SiteIsolation, AlwaysShowsVerticalScrollerInCrossOriginIframe)
{
    // A custom scrollbar takes up layout width, unlike an overlay scrollbar.
    static constexpr auto iframeHTML = "<body><style>::-webkit-scrollbar { width: 20px; height: 20px; }</style>iframe</body>"_s;
    HTTPServer server({
        { "/mainframe"_s, { "<body><iframe style='width: 300px; height: 300px; border: none' src='https://webkit.org/iframe'></iframe></body>"_s } },
        { "/iframe"_s, { iframeHTML } },
        { "/iframe2"_s, { iframeHTML } }
    }, HTTPServer::Protocol::HttpsProxy);

    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegate(server, CGRectMake(0, 0, 800, 600));
    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/mainframe"]]];
    [navigationDelegate waitForDidFinishNavigation];
    RetainPtr childFrame = [webView firstChildFrame];
    EXPECT_NE(childFrame.get()._processIdentifier, [webView _webProcessIdentifier]);

    auto iframeHasVerticalScrollbar = [&] {
        return [[webView objectByEvaluatingJavaScript:@"document.documentElement.clientWidth < innerWidth" inFrame:[webView firstChildFrame]] boolValue];
    };
    EXPECT_FALSE(iframeHasVerticalScrollbar());

    // Like a same-process iframe, the iframe's frame view reads the setting when its next document commits.
    [webView _setAlwaysShowsVerticalScroller:YES];
    [webView objectByEvaluatingJavaScript:@"location.href = '/iframe2'; true" inFrame:childFrame.get()];
    EXPECT_TRUE(Util::waitFor([&] {
        return [[webView firstChildFrame].request.URL.path isEqualToString:@"/iframe2"];
    }));
    EXPECT_TRUE(iframeHasVerticalScrollbar());
    EXPECT_EQ([webView firstChildFrame]._processIdentifier, childFrame.get()._processIdentifier);
}

#endif // PLATFORM(MAC)

#if PLATFORM(IOS_FAMILY)

static NSUInteger markerCountInFrame(TestWKWebView *webView, WKFrameInfo *frame, NSString *markerType)
{
    RetainPtr script = [NSString stringWithFormat:@"internals.markerCountForNode(document.body.firstChild, '%@')", markerType];
    return [[webView objectByEvaluatingJavaScript:script.get() inFrame:frame] unsignedIntegerValue];
}

TEST(SiteIsolation, DictationAlternativesInCrossOriginIframe)
{
    HTTPServer server({
        { "/mainframe"_s, { mainFrameTextWithCrossOriginIframe } },
        { "/iframe"_s, { "<body contenteditable>hello world&nbsp;</body>"_s } }
    }, HTTPServer::Protocol::HttpsProxy);

    RetainPtr configuration = configurationWithInternals(server);
    auto [webView, navigationDelegate, childFrame] = webViewWithFocusedCrossOriginIframe(server, configuration.get());
    setSelectionInFrame(webView.get(), childFrame.get(), @"getSelection().setPosition(document.body.firstChild, 11)", _WKSelectionAttributeIsCaret);

    RetainPtr alternatives = adoptNS([[NSTextAlternatives alloc] initWithPrimaryString:@"hello world" alternativeStrings:@[ @"👋🌎" ]]);
    [[webView textInputContentView] addTextAlternatives:alternatives.get()];
    EXPECT_TRUE(Util::waitFor([&] {
        return markerCountInFrame(webView.get(), childFrame.get(), @"dictationalternatives") == 1;
    }));

    [[webView textInputContentView] removeEmojiAlternatives];
    EXPECT_TRUE(Util::waitFor([&] {
        return !markerCountInFrame(webView.get(), childFrame.get(), @"dictationalternatives");
    }));
}

TEST(SiteIsolation, DictationStreamingOpacityInCrossOriginIframe)
{
    HTTPServer server({
        { "/mainframe"_s, { mainFrameTextWithCrossOriginIframe } },
        { "/iframe"_s, { "<body contenteditable>hello world</body>"_s } }
    }, HTTPServer::Protocol::HttpsProxy);

    RetainPtr configuration = configurationWithInternals(server);
    auto [webView, navigationDelegate, childFrame] = webViewWithFocusedCrossOriginIframe(server, configuration.get());
    setSelectionInFrame(webView.get(), childFrame.get(), @"getSelection().setPosition(document.body.firstChild, 11)", _WKSelectionAttributeIsCaret);

    [[webView textInputContentView] _setDictationStreamingOpacity:0.5 forHypothesisText:@"hello world" streamingRange:NSMakeRange(6, 5)];
    EXPECT_TRUE(Util::waitFor([&] {
        return markerCountInFrame(webView.get(), childFrame.get(), @"dictationstreamingopacity") == 1;
    }));

    [[webView textInputContentView] _clearDictationStreamingOpacity];
    EXPECT_TRUE(Util::waitFor([&] {
        return !markerCountInFrame(webView.get(), childFrame.get(), @"dictationstreamingopacity");
    }));
}

TEST(SiteIsolation, InsertFinalDictationResultInCrossOriginIframe)
{
    HTTPServer server({
        { "/mainframe"_s, { mainFrameTextWithCrossOriginIframe } },
        { "/iframe"_s, { "<body contenteditable></body>"_s } }
    }, HTTPServer::Protocol::HttpsProxy);

    RetainPtr configuration = configurationWithInternals(server);
    auto [webView, navigationDelegate, childFrame] = webViewWithFocusedCrossOriginIframe(server, configuration.get());
    setSelectionInFrame(webView.get(), childFrame.get(), @"getSelection().setPosition(document.body, 0)", _WKSelectionAttributeIsCaret);

    // Typing right after a dictated word removes its alternatives, unless it's part of inserting the final dictation result.
    [[webView textInputContentView] willInsertFinalDictationResult];
    [webView insertText:@"wanna" alternatives:@[ @"want to" ]];
    [webView insertText:@"." alternatives:@[ ]];
    [[webView textInputContentView] didInsertFinalDictationResult];

    EXPECT_TRUE(Util::waitFor([&] {
        return [[webView stringByEvaluatingJavaScript:@"document.body.textContent" inFrame:childFrame.get()] isEqualToString:@"wanna."];
    }));
    EXPECT_EQ(1U, markerCountInFrame(webView.get(), childFrame.get(), @"dictationalternatives"));
}

#endif // PLATFORM(IOS_FAMILY)

#if ENABLE(ATTACHMENT_ELEMENT)

// Inserting an attachment acts on the focused frame's selection, so it must go to the focused frame's process.
// Updates and icons for an existing attachment must go to the process whose document contains it, and that
// process must be able to find the element even when it isn't in the main frame's document.

static RetainPtr<WKWebViewConfiguration> attachmentEnabledConfiguration(const HTTPServer& server)
{
    RetainPtr configuration = server.httpsProxyConfiguration();
    [configuration _setAttachmentElementEnabled:YES];
    return configuration;
}

static RetainPtr<NSFileWrapper> textFileWrapper(NSString *filename)
{
    RetainPtr fileWrapper = adoptNS([[NSFileWrapper alloc] initRegularFileWithContents:[@"Hello world" dataUsingEncoding:NSUTF8StringEncoding]]);
    [fileWrapper setPreferredFilename:filename];
    return fileWrapper;
}

static NSString * const attachmentTitleScript = @"document.querySelector('attachment')?.getAttribute('title') ?? ''";

TEST(SiteIsolation, InsertAttachmentInCrossOriginIframe)
{
    HTTPServer server({
        { "/mainframe"_s, { mainFrameTextWithCrossOriginIframe } },
        { "/iframe"_s, { "<body contenteditable></body>"_s } }
    }, HTTPServer::Protocol::HttpsProxy);

    RetainPtr configuration = attachmentEnabledConfiguration(server);
    auto [webView, navigationDelegate, childFrame] = webViewWithFocusedCrossOriginIframe(server, configuration.get());
    setSelectionInFrame(webView.get(), childFrame.get(), @"getSelection().setPosition(document.body, 0)", _WKSelectionAttributeIsCaret);

    // The completion handler runs whether or not anything was inserted, so check the iframe's document.
    __block bool done = false;
    [webView _insertAttachmentWithFileWrapper:textFileWrapper(@"hello.txt").get() contentType:@"text/plain" completion:^(BOOL) {
        done = true;
    }];
    Util::run(&done);

    EXPECT_TRUE(Util::waitFor([&] {
        return [[webView stringByEvaluatingJavaScript:attachmentTitleScript inFrame:childFrame.get()] isEqualToString:@"hello.txt"];
    }));
}

TEST(SiteIsolation, SetFileWrapperForAttachmentInCrossOriginIframe)
{
    HTTPServer server({
        { "/mainframe"_s, { mainFrameTextWithCrossOriginIframe } },
        { "/iframe"_s, { "<body><attachment title='original.txt' type='text/plain'></attachment></body>"_s } }
    }, HTTPServer::Protocol::HttpsProxy);

    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegate(attachmentEnabledConfiguration(server), CGRectMake(0, 0, 800, 600));
    RetainPtr observer = adoptNS([SiteIsolationAttachmentObserver new]);
    [webView setUIDelegate:observer.get()];
    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/mainframe"]]];
    [navigationDelegate waitForDidFinishNavigation];

    // The iframe's process reports the attachment when its element is connected.
    EXPECT_TRUE(Util::waitFor([&] {
        return [observer insertedAttachments].count == 1;
    }));
    RetainPtr<_WKAttachment> attachment = [observer insertedAttachments].firstObject;

    __block bool done = false;
    [attachment setFileWrapper:textFileWrapper(@"updated.txt").get() contentType:@"text/plain" completion:^(NSError *) {
        done = true;
    }];
    Util::run(&done);

    RetainPtr childFrame = [webView firstChildFrame];
    EXPECT_TRUE(Util::waitFor([&] {
        return [[webView stringByEvaluatingJavaScript:attachmentTitleScript inFrame:childFrame.get()] isEqualToString:@"updated.txt"];
    }));
}

#if PLATFORM(MAC)

TEST(SiteIsolation, AttachmentIconInCrossOriginIframe)
{
    HTTPServer server({
        { "/mainframe"_s, { "<body style='margin: 0'><attachment title='main.txt' type='text/plain'></attachment><iframe id='iframe' style='width: 400px; height: 300px; border: none;' src='https://webkit.org/iframe'></iframe></body>"_s } },
        { "/iframe"_s, { "<body><attachment title='subframe.txt' type='text/plain'></attachment></body>"_s } }
    }, HTTPServer::Protocol::HttpsProxy);

    // Use the internals-enabled plug-in to reach the attachment's user agent shadow tree, and point the data
    // store at the test HTTPS proxy, since _test_configurationWithTestPlugInClassName: doesn't set one up.
    RetainPtr configuration = [WKWebViewConfiguration _test_configurationWithTestPlugInClassName:@"WebProcessPlugInWithInternals" configureJSCForTesting:YES];
    RetainPtr storeConfiguration = adoptNS([[_WKWebsiteDataStoreConfiguration alloc] initNonPersistentConfiguration]);
    [storeConfiguration setHTTPSProxy:[NSURL URLWithString:[NSString stringWithFormat:@"https://127.0.0.1:%d/", server.port()]]];
    [configuration setWebsiteDataStore:adoptNS([[WKWebsiteDataStore alloc] _initWithConfiguration:storeConfiguration.get()]).get()];
    [configuration _setAttachmentElementEnabled:YES];

    // A wide-layout attachment shows its icon in an <img> in its shadow tree, so a delivered icon is observable.
    // This has to be set on the configuration; WKWebView overwrites the preference from it at initialization.
    [configuration _setAttachmentWideLayoutEnabled:YES];

    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegate(configuration, CGRectMake(0, 0, 800, 600));
    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/mainframe"]]];
    [navigationDelegate waitForDidFinishNavigation];
    [webView waitForNextPresentationUpdate];

    NSString *iconIsLoadedScript = @"(() => {"
        "    const icon = internals.shadowRoot(document.querySelector('attachment'))?.getElementById('attachment-icon');"
        "    return !!icon && icon.src.startsWith('blob:');"
        "})()";

    // The main frame's attachment checks that icons are delivered at all, so a failure below is specific to the iframe.
    EXPECT_TRUE(Util::waitFor([&] {
        return [[webView objectByEvaluatingJavaScript:iconIsLoadedScript] boolValue];
    }));

    RetainPtr childFrame = [webView firstChildFrame];
    EXPECT_TRUE(Util::waitFor([&] {
        return [[webView objectByEvaluatingJavaScript:iconIsLoadedScript inFrame:childFrame.get()] boolValue];
    }));
}

#endif // PLATFORM(MAC)

#endif // ENABLE(ATTACHMENT_ELEMENT)

#if PLATFORM(MAC)

TEST(SiteIsolation, DeviceScaleFactorChangeUpdatesCrossOriginIframeCompositingScale)
{
    HTTPServer server({
        { "/mainframe"_s, { mainFrameTextWithCrossOriginIframe } },
        { "/iframe"_s, { "<body><div style='will-change: transform; width: 100px; height: 100px; background: green'></div></body>"_s } }
    }, HTTPServer::Protocol::HttpsProxy);

    RetainPtr configuration = [WKWebViewConfiguration _test_configurationWithTestPlugInClassName:@"WebProcessPlugInWithInternals" configureJSCForTesting:YES];
    RetainPtr storeConfiguration = adoptNS([[_WKWebsiteDataStoreConfiguration alloc] initNonPersistentConfiguration]);
    [storeConfiguration setHTTPSProxy:[NSURL URLWithString:[NSString stringWithFormat:@"https://127.0.0.1:%d/", server.port()]]];
    [configuration setWebsiteDataStore:adoptNS([[WKWebsiteDataStore alloc] _initWithConfiguration:storeConfiguration.get()]).get()];

    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegate(configuration, CGRectMake(0, 0, 800, 600));
    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/mainframe"]]];
    [navigationDelegate waitForDidFinishNavigation];
    RetainPtr childFrame = [webView firstChildFrame];

    NSString *layerTreeScript = @"internals.layerTreeAsText(document, internals.LAYER_TREE_INCLUDES_VISIBLE_RECTS)";

    [webView _setOverrideDeviceScaleFactor:3];
    [webView waitForNextPresentationUpdate];
    EXPECT_TRUE(Util::waitFor([&] {
        return [[webView stringByEvaluatingJavaScript:layerTreeScript inFrame:childFrame.get()] containsString:@"(contentsScale 3.00)"];
    }));

    [webView _setOverrideDeviceScaleFactor:1];
    [webView waitForNextPresentationUpdate];
    EXPECT_TRUE(Util::waitFor([&] {
        return [[webView stringByEvaluatingJavaScript:layerTreeScript inFrame:childFrame.get()] containsString:@"(contentsScale 1.00)"];
    }));
}

static NSScrollerStyle siteIsolationScrollerStyle;

static NSScrollerStyle siteIsolationPreferredScrollerStyle(id, SEL)
{
    return siteIsolationScrollerStyle;
}

TEST(SiteIsolation, ScrollerStyleChangeUpdatesCrossOriginIframe)
{
    static constexpr auto scrollerHTML = "<div id='scroller' style='width: 200px; height: 200px; overflow: scroll'><div id='content' style='height: 1000px'></div></div>"_s;
    HTTPServer server({
        { "/mainframe"_s, { makeString("<body style='margin: 0'>"_s, scrollerHTML, "<iframe id='iframe' style='width: 400px; height: 300px; border: none;' src='https://webkit.org/iframe'></iframe></body>"_s) } },
        { "/iframe"_s, { makeString("<body style='margin: 0'>"_s, scrollerHTML, "</body>"_s) } }
    }, HTTPServer::Protocol::HttpsProxy);

    {
        // Web processes take their initial scroller style from the UI process, so they all start with legacy scroll bars.
        siteIsolationScrollerStyle = NSScrollerStyleLegacy;
        ClassMethodSwizzler swizzler(NSScroller.class, @selector(preferredScrollerStyle), reinterpret_cast<IMP>(siteIsolationPreferredScrollerStyle));

        RetainPtr configuration = [WKWebViewConfiguration _test_configurationWithTestPlugInClassName:@"WebProcessPlugInWithInternals" configureJSCForTesting:YES];
        RetainPtr storeConfiguration = adoptNS([[_WKWebsiteDataStoreConfiguration alloc] initNonPersistentConfiguration]);
        [storeConfiguration setHTTPSProxy:[NSURL URLWithString:[NSString stringWithFormat:@"https://127.0.0.1:%d/", server.port()]]];
        [configuration setWebsiteDataStore:adoptNS([[WKWebsiteDataStore alloc] _initWithConfiguration:storeConfiguration.get()]).get()];

        auto [webView, navigationDelegate] = siteIsolatedViewAndDelegate(configuration, CGRectMake(0, 0, 800, 600));
        [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/mainframe"]]];
        [navigationDelegate waitForDidFinishNavigation];
        RetainPtr childFrame = [webView firstChildFrame];

        // AppKit restyles scrollers that aren't scrolled asynchronously by itself, so wait until both are.
        NSString *controllerTypeScript = @"internals.scrollbarsControllerTypeForNode(document.getElementById('scroller'))";
        EXPECT_TRUE(Util::waitFor([&] {
            return [[webView stringByEvaluatingJavaScript:controllerTypeScript] isEqualToString:@"RemoteScrollbarsController"]
                && [[webView stringByEvaluatingJavaScript:controllerTypeScript inFrame:childFrame.get()] isEqualToString:@"RemoteScrollbarsController"];
        }));

        // The content only gets the vertical scroll bar's space back once its scroller is laid out again for the new style.
        NSString *contentWidthScript = @"document.getElementById('content').offsetWidth";
        EXPECT_LT([webView stringByEvaluatingJavaScript:contentWidthScript].intValue, 200);
        EXPECT_LT([webView stringByEvaluatingJavaScript:contentWidthScript inFrame:childFrame.get()].intValue, 200);

        siteIsolationScrollerStyle = NSScrollerStyleOverlay;
        [NSNotificationCenter.defaultCenter postNotificationName:NSPreferredScrollerStyleDidChangeNotification object:nil];

        // The main frame checks that the new style reaches web processes at all, so a failure below is specific to the iframe.
        EXPECT_TRUE(Util::waitFor([&] {
            return [webView stringByEvaluatingJavaScript:contentWidthScript].intValue == 200;
        }));
        EXPECT_TRUE(Util::waitFor([&] {
            return [webView stringByEvaluatingJavaScript:contentWidthScript inFrame:childFrame.get()].intValue == 200;
        }));
    }

    // Put anything that observed the swizzled style back on the real one.
    [NSNotificationCenter.defaultCenter postNotificationName:NSPreferredScrollerStyleDidChangeNotification object:nil];
}

// Remote snapshots record the frames into the GPU process, so the legacy scroll bars, which are drawn
// into image buffers there, have to be drawn into image buffers with pixels.
TEST(SiteIsolation, RemoteSnapshotIncludesLegacyScrollbars)
{
    static constexpr auto scrollerHTML = "<div id='scroller' style='width: 100px; height: 100px; overflow: scroll; background-color: rgb(0, 255, 0)'><div style='height: 1000px'></div></div>"_s;
    HTTPServer server({
        { "/mainframe"_s, { makeString("<body style='margin: 0'>"_s, scrollerHTML, "<iframe style='display: block; width: 200px; height: 200px; border: none;' src='https://webkit.org/iframe'></iframe></body>"_s) } },
        { "/iframe"_s, { makeString("<body style='margin: 0'>"_s, scrollerHTML, "</body>"_s) } }
    }, HTTPServer::Protocol::HttpsProxy);

    {
        // Web processes take their scroller style from the UI process.
        siteIsolationScrollerStyle = NSScrollerStyleLegacy;
        ClassMethodSwizzler swizzler(NSScroller.class, @selector(preferredScrollerStyle), reinterpret_cast<IMP>(siteIsolationPreferredScrollerStyle));

        RetainPtr configuration = server.httpsProxyConfiguration();
        setFeatureEnabled(configuration.get(), @"RemoteSnapshottingEnabled", true);
        setFeatureEnabled(configuration.get(), @"UseGPUProcessForDOMRenderingEnabled", true);
        CGFloat viewSize = 400;
        auto [webView, navigationDelegate] = siteIsolatedViewAndDelegate(configuration, CGRectMake(0, 0, viewSize, viewSize));
        [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/mainframe"]]];
        [navigationDelegate waitForDidFinishNavigationAndLoadInSubframe];
        RetainPtr childFrame = [webView firstChildFrame];
        EXPECT_NE([webView mainFrame].info._processIdentifier, [childFrame _processIdentifier]);

        // Legacy scroll bars take up space. The scroll bar tracks start where the client area ends.
        NSString *clientWidthScript = @"document.getElementById('scroller').clientWidth";
        int clientWidth = [webView stringByEvaluatingJavaScript:clientWidthScript].intValue;
        EXPECT_LT(clientWidth, 100);
        EXPECT_EQ([webView stringByEvaluatingJavaScript:clientWidthScript inFrame:childFrame.get()].intValue, clientWidth);

        RetainPtr snapshotConfiguration = adoptNS([[WKSnapshotConfiguration alloc] init]);
        [snapshotConfiguration setRect:NSMakeRect(0, 0, viewSize, viewSize)];
        [snapshotConfiguration setSnapshotWidth:@(viewSize)];

        __block RetainPtr<CGImageRef> image;
        __block bool done = false;
        [webView takeSnapshotWithConfiguration:snapshotConfiguration.get() completionHandler:^(NSImage *snapshotImage, NSError *error) {
            EXPECT_NULL(error);
            image = Util::convertToCGImage(snapshotImage);
            done = true;
        }];
        Util::run(&done);
        ASSERT_NOT_NULL(image.get());

        CGImagePixelReader reader { image.get() };
        unsigned scale = reader.width() / viewSize;
        unsigned trackMiddle = (clientWidth + 100) / 2;
        // The main frame's scroller is at the top, and the iframe's scroller is right below it.
        for (unsigned top : { 0, 100 }) {
            EXPECT_WK_STREQ("rgb(0, 255, 0)", reader.cssColorAt(40 * scale, (top + 40) * scale));
            EXPECT_WK_STRNE("rgb(0, 255, 0)", reader.cssColorAt(trackMiddle * scale, (top + 60) * scale));
            EXPECT_WK_STRNE("rgb(0, 255, 0)", reader.cssColorAt(40 * scale, (top + trackMiddle) * scale));
        }
    }

    // Put anything that observed the swizzled style back on the real one.
    [NSNotificationCenter.defaultCenter postNotificationName:NSPreferredScrollerStyleDidChangeNotification object:nil];
}

// A cross-site frame paints itself into remote snapshots in its own process, so its process has to paint its scroll bars.
TEST(SiteIsolation, RemoteSnapshotIncludesCrossSiteFrameScrollbars)
{
    static constexpr auto frameHTML = "<body style='margin: 0; height: 1000px; background-color: rgb(0, 255, 0)'></body>"_s;
    HTTPServer server({
        { "/mainframe"_s, { "<body style='margin: 0; background-color: rgb(0, 255, 0)'><iframe style='display: block; width: 200px; height: 200px; border: none;' src='https://webkit.org/iframe'></iframe></body>"_s } },
        { "/iframe"_s, { frameHTML } }
    }, HTTPServer::Protocol::HttpsProxy);

    {
        // Web processes take their scroller style from the UI process.
        siteIsolationScrollerStyle = NSScrollerStyleLegacy;
        ClassMethodSwizzler swizzler(NSScroller.class, @selector(preferredScrollerStyle), reinterpret_cast<IMP>(siteIsolationPreferredScrollerStyle));

        RetainPtr configuration = server.httpsProxyConfiguration();
        setFeatureEnabled(configuration.get(), @"RemoteSnapshottingEnabled", true);
        setFeatureEnabled(configuration.get(), @"UseGPUProcessForDOMRenderingEnabled", true);
        CGFloat viewSize = 400;
        auto [webView, navigationDelegate] = siteIsolatedViewAndDelegate(configuration, CGRectMake(0, 0, viewSize, viewSize));
        [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/mainframe"]]];
        [navigationDelegate waitForDidFinishNavigationAndLoadInSubframe];
        RetainPtr childFrame = [webView firstChildFrame];
        EXPECT_NE([webView mainFrame].info._processIdentifier, [childFrame _processIdentifier]);

        // Legacy scroll bars take up space. The scroll bar track starts where the client area ends.
        int clientWidth = [webView stringByEvaluatingJavaScript:@"document.documentElement.clientWidth" inFrame:childFrame.get()].intValue;
        ASSERT_GT(clientWidth, 0);
        EXPECT_LT(clientWidth, 200);

        RetainPtr snapshotConfiguration = adoptNS([[WKSnapshotConfiguration alloc] init]);
        [snapshotConfiguration setRect:NSMakeRect(0, 0, viewSize, viewSize)];
        [snapshotConfiguration setSnapshotWidth:@(viewSize)];

        __block RetainPtr<CGImageRef> image;
        __block bool done = false;
        [webView takeSnapshotWithConfiguration:snapshotConfiguration.get() completionHandler:^(NSImage *snapshotImage, NSError *error) {
            EXPECT_NULL(error);
            image = Util::convertToCGImage(snapshotImage);
            done = true;
        }];
        Util::run(&done);
        ASSERT_NOT_NULL(image.get());

        CGImagePixelReader reader { image.get() };
        unsigned scale = reader.width() / viewSize;
        EXPECT_WK_STREQ("rgb(0, 255, 0)", reader.cssColorAt(40 * scale, 100 * scale));
        EXPECT_WK_STRNE("rgb(0, 255, 0)", reader.cssColorAt((clientWidth + 200) / 2 * scale, 100 * scale));
        EXPECT_WK_STREQ("rgb(0, 255, 0)", reader.cssColorAt(300 * scale, 100 * scale));
    }

    // Put anything that observed the swizzled style back on the real one.
    [NSNotificationCenter.defaultCenter postNotificationName:NSPreferredScrollerStyleDidChangeNotification object:nil];
}

// A cross-site frame paints itself into remote snapshots in its own process, so its process has to leave
// out its selection when the snapshot is taken without selection highlighting.
TEST(SiteIsolation, RemoteSnapshotExcludesSelectionInCrossSiteFrame)
{
    HTTPServer server({
        { "/mainframe"_s, { "<body style='margin: 0; background-color: rgb(0, 0, 255)'><iframe style='display: block; width: 300px; height: 200px; border: none;' src='https://webkit.org/iframe'></iframe></body>"_s } },
        { "/iframe"_s, { "<style>::selection { background-color: rgb(255, 0, 0); }</style><body style='margin: 0; background-color: rgb(0, 255, 0)'><div id='target' style='font-size: 100px; line-height: 100px; white-space: pre'>&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;</div></body>"_s } }
    }, HTTPServer::Protocol::HttpsProxy);

    RetainPtr configuration = server.httpsProxyConfiguration();
    setFeatureEnabled(configuration.get(), @"RemoteSnapshottingEnabled", true);
    setFeatureEnabled(configuration.get(), @"UseGPUProcessForDOMRenderingEnabled", true);
    CGFloat viewSize = 400;
    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegate(configuration, CGRectMake(0, 0, viewSize, viewSize));
    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/mainframe"]]];
    [navigationDelegate waitForDidFinishNavigationAndLoadInSubframe];
    RetainPtr childFrame = [webView firstChildFrame];

    [webView objectByEvaluatingJavaScript:@"getSelection().selectAllChildren(document.getElementById('target'))" inFrame:childFrame.get()];
    EXPECT_WK_STREQ("range", [webView stringByEvaluatingJavaScript:@"getSelection().type.toLowerCase()" inFrame:childFrame.get()]);

    auto takeSnapshot = [&](BOOL includesSelectionHighlighting) {
        RetainPtr snapshotConfiguration = adoptNS([[WKSnapshotConfiguration alloc] init]);
        [snapshotConfiguration setRect:NSMakeRect(0, 0, viewSize, viewSize)];
        [snapshotConfiguration setSnapshotWidth:@(viewSize)];
        [snapshotConfiguration _setIncludesSelectionHighlighting:includesSelectionHighlighting];

        __block RetainPtr<CGImageRef> image;
        __block bool done = false;
        [webView takeSnapshotWithConfiguration:snapshotConfiguration.get() completionHandler:^(NSImage *snapshotImage, NSError *error) {
            EXPECT_NULL(error);
            image = Util::convertToCGImage(snapshotImage);
            done = true;
        }];
        Util::run(&done);
        return image;
    };

    // The selection covers the start of the frame, which is otherwise green, and the main frame is blue around it.
    // A snapshot that excludes selection highlighting must show the frame's green background under the selection.
    RetainPtr imageWithoutSelection = takeSnapshot(NO);
    ASSERT_NOT_NULL(imageWithoutSelection.get());
    CGImagePixelReader readerWithoutSelection { imageWithoutSelection.get() };
    unsigned scale = readerWithoutSelection.width() / viewSize;
    EXPECT_WK_STREQ("rgb(0, 255, 0)", readerWithoutSelection.cssColorAt(20 * scale, 50 * scale));
    EXPECT_WK_STREQ("rgb(0, 255, 0)", readerWithoutSelection.cssColorAt(20 * scale, 150 * scale));
    EXPECT_WK_STREQ("rgb(0, 0, 255)", readerWithoutSelection.cssColorAt(350 * scale, 50 * scale));

    // Taking the snapshot leaves the selection in place.
    EXPECT_WK_STREQ("range", [webView stringByEvaluatingJavaScript:@"getSelection().type.toLowerCase()" inFrame:childFrame.get()]);
}

TEST(SiteIsolation, OverlayScrollbarStyleChangeUpdatesCrossOriginIframe)
{
    HTTPServer server({
        { "/mainframe"_s, { mainFrameTextWithCrossOriginIframe } },
        { "/iframe"_s, { "<body>iframe text</body>"_s } }
    }, HTTPServer::Protocol::HttpsProxy);

    RetainPtr configuration = [WKWebViewConfiguration _test_configurationWithTestPlugInClassName:@"WebProcessPlugInWithInternals" configureJSCForTesting:YES];
    RetainPtr storeConfiguration = adoptNS([[_WKWebsiteDataStoreConfiguration alloc] initNonPersistentConfiguration]);
    [storeConfiguration setHTTPSProxy:[NSURL URLWithString:[NSString stringWithFormat:@"https://127.0.0.1:%d/", server.port()]]];
    [configuration setWebsiteDataStore:adoptNS([[WKWebsiteDataStore alloc] _initWithConfiguration:storeConfiguration.get()]).get()];

    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegate(configuration, CGRectMake(0, 0, 800, 600));
    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/mainframe"]]];
    [navigationDelegate waitForDidFinishNavigation];
    RetainPtr childFrame = [webView firstChildFrame];

    NSString *styleScript = @"internals.scrollbarOverlayStyle()";
    EXPECT_WK_STREQ("default", [webView stringByEvaluatingJavaScript:styleScript inFrame:childFrame.get()]);

    [webView _setOverlayScrollbarStyle:_WKOverlayScrollbarStyleLight];
    EXPECT_TRUE(Util::waitFor([&] {
        return [[webView stringByEvaluatingJavaScript:styleScript inFrame:childFrame.get()] isEqualToString:@"light"];
    }));
    EXPECT_WK_STREQ("light", [webView stringByEvaluatingJavaScript:styleScript]);
}

static void checkScrollerStyleChangeUpdatesNestedIframes(bool siteIsolationEnabled)
{
    static constexpr auto scrollerHTML = "<div id='scroller' style='width: 200px; height: 200px; overflow: scroll'><div id='content' style='height: 1000px'></div></div>"_s;
    static constexpr auto nestedIframeHTML = "<iframe style='width: 200px; height: 200px; border: none;' src='/nested'></iframe>"_s;
    HTTPServer server({
        { "/mainframe"_s, { makeString("<body style='margin: 0; display: flex'>"_s, scrollerHTML, nestedIframeHTML, "<iframe style='width: 400px; height: 200px; border: none;' src='https://webkit.org/iframe'></iframe></body>"_s) } },
        { "/iframe"_s, { makeString("<body style='margin: 0; display: flex'>"_s, scrollerHTML, nestedIframeHTML, "</body>"_s) } },
        { "/nested"_s, { makeString("<body style='margin: 0'>"_s, scrollerHTML, "</body>"_s) } }
    }, HTTPServer::Protocol::HttpsProxy);

    {
        siteIsolationScrollerStyle = NSScrollerStyleLegacy;
        ClassMethodSwizzler swizzler(NSScroller.class, @selector(preferredScrollerStyle), reinterpret_cast<IMP>(siteIsolationPreferredScrollerStyle));

        RetainPtr configuration = [WKWebViewConfiguration _test_configurationWithTestPlugInClassName:@"WebProcessPlugInWithInternals" configureJSCForTesting:YES];
        RetainPtr storeConfiguration = adoptNS([[_WKWebsiteDataStoreConfiguration alloc] initNonPersistentConfiguration]);
        [storeConfiguration setHTTPSProxy:[NSURL URLWithString:[NSString stringWithFormat:@"https://127.0.0.1:%d/", server.port()]]];
        [configuration setWebsiteDataStore:adoptNS([[WKWebsiteDataStore alloc] _initWithConfiguration:storeConfiguration.get()]).get()];

        auto [webView, navigationDelegate] = siteIsolatedViewAndDelegate(configuration, CGRectMake(0, 0, 800, 600), siteIsolationEnabled);
        [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/mainframe"]]];
        [navigationDelegate waitForDidFinishNavigation];

        // Under Site Isolation the main frame and the cross-site iframe are local roots. The two /nested iframes never are.
        RetainPtr<WKFrameInfo> sameSiteIframe;
        RetainPtr<WKFrameInfo> crossSiteIframe;
        RetainPtr<WKFrameInfo> iframeInCrossSiteIframe;
        ASSERT_TRUE(Util::waitFor([&] -> bool {
            RetainPtr<NSArray<_WKFrameTreeNode *>> childFrames = [webView mainFrame].childFrames;
            if ([childFrames count] != 2 || ![childFrames.get()[1] childFrames].count)
                return false;
            sameSiteIframe = [childFrames.get()[0] info];
            crossSiteIframe = [childFrames.get()[1] info];
            iframeInCrossSiteIframe = [childFrames.get()[1] childFrames].firstObject.info;
            return [[webView stringByEvaluatingJavaScript:@"location.href" inFrame:iframeInCrossSiteIframe.get()] isEqualToString:@"https://webkit.org/nested"];
        }));
        EXPECT_WK_STREQ("https://example.com/nested", [webView stringByEvaluatingJavaScript:@"location.href" inFrame:sameSiteIframe.get()]);
        EXPECT_WK_STREQ("https://webkit.org/iframe", [webView stringByEvaluatingJavaScript:@"location.href" inFrame:crossSiteIframe.get()]);

        std::array<std::pair<const char*, RetainPtr<WKFrameInfo>>, 4> frames { {
            { "main frame", nil },
            { "same-site iframe", sameSiteIframe },
            { "cross-site iframe", crossSiteIframe },
            { "iframe in cross-site iframe", iframeInCrossSiteIframe },
        } };

        auto contentWidth = [&](WKFrameInfo *frame) {
            return [webView stringByEvaluatingJavaScript:@"document.getElementById('content').offsetWidth" inFrame:frame].intValue;
        };
        for (auto& [name, frame] : frames) {
            EXPECT_TRUE(Util::waitFor([&] {
                return [[webView stringByEvaluatingJavaScript:@"internals.scrollbarsControllerTypeForNode(document.getElementById('scroller'))" inFrame:frame.get()] isEqualToString:@"RemoteScrollbarsController"];
            })) << name;
            EXPECT_LT(contentWidth(frame.get()), 200) << name;
        }

        siteIsolationScrollerStyle = NSScrollerStyleOverlay;
        [NSNotificationCenter.defaultCenter postNotificationName:NSPreferredScrollerStyleDidChangeNotification object:nil];

        Util::waitFor([&] {
            return std::ranges::all_of(frames, [&](auto& entry) {
                return contentWidth(entry.second.get()) == 200;
            });
        });
        for (auto& [name, frame] : frames)
            EXPECT_EQ(contentWidth(frame.get()), 200) << name;
    }

    [NSNotificationCenter.defaultCenter postNotificationName:NSPreferredScrollerStyleDidChangeNotification object:nil];
}

TEST(SiteIsolation, ScrollerStyleChangeUpdatesNestedIframes)
{
    checkScrollerStyleChangeUpdatesNestedIframes(true);
}

TEST(SiteIsolation, ScrollerStyleChangeUpdatesNestedIframesWithoutSiteIsolation)
{
    checkScrollerStyleChangeUpdatesNestedIframes(false);
}

#endif // PLATFORM(MAC)

// Replies to a text checking request must go to the web process that made it. Only that process has the
// pending request; any other process drops the reply.

#if PLATFORM(MAC)

static unsigned synchronousTextCheckCount;
static RetainPtr<NSString> pendingExtendedCheckString;
static BlockPtr<void(NSInteger, NSArray<NSTextCheckingResult *> *)> pendingExtendedCheckCompletion;

static NSArray<NSTextCheckingResult *> *swizzledCheckStringCountingChecks(id, SEL, NSString *, NSRange, NSTextCheckingTypes, NSDictionary *, NSInteger, NSOrthography **, NSInteger *)
{
    ++synchronousTextCheckCount;
    return @[ ];
}

static NSInteger swizzledRequestGrammarCheckingDeferringCompletion(id, SEL, NSString *stringToCheck, NSRange, NSString *, NSDictionary *, void (^completionHandler)(NSInteger, NSArray<NSTextCheckingResult *> *))
{
    pendingExtendedCheckString = stringToCheck;
    pendingExtendedCheckCompletion = makeBlockPtr(completionHandler);
    return 0;
}

// Types into the editable body of the frame (the main frame if nil), then replies to the extended proofreading
// request that follows with a grammar result the synchronous check didn't report. The web process that made the
// request responds by checking the paragraph again, so this returns whether another synchronous check arrives.
// Setup problems are reported as separate failures, so a bare false means the reply never reached the requester.
static bool extendedProofreadingReplyTriggersRecheck(TestWKWebView *webView, WKFrameInfo *frame)
{
    synchronousTextCheckCount = 0;
    pendingExtendedCheckString = nil;
    pendingExtendedCheckCompletion = nullptr;

    [webView objectByEvaluatingJavaScript:@"getSelection().setPosition(document.body)" inFrame:frame];
    [(id<NSTextInputClient>)webView insertText:@"Let's go in then store\n" replacementRange:NSMakeRange(NSNotFound, 0)];
    if (!Util::waitFor([] { return !!pendingExtendedCheckCompletion; })) {
        ADD_FAILURE() << "No extended proofreading request was made";
        return false;
    }

    // Let every check caused by the insertion finish, so that any check after the reply is the re-check.
    [webView waitForNextPresentationUpdate];
    auto checkCountBeforeReply = synchronousTextCheckCount;

    NSRange phraseRange = [pendingExtendedCheckString rangeOfString:@"go in then"];
    if (phraseRange.location == NSNotFound) {
        ADD_FAILURE() << "The extended proofreading request didn't include the typed text: " << [pendingExtendedCheckString UTF8String];
        return false;
    }
    NSDictionary *detail = @{
        NSGrammarRange: [NSValue valueWithRange:NSMakeRange(0, phraseRange.length)],
        NSGrammarCorrections: @[ @"go in the" ],
    };
    auto completion = std::exchange(pendingExtendedCheckCompletion, nullptr);
    completion(0, @[ [NSTextCheckingResult grammarCheckingResultWithRange:phraseRange details:@[ detail ]] ]);

    return Util::waitFor([&] {
        return synchronousTextCheckCount > checkCountBeforeReply;
    });
}

TEST(SiteIsolation, ExtendedProofreadingReplyReachesCrossOriginIframe)
{
    HTTPServer server({
        { "/control"_s, { "<body contenteditable></body>"_s } },
        { "/mainframe"_s, { mainFrameTextWithCrossOriginIframe } },
        { "/iframe"_s, { "<body contenteditable></body>"_s } }
    }, HTTPServer::Protocol::HttpsProxy);

    InstanceMethodSwizzler checkStringSwizzler {
        NSSpellChecker.sharedSpellChecker.class,
        @selector(checkString:range:types:options:inSpellDocumentWithTag:orthography:wordCount:),
        reinterpret_cast<IMP>(swizzledCheckStringCountingChecks)
    };
    InstanceMethodSwizzler requestGrammarCheckingSwizzler {
        NSSpellChecker.sharedSpellChecker.class,
        @selector(requestGrammarCheckingOfString:range:language:options:completionHandler:),
        reinterpret_cast<IMP>(swizzledRequestGrammarCheckingDeferringCompletion)
    };

    RetainPtr configuration = server.httpsProxyConfiguration();
    setFeatureEnabled(configuration.get(), @"ExtendedProofreadingEnabled", true);

    // Check the whole mechanism in a main frame first, so that a failure below can only be the routing of the reply.
    {
        auto [webView, navigationDelegate] = siteIsolatedViewAndDelegate(configuration, CGRectMake(0, 0, 800, 600));
        [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/control"]]];
        [navigationDelegate waitForDidFinishNavigation];
        [webView _setContinuousSpellCheckingEnabledForTesting:YES];
        [webView _setGrammarCheckingEnabledForTesting:YES];
        [webView objectByEvaluatingJavaScript:@"document.body.focus()"];
        EXPECT_TRUE(extendedProofreadingReplyTriggersRecheck(webView.get(), nil));
    }

    auto [webView, navigationDelegate, childFrame] = webViewWithFocusedCrossOriginIframe(server, configuration.get());
    [webView _setContinuousSpellCheckingEnabledForTesting:YES];
    [webView _setGrammarCheckingEnabledForTesting:YES];
    [webView objectByEvaluatingJavaScriptWithUserGesture:@"document.body.focus()" inFrame:childFrame.get()];
    EXPECT_TRUE(extendedProofreadingReplyTriggersRecheck(webView.get(), childFrame.get()));

    pendingExtendedCheckCompletion = nullptr;
    pendingExtendedCheckString = nil;
}

TEST(SiteIsolation, DrawsBackgroundInCrossOriginIframe)
{
    HTTPServer server({
        { "/mainframe"_s, { mainFrameTextWithCrossOriginIframe } },
        { "/iframe"_s, { "<body>subframe text</body>"_s } }
    }, HTTPServer::Protocol::HttpsProxy);

    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegate(configurationWithInternals(server), CGRectMake(0, 0, 800, 600));
    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/mainframe"]]];
    [navigationDelegate waitForDidFinishNavigation];
    RetainPtr childFrame = [webView firstChildFrame];
    EXPECT_NE(childFrame.get()._processIdentifier, [webView _webProcessIdentifier]);

    auto baseBackgroundColor = [&](WKFrameInfo *frame) -> String {
        return [webView stringByEvaluatingJavaScript:@"internals.viewBaseBackgroundColor()" inFrame:frame];
    };
    auto opaqueColor = baseBackgroundColor(nil);
    EXPECT_WK_STREQ(baseBackgroundColor(childFrame.get()), opaqueColor);

    [webView _setDrawsBackground:NO];
    String transparentColor;
    EXPECT_TRUE(Util::waitFor([&] {
        transparentColor = baseBackgroundColor(nil);
        return transparentColor != opaqueColor;
    }));
    EXPECT_TRUE(Util::waitFor([&] {
        return baseBackgroundColor(childFrame.get()) == transparentColor;
    }));
}

#endif // PLATFORM(MAC)

#if ENABLE(APP_HIGHLIGHTS)

// Creating an app highlight acts on the focused frame's selection, so it must go to the focused frame's process.
// The request must also complete even when there's nothing to highlight: under site isolation the UI process
// crashes on a failed message check, and a request that's never answered is eventually cancelled with an empty
// highlight, which fails the check.

TEST(SiteIsolation, AddAppHighlightInCrossOriginIframe)
{
    HTTPServer server({
        { "/mainframe"_s, { mainFrameTextWithCrossOriginIframe } },
        { "/iframe"_s, { "<body>subframe text</body>"_s } }
    }, HTTPServer::Protocol::HttpsProxy);

    auto [webView, navigationDelegate, childFrame] = webViewWithFocusedCrossOriginIframe(server);
    RetainPtr delegate = adoptNS([SiteIsolationAppHighlightDelegate new]);
    [webView _setAppHighlightDelegate:delegate.get()];
    setSelectionInFrame(webView.get(), childFrame.get(), @"getSelection().selectAllChildren(document.body)", _WKSelectionAttributeIsRange);

    [webView _addAppHighlight];
    EXPECT_TRUE(Util::waitFor([&] {
        return [delegate storedHighlights].count == 1;
    }));
    EXPECT_WK_STREQ("subframe text", [delegate storedHighlights].firstObject.text);
}

TEST(SiteIsolation, AddAppHighlightWithoutSelectionDoesNotCrashWhenWebProcessesExit)
{
    HTTPServer server({
        { "/mainframe"_s, { mainFrameTextWithCrossOriginIframe } },
        { "/iframe"_s, { "<body>subframe text</body>"_s } }
    }, HTTPServer::Protocol::HttpsProxy);

    auto [webView, navigationDelegate, childFrame] = webViewWithFocusedCrossOriginIframe(server);
    RetainPtr delegate = adoptNS([SiteIsolationAppHighlightDelegate new]);
    [webView _setAppHighlightDelegate:delegate.get()];

    // Nothing is selected in either frame, so whichever process gets the request has nothing to highlight.
    [webView _addAppHighlight];
    [webView waitForNextPresentationUpdate];

    // Any request that was never answered is cancelled when its process exits. That must not crash the UI process.
    pid_t mainFramePID = [webView mainFrame].info._processIdentifier;
    pid_t childFramePID = [webView firstChildFrame]._processIdentifier;
    EXPECT_NE(mainFramePID, childFramePID);
    kill(childFramePID, SIGKILL);
    kill(mainFramePID, SIGKILL);
    while (!kill(childFramePID, 0) || !kill(mainFramePID, 0))
        Util::spinRunLoop();
    Util::runFor(0.5_s);

    EXPECT_EQ(0U, [delegate storedHighlights].count);
}

TEST(SiteIsolation, RestoreAppHighlightInFocusedCrossOriginIframe)
{
    HTTPServer server({
        { "/mainframe"_s, { mainFrameTextWithCrossOriginIframe } },
        { "/iframe"_s, { "<body>subframe text</body>"_s } }
    }, HTTPServer::Protocol::HttpsProxy);

    RetainPtr<_WKAppHighlight> highlight;
    {
        auto [webView, navigationDelegate, childFrame] = webViewWithFocusedCrossOriginIframe(server);
        RetainPtr delegate = adoptNS([SiteIsolationAppHighlightDelegate new]);
        [webView _setAppHighlightDelegate:delegate.get()];
        setSelectionInFrame(webView.get(), childFrame.get(), @"getSelection().selectAllChildren(document.body)", _WKSelectionAttributeIsRange);
        [webView _addAppHighlight];
        EXPECT_TRUE(Util::waitFor([&] {
            return [delegate storedHighlights].count == 1;
        }));
        highlight = [delegate storedHighlights].firstObject;
    }
    ASSERT_NOT_NULL(highlight);
    EXPECT_WK_STREQ("subframe text", [highlight text]);

    auto [webView, navigationDelegate, childFrame] = webViewWithFocusedCrossOriginIframe(server, configurationWithInternals(server).get());
    [webView _restoreAppHighlights:@[ [highlight highlight] ]];
    EXPECT_TRUE(Util::waitFor([&] {
        return [[webView objectByEvaluatingJavaScript:@"internals.numberOfAppHighlights()" inFrame:childFrame.get()] unsignedIntegerValue] == 1;
    }));
}

TEST(SiteIsolation, AppHighlightsVisibilityInCrossOriginIframe)
{
    HTTPServer server({
        { "/mainframe"_s, { mainFrameTextWithCrossOriginIframe } },
        { "/iframe"_s, { "<body>subframe text</body>"_s } }
    }, HTTPServer::Protocol::HttpsProxy);

    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegate(configurationWithInternals(server));
    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/mainframe"]]];
    [navigationDelegate waitForDidFinishNavigation];
    RetainPtr childFrame = [webView firstChildFrame];
    EXPECT_NE(childFrame.get()._processIdentifier, [webView _webProcessIdentifier]);

    // Reading the visibility creates each document's highlight registry, which takes the page's visibility only when it's created.
    auto highlightsVisible = [&](WKFrameInfo *frame) {
        return [[webView objectByEvaluatingJavaScript:@"internals.appHighlightsVisible()" inFrame:frame] boolValue];
    };
    EXPECT_FALSE(highlightsVisible(nil));
    EXPECT_FALSE(highlightsVisible(childFrame.get()));

    [webView _setAppHighlightsVisibleForTesting:YES];
    EXPECT_TRUE(Util::waitFor([&] {
        return highlightsVisible(nil);
    }));
    EXPECT_TRUE(Util::waitFor([&] {
        return highlightsVisible(childFrame.get());
    }));
}

#if PLATFORM(MAC)
TEST(SiteIsolation, ContextMenuQuickNoteInCrossOriginIframe)
{
    HTTPServer server({
        { "/mainframe"_s, { "<body style='margin: 0'><iframe src='https://webkit.org/iframe' style='display: block; width: 300px; height: 150px; border: none'></iframe>main frame text <input id='input'></body>"_s } },
        { "/iframe"_s, { "<body style='margin: 0; font-size: 60px' onmousedown='event.preventDefault()'>subframe</body>"_s } }
    }, HTTPServer::Protocol::HttpsProxy);

    RetainPtr configuration = server.httpsProxyConfiguration();
    [configuration _setAppHighlightsEnabled:YES];
    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegate(configuration, CGRectMake(0, 0, 400, 400));
    RetainPtr delegate = adoptNS([SiteIsolationAppHighlightDelegate new]);
    [webView _setAppHighlightDelegate:delegate.get()];
    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/mainframe"]]];
    [navigationDelegate waitForDidFinishNavigation];
    [webView stringByEvaluatingJavaScript:@"document.getElementById('input').focus()"];

    [webView rightClick:NSMakePoint(50, 350) andSelectItemMatching:^BOOL(NSMenuItem *item) {
        return [item.title isEqualToString:@"New Quick Note"];
    }];

    EXPECT_TRUE(Util::waitFor([&] {
        return [delegate storedHighlights].count == 1;
    }));
    EXPECT_WK_STREQ("subframe", [delegate storedHighlights].firstObject.text);
}
#endif // PLATFORM(MAC)

#endif // ENABLE(APP_HIGHLIGHTS)

#if ENABLE(SPEECH_SYNTHESIS)

TEST(SiteIsolation, SpeechSynthesisBoundaryEventInCrossOriginIframe)
{
    HTTPServer server({
        { "/mainframe"_s, { mainFrameTextWithCrossOriginIframe } },
        { "/iframe"_s, { "<body>subframe text</body>"_s } }
    }, HTTPServer::Protocol::HttpsProxy);

    RetainPtr configuration = server.httpsProxyConfiguration();
#if PLATFORM(IOS_FAMILY)
    configuration.get().mediaTypesRequiringUserActionForPlayback = WKAudiovisualMediaTypeNone;
#endif

    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegate(configuration, CGRectMake(0, 0, 800, 600));
    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/mainframe"]]];
    [navigationDelegate waitForDidFinishNavigation];

    RetainPtr childFrame = [webView firstChildFrame];
    [webView objectByEvaluatingJavaScript:@"window.sawBoundaryEvent = false; window.sawEndEvent = false;"
        "var utterance = new SpeechSynthesisUtterance('hello world');"
        "utterance.onboundary = () => { window.sawBoundaryEvent = true; };"
        "utterance.onend = () => { window.sawEndEvent = true; };"
        "speechSynthesis.speak(utterance); true" inFrame:childFrame.get()];

    auto sawEvent = [&](const char *flag) {
        return [[webView objectByEvaluatingJavaScript:[NSString stringWithUTF8String:flag] inFrame:childFrame.get()] boolValue];
    };

    EXPECT_TRUE(Util::waitFor([&] {
        return sawEvent("window.sawEndEvent");
    }));

    EXPECT_TRUE(Util::waitFor([&] {
        return sawEvent("window.sawBoundaryEvent");
    }));

    [webView objectByEvaluatingJavaScript:@"speechSynthesis.cancel(); true" inFrame:childFrame.get()];
}

TEST(SiteIsolation, SpeechSynthesisVoicesChangedInCrossOriginIframe)
{
    if (![PAL::getAVSpeechSynthesisVoiceClassSingleton() respondsToSelector:NSSelectorFromString(@"speechVoicesIncludingSuperCompactWithCompletionHandler:")])
        return;

    HTTPServer server({
        { "/mainframe"_s, { mainFrameTextWithCrossOriginIframe } },
        { "/iframe"_s, { "<body>subframe text</body>"_s } }
    }, HTTPServer::Protocol::HttpsProxy);

    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegate(server, CGRectMake(0, 0, 800, 600));
    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/mainframe"]]];
    [navigationDelegate waitForDidFinishNavigation];

    RetainPtr childFrame = [webView firstChildFrame];
    [webView objectByEvaluatingJavaScript:@"window.sawVoicesChanged = false;"
        "speechSynthesis.onvoiceschanged = () => { window.sawVoicesChanged = true; };"
        "speechSynthesis.getVoices(); true" inFrame:childFrame.get()];

    EXPECT_TRUE(Util::waitFor([&] {
        return [[webView objectByEvaluatingJavaScript:@"window.sawVoicesChanged" inFrame:childFrame.get()] boolValue];
    }));
}

#endif // ENABLE(SPEECH_SYNTHESIS)

#if PLATFORM(MAC) && HAVE(SUPPORT_HDR_DISPLAY_APIS)

TEST(SiteIsolation, HDRSuppressionReachesCrossOriginIframe)
{
    HTTPServer server({
        { "/mainframe"_s, { "<body><video></video><iframe src='https://webkit.org/iframe'></iframe></body>"_s } },
        { "/iframe"_s, { "<body><video></video></body>"_s } }
    }, HTTPServer::Protocol::HttpsProxy);

    RetainPtr configuration = configurationWithInternals(server);
    setFeatureEnabled(configuration.get(), @"SupportHDRDisplayEnabled", true);
    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegate(configuration, CGRectMake(0, 0, 800, 600));

    auto setApplicationSuppressesHDR = [](bool suppress) {
        [NSNotificationCenter.defaultCenter postNotificationName:suppress ? NSApplicationShouldBeginSuppressingHighDynamicRangeContentNotification : NSApplicationShouldEndSuppressingHighDynamicRangeContentNotification object:NSApp];
    };
    auto dynamicRangeLimit = [&](WKFrameInfo *frame) {
        return [[webView objectByEvaluatingJavaScript:@"internals.effectiveDynamicRangeLimitValue(document.querySelector('video'))" inFrame:frame] doubleValue];
    };

    // The iframe's process is created after HDR is suppressed, so it has to learn it when it's created.
    setApplicationSuppressesHDR(true);
    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/mainframe"]]];
    [navigationDelegate waitForDidFinishNavigation];
    RetainPtr childFrame = [webView firstChildFrame];
    EXPECT_NE(childFrame.get()._processIdentifier, [webView _webProcessIdentifier]);
    auto suppressedLimit = dynamicRangeLimit(nil);
    EXPECT_EQ(dynamicRangeLimit(childFrame.get()), suppressedLimit);

    // Changes made after that have to reach the iframe's process too.
    setApplicationSuppressesHDR(false);
    double unsuppressedLimit = 0;
    EXPECT_TRUE(Util::waitFor([&] {
        unsuppressedLimit = dynamicRangeLimit(nil);
        return unsuppressedLimit != suppressedLimit;
    }));
    EXPECT_TRUE(Util::waitFor([&] {
        return dynamicRangeLimit(childFrame.get()) == unsuppressedLimit;
    }));

    setApplicationSuppressesHDR(true);
    EXPECT_TRUE(Util::waitFor([&] {
        return dynamicRangeLimit(nil) == suppressedLimit;
    }));
    EXPECT_TRUE(Util::waitFor([&] {
        return dynamicRangeLimit(childFrame.get()) == suppressedLimit;
    }));

    setApplicationSuppressesHDR(false);
}

#endif // PLATFORM(MAC) && HAVE(SUPPORT_HDR_DISPLAY_APIS)

#if PLATFORM(IOS_FAMILY)

TEST(SiteIsolation, SnapshotSequenceForApplicationSuspensionReachesCrossOriginIframe)
{
    HTTPServer server({
        { "/mainframe"_s, { "<body><iframe src='https://webkit.org/iframe'></iframe></body>"_s } },
        { "/iframe"_s, { "<body>subframe</body>"_s } }
    }, HTTPServer::Protocol::HttpsProxy);

    // Give each site its own process, so the iframe added below needs a new one.
    RetainPtr configuration = configurationWithInternals(server);
    setFeatureEnabled(configuration.get(), @"SiteIsolationSharedProcessEnabled", false);
    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegate(configuration, CGRectMake(0, 0, 800, 600));
    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/mainframe"]]];
    [navigationDelegate waitForDidFinishNavigation];
    RetainPtr childFrame = [webView firstChildFrame];
    EXPECT_NE(childFrame.get()._processIdentifier, [webView _webProcessIdentifier]);

    auto isTakingSnapshots = [&](WKFrameInfo *frame) {
        return [[webView objectByEvaluatingJavaScript:@"internals.pageIsTakingSnapshotsForApplicationSuspension()" inFrame:frame] boolValue];
    };
    EXPECT_FALSE(isTakingSnapshots(nil));
    EXPECT_FALSE(isTakingSnapshots(childFrame.get()));

    UIWindowScene *scene = [webView window].windowScene;
    [NSNotificationCenter.defaultCenter postNotificationName:_UISceneWillBeginSystemSnapshotSequence object:scene];
    EXPECT_TRUE(Util::waitFor([&] {
        return isTakingSnapshots(nil);
    }));
    EXPECT_TRUE(Util::waitFor([&] {
        return isTakingSnapshots(childFrame.get());
    }));

    // A process created during the snapshot sequence has to learn about it when it's created.
    [webView evaluateJavaScript:@"let iframe = document.createElement('iframe'); iframe.src = 'https://apple.com/iframe'; document.body.appendChild(iframe)" completionHandler:nil];
    EXPECT_TRUE(Util::waitFor([&] {
        if ([webView mainFrame].childFrames.count < 2)
            return false;
        RetainPtr frame = [webView secondChildFrame];
        return [frame.get().request.URL.host isEqualToString:@"apple.com"] && frame.get()._processIdentifier != [webView _webProcessIdentifier];
    }));
    RetainPtr newChildFrame = [webView secondChildFrame];
    EXPECT_NE(newChildFrame.get()._processIdentifier, childFrame.get()._processIdentifier);
    EXPECT_NE(newChildFrame.get()._processIdentifier, [webView _webProcessIdentifier]);
    EXPECT_TRUE(isTakingSnapshots(newChildFrame.get()));

    [NSNotificationCenter.defaultCenter postNotificationName:_UISceneDidCompleteSystemSnapshotSequence object:scene];
    EXPECT_TRUE(Util::waitFor([&] {
        return !isTakingSnapshots(nil);
    }));
    EXPECT_TRUE(Util::waitFor([&] {
        return !isTakingSnapshots(childFrame.get());
    }));
    EXPECT_TRUE(Util::waitFor([&] {
        return !isTakingSnapshots(newChildFrame.get());
    }));
}

#endif // PLATFORM(IOS_FAMILY)

#if PLATFORM(IOS_FAMILY)

// UIKit reads text and geometry around the insertion point to drive autocorrection, predictive text, and
// accessibility. With the caret in a cross-origin iframe, those requests must go to the iframe's process, and
// any rects in the reply must be in the main frame's coordinates rather than the iframe's.

static constexpr auto mainFrameWithPositionedCrossOriginIframe = "<meta name='viewport' content='width=device-width, initial-scale=1'>"
    "<body style='margin: 0'><iframe id='iframe' style='position: absolute; left: 100px; top: 100px; width: 400px; height: 300px; border: none;' src='https://webkit.org/iframe'></iframe></body>"_s;
static constexpr auto editableIframeWithText = "<body contenteditable style='margin: 0; font-size: 20px;'>hello world</body>"_s;

// The iframe in mainFrameWithPositionedCrossOriginIframe covers (100, 100) to (500, 400) in the main frame.
static void expectRectInPositionedCrossOriginIframe(CGRect rect)
{
    EXPECT_FALSE(CGRectIsEmpty(rect));
    EXPECT_GE(CGRectGetMinX(rect), 100);
    EXPECT_GE(CGRectGetMinY(rect), 100);
    EXPECT_LE(CGRectGetMaxX(rect), 500);
    EXPECT_LE(CGRectGetMaxY(rect), 400);
}

// Focuses the iframe's editable body with a user gesture, so that it becomes the focused element and starts an
// input session, then puts the caret after "hello world". Focusing already leaves a caret, so the UI process may not
// have seen the caret move by the time this returns; callers that depend on UI-side editor state must wait for more.
static RetainPtr<TestInputDelegate> startInputSessionInCrossOriginIframe(TestWKWebView *webView, WKFrameInfo *frame)
{
    RetainPtr inputDelegate = adoptNS([TestInputDelegate new]);
    __block bool didStartInputSession = false;
    [inputDelegate setFocusStartsInputSessionPolicyHandler:^_WKFocusStartsInputSessionPolicy(WKWebView *, id<_WKFocusedElementInfo>) {
        didStartInputSession = true;
        return _WKFocusStartsInputSessionPolicyAllow;
    }];
    [webView _setInputDelegate:inputDelegate.get()];
    [webView objectByEvaluatingJavaScriptWithUserGesture:@"document.body.focus()" inFrame:frame];
    Util::run(&didStartInputSession);
    setSelectionInFrame(webView, frame, @"getSelection().setPosition(document.body.firstChild, 11)", _WKSelectionAttributeIsCaret);
    return inputDelegate;
}

TEST(SiteIsolation, AutocorrectionContextInCrossOriginIframe)
{
    // With the out-of-process keyboard, UIKit doesn't ask the web process for autocorrection context.
    if ([UIKeyboard usesInputSystemUI])
        return;

    HTTPServer server({
        { "/mainframe"_s, { mainFrameWithPositionedCrossOriginIframe } },
        { "/iframe"_s, { editableIframeWithText } }
    }, HTTPServer::Protocol::HttpsProxy);

    auto [webView, navigationDelegate, childFrame] = webViewWithFocusedCrossOriginIframe(server);
    RetainPtr inputDelegate = startInputSessionInCrossOriginIframe(webView.get(), childFrame.get());

    // The UI process caches the context the iframe sent when its body was focused, and only asks a web process
    // again after it sees the selection change. Switching from a caret to a range gives us something to wait for.
    setSelectionInFrame(webView.get(), childFrame.get(), @"getSelection().setBaseAndExtent(document.body.firstChild, 6, document.body.firstChild, 11)", _WKSelectionAttributeIsRange);

    // The request is answered by a separate message that the UI process waits for, so the wait has to be on the
    // process that got the request. Otherwise the wait times out and the context comes back empty.
    auto context = [webView autocorrectionContext];
    EXPECT_WK_STREQ("world", context.selectedText);
    EXPECT_TRUE(context.contextBeforeSelection.startsWith("hello"_s));
}

TEST(SiteIsolation, AutocorrectionRectsInCrossOriginIframe)
{
    HTTPServer server({
        { "/mainframe"_s, { mainFrameWithPositionedCrossOriginIframe } },
        { "/iframe"_s, { editableIframeWithText } }
    }, HTTPServer::Protocol::HttpsProxy);

    auto [webView, navigationDelegate, childFrame] = webViewWithFocusedCrossOriginIframe(server);
    RetainPtr inputDelegate = startInputSessionInCrossOriginIframe(webView.get(), childFrame.get());

    auto [firstRect, lastRect] = [webView autocorrectionRectsForString:@"world"];
    expectRectInPositionedCrossOriginIframe(firstRect);
    expectRectInPositionedCrossOriginIframe(lastRect);
}

TEST(SiteIsolation, MarkedTextRectsInSameSiteFrameInCrossOriginIframe)
{
    HTTPServer server({
        { "/mainframe"_s, { mainFrameWithPositionedCrossOriginIframe } },
        { "/iframe"_s, { "<body style='margin: 0'><iframe style='position: absolute; left: 50px; top: 80px; width: 300px; height: 200px; border: none;' src='https://example.com/editable'></iframe></body>"_s } },
        { "/editable"_s, { editableIframeWithText } }
    }, HTTPServer::Protocol::HttpsProxy);

    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegate(server, CGRectMake(0, 0, 800, 600));
    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/mainframe"]]];
    [navigationDelegate waitForDidFinishNavigation];
    [webView waitForNextPresentationUpdate];
    [webView focusInWindow];

    RetainPtr<WKFrameInfo> editableFrame;
    EXPECT_TRUE(Util::waitFor([&] {
        editableFrame = [webView mainFrame].childFrames.firstObject.childFrames.firstObject.info;
        return editableFrame && [[webView objectByEvaluatingJavaScript:@"document.readyState" inFrame:editableFrame.get()] isEqualToString:@"complete"];
    }));
    RetainPtr inputDelegate = startInputSessionInCrossOriginIframe(webView.get(), editableFrame.get());

    id<UIWKInteractionViewProtocol> contentView = (id<UIWKInteractionViewProtocol>)[webView textInputContentView];
    [[webView textInputContentView] setMarkedText:@"abc" selectedRange:NSMakeRange(3, 0)];
    EXPECT_TRUE(Util::waitFor([&] {
        return !CGRectIsEmpty([contentView textFirstRect]);
    }));

    CGRect markedTextRect = [contentView textFirstRect];
    EXPECT_GE(CGRectGetMinX(markedTextRect), 150);
    EXPECT_GE(CGRectGetMinY(markedTextRect), 180);
    EXPECT_LE(CGRectGetMaxX(markedTextRect), 450);
    EXPECT_LE(CGRectGetMaxY(markedTextRect), 380);
}

#if HAVE(UI_EDIT_MENU_INTERACTION)

// The edit menu shows beneath the selection when there are controls just above it, so it doesn't cover them. With the
// selection in a cross-origin iframe, controls above the iframe are in the main frame's process.
static constexpr auto mainFrameWithControlsAboveCrossOriginIframe = "<meta name='viewport' content='width=device-width, initial-scale=1'>"
    "<body style='margin: 0'>"
    "<div style='position: absolute; left: 0; top: 220px;'><input type='button' value='1'><input type='button' value='2'><input type='button' value='3'><input type='button' value='4'><input type='button' value='5'><input type='button' value='6'></div>"
    "<iframe id='iframe' style='position: absolute; left: 0; top: 260px; width: 320px; height: 100px; border: none;' src='https://webkit.org/iframe'></iframe>"
    "</body>"_s;

TEST(SiteIsolation, EditMenuAvoidsControlsAboveCrossOriginIframe)
{
    HTTPServer server({
        { "/mainframe"_s, { mainFrameWithControlsAboveCrossOriginIframe } },
        { "/iframe"_s, { editableIframeWithText } }
    }, HTTPServer::Protocol::HttpsProxy);

    auto [webView, navigationDelegate, childFrame] = webViewWithFocusedCrossOriginIframe(server);
    RetainPtr inputDelegate = startInputSessionInCrossOriginIframe(webView.get(), childFrame.get());
    setSelectionInFrame(webView.get(), childFrame.get(), @"getSelection().selectAllChildren(document.body)", _WKSelectionAttributeIsRange);

    __block bool done = false;
    __block UIEditMenuArrowDirection arrowDirection = UIEditMenuArrowDirectionAutomatic;
    [[webView textInputContentView] requestPreferredArrowDirectionForEditMenuWithCompletionHandler:^(UIEditMenuArrowDirection direction) {
        arrowDirection = direction;
        done = true;
    }];
    Util::run(&done);

    // An upward arrow puts the menu beneath the selection.
    EXPECT_EQ(UIEditMenuArrowDirectionUp, arrowDirection);
}

// The controls can also be in a frame between the main frame and the selection's frame, in a process of its own, or in
// the main frame when the selection's frame is back in the main frame's process under a cross-site parent.
static UIEditMenuArrowDirection editMenuArrowDirectionForSelectionInCrossOriginGrandchildFrame(ASCIILiteral mainFrameHTML, ASCIILiteral middleFrameHTML, bool sharedProcessEnabled = true)
{
    HTTPServer server({
        { "/mainframe"_s, { mainFrameHTML } },
        { "/middle"_s, { middleFrameHTML } },
        { "/grandchild"_s, { editableIframeWithText } }
    }, HTTPServer::Protocol::HttpsProxy);

    RetainPtr configuration = server.httpsProxyConfiguration();
    setFeatureEnabled(configuration.get(), @"SiteIsolationSharedProcessEnabled", sharedProcessEnabled);
    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegate(configuration, CGRectMake(0, 0, 800, 600));
    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/mainframe"]]];
    [navigationDelegate waitForDidFinishNavigation];
    [webView focusInWindow];

    RetainPtr<WKFrameInfo> grandchildFrame;
    EXPECT_TRUE(Util::waitFor([&] {
        RetainPtr<_WKFrameTreeNode> mainFrameNode = [webView frameTree];
        RetainPtr<_WKFrameTreeNode> middleFrameNode = [mainFrameNode.get() childFrames].firstObject;
        grandchildFrame = [middleFrameNode.get() childFrames].firstObject.info;
        return !!grandchildFrame;
    }));
    [webView waitForNextPresentationUpdate];

    RetainPtr inputDelegate = startInputSessionInCrossOriginIframe(webView.get(), grandchildFrame.get());
    setSelectionInFrame(webView.get(), grandchildFrame.get(), @"getSelection().selectAllChildren(document.body)", _WKSelectionAttributeIsRange);

    __block bool done = false;
    __block UIEditMenuArrowDirection arrowDirection = UIEditMenuArrowDirectionAutomatic;
    [[webView textInputContentView] requestPreferredArrowDirectionForEditMenuWithCompletionHandler:^(UIEditMenuArrowDirection direction) {
        arrowDirection = direction;
        done = true;
    }];
    Util::run(&done);
    return arrowDirection;
}

TEST(SiteIsolation, EditMenuAvoidsControlsInIntermediateCrossOriginFrame)
{
    // example.com, then webkit.org with the controls, then apple.com with the selection. Without the shared process for
    // cross-site frames, that's three processes.
    auto mainFrameHTML = "<meta name='viewport' content='width=device-width, initial-scale=1'><body style='margin: 0'>"
        "<iframe style='position: absolute; left: 0; top: 100px; width: 400px; height: 400px; border: none;' src='https://webkit.org/middle'></iframe>"
        "</body>"_s;
    auto middleFrameHTML = "<body style='margin: 0'>"
        "<div style='position: absolute; left: 0; top: 120px;'><input type='button' value='1'><input type='button' value='2'><input type='button' value='3'><input type='button' value='4'><input type='button' value='5'><input type='button' value='6'></div>"
        "<iframe style='position: absolute; left: 0; top: 160px; width: 320px; height: 100px; border: none;' src='https://apple.com/grandchild'></iframe>"
        "</body>"_s;
    EXPECT_EQ(UIEditMenuArrowDirectionUp, editMenuArrowDirectionForSelectionInCrossOriginGrandchildFrame(mainFrameHTML, middleFrameHTML, false));
}

TEST(SiteIsolation, EditMenuAvoidsMainFrameControlsAboveGrandchildFrameInMainFrameProcess)
{
    // example.com with the controls, then webkit.org, then example.com again with the selection, back in the main
    // frame's process but under a cross-site parent.
    auto mainFrameHTML = "<meta name='viewport' content='width=device-width, initial-scale=1'><body style='margin: 0'>"
        "<div style='position: absolute; left: 0; top: 220px;'><input type='button' value='1'><input type='button' value='2'><input type='button' value='3'><input type='button' value='4'><input type='button' value='5'><input type='button' value='6'></div>"
        "<iframe style='position: absolute; left: 0; top: 240px; width: 400px; height: 300px; border: none;' src='https://webkit.org/middle'></iframe>"
        "</body>"_s;
    auto middleFrameHTML = "<body style='margin: 0'>"
        "<iframe style='position: absolute; left: 0; top: 20px; width: 320px; height: 100px; border: none;' src='https://example.com/grandchild'></iframe>"
        "</body>"_s;
    EXPECT_EQ(UIEditMenuArrowDirectionUp, editMenuArrowDirectionForSelectionInCrossOriginGrandchildFrame(mainFrameHTML, middleFrameHTML));
}

// The controls can also be in a sibling frame just above the selection's frame. The sibling here is bigger than the edit
// menu's area limit, so the main frame's process can't count the sibling <iframe> element itself as the thing to evade.
static UIEditMenuArrowDirection editMenuArrowDirectionForSelectionInFrameBelowCrossOriginSibling(bool sharedProcessEnabled)
{
    HTTPServer server({
        { "/mainframe"_s, { "<meta name='viewport' content='width=device-width, initial-scale=1'><body style='margin: 0'>"
            "<iframe style='position: absolute; left: 0; top: 0; width: 800px; height: 420px; border: none;' src='https://webkit.org/sibling'></iframe>"
            "<iframe style='position: absolute; left: 0; top: 440px; width: 320px; height: 100px; border: none;' src='https://apple.com/editable'></iframe>"
            "</body>"_s } },
        { "/sibling"_s, { "<body style='margin: 0'>"
            "<div style='position: absolute; left: 0; top: 400px;'><input type='button' value='1'><input type='button' value='2'><input type='button' value='3'><input type='button' value='4'><input type='button' value='5'><input type='button' value='6'></div>"
            "</body>"_s } },
        { "/editable"_s, { editableIframeWithText } }
    }, HTTPServer::Protocol::HttpsProxy);

    RetainPtr configuration = server.httpsProxyConfiguration();
    setFeatureEnabled(configuration.get(), @"SiteIsolationSharedProcessEnabled", sharedProcessEnabled);
    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegate(configuration, CGRectMake(0, 0, 800, 600));
    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/mainframe"]]];
    [navigationDelegate waitForDidFinishNavigation];
    [webView focusInWindow];

    RetainPtr<WKFrameInfo> editableFrame;
    EXPECT_TRUE(Util::waitFor([&] {
        RetainPtr<_WKFrameTreeNode> mainFrameNode = [webView frameTree];
        for (_WKFrameTreeNode *child in [mainFrameNode.get() childFrames]) {
            if ([child.info.request.URL.host isEqualToString:@"apple.com"])
                editableFrame = child.info;
        }
        return !!editableFrame;
    }));
    [webView waitForNextPresentationUpdate];

    RetainPtr inputDelegate = startInputSessionInCrossOriginIframe(webView.get(), editableFrame.get());
    setSelectionInFrame(webView.get(), editableFrame.get(), @"getSelection().selectAllChildren(document.body)", _WKSelectionAttributeIsRange);

    __block bool done = false;
    __block UIEditMenuArrowDirection arrowDirection = UIEditMenuArrowDirectionAutomatic;
    [[webView textInputContentView] requestPreferredArrowDirectionForEditMenuWithCompletionHandler:^(UIEditMenuArrowDirection direction) {
        arrowDirection = direction;
        done = true;
    }];
    Util::run(&done);
    return arrowDirection;
}

TEST(SiteIsolation, EditMenuAvoidsControlsInCrossOriginSiblingFrame)
{
    // With the shared process for cross-site frames, both iframes are in one process, as separate local roots.
    EXPECT_EQ(UIEditMenuArrowDirectionUp, editMenuArrowDirectionForSelectionInFrameBelowCrossOriginSibling(true));
}

TEST(SiteIsolation, EditMenuAvoidsControlsInCrossOriginSiblingFrameInItsOwnProcess)
{
    EXPECT_EQ(UIEditMenuArrowDirectionUp, editMenuArrowDirectionForSelectionInFrameBelowCrossOriginSibling(false));
}

#endif // HAVE(UI_EDIT_MENU_INTERACTION)

TEST(SiteIsolation, AccessibilityRectsAtSelectionOffsetInCrossOriginIframe)
{
    HTTPServer server({
        { "/mainframe"_s, { mainFrameWithPositionedCrossOriginIframe } },
        { "/iframe"_s, { editableIframeWithText } }
    }, HTTPServer::Protocol::HttpsProxy);

    auto [webView, navigationDelegate, childFrame] = webViewWithFocusedCrossOriginIframe(server);
    setSelectionInFrame(webView.get(), childFrame.get(), @"getSelection().selectAllChildren(document.body)", _WKSelectionAttributeIsRange);

    __block bool done = false;
    __block RetainPtr<NSArray<NSValue *>> rects;
    [webView _accessibilityRetrieveRectsAtSelectionOffset:0 withText:@"hello" completionHandler:^(NSArray<NSValue *> *result) {
        rects = result;
        done = true;
    }];
    Util::run(&done);

    ASSERT_GE([rects count], 1U);
    expectRectInPositionedCrossOriginIframe([rects firstObject].CGRectValue);
}

TEST(SiteIsolation, AccessibilityRectsEnclosingSelectionOffsetInCrossOriginIframe)
{
    HTTPServer server({
        { "/mainframe"_s, { mainFrameWithPositionedCrossOriginIframe } },
        { "/iframe"_s, { editableIframeWithText } }
    }, HTTPServer::Protocol::HttpsProxy);

    auto [webView, navigationDelegate, childFrame] = webViewWithFocusedCrossOriginIframe(server);
    setSelectionInFrame(webView.get(), childFrame.get(), @"getSelection().selectAllChildren(document.body)", _WKSelectionAttributeIsRange);

    // The content view only reports these rects if it implements the accessibility callback, so give it a no-op
    // implementation to swizzle.
    UIView *contentView = [webView textInputContentView];
    SEL callback = @selector(_accessibilityDidGetSelectionRects:withGranularity:atOffset:);
    class_addMethod([contentView class], callback, imp_implementationWithBlock(^(id, NSArray *, UITextGranularity, NSInteger) { }), "v@:@qq");

    __block bool done = false;
    __block CGRect firstRect = CGRectZero;
    InstanceMethodSwizzler swizzler { [contentView class], callback, imp_implementationWithBlock(^(id, NSArray<NSObject *> *rects, UITextGranularity, NSInteger) {
        // The rects are WebSelectionRects, which tests can't name, so read the first one's rect through key-value coding.
        NSValue *rect = [rects.firstObject valueForKey:@"rect"];
        firstRect = rect.CGRectValue;
        done = true;
    }) };
    [contentView _accessibilityRetrieveRectsEnclosingSelectionOffset:0 withGranularity:UITextGranularityWord];
    Util::run(&done);

    expectRectInPositionedCrossOriginIframe(firstRect);
}

// Each process reports the text inputs in its own frames, and the UI process lists them in whatever order the
// replies arrive, so sort them to give tests a stable order.
static RetainPtr<NSArray<_WKTextInputContext *>> textInputContextsSortedByX(TestWKWebView *webView, CGRect rect)
{
    RetainPtr contexts = [webView synchronouslyRequestTextInputContextsInRect:rect];
    return [contexts sortedArrayUsingComparator:^NSComparisonResult(_WKTextInputContext *a, _WKTextInputContext *b) {
        if (CGRectGetMinX(a.boundingRect) == CGRectGetMinX(b.boundingRect))
            return NSOrderedSame;
        return CGRectGetMinX(a.boundingRect) < CGRectGetMinX(b.boundingRect) ? NSOrderedAscending : NSOrderedDescending;
    }];
}

#if HAVE(UI_WK_DOCUMENT_CONTEXT)

TEST(SiteIsolation, DocumentEditingContextInCrossOriginIframe)
{
    HTTPServer server({
        { "/mainframe"_s, { mainFrameWithPositionedCrossOriginIframe } },
        { "/iframe"_s, { editableIframeWithText } }
    }, HTTPServer::Protocol::HttpsProxy);

    auto [webView, navigationDelegate, childFrame] = webViewWithFocusedCrossOriginIframe(server);
    RetainPtr inputDelegate = startInputSessionInCrossOriginIframe(webView.get(), childFrame.get());

    RetainPtr request = adoptNS([[UIWKDocumentRequest alloc] init]);
    [request setFlags:UIWKDocumentRequestText | UIWKDocumentRequestRects];
    [request setSurroundingGranularity:UITextGranularityParagraph];
    [request setGranularityCount:1];
    RetainPtr context = [webView synchronouslyRequestDocumentContext:request.get()];

    EXPECT_TRUE([[context contextBefore] isKindOfClass:NSString.class]);
    EXPECT_WK_STREQ("hello world", (NSString *)[context contextBefore]);
    RetainPtr<NSArray<NSValue *>> characterRects = [context characterRectsForCharacterRange:NSMakeRange(0, 1)];
    ASSERT_GE([characterRects count], 1U);
    expectRectInPositionedCrossOriginIframe([characterRects firstObject].CGRectValue);
}

TEST(SiteIsolation, DocumentEditingContextForTextInputOutsideFocusedCrossOriginIframe)
{
    HTTPServer server({
        { "/mainframe"_s, { "<body style='margin: 0'><input value='main field'><iframe id='iframe' src='https://webkit.org/iframe'></iframe></body>"_s } },
        { "/iframe"_s, { editableIframeWithText } }
    }, HTTPServer::Protocol::HttpsProxy);

    auto [webView, navigationDelegate, childFrame] = webViewWithFocusedCrossOriginIframe(server);

    // A request that names a text input has to go to that input's process, not to the focused iframe's. The
    // iframe's body is editable too, and the main frame's input is the context to its left.
    RetainPtr textInputContexts = textInputContextsSortedByX(webView.get(), [webView bounds]);
    ASSERT_EQ(2U, [textInputContexts count]);

    RetainPtr request = adoptNS([[UIWKDocumentRequest alloc] init]);
    [request setFlags:UIWKDocumentRequestText];
    [request setSurroundingGranularity:UITextGranularityParagraph];
    [request setGranularityCount:1];
    [request setInputElementIdentifier:[textInputContexts firstObject]];
    RetainPtr context = [webView synchronouslyRequestDocumentContext:request.get()];

    RetainPtr text = [NSString stringWithFormat:@"%@%@%@", [context contextBefore] ?: @"", [context selectedText] ?: @"", [context contextAfter] ?: @""];
    EXPECT_WK_STREQ("main field", text.get());
}

#endif // HAVE(UI_WK_DOCUMENT_CONTEXT)

#endif // PLATFORM(IOS_FAMILY)

TEST(SiteIsolation, CORSDisablingPatternsApplyInCrossOriginIframe)
{
    HTTPServer server({
        { "/mainframe"_s, { mainFrameTextWithCrossOriginIframe } },
        { "/iframe"_s, { "<body>subframe text</body>"_s } },
        { "/resource"_s, { "hello"_s } }
    }, HTTPServer::Protocol::HttpsProxy);

    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegate(server, CGRectMake(0, 0, 800, 600));
    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/mainframe"]]];
    [navigationDelegate waitForDidFinishNavigation];

    RetainPtr childFrame = [webView firstChildFrame];
    [webView _setCORSDisablingPatterns:@[ @"*://apple.com/*" ]];

    [webView objectByEvaluatingJavaScript:@"window.fetchResult = 'pending';"
        "fetch('https://apple.com/resource').then(response => response.text()).then(() => { window.fetchResult = 'ok'; }, () => { window.fetchResult = 'fail'; }); true" inFrame:childFrame.get()];

    EXPECT_TRUE(Util::waitFor([&] {
        return [[webView objectByEvaluatingJavaScript:@"window.fetchResult" inFrame:childFrame.get()] isEqualToString:@"ok"];
    }));
}

TEST(SiteIsolation, CORSDisablingPatternsFromConfigurationReachNetworkProcessForCrossOriginIframe)
{
    HTTPServer server({
        { "/mainframe"_s, { mainFrameTextWithCrossOriginIframe } },
        { "/iframe"_s, { "<body>subframe text</body>"_s } },
        { "/resource"_s, { { { "X-Custom"_s, "value"_s } }, "hello"_s } }
    }, HTTPServer::Protocol::HttpsProxy);
    RetainPtr configuration = server.httpsProxyConfiguration();
    [configuration _setCORSDisablingPatterns:@[ @"*://apple.com/*" ]];

    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegate(configuration, CGRectMake(0, 0, 800, 600));
    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/mainframe"]]];
    [navigationDelegate waitForDidFinishNavigation];

    RetainPtr childFrame = [webView firstChildFrame];
    [webView objectByEvaluatingJavaScript:@"window.fetchResult = 'pending';"
        "fetch('https://apple.com/resource').then(response => { window.fetchResult = response.headers.get('X-Custom') ?? 'stripped'; }, () => { window.fetchResult = 'fail'; }); true" inFrame:childFrame.get()];

    NSString *result = nil;
    EXPECT_TRUE(Util::waitFor([&] {
        result = [webView objectByEvaluatingJavaScript:@"window.fetchResult" inFrame:childFrame.get()];
        return ![result isEqualToString:@"pending"];
    }));
    EXPECT_WK_STREQ(result, "value");
}


// Point-based selection. The UI process hands these messages a point in web-view coordinates. The iOS
// selection gestures hit-test it and re-dispatch into the cross-origin iframe under it, so they work whether
// or not that iframe is focused; `CharacterIndexForPointAsync` resolves it in the focused frame's process.

// initial-scale=1 keeps CSS pixels equal to web-view coordinates, which the helper below relies on.
static constexpr auto pointSelectionMainFrame = "<meta name='viewport' content='initial-scale=1'><body style='margin: 0'>main frame text<iframe id='iframe' style='position: absolute; left: 100px; top: 100px; width: 400px; height: 300px; border: none;' src='https://webkit.org/iframe'></iframe></body>"_s;
static constexpr auto pointSelectionIframe = "<body contenteditable style='margin: 0; font: 20px monospace'>hello world</body>"_s;

// A point in web-view coordinates just inside the left edge of the character at `offset` in the iframe's
// first text node, so that the nearest character boundary is unambiguously `offset` itself. The iframe is
// positioned at (100, 100) and nothing is scrolled, so its client coordinates are offset by exactly that.
static CGPoint pointAtCharacterInIframe(TestWKWebView *webView, WKFrameInfo *childFrame, unsigned offset)
{
    RetainPtr script = [NSString stringWithFormat:@"(() => {"
        "let range = document.createRange();"
        "range.setStart(document.body.firstChild, %u);"
        "range.setEnd(document.body.firstChild, %u);"
        "let rect = range.getBoundingClientRect();"
        "return [rect.left + 2, rect.top + rect.height / 2];"
        "})()", offset, offset + 1];
    RetainPtr result = [webView objectByEvaluatingJavaScript:script.get() inFrame:childFrame];
    return CGPointMake(100 + [[result objectAtIndex:0] doubleValue], 100 + [[result objectAtIndex:1] doubleValue]);
}

#if PLATFORM(IOS_FAMILY)

static int selectionAnchorOffsetInFrame(TestWKWebView *webView, WKFrameInfo *frame)
{
    return [[webView objectByEvaluatingJavaScript:@"getSelection().anchorOffset" inFrame:frame] intValue];
}

TEST(SiteIsolation, SelectPositionAtBoundaryInCrossOriginIframe)
{
    HTTPServer server({
        { "/mainframe"_s, { pointSelectionMainFrame } },
        { "/iframe"_s, { pointSelectionIframe } }
    }, HTTPServer::Protocol::HttpsProxy);

    auto [webView, navigationDelegate, childFrame] = webViewWithFocusedCrossOriginIframe(server);
    setSelectionInFrame(webView.get(), childFrame.get(), @"getSelection().setPosition(document.body.firstChild, 0)", _WKSelectionAttributeIsCaret);
    ASSERT_EQ(0, selectionAnchorOffsetInFrame(webView.get(), childFrame.get()));

    // Starting from a point at "h", the next word boundary forward is the end of "hello".
    __block bool done = false;
    [[webView textInputContentView] selectPositionAtBoundary:UITextGranularityWord inDirection:UITextStorageDirectionForward fromPoint:pointAtCharacterInIframe(webView.get(), childFrame.get(), 0) completionHandler:^{
        done = true;
    }];
    Util::run(&done);

    EXPECT_TRUE(Util::waitFor([&] {
        return selectionAnchorOffsetInFrame(webView.get(), childFrame.get()) == 5;
    }));
    EXPECT_EQ(5, selectionAnchorOffsetInFrame(webView.get(), childFrame.get()));
}

TEST(SiteIsolation, SelectWithTwoTouchesInCrossOriginIframe)
{
    HTTPServer server({
        { "/mainframe"_s, { pointSelectionMainFrame } },
        { "/iframe"_s, { pointSelectionIframe } }
    }, HTTPServer::Protocol::HttpsProxy);

    auto [webView, navigationDelegate, childFrame] = webViewWithFocusedCrossOriginIframe(server);
    setSelectionInFrame(webView.get(), childFrame.get(), @"getSelection().setPosition(document.body.firstChild, 0)", _WKSelectionAttributeIsCaret);

    // Two touches at "h" and at "w" must select everything between them, in the iframe.
    CGPoint from = pointAtCharacterInIframe(webView.get(), childFrame.get(), 0);
    CGPoint to = pointAtCharacterInIframe(webView.get(), childFrame.get(), 6);
    [[webView textInputContentView] changeSelectionWithTouchesFrom:from to:to withGesture:UIWKGestureLoupe withState:UIGestureRecognizerStateEnded];

    EXPECT_TRUE(Util::waitFor([&] {
        return [[webView stringByEvaluatingJavaScript:@"getSelection().toString()" inFrame:childFrame.get()] isEqualToString:@"hello "];
    }));
    EXPECT_WK_STREQ("hello ", [webView stringByEvaluatingJavaScript:@"getSelection().toString()" inFrame:childFrame.get()]);
}

static NSArray<_WKTextInputContext *> *synchronouslyRequestTextInputContextsInRect(WKWebView *webView, CGRect rect)
{
    __block RetainPtr<NSArray<_WKTextInputContext *>> result;
    __block bool done = false;
    [webView _requestTextInputContextsInRect:rect completionHandler:^(NSArray<_WKTextInputContext *> *contexts) {
        result = contexts;
        done = true;
    }];
    Util::run(&done);
    return result.autorelease();
}

static UIResponder<UITextInput> *synchronouslyFocusTextInputContext(WKWebView *webView, _WKTextInputContext *context, CGPoint point)
{
    __block UIResponder<UITextInput> *result = nil;
    __block bool done = false;
    [webView _focusTextInputContext:context placeCaretAt:point completionHandler:^(UIResponder<UITextInput> *responder) {
        result = responder;
        done = true;
    }];
    Util::run(&done);
    return result;
}

TEST(SiteIsolation, RequestTextInputContextsInRectCoveringCrossOriginIframe)
{
    HTTPServer server({
        { "/mainframe"_s, { "<iframe src='https://webkit.org/iframe'></iframe>"_s } },
        { "/iframe"_s, { "<!DOCTYPE html><body><input type='password'></body>"_s } }
    }, HTTPServer::Protocol::HttpsProxy);

    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegate(server, CGRectMake(0, 0, 800, 600));
    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/mainframe"]]];
    [navigationDelegate waitForDidFinishNavigation];
    [webView waitForNextPresentationUpdate];

    NSArray<_WKTextInputContext *> *contexts = synchronouslyRequestTextInputContextsInRect(webView.get(), [webView bounds]);

    EXPECT_EQ(1UL, [contexts count]);
}

TEST(SiteIsolation, RequestTextInputContextsInRectCoveringOffsetCrossOriginIframes)
{
    static constexpr auto mainFrameHTML = "<meta name='viewport' content='width=device-width, initial-scale=1'>"
        "<style>body { margin: 0; } iframe { position: absolute; top: 200px; width: 300px; height: 150px; border: none; }</style>"
        "<iframe style='left: 0' src='https://a.com/iframe'></iframe>"
        "<iframe style='left: 400px' src='https://b.com/iframe'></iframe>"_s;
    static constexpr auto iframeHTML = "<style>body { margin: 0; } input { position: absolute; left: 20px; top: 30px; width: 100px; height: 40px; box-sizing: border-box; }</style>"
        "<input type='text'>"_s;

    HTTPServer server({
        { "/mainframe"_s, { mainFrameHTML } },
        { "/iframe"_s, { iframeHTML } }
    }, HTTPServer::Protocol::HttpsProxy);

    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegate(server, CGRectMake(0, 0, 800, 600));
    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/mainframe"]]];
    [navigationDelegate waitForDidFinishNavigation];
    [webView waitForNextPresentationUpdate];

    RetainPtr contexts = textInputContextsSortedByX(webView.get(), [webView bounds]);
    ASSERT_EQ(2U, [contexts count]);
    EXPECT_EQ(CGRectMake(20, 230, 100, 40), [contexts objectAtIndex:0].boundingRect);
    EXPECT_EQ(CGRectMake(420, 230, 100, 40), [contexts objectAtIndex:1].boundingRect);

    contexts = textInputContextsSortedByX(webView.get(), CGRectMake(410, 220, 120, 60));
    ASSERT_EQ(1U, [contexts count]);
    EXPECT_EQ(CGRectMake(420, 230, 100, 40), [contexts objectAtIndex:0].boundingRect);
}

TEST(SiteIsolation, FocusTextInputContextInCrossOriginIframeMovesCaret)
{
    HTTPServer server({
        { "/mainframe"_s, { "<iframe src='https://webkit.org/iframe'></iframe>"_s } },
        { "/iframe"_s, { "<!DOCTYPE html><input id='iframeInput' value='hello world'>"_s } }
    }, HTTPServer::Protocol::HttpsProxy);

    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegate(server, CGRectMake(0, 0, 800, 600));
    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/mainframe"]]];
    [navigationDelegate waitForDidFinishNavigation];
    [webView waitForNextPresentationUpdate];

    NSArray<_WKTextInputContext *> *contexts = synchronouslyRequestTextInputContextsInRect(webView.get(), [webView bounds]);
    ASSERT_EQ(1UL, contexts.count);

    RetainPtr<_WKTextInputContext> iframeField = contexts[0];
    EXPECT_NOT_NULL(synchronouslyFocusTextInputContext(webView.get(), iframeField.get(), [iframeField boundingRect].origin));

    RetainPtr childFrame = [webView firstChildFrame];
    EXPECT_WK_STREQ("INPUT", [webView stringByEvaluatingJavaScript:@"document.activeElement.tagName" inFrame:childFrame.get()]);
    EXPECT_WK_STREQ("iframeInput", [webView stringByEvaluatingJavaScript:@"document.activeElement.id" inFrame:childFrame.get()]);
    EXPECT_EQ(0, [[webView objectByEvaluatingJavaScript:@"document.activeElement.selectionStart" inFrame:childFrame.get()] intValue]);
}

TEST(SiteIsolation, FocusTextInputContextInOffsetCrossOriginIframeMovesCaret)
{
    HTTPServer server({
        { "/mainframe"_s, { "<iframe style='margin-left: 100px; margin-top: 50px;' src='https://webkit.org/iframe'></iframe>"_s } },
        { "/iframe"_s, { "<!DOCTYPE html><input id='iframeInput' value='hello world'>"_s } }
    }, HTTPServer::Protocol::HttpsProxy);

    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegate(server, CGRectMake(0, 0, 800, 600));
    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/mainframe"]]];
    [navigationDelegate waitForDidFinishNavigation];
    [webView waitForNextPresentationUpdate];

    NSArray<_WKTextInputContext *> *contexts = synchronouslyRequestTextInputContextsInRect(webView.get(), [webView bounds]);
    ASSERT_EQ(1UL, contexts.count);

    RetainPtr<_WKTextInputContext> iframeField = contexts[0];
    EXPECT_NOT_NULL(synchronouslyFocusTextInputContext(webView.get(), iframeField.get(), [iframeField boundingRect].origin));

    RetainPtr childFrame = [webView firstChildFrame];
    EXPECT_WK_STREQ("INPUT", [webView stringByEvaluatingJavaScript:@"document.activeElement.tagName" inFrame:childFrame.get()]);
    EXPECT_EQ(0, [[webView objectByEvaluatingJavaScript:@"document.activeElement.selectionStart" inFrame:childFrame.get()] intValue]);
}

TEST(SiteIsolation, SetCanShowPlaceholderForElementInCrossOriginIframe)
{
    HTTPServer server({
        { "/mainframe"_s, { "<iframe src='https://webkit.org/iframe'></iframe>"_s } },
        { "/iframe"_s, { "<!DOCTYPE html><body><input id='iframeInput' placeholder='ph''></body>"_s } }
    }, HTTPServer::Protocol::HttpsProxy);

    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegate(server, CGRectMake(0, 0, 800, 600));
    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/mainframe"]]];
    [navigationDelegate waitForDidFinishNavigation];
    [webView waitForNextPresentationUpdate];
    RetainPtr childFrame = [webView firstChildFrame];
    [webView objectByEvaluatingJavaScriptWithUserGesture:@"document.getElementById('iframeInput').focus()" inFrame:childFrame.get()];
    while (![childFrame _isFocused])
        childFrame = [webView firstChildFrame];

    NSArray<_WKTextInputContext *> *contexts = synchronouslyRequestTextInputContextsInRect(webView.get(), [webView bounds]);
    ASSERT_EQ(1UL, contexts.count);

    RetainPtr<_WKTextInputContext> iframeField = contexts[0];
    EXPECT_TRUE([[webView objectByEvaluatingJavaScript:@"document.activeElement.matches(':placeholder-shown')" inFrame:childFrame.get()] boolValue]);
    [webView _willBeginTextInteractionInTextInputContext:iframeField.get()];
    EXPECT_FALSE([[webView objectByEvaluatingJavaScript:@"document.activeElement.matches(':placeholder-shown')" inFrame:childFrame.get()] boolValue]);
    [webView _didFinishTextInteractionInTextInputContext:iframeField.get()];
    [webView waitForNextPresentationUpdate];
    EXPECT_TRUE([[webView objectByEvaluatingJavaScript:@"document.activeElement.matches(':placeholder-shown')" inFrame:childFrame.get()] boolValue]);
}

TEST(SiteIsolation, SelectPositionAtBoundaryInUnfocusedCrossOriginIframe)
{
    HTTPServer server({
        { "/mainframe"_s, { pointSelectionMainFrame } },
        { "/iframe"_s, { pointSelectionIframe } }
    }, HTTPServer::Protocol::HttpsProxy);

    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegate(server, CGRectMake(0, 0, 800, 600));
    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/mainframe"]]];
    [navigationDelegate waitForDidFinishNavigation];
    [webView waitForNextPresentationUpdate];
    RetainPtr childFrame = [webView firstChildFrame];

    __block bool done = false;
    [[webView textInputContentView] selectPositionAtBoundary:UITextGranularityWord inDirection:UITextStorageDirectionForward fromPoint:pointAtCharacterInIframe(webView.get(), childFrame.get(), 0) completionHandler:^{
        done = true;
    }];
    EXPECT_TRUE(Util::runFor(&done, 5_s));

    EXPECT_TRUE(Util::waitFor([&] {
        return selectionAnchorOffsetInFrame(webView.get(), childFrame.get()) == 5;
    }));
}

TEST(SiteIsolation, SelectWithTwoTouchesInUnfocusedCrossOriginIframe)
{
    HTTPServer server({
        { "/mainframe"_s, { pointSelectionMainFrame } },
        { "/iframe"_s, { pointSelectionIframe } }
    }, HTTPServer::Protocol::HttpsProxy);

    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegate(server, CGRectMake(0, 0, 800, 600));
    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/mainframe"]]];
    [navigationDelegate waitForDidFinishNavigation];
    [webView waitForNextPresentationUpdate];
    RetainPtr childFrame = [webView firstChildFrame];

    CGPoint from = pointAtCharacterInIframe(webView.get(), childFrame.get(), 0);
    CGPoint to = pointAtCharacterInIframe(webView.get(), childFrame.get(), 6);
    [[webView textInputContentView] changeSelectionWithTouchesFrom:from to:to withGesture:UIWKGestureLoupe withState:UIGestureRecognizerStateEnded];

    EXPECT_TRUE(Util::waitFor([&] {
        return [[webView stringByEvaluatingJavaScript:@"getSelection().toString()" inFrame:childFrame.get()] isEqualToString:@"hello "];
    }));
}

// "Open" in a link's context menu or action sheet sends a synthetic click to the point that was long-pressed. Over a
// cross-origin iframe, only the iframe's process can find the link there; the main frame's process sees the <iframe>.
TEST(SiteIsolation, OpenElementActionOnLinkInCrossOriginIframe)
{
    HTTPServer server({
        { "/mainframe"_s, { mainFrameWithPositionedCrossOriginIframe } },
        { "/iframe"_s, { "<body style='margin: 0'><a href='https://webkit.org/destination' style='display: block; width: 400px; height: 300px;'>link</a></body>"_s } }
    }, HTTPServer::Protocol::HttpsProxy);

    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegate(server, CGRectMake(0, 0, 800, 600));
    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/mainframe"]]];
    [navigationDelegate waitForDidFinishNavigation];
    [webView waitForNextPresentationUpdate];

    __block bool navigationAttempted = false;
    __block RetainPtr<NSURL> navigationURL;
    __block bool targetsMainFrame = true;
    [navigationDelegate setDecidePolicyForNavigationAction:^(WKNavigationAction *action, void (^decisionHandler)(WKNavigationActionPolicy)) {
        navigationURL = action.request.URL;
        targetsMainFrame = action.targetFrame.isMainFrame;
        navigationAttempted = true;
        decisionHandler(WKNavigationActionPolicyCancel);
    }];

    // The middle of the link, which fills the iframe at (100, 100) to (500, 400).
    [webView _simulateElementAction:_WKElementActionTypeOpen atLocation:CGPointMake(300, 250)];

    ASSERT_TRUE(Util::runFor(&navigationAttempted, 5_s));
    EXPECT_WK_STREQ("https://webkit.org/destination", [navigationURL absoluteString]);
    EXPECT_FALSE(targetsMainFrame);
}

TEST(SiteIsolation, NavigationActionClickLocationInCrossOriginIframe)
{
    HTTPServer server({
        { "/mainframe"_s, { mainFrameWithPositionedCrossOriginIframe } },
        { "/iframe"_s, { "<body style='margin: 0'><a href='https://webkit.org/destination' style='display: block; width: 400px; height: 300px;'>link</a></body>"_s } }
    }, HTTPServer::Protocol::HttpsProxy);

    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegate(server, CGRectMake(0, 0, 800, 600));
    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/mainframe"]]];
    [navigationDelegate waitForDidFinishNavigation];
    [webView waitForNextPresentationUpdate];

    __block bool navigationAttempted = false;
    __block CGPoint clickLocation = CGPointZero;
    [navigationDelegate setDecidePolicyForNavigationAction:^(WKNavigationAction *action, void (^decisionHandler)(WKNavigationActionPolicy)) {
        clickLocation = action._clickLocationInRootViewCoordinates;
        navigationAttempted = true;
        decisionHandler(WKNavigationActionPolicyCancel);
    }];

    [webView _simulateElementAction:_WKElementActionTypeOpen atLocation:CGPointMake(300, 250)];

    ASSERT_TRUE(Util::runFor(&navigationAttempted, 5_s));
    EXPECT_EQ(300, clickLocation.x);
    EXPECT_EQ(250, clickLocation.y);
}

// When a tap in a cross-origin iframe isn't handled as a click, clients are told where it was, in the main frame's
// coordinates. The iframe's process only knows the point relative to the iframe, so it has to convert it.
TEST(SiteIsolation, OpenElementActionOnNothingClickableInCrossOriginIframeReportsMainFramePoint)
{
    HTTPServer server({
        { "/mainframe"_s, { mainFrameWithPositionedCrossOriginIframe } },
        { "/iframe"_s, { "<body style='margin: 0'><div style='width: 400px; height: 300px;'></div></body>"_s } }
    }, HTTPServer::Protocol::HttpsProxy);

    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegate(server, CGRectMake(0, 0, 800, 600));
    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/mainframe"]]];
    [navigationDelegate waitForDidFinishNavigation];
    [webView waitForNextPresentationUpdate];

    __block bool didReportPoint = false;
    __block CGPoint reportedPoint = CGPointZero;
    RetainPtr uiDelegate = adoptNS([TestUIDelegate new]);
    [uiDelegate setDidNotHandleTapAsClickAtPoint:^(WKWebView *, CGPoint point) {
        reportedPoint = point;
        didReportPoint = true;
    }];
    [webView setUIDelegate:uiDelegate.get()];

    // The iframe covers (100, 100) to (500, 400).
    [webView _simulateElementAction:_WKElementActionTypeOpen atLocation:CGPointMake(300, 250)];

    ASSERT_TRUE(Util::runFor(&didReportPoint, 5_s));
    EXPECT_EQ(300, reportedPoint.x);
    EXPECT_EQ(250, reportedPoint.y);
}

#endif // PLATFORM(IOS_FAMILY)

#if PLATFORM(MAC)

TEST(SiteIsolation, CharacterIndexForPointInCrossOriginIframe)
{
    HTTPServer server({
        { "/mainframe"_s, { pointSelectionMainFrame } },
        { "/iframe"_s, { pointSelectionIframe } }
    }, HTTPServer::Protocol::HttpsProxy);

    auto [webView, navigationDelegate, childFrame] = webViewWithFocusedCrossOriginIframe(server);

    // characterIndexForPoint: takes a screen point, so undo what WebViewImpl will redo. WKWebView is
    // flipped on macOS, so its coordinates match the CSS pixels the helper reports.
    CGPoint pointInView = pointAtCharacterInIframe(webView.get(), childFrame.get(), 6);
    NSPoint pointInWindow = [webView convertPoint:NSPointFromCGPoint(pointInView) toView:nil];
    NSPoint point = [webView window] ? [[webView window] convertPointToScreen:pointInWindow] : pointInWindow;

    __block NSUInteger index = NSNotFound;
    __block bool done = false;
    [static_cast<id<NSTextInputClient_Async>>(webView.get()) characterIndexForPoint:point completionHandler:^(NSUInteger result) {
        index = result;
        done = true;
    }];
    Util::run(&done);

    // "w" is at offset 6 in the iframe's "hello world".
    EXPECT_EQ(6U, index);
}

#endif // PLATFORM(MAC)

#if HAVE(REDESIGNED_TEXT_CURSOR) && PLATFORM(MAC)

TEST(SiteIsolation, DictationCaretStateInCrossOriginIframe)
{
    HTTPServer server({
        { "/mainframe"_s, { mainFrameTextWithCrossOriginIframe } },
        { "/iframe"_s, { "<body contenteditable>subframe text</body>"_s } }
    }, HTTPServer::Protocol::HttpsProxy);

    RetainPtr configuration = configurationWithInternals(server);
    auto [webView, navigationDelegate, childFrame] = webViewWithFocusedCrossOriginIframe(server, configuration.get());
    setSelectionInFrame(webView.get(), childFrame.get(), @"getSelection().setPosition(document.body.firstChild, 8)", _WKSelectionAttributeIsCaret);

    auto isCaretBlinkingSuspendedInIframe = [&] {
        return [[webView objectByEvaluatingJavaScript:@"internals.isCaretBlinkingSuspended()" inFrame:childFrame.get()] boolValue];
    };
    ASSERT_FALSE(isCaretBlinkingSuspendedInIframe());

    [[NSNotificationCenter defaultCenter] postNotificationName:@"_NSTextInputContextDictationDidPauseNotification" object:nil];
    EXPECT_TRUE(Util::waitFor(isCaretBlinkingSuspendedInIframe));

    // Changing the caret animator type replaces the animator, and a new animator's blinking isn't suspended.
    [[NSNotificationCenter defaultCenter] postNotificationName:@"_NSTextInputContextDictationDidStartNotification" object:nil];
    EXPECT_TRUE(Util::waitFor([&] {
        return !isCaretBlinkingSuspendedInIframe();
    }));
}

#endif // HAVE(REDESIGNED_TEXT_CURSOR) && PLATFORM(MAC)

#if PLATFORM(MAC)

// The immediate-action (force-click) hit test starts in the main frame's process, which hands it to the process of a
// cross-origin iframe under the point. That process must answer, whether or not anything in it is focused, and the
// main frame's process must not act on the hit test it handed off. Once it answers, Look Up must be offered.

static constexpr auto mainFrameWithCrossOriginIframeAtTopLeft = "<body style='margin: 0'><iframe id='iframe' style='position: absolute; left: 0; top: 0; width: 400px; height: 300px; border: none;' src='https://webkit.org/iframe'></iframe></body>"_s;

static std::pair<RetainPtr<WKWebViewForTestingImmediateActions>, RetainPtr<TestNavigationDelegate>> immediateActionWebViewWithCrossOriginIframe(const HTTPServer& server)
{
    RetainPtr configuration = server.httpsProxyConfiguration();
    enableSiteIsolation(configuration.get());
    RetainPtr webView = adoptNS([[WKWebViewForTestingImmediateActions alloc] initWithFrame:NSMakeRect(0, 0, 500, 500) configuration:configuration.get()]);
    RetainPtr navigationDelegate = adoptNS([TestNavigationDelegate new]);
    [navigationDelegate allowAnyTLSCertificate];
    [webView setNavigationDelegate:navigationDelegate.get()];

    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/mainframe"]]];
    [navigationDelegate waitForDidFinishNavigation];
    [webView waitForNextPresentationUpdate];
    return { WTF::move(webView), WTF::move(navigationDelegate) };
}

// Focuses the iframe, so that its process answers the immediate-action hit test even without the fix for
// ImmediateActionInUnfocusedCrossOriginIframe.
static RetainPtr<WKFrameInfo> focusCrossOriginIframe(TestWKWebView *webView)
{
    [webView evaluateJavaScript:@"document.getElementById('iframe').focus()" completionHandler:nil];
    RetainPtr childFrame = [webView firstChildFrame];
    while (![childFrame _isFocused]) {
        Util::spinRunLoop();
        childFrame = [webView firstChildFrame];
    }
    return childFrame;
}

TEST(SiteIsolation, ImmediateActionInUnfocusedCrossOriginIframe)
{
    HTTPServer server({
        { "/mainframe"_s, { mainFrameWithCrossOriginIframeAtTopLeft } },
        { "/iframe"_s, { "<body style='margin: 0'><div style='font-size: 32px;'>Foobar</div></body>"_s } }
    }, HTTPServer::Protocol::HttpsProxy);

    auto [webView, navigationDelegate] = immediateActionWebViewWithCrossOriginIframe(server);
    RetainPtr childFrame = [webView firstChildFrame];
    EXPECT_FALSE([childFrame _isFocused]);

    auto [hitTestResult, actionType] = [webView simulateImmediateAction:NSMakePoint(16, 16)];
    EXPECT_WK_STREQ("Foobar", [hitTestResult lookupText]);
    EXPECT_TRUE([[hitTestResult frameInfo]._handle isEqual:[childFrame _handle]]);
}

TEST(SiteIsolation, ImmediateActionInCrossOriginIframeDoesNotDispatchForceWillBeginInParent)
{
    static constexpr auto countForceWillBegin = "<script>window.forceWillBeginCount = 0; addEventListener('webkitmouseforcewillbegin', () => window.forceWillBeginCount++, true);</script>"_s;
    HTTPServer server({
        { "/mainframe"_s, { makeString(countForceWillBegin, mainFrameWithCrossOriginIframeAtTopLeft) } },
        { "/iframe"_s, { makeString(countForceWillBegin, "<body style='margin: 0'><div style='font-size: 32px;'>Foobar</div></body>"_s) } }
    }, HTTPServer::Protocol::HttpsProxy);

    auto [webView, navigationDelegate] = immediateActionWebViewWithCrossOriginIframe(server);

    RetainPtr childFrame = focusCrossOriginIframe(webView.get());

    auto [hitTestResult, actionType] = [webView simulateImmediateAction:NSMakePoint(16, 16)];
    EXPECT_WK_STREQ("Foobar", [hitTestResult lookupText]);

    EXPECT_EQ(1, [[webView objectByEvaluatingJavaScript:@"window.forceWillBeginCount" inFrame:childFrame.get()] intValue]);
    EXPECT_EQ(0, [[webView objectByEvaluatingJavaScript:@"window.forceWillBeginCount"] intValue]);
}

TEST(SiteIsolation, ImmediateActionOffersLookUpInCrossOriginIframe)
{
    HTTPServer server({
        { "/mainframe"_s, { mainFrameWithCrossOriginIframeAtTopLeft } },
        { "/iframe"_s, { "<body style='margin: 0'><div style='font-size: 32px;'>Foobar</div></body>"_s } }
    }, HTTPServer::Protocol::HttpsProxy);

    auto [webView, navigationDelegate] = immediateActionWebViewWithCrossOriginIframe(server);
    focusCrossOriginIframe(webView.get());

    auto [hitTestResult, actionType] = [webView simulateImmediateAction:NSMakePoint(16, 16)];
    EXPECT_WK_STREQ("Foobar", [hitTestResult lookupText]);
    EXPECT_NOT_NULL([webView immediateActionGesture].animationController);
    EXPECT_EQ(actionType, _WKImmediateActionLookupText);
}

// Geometry in an immediate-action hit test result must be in the main frame's coordinates, like it is without site
// isolation, so the UI process can anchor link previews and highlights to it.
TEST(SiteIsolation, ImmediateActionElementBoundingBoxInCrossOriginIframe)
{
    HTTPServer server({
        { "/mainframe"_s, { "<body style='margin: 0'><iframe id='iframe' style='position: absolute; left: 100px; top: 100px; width: 300px; height: 200px; border: none;' src='https://webkit.org/iframe'></iframe></body>"_s } },
        { "/iframe"_s, { "<body style='margin: 0'><div id='text' style='font-size: 32px;'>Foobar</div></body>"_s } }
    }, HTTPServer::Protocol::HttpsProxy);

    auto [webView, navigationDelegate] = immediateActionWebViewWithCrossOriginIframe(server);
    RetainPtr childFrame = [webView firstChildFrame];

    auto [hitTestResult, actionType] = [webView simulateImmediateAction:NSMakePoint(116, 116)];
    EXPECT_WK_STREQ("Foobar", [hitTestResult lookupText]);

    // The hit is on the text node, so the box is the text's.
    RetainPtr textRect = [webView objectByEvaluatingJavaScript:@"(() => { const range = document.createRange(); range.selectNodeContents(document.getElementById('text').firstChild); const rect = range.getBoundingClientRect(); return [rect.x, rect.y, rect.width, rect.height]; })()" inFrame:childFrame.get()];
    CGRect boundingBox = [hitTestResult elementBoundingBox];
    EXPECT_NEAR(CGRectGetMinX(boundingBox), 100 + [[textRect objectAtIndex:0] doubleValue], 1);
    EXPECT_NEAR(CGRectGetMinY(boundingBox), 100 + [[textRect objectAtIndex:1] doubleValue], 1);
    EXPECT_NEAR(CGRectGetWidth(boundingBox), [[textRect objectAtIndex:2] doubleValue], 1);
    EXPECT_NEAR(CGRectGetHeight(boundingBox), [[textRect objectAtIndex:3] doubleValue], 1);
}

// The animation can begin before the hit test's reply arrives, in which case the UI process waits for it. When the
// hit is in a cross-origin iframe, the reply that matters comes from the iframe's process, not the main frame's.
TEST(SiteIsolation, ImmediateActionAnimationBeginsBeforeCrossOriginIframeAnswers)
{
    HTTPServer server({
        { "/mainframe"_s, { mainFrameWithCrossOriginIframeAtTopLeft } },
        { "/iframe"_s, { "<body style='margin: 0'><div style='font-size: 32px;'>Foobar</div></body>"_s } }
    }, HTTPServer::Protocol::HttpsProxy);

    auto [webView, navigationDelegate] = immediateActionWebViewWithCrossOriginIframe(server);

    auto [hitTestResult, actionType] = [webView simulateImmediateActionBeginningAnimationImmediately:NSMakePoint(16, 16)];
    EXPECT_WK_STREQ("Foobar", [hitTestResult lookupText]);
    EXPECT_NOT_NULL([webView immediateActionGesture].animationController);
    EXPECT_EQ(actionType, _WKImmediateActionLookupText);
}

// Once a force click's animation has run, the mouse up that ends it only dispatches mouseup, without a click. That
// relies on the animation's progress reaching the process that did the hit test, which is the iframe's.
TEST(SiteIsolation, MouseUpAfterImmediateActionInCrossOriginIframe)
{
    HTTPServer server({
        { "/mainframe"_s, { mainFrameWithCrossOriginIframeAtTopLeft } },
        { "/iframe"_s, { "<script>window.events = []; for (const type of ['mousedown', 'mouseup', 'click']) addEventListener(type, () => events.push(type));</script><body style='margin: 0'><div style='font-size: 32px;'>Foobar</div></body>"_s } }
    }, HTTPServer::Protocol::HttpsProxy);

    auto [webView, navigationDelegate] = immediateActionWebViewWithCrossOriginIframe(server);
    RetainPtr childFrame = [webView firstChildFrame];
    auto eventsInIframe = [&] {
        return [webView stringByEvaluatingJavaScript:@"events.join()" inFrame:childFrame.get()];
    };

    NSPoint pointInWindow = [webView convertPoint:NSMakePoint(16, 16) toView:nil];
    [webView mouseDownAtPoint:pointInWindow simulatePressure:NO];
    EXPECT_TRUE(Util::waitFor([&] {
        return [eventsInIframe() isEqualToString:@"mousedown"];
    }));

    auto [hitTestResult, actionType] = [webView simulateImmediateAction:NSMakePoint(16, 16)];
    EXPECT_WK_STREQ("Foobar", [hitTestResult lookupText]);

    auto immediateActionGesture = [webView immediateActionGesture];
    [immediateActionGesture.delegate immediateActionRecognizerWillBeginAnimation:immediateActionGesture];
    [immediateActionGesture.delegate immediateActionRecognizerDidUpdateAnimation:immediateActionGesture];
    [immediateActionGesture.delegate immediateActionRecognizerDidCompleteAnimation:immediateActionGesture];

    [webView mouseUpAtPoint:pointInWindow];
    EXPECT_TRUE(Util::waitFor([&] {
        return ![eventsInIframe() isEqualToString:@"mousedown"];
    }));
    EXPECT_WK_STREQ("mousedown,mouseup", eventsInIframe());
}

#endif // PLATFORM(MAC)

#if ENABLE(ORIENTATION_EVENTS) && PLATFORM(IOS_FAMILY)

TEST(SiteIsolation, CrossSiteIFrameReceivesOrientationChangeEvent)
{
    auto mainFrameHTML = "<iframe src='https://webkit.org/subframe'></iframe>"_s;
    auto subFrameHTML = "<script>window.addEventListener('orientationchange', () => { window.gotOrientationChange = true; });</script>"_s;

    HTTPServer server({
        { "/mainframe"_s, { mainFrameHTML } },
        { "/subframe"_s, { subFrameHTML } }
    }, HTTPServer::Protocol::HttpsProxy);

    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegate(server, CGRectMake(0, 0, 800, 600));
    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/mainframe"]]];
    [navigationDelegate waitForDidFinishNavigation];

    RetainPtr childFrame = [webView firstChildFrame];
    [webView _setInterfaceOrientationOverride:UIInterfaceOrientationLandscapeRight];

    EXPECT_TRUE(Util::waitFor([&] {
        return [[webView objectByEvaluatingJavaScript:@"window.gotOrientationChange === true" inFrame:childFrame.get()] boolValue];
    }));
}

TEST(SiteIsolation, ScreenOrientationChangeEventsContinueWhenFrameInAnotherProcessStopsListening)
{
    HTTPServer server({
        { "/mainframe"_s, { "<iframe src='https://webkit.org/listener'></iframe><iframe src='https://example.com/listener'></iframe>"_s } },
        { "/listener"_s, { "<script>window.gotChange = false; screen.orientation.addEventListener('change', () => { window.gotChange = true; });</script>"_s } },
        { "/blank"_s, { ""_s } }
    }, HTTPServer::Protocol::HttpsProxy);

    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegate(server, CGRectMake(0, 0, 800, 600));
    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/mainframe"]]];
    [navigationDelegate waitForDidFinishNavigation];

    constexpr NSUInteger crossSiteFrame = 0;
    constexpr NSUInteger sameSiteFrame = 1;
    auto waitForValueInChildFrame = [&](NSUInteger index, NSString *script, NSString *expectedValue) {
        return Util::waitFor([&] {
            return [[webView stringByEvaluatingJavaScript:script inFrame:[webView mainFrame].childFrames[index].info] isEqualToString:expectedValue];
        });
    };
    auto navigateChildFrame = [&](NSUInteger index, NSString *path) {
        [webView evaluateJavaScript:[NSString stringWithFormat:@"location.href = '%@'", path] inFrame:[webView mainFrame].childFrames[index].info completionHandler:nil];
        EXPECT_TRUE(waitForValueInChildFrame(index, @"location.pathname", path));
    };

    EXPECT_TRUE(waitForValueInChildFrame(crossSiteFrame, @"window.gotChange", @"0"));
    EXPECT_TRUE(waitForValueInChildFrame(sameSiteFrame, @"window.gotChange", @"0"));

    // A process stops listening when its last document that used screen.orientation goes away.
    navigateChildFrame(crossSiteFrame, @"/blank");
    [webView _setInterfaceOrientationOverride:UIInterfaceOrientationLandscapeRight];
    EXPECT_TRUE(waitForValueInChildFrame(sameSiteFrame, @"window.gotChange", @"1"));

    navigateChildFrame(crossSiteFrame, @"/listener");
    EXPECT_TRUE(waitForValueInChildFrame(crossSiteFrame, @"window.gotChange", @"0"));
    navigateChildFrame(sameSiteFrame, @"/blank");
    [webView _setInterfaceOrientationOverride:UIInterfaceOrientationPortrait];
    EXPECT_TRUE(waitForValueInChildFrame(crossSiteFrame, @"window.gotChange", @"1"));
}

#endif // ENABLE(ORIENTATION_EVENTS) && PLATFORM(IOS_FAMILY)

#if PLATFORM(MAC)

// Pressing or releasing a modifier key while the mouse is still re-runs the hover hit test. Over a cross-origin
// iframe, it must report what's under the mouse in the iframe, not the main frame's <iframe> element.
TEST(SiteIsolation, ModifierKeyChangeOverLinkInCrossOriginIframe)
{
    HTTPServer server({
        { "/mainframe"_s, { mainFrameWithCrossOriginIframeAtTopLeft } },
        { "/iframe"_s, { "<body style='margin: 0'><a href='https://webkit.org/destination' style='display: block; width: 400px; height: 300px;'>link label</a></body>"_s } }
    }, HTTPServer::Protocol::HttpsProxy);

    auto linkLocation = NSMakePoint(200, 150);
    LocalEventMonitorSwizzler localMonitorSwizzler;
    // The flags-changed monitor takes the mouse location from the window, which a test can't move.
    InstanceMethodSwizzler mouseLocationSwizzler {
        NSWindow.class,
        @selector(mouseLocationOutsideOfEventStream),
        imp_implementationWithBlock(^{
            return linkLocation;
        })
    };

    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegate(server, CGRectMake(0, 0, 400, 300));
    struct {
        RetainPtr<_WKHitTestResult> hitTestResult;
        NSEventModifierFlags flags { 0 };
    } lastHover;
    auto* lastHoverPointer = &lastHover;
    RetainPtr uiDelegate = adoptNS([SiteIsolationMouseMoveOverElementDelegate new]);
    [uiDelegate setMouseDidMoveOverElement:^(_WKHitTestResult *hitTestResult, NSEventModifierFlags flags) {
        lastHoverPointer->hitTestResult = hitTestResult;
        lastHoverPointer->flags = flags;
    }];
    [webView setUIDelegate:uiDelegate.get()];
    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/mainframe"]]];
    [navigationDelegate waitForDidFinishNavigation];
    [webView waitForNextPresentationUpdate];
    [webView _createFlagsChangedEventMonitorForTesting];

    [webView mouseMoveToPoint:linkLocation withFlags:0];
    EXPECT_TRUE(Util::waitFor([&] {
        return [[lastHover.hitTestResult absoluteLinkURL].absoluteString isEqualToString:@"https://webkit.org/destination"];
    }));

    lastHover.hitTestResult = nil;
    localMonitorSwizzler.sendEventToMonitor([NSEvent mouseEventWithType:NSEventTypeMouseMoved location:linkLocation modifierFlags:NSEventModifierFlagCommand timestamp:0 windowNumber:[[webView hostWindow] windowNumber] context:nil eventNumber:0 clickCount:0 pressure:0]);
    EXPECT_TRUE(Util::waitFor([&] {
        return lastHover.hitTestResult && (lastHover.flags & NSEventModifierFlagCommand);
    }));
    EXPECT_WK_STREQ("https://webkit.org/destination", [lastHover.hitTestResult absoluteLinkURL].absoluteString);
}

TEST(SiteIsolation, ScrollingMainFrameHoversElementInCrossOriginIframeUnderStillMouse)
{
    HTTPServer server({
        { "/mainframe"_s, { "<body style='margin: 0; height: 2000px'><iframe src='https://webkit.org/iframe' style='display: block; width: 300px; height: 300px; border: none'></iframe></body>"_s } },
        { "/iframe"_s, { "<body style='margin: 0'><div id='a' style='height: 100px'></div><div id='b' style='height: 100px'></div>"
            "<script>window.hovered = []; for (const id of ['a', 'b']) document.getElementById(id).addEventListener('mouseover', () => hovered.push(id));</script></body>"_s } }
    }, HTTPServer::Protocol::HttpsProxy);

    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegate(server, CGRectMake(0, 0, 400, 300));
    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/mainframe"]]];
    [navigationDelegate waitForDidFinishNavigation];
    [webView waitForNextPresentationUpdate];
    RetainPtr childFrame = [webView firstChildFrame];
    EXPECT_NE([webView mainFrame].info._processIdentifier, [childFrame _processIdentifier]);

    CGPoint pointOverA = [webView convertPoint:CGPointMake(50, 50) toView:nil];
    [webView mouseEnterAtPoint:pointOverA];
    [webView mouseMoveToPoint:pointOverA withFlags:0];
    EXPECT_TRUE(Util::waitFor([&] {
        return [[webView stringByEvaluatingJavaScript:@"hovered.join()" inFrame:childFrame.get()] isEqualToString:@"a"];
    }));

    [webView stringByEvaluatingJavaScript:@"scrollTo(0, 100)"];
    EXPECT_TRUE(Util::waitFor([&] {
        return [[webView stringByEvaluatingJavaScript:@"hovered.join()" inFrame:childFrame.get()] isEqualToString:@"a,b"];
    }));
}

#endif // PLATFORM(MAC)

static void evaluateJavaScriptInFrame(TestWKWebView *webView, NSString *script, WKFrameInfo *frame, BOOL withUserGesture)
{
    __block bool done = false;
    [webView _evaluateJavaScript:script withSourceURL:nil inFrame:frame inContentWorld:WKContentWorld.pageWorld withUserGesture:withUserGesture completionHandler:^(id, NSError *error) {
        EXPECT_NULL(error);
        done = true;
    }];
    Util::run(&done);
}

// Evaluates without a user gesture, so that querying the state neither grants nor removes activation.
static bool hasTransientActivationInFrame(TestWKWebView *webView, WKFrameInfo *frame)
{
    __block bool done = false;
    __block bool hasActivation = false;
    [webView _evaluateJavaScript:@"internals.hasTransientActivation()" withSourceURL:nil inFrame:frame inContentWorld:WKContentWorld.pageWorld withUserGesture:NO completionHandler:^(id result, NSError *error) {
        EXPECT_NULL(error);
        hasActivation = [result isEqual:@YES];
        done = true;
    }];
    Util::run(&done);
    return hasActivation;
}

TEST(SiteIsolation, TransientActivationFromForcedUserGestureInCrossOriginIframeIsRevoked)
{
    HTTPServer server({
        { "/mainframe"_s, { mainFrameTextWithCrossOriginIframe } },
        { "/iframe"_s, { "iframe text"_s } }
    }, HTTPServer::Protocol::HttpsProxy);

    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegate(configurationWithInternals(server), CGRectMake(0, 0, 800, 600));
    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/mainframe"]]];
    [navigationDelegate waitForDidFinishNavigation];
    RetainPtr childFrame = [webView firstChildFrame];

    EXPECT_FALSE(hasTransientActivationInFrame(webView.get(), nil));

    // The pending timer keeps the forced user gesture in the iframe alive. Its activation is also given to
    // the main frame, which is in another process.
    evaluateJavaScriptInFrame(webView.get(), @"window.pendingTimer = setTimeout(() => { }, 100000); 1", childFrame.get(), YES);
    EXPECT_TRUE(hasTransientActivationInFrame(webView.get(), childFrame.get()));
    EXPECT_TRUE(hasTransientActivationInFrame(webView.get(), nil));

    evaluateJavaScriptInFrame(webView.get(), @"clearTimeout(window.pendingTimer)", childFrame.get(), NO);
    EXPECT_FALSE(hasTransientActivationInFrame(webView.get(), childFrame.get()));
    EXPECT_FALSE(hasTransientActivationInFrame(webView.get(), nil));
}

TEST(SiteIsolation, TransientActivationFromForcedUserGesturePostedFromCrossOriginIframeIsRevoked)
{
    HTTPServer server({
        { "/mainframe"_s, { "<script>addEventListener('message', () => window.webkit.messageHandlers.testHandler.postMessage(navigator.userActivation.isActive ? 'active' : 'inactive'))</script><iframe id='iframe' style='width: 400px; height: 300px; border: none;' src='https://webkit.org/iframe'></iframe>"_s } },
        { "/iframe"_s, { "iframe text"_s } }
    }, HTTPServer::Protocol::HttpsProxy);

    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegate(configurationWithInternals(server), CGRectMake(0, 0, 800, 600));
    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/mainframe"]]];
    [navigationDelegate waitForDidFinishNavigation];
    RetainPtr childFrame = [webView firstChildFrame];

    // The pending timer keeps the forced user gesture in the iframe alive. Its activation was also given to the main
    // frame, which is in another process, so the main frame has activation while it handles the message.
    __block bool receivedMessage = false;
    [webView performAfterReceivingMessage:@"active" action:^{
        receivedMessage = true;
    }];
    evaluateJavaScriptInFrame(webView.get(), @"window.pendingTimer = setTimeout(() => { }, 100000); parent.postMessage('hello', '*'); 1", childFrame.get(), YES);
    Util::run(&receivedMessage);

    evaluateJavaScriptInFrame(webView.get(), @"clearTimeout(window.pendingTimer)", childFrame.get(), NO);
    EXPECT_FALSE(hasTransientActivationInFrame(webView.get(), childFrame.get()));
    EXPECT_FALSE(hasTransientActivationInFrame(webView.get(), nil));
}

// Loads a main frame with a cross-origin iframe, and runs a forced user gesture in the iframe that a pending timer
// keeps alive. Its activation is also given to the main frame, which is in another process.
static std::pair<RetainPtr<TestWKWebView>, RetainPtr<TestNavigationDelegate>> webViewWithPendingForcedUserGestureInCrossOriginIframe(const HTTPServer& server)
{
    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegate(configurationWithInternals(server), CGRectMake(0, 0, 800, 600));
    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/mainframe"]]];
    [navigationDelegate waitForDidFinishNavigation];

    evaluateJavaScriptInFrame(webView.get(), @"window.pendingTimer = setTimeout(() => { }, 100000); 1", [webView firstChildFrame], YES);
    EXPECT_TRUE(hasTransientActivationInFrame(webView.get(), nil));
    return { webView, navigationDelegate };
}

TEST(SiteIsolation, TransientActivationFromForcedUserGestureIsRevokedWhenCrossOriginIframeIsRemoved)
{
    HTTPServer server({
        { "/mainframe"_s, { mainFrameTextWithCrossOriginIframe } },
        { "/iframe"_s, { "iframe text"_s } }
    }, HTTPServer::Protocol::HttpsProxy);

    auto [webView, navigationDelegate] = webViewWithPendingForcedUserGestureInCrossOriginIframe(server);

    // The main frame's process reports that the iframe was destroyed before it replies.
    evaluateJavaScriptInFrame(webView.get(), @"document.getElementById('iframe').remove(); 1", nil, NO);
    EXPECT_FALSE(hasTransientActivationInFrame(webView.get(), nil));
}

TEST(SiteIsolation, TransientActivationFromForcedUserGestureIsRevokedWhenCrossOriginIframeNavigatesToAnotherSite)
{
    HTTPServer server({
        { "/mainframe"_s, { mainFrameTextWithCrossOriginIframe } },
        { "/iframe"_s, { "iframe text"_s } },
        { "/destination"_s, { "<script>window.webkit.messageHandlers.testHandler.postMessage('loaded')</script>"_s } }
    }, HTTPServer::Protocol::HttpsProxy);

    auto [webView, navigationDelegate] = webViewWithPendingForcedUserGestureInCrossOriginIframe(server);
    pid_t mainFrameProcessIdentifier = [webView mainFrame].info._processIdentifier;
    EXPECT_NE(mainFrameProcessIdentifier, [webView firstChildFrame]._processIdentifier);

    // Navigating to the main frame's site moves the iframe to the main frame's process. That process reports that
    // the load committed before the new document's message.
    __block bool loaded = false;
    [webView performAfterReceivingMessage:@"loaded" action:^{
        loaded = true;
    }];
    evaluateJavaScriptInFrame(webView.get(), @"document.getElementById('iframe').src = 'https://example.com/destination'; 1", nil, NO);
    Util::run(&loaded);
    EXPECT_EQ(mainFrameProcessIdentifier, [webView firstChildFrame]._processIdentifier);

    EXPECT_FALSE(hasTransientActivationInFrame(webView.get(), nil));
}

TEST(SiteIsolation, TransientActivationFromForcedUserGestureIsRevokedWhenCrossOriginIframeProcessExits)
{
    HTTPServer server({
        { "/mainframe"_s, { mainFrameTextWithCrossOriginIframe } },
        { "/iframe"_s, { "iframe text"_s } }
    }, HTTPServer::Protocol::HttpsProxy);

    auto [webView, navigationDelegate] = webViewWithPendingForcedUserGestureInCrossOriginIframe(server);
    pid_t mainFrameProcessIdentifier = [webView mainFrame].info._processIdentifier;
    pid_t iframeProcessIdentifier = [webView firstChildFrame]._processIdentifier;
    EXPECT_NE(mainFrameProcessIdentifier, iframeProcessIdentifier);

    // Nothing tells the client that a subframe's process exited, so wait for the activation to go away. Make it last
    // much longer than the wait, so that it can't expire first.
    evaluateJavaScriptInFrame(webView.get(), @"internals.setTransientActivationDuration(1000); 1", nil, NO);
    kill(iframeProcessIdentifier, SIGKILL);
    EXPECT_TRUE(Util::waitFor([&] {
        return !hasTransientActivationInFrame(webView.get(), nil);
    }));

    evaluateJavaScriptInFrame(webView.get(), @"internals.setTransientActivationDuration(5); 1", nil, NO);
}

TEST(SiteIsolation, RemovingCrossOriginIframeAfterForcedUserGestureNavigationDoesNotCrash)
{
    HTTPServer server({
        { "/mainframe"_s, { "<iframe id='iframe' src='https://webkit.org/iframe'></iframe><iframe src='https://webkit.org/other'></iframe>"_s } },
        { "/iframe"_s, { "iframe text"_s } },
        { "/other"_s, { "other text"_s } },
        { "/destination"_s, { "<script>window.webkit.messageHandlers.testHandler.postMessage('loaded')</script>"_s } }
    }, HTTPServer::Protocol::HttpsProxy);

    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegate(configurationWithInternals(server), CGRectMake(0, 0, 800, 600));
    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/mainframe"]]];
    [navigationDelegate waitForDidFinishNavigation];
    pid_t iframeProcessIdentifier = [webView firstChildFrame]._processIdentifier;
    EXPECT_NE([webView mainFrame].info._processIdentifier, iframeProcessIdentifier);
    EXPECT_EQ([webView secondChildFrame]._processIdentifier, iframeProcessIdentifier);

    // The iframe's new document loader keeps the forced user gesture alive until the iframe is destroyed.
    __block bool loaded = false;
    [webView performAfterReceivingMessage:@"loaded" action:^{
        loaded = true;
    }];
    evaluateJavaScriptInFrame(webView.get(), @"location.href = 'https://webkit.org/destination'; 1", [webView firstChildFrame], YES);
    Util::run(&loaded);
    EXPECT_EQ([webView firstChildFrame]._processIdentifier, iframeProcessIdentifier);

    evaluateJavaScriptInFrame(webView.get(), @"document.getElementById('iframe').remove(); 1", nil, NO);

    RetainPtr remainingFrame = [webView firstChildFrame];
    ASSERT_TRUE(!!remainingFrame);
    EXPECT_EQ(remainingFrame.get()._processIdentifier, iframeProcessIdentifier);
    evaluateJavaScriptInFrame(webView.get(), @"1", remainingFrame.get(), NO);
}

#if PLATFORM(MAC)

TEST(SiteIsolation, TransientActivationFromUserGestureIsPreservedAfterForcedUserGestureInCrossOriginIframe)
{
    HTTPServer server({
        { "/mainframe"_s, { "<script>addEventListener('click', () => window.webkit.messageHandlers.testHandler.postMessage('gesture'))</script><iframe id='iframe' style='width: 400px; height: 300px; border: none;' src='https://webkit.org/iframe'></iframe>"_s } },
        { "/iframe"_s, { "iframe text"_s } }
    }, HTTPServer::Protocol::HttpsProxy);

    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegate(configurationWithInternals(server), CGRectMake(0, 0, 800, 600));
    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/mainframe"]]];
    [navigationDelegate waitForDidFinishNavigation];
    RetainPtr childFrame = [webView firstChildFrame];

    // Click the main frame, beside the iframe.
    __block bool receivedGesture = false;
    [webView performAfterReceivingMessage:@"gesture" action:^{
        receivedGesture = true;
    }];
    [webView sendClickAtPoint:NSMakePoint(600, 100)];
    Util::run(&receivedGesture);
    EXPECT_TRUE(hasTransientActivationInFrame(webView.get(), nil));

    evaluateJavaScriptInFrame(webView.get(), @"1", childFrame.get(), YES);

    // Taking back the activation the forced user gesture in the iframe gave the main frame must not also
    // take away the activation the user's gesture gave it.
    EXPECT_FALSE(hasTransientActivationInFrame(webView.get(), childFrame.get()));
    EXPECT_TRUE(hasTransientActivationInFrame(webView.get(), nil));
}

#endif // PLATFORM(MAC)

#if PLATFORM(MAC)

// Clicking a background window only activates it, unless the click lands on something it can act on right away, like
// a selection it can start dragging. The focused frame's process answers that, and it has to hand the question on when
// the click is over a frame in another process.

struct InactiveWebViewWithSelectionInCrossOriginIframe {
    RetainPtr<TestWKWebView> webView;
    RetainPtr<TestNavigationDelegate> navigationDelegate;
    RetainPtr<NSWindow> window;
    NSPoint selectionCenterInWindow;
};

static InactiveWebViewWithSelectionInCrossOriginIframe inactiveWebViewWithSelectionInFocusedCrossOriginIframe(const HTTPServer& server)
{
    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegate(server, CGRectMake(0, 0, 400, 300));
    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/mainframe"]]];
    [navigationDelegate waitForDidFinishNavigation];
    [webView waitForNextPresentationUpdate];

    RetainPtr childFrame = focusCrossOriginIframe(webView.get());
    setSelectionInFrame(webView.get(), childFrame.get(), @"getSelection().selectAllChildren(document.getElementById('text'))", _WKSelectionAttributeIsRange);

    // The iframe is at the top left of the view, so its coordinates are the view's. The window's are flipped.
    RetainPtr center = [webView objectByEvaluatingJavaScript:@"(() => { const rect = getSelection().getRangeAt(0).getBoundingClientRect(); return [rect.x + rect.width / 2, rect.y + rect.height / 2]; })()" inFrame:childFrame.get()];
    auto selectionCenterInWindow = NSMakePoint([[center objectAtIndex:0] doubleValue], NSHeight([webView frame]) - [[center objectAtIndex:1] doubleValue]);

    // These questions are only asked when the window isn't key, and TestWKWebView's own window always is.
    RetainPtr window = adoptNS([[NSWindow alloc] initWithContentRect:[webView frame] styleMask:NSWindowStyleMaskBorderless backing:NSBackingStoreBuffered defer:NO]);
    [[window contentView] addSubview:webView.get()];
    [webView waitForNextPresentationUpdate];
    EXPECT_FALSE([window isKeyWindow]);

    return { WTF::move(webView), WTF::move(navigationDelegate), WTF::move(window), selectionCenterInWindow };
}

static RetainPtr<NSEvent> firstMouseDownEvent(NSWindow *window, NSPoint location)
{
    return [NSEvent mouseEventWithType:NSEventTypeLeftMouseDown location:location modifierFlags:0 timestamp:0 windowNumber:window.windowNumber context:nil eventNumber:1 clickCount:1 pressure:1];
}

static constexpr auto largeTextAtTopLeft = "<body style='margin: 0'><div id='text' style='font-size: 100px;'>Foobar</div></body>"_s;

TEST(SiteIsolation, AcceptsFirstMouseOverSelectionInFocusedCrossOriginIframe)
{
    HTTPServer server({
        { "/mainframe"_s, { mainFrameWithCrossOriginIframeAtTopLeft } },
        { "/iframe"_s, { largeTextAtTopLeft } }
    }, HTTPServer::Protocol::HttpsProxy);

    auto [webView, navigationDelegate, window, selectionCenter] = inactiveWebViewWithSelectionInFocusedCrossOriginIframe(server);
    EXPECT_TRUE([webView acceptsFirstMouse:firstMouseDownEvent(window.get(), selectionCenter).get()]);
}

TEST(SiteIsolation, ShouldDelayWindowOrderingOverSelectionInFocusedCrossOriginIframe)
{
    HTTPServer server({
        { "/mainframe"_s, { mainFrameWithCrossOriginIframeAtTopLeft } },
        { "/iframe"_s, { largeTextAtTopLeft } }
    }, HTTPServer::Protocol::HttpsProxy);

    auto [webView, navigationDelegate, window, selectionCenter] = inactiveWebViewWithSelectionInFocusedCrossOriginIframe(server);
    EXPECT_TRUE([webView shouldDelayWindowOrderingForEvent:firstMouseDownEvent(window.get(), selectionCenter).get()]);
}

#endif // PLATFORM(MAC)

TEST(SiteIsolation, AccessibilitySettingsChangeReachesCrossOriginIframe)
{
    HTTPServer server({
        { "/mainframe"_s, { "<style>p { color: black } @media (prefers-reduced-motion: reduce) { p { color: green } }</style><p id='target'>main frame text</p><iframe src='https://webkit.org/iframe'></iframe>"_s } },
        { "/iframe"_s, { "<style>p { color: black } @media (prefers-reduced-motion: reduce) { p { color: green } }</style><p id='target'>subframe text</p>"_s } }
    }, HTTPServer::Protocol::HttpsProxy);

    RetainPtr configuration = configurationWithInternals(server);
    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegate(configuration, CGRectMake(0, 0, 800, 600));
    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/mainframe"]]];
    [navigationDelegate waitForDidFinishNavigation];

    RetainPtr childFrame = [webView firstChildFrame];
    auto targetColorInFrame = [&](WKFrameInfo *frame) {
        return [webView stringByEvaluatingJavaScript:@"getComputedStyle(document.getElementById('target')).color" inFrame:frame];
    };
    EXPECT_WK_STREQ("rgb(0, 0, 0)", targetColorInFrame(nil));
    EXPECT_WK_STREQ("rgb(0, 0, 0)", targetColorInFrame(childFrame.get()));

    // The forced value only takes effect once the settings change notification re-evaluates media queries.
    [webView objectByEvaluatingJavaScript:@"internals.settings.forcedPrefersReducedMotionAccessibilityValue = 'on'"];
    [webView objectByEvaluatingJavaScript:@"internals.settings.forcedPrefersReducedMotionAccessibilityValue = 'on'" inFrame:childFrame.get()];

#if PLATFORM(MAC)
    [[[NSWorkspace sharedWorkspace] notificationCenter] postNotificationName:NSWorkspaceAccessibilityDisplayOptionsDidChangeNotification object:nil];
#else
    [[NSNotificationCenter defaultCenter] postNotificationName:UIAccessibilityReduceMotionStatusDidChangeNotification object:nil];
#endif

    EXPECT_TRUE(Util::waitFor([&] {
        return [targetColorInFrame(nil) isEqualToString:@"rgb(0, 128, 0)"];
    }));
    EXPECT_TRUE(Util::waitFor([&] {
        return [targetColorInFrame(childFrame.get()) isEqualToString:@"rgb(0, 128, 0)"];
    }));
}

#if ENABLE(WRITING_TOOLS)

// Writing Tools sessions go to the main frame's process, so the editor is same-site with the main frame.
// It's nested in a cross-origin iframe, which makes it a local root in that process.
static void checkProofreadingDetailsPopoverInFrameNestedInCrossOriginIframe(int mainFrameScrollY, int crossOriginIframeScrollY)
{
    HTTPServer server({
        { "/mainframe"_s, { "<body style='margin: 0; height: 2000px'><iframe style='position: absolute; left: 100px; top: 150px; width: 500px; height: 300px; border: none;' src='https://webkit.org/iframe'></iframe></body>"_s } },
        { "/iframe"_s, { "<body style='margin: 0; height: 1000px'><iframe style='position: absolute; left: 30px; top: 40px; width: 400px; height: 200px; border: none;' src='https://example.com/editor'></iframe></body>"_s } },
        { "/editor"_s, { "<body contenteditable style='margin: 0; font-family: monospace'>AAAA BBBB CCCC</body>"_s } }
    }, HTTPServer::Protocol::HttpsProxy);

    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegate(server, CGRectMake(0, 0, 800, 600));
    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/mainframe"]]];
    [navigationDelegate waitForDidFinishNavigation];

    RetainPtr<WKFrameInfo> crossOriginIframe;
    RetainPtr<WKFrameInfo> editorFrame;
    ASSERT_TRUE(Util::waitFor([&] {
        RetainPtr<_WKFrameTreeNode> crossOriginIframeNode = [webView mainFrame].childFrames.firstObject;
        crossOriginIframe = [crossOriginIframeNode info];
        editorFrame = [crossOriginIframeNode childFrames].firstObject.info;
        return editorFrame && [[webView stringByEvaluatingJavaScript:@"document.body.textContent" inFrame:editorFrame.get()] isEqualToString:@"AAAA BBBB CCCC"];
    }));

    auto scrollFrame = [&](WKFrameInfo *frame, int scrollY) {
        [webView objectByEvaluatingJavaScript:[NSString stringWithFormat:@"window.scrollTo(0, %d)", scrollY] inFrame:frame];
        EXPECT_TRUE(Util::waitFor([&] {
            return [[webView objectByEvaluatingJavaScript:@"window.scrollY" inFrame:frame] intValue] == scrollY;
        }));
        [webView waitForNextPresentationUpdate];
    };
    if (mainFrameScrollY)
        scrollFrame(nil, mainFrameScrollY);
    if (crossOriginIframeScrollY)
        scrollFrame(crossOriginIframe.get(), crossOriginIframeScrollY);

    NSArray<NSNumber *> *textRect = [webView objectByEvaluatingJavaScript:@"(() => {"
        "document.body.focus();"
        "const text = document.body.firstChild;"
        "getSelection().setBaseAndExtent(text, 0, text, text.length);"
        "const range = document.createRange();"
        "range.setStart(text, 5);"
        "range.setEnd(text, 9);"
        "const rect = range.getBoundingClientRect();"
        "return [rect.x, rect.y, rect.width, rect.height];"
        "})()" inFrame:editorFrame.get()];
    auto textRectInEditor = CGRectMake([textRect[0] doubleValue], [textRect[1] doubleValue], [textRect[2] doubleValue], [textRect[3] doubleValue]);
#if PLATFORM(IOS_FAMILY)
    // The popover is placed in the content view, which scrolls with the main frame.
    int mainFrameScrollOffset = 0;
#else
    int mainFrameScrollOffset = mainFrameScrollY;
#endif
    auto expectedRect = CGRectOffset(textRectInEditor, 100 + 30, 150 + 40 - mainFrameScrollOffset - crossOriginIframeScrollY);

    RetainPtr observer = adoptNS([[SiteIsolationProofreadingDetailsObserver alloc] init]);
    RetainPtr session = adoptNS([[WTSession alloc] initWithType:WTSessionTypeProofreading textViewDelegate:observer.get()]);
    RetainPtr suggestion = adoptNS([[WTTextSuggestion alloc] initWithOriginalRange:NSMakeRange(5, 4) replacement:@"YYYY"]);
#if PLATFORM(IOS_FAMILY)
    auto writingToolsDelegate = (id<WTWritingToolsDelegate>)[webView textInputContentView];
#else
    auto writingToolsDelegate = (id<WTWritingToolsDelegate>)webView.get();
#endif

    __block RetainPtr<WTContext> context;
    __block bool didReceiveContexts = false;
    [writingToolsDelegate willBeginWritingToolsSession:session.get() requestContexts:^(NSArray<WTContext *> *contexts) {
        context = contexts.firstObject;
        didReceiveContexts = true;
    }];
    ASSERT_TRUE(Util::runFor(&didReceiveContexts, 5_s));
    ASSERT_NOT_NULL(context.get());
    EXPECT_WK_STREQ(@"AAAA BBBB CCCC", [context attributedText].string);

    [writingToolsDelegate didBeginWritingToolsSession:session.get() contexts:@[ context.get() ]];
    [writingToolsDelegate proofreadingSession:session.get() didReceiveSuggestions:@[ suggestion.get() ] processedRange:NSMakeRange(0, 14) inContext:context.get() finished:YES];
    EXPECT_TRUE(Util::waitFor([&] {
        return [[webView stringByEvaluatingJavaScript:@"document.body.textContent" inFrame:editorFrame.get()] containsString:@"YYYY"];
    }));

    [writingToolsDelegate proofreadingSession:session.get() didUpdateState:WTTextSuggestionStateReviewing forSuggestionWithUUID:[suggestion uuid] inContext:context.get()];
    ASSERT_TRUE(Util::waitFor([&] {
        return [observer detailsRect].has_value();
    }));

    auto detailsRect = *[observer detailsRect];
    EXPECT_NEAR(CGRectGetMinX(detailsRect), CGRectGetMinX(expectedRect), 2);
    EXPECT_NEAR(CGRectGetWidth(detailsRect), CGRectGetWidth(expectedRect), 2);
    EXPECT_GE(CGRectGetMinY(detailsRect), CGRectGetMinY(expectedRect) - 1);
    EXPECT_LT(CGRectGetMinY(detailsRect), CGRectGetMaxY(expectedRect));
}

TEST(SiteIsolation, ProofreadingDetailsPopoverInFrameNestedInCrossOriginIframe)
{
    checkProofreadingDetailsPopoverInFrameNestedInCrossOriginIframe(0, 0);
}

TEST(SiteIsolation, ProofreadingDetailsPopoverInFrameNestedInCrossOriginIframeWithScrolledMainFrame)
{
    checkProofreadingDetailsPopoverInFrameNestedInCrossOriginIframe(100, 0);
}

TEST(SiteIsolation, ProofreadingDetailsPopoverInFrameNestedInScrolledCrossOriginIframe)
{
    checkProofreadingDetailsPopoverInFrameNestedInCrossOriginIframe(0, 30);
}

TEST(SiteIsolation, ProofreadingDetailsPopoverInFrameNestedInScrolledCrossOriginIframeWithScrolledMainFrame)
{
    checkProofreadingDetailsPopoverInFrameNestedInCrossOriginIframe(100, 30);
}

TEST(SiteIsolation, WritingToolsAvailabilitySentToProcessCreatedAfterAvailabilityChange)
{
    HTTPServer server({
        { "/mainframe"_s, { "<body><iframe src='https://webkit.org/textarea'></iframe></body>"_s } },
        { "/textarea"_s, { "<body><textarea>Hello</textarea></body>"_s } }
    }, HTTPServer::Protocol::HttpsProxy);

    RetainPtr configuration = configurationWithInternals(server);
    setFeatureEnabled(configuration.get(), @"SiteIsolationSharedProcessEnabled", false);
    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegate(configuration, CGRectMake(0, 0, 800, 600));
    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/mainframe"]]];
    [navigationDelegate waitForDidFinishNavigation];
    [webView waitForNextPresentationUpdate];
#if PLATFORM(IOS_FAMILY)
    [webView focusInWindow];
#endif

    auto writingToolsAvailable = [&](WKFrameInfo *frame) {
        return [[webView objectByEvaluatingJavaScript:@"internals.writingToolsAvailable()" inFrame:frame] boolValue];
    };

    RetainPtr focusedFrame = [webView firstChildFrame];
    [webView objectByEvaluatingJavaScriptWithUserGesture:@"document.querySelector('textarea').focus()" inFrame:focusedFrame.get()];
    ASSERT_TRUE(Util::waitFor([&] {
        focusedFrame = [webView firstChildFrame];
        return [focusedFrame _isFocused];
    }));
    ASSERT_TRUE(Util::waitFor([&] {
        return writingToolsAvailable(focusedFrame.get());
    }));

    [webView objectByEvaluatingJavaScript:@"(() => {"
        "const iframe = document.createElement('iframe');"
        "iframe.src = 'https://apple.com/textarea';"
        "document.body.appendChild(iframe);"
        "})()"];

    RetainPtr<WKFrameInfo> lateFrame;
    ASSERT_TRUE(Util::waitFor([&] {
        if ([webView mainFrame].childFrames.count < 2)
            return false;
        lateFrame = [webView secondChildFrame];
        return [[lateFrame securityOrigin].host isEqualToString:@"apple.com"]
            && [[webView stringByEvaluatingJavaScript:@"document.readyState" inFrame:lateFrame.get()] isEqualToString:@"complete"];
    }));

    EXPECT_TRUE(writingToolsAvailable(lateFrame.get()));
}

static WebViewWithFocusedCrossOriginIframe writingToolsWebViewWithEditableCrossOriginIframe(const HTTPServer& server, WKWebViewConfiguration *configuration = nil)
{
    auto [webView, navigationDelegate, childFrame] = webViewWithFocusedCrossOriginIframe(server, configuration ?: configurationWithInternals(server).get());

    EXPECT_TRUE(Util::waitFor([&] {
        return [[webView objectByEvaluatingJavaScript:@"document.body ? document.body.textContent : ''" inFrame:childFrame.get()] isEqualToString:@"AAAA BBBB CCCC"];
    }));

    [webView objectByEvaluatingJavaScript:@"document.body.focus(); getSelection().setBaseAndExtent(document.body.firstChild, 0, document.body.firstChild, document.body.firstChild.length)" inFrame:childFrame.get()];
    [webView waitForNextPresentationUpdate];

    return { WTF::move(webView), WTF::move(navigationDelegate), WTF::move(childFrame) };
}

static id<WTWritingToolsDelegate> writingToolsDelegateForWebView(TestWKWebView *webView)
{
#if PLATFORM(IOS_FAMILY)
    return (id<WTWritingToolsDelegate>)[webView textInputContentView];
#else
    return (id<WTWritingToolsDelegate>)webView;
#endif
}

TEST(SiteIsolation, ProofreadingSessionInCrossOriginIframe)
{
    HTTPServer server({
        { "/mainframe"_s, { "<iframe id='iframe' src='https://webkit.org/iframe'></iframe>"_s } },
        { "/iframe"_s, { "<body contenteditable>AAAA BBBB CCCC</body>"_s } }
    }, HTTPServer::Protocol::HttpsProxy);

    auto [webView, navigationDelegate, childFrame] = writingToolsWebViewWithEditableCrossOriginIframe(server);
    auto writingToolsDelegate = writingToolsDelegateForWebView(webView.get());

    auto bodyText = [&] {
        return [webView stringByEvaluatingJavaScript:@"document.body.textContent" inFrame:childFrame.get()];
    };
    auto hasSuggestionMarker = [&] {
        return [[webView objectByEvaluatingJavaScript:@"(() => { getSelection().setBaseAndExtent(document.body.firstChild, 0, document.body.firstChild, 0); return internals.hasWritingToolsTextSuggestionMarker(0, 4); })()" inFrame:childFrame.get()] boolValue];
    };

    RetainPtr session = adoptNS([[WTSession alloc] initWithType:WTSessionTypeProofreading textViewDelegate:nil]);

    __block RetainPtr<WTContext> context;
    __block bool didReceiveContexts = false;
    [writingToolsDelegate willBeginWritingToolsSession:session.get() requestContexts:^(NSArray<WTContext *> *contexts) {
        context = contexts.firstObject;
        didReceiveContexts = true;
    }];
    ASSERT_TRUE(Util::runFor(&didReceiveContexts, 5_s));

    ASSERT_NOT_NULL(context.get());
    EXPECT_WK_STREQ(@"AAAA BBBB CCCC", [context attributedText].string);

    [writingToolsDelegate didBeginWritingToolsSession:session.get() contexts:@[ context.get() ]];

    RetainPtr firstSuggestion = adoptNS([[WTTextSuggestion alloc] initWithOriginalRange:NSMakeRange(0, 4) replacement:@"ZZZZ"]);
    RetainPtr secondSuggestion = adoptNS([[WTTextSuggestion alloc] initWithOriginalRange:NSMakeRange(10, 4) replacement:@"YYYY"]);
    [writingToolsDelegate proofreadingSession:session.get() didReceiveSuggestions:@[ firstSuggestion.get(), secondSuggestion.get() ] processedRange:NSMakeRange(0, 14) inContext:context.get() finished:YES];
    EXPECT_TRUE(Util::waitFor([&] {
        return [bodyText() isEqualToString:@"ZZZZ BBBB YYYY"];
    }));

    [writingToolsDelegate writingToolsSession:session.get() didReceiveAction:WTActionShowOriginal];
    EXPECT_TRUE(Util::waitFor([&] {
        return [bodyText() isEqualToString:@"AAAA BBBB CCCC"];
    }));

    [writingToolsDelegate writingToolsSession:session.get() didReceiveAction:WTActionShowRewritten];
    EXPECT_TRUE(Util::waitFor([&] {
        return [bodyText() isEqualToString:@"ZZZZ BBBB YYYY"];
    }));

    [writingToolsDelegate proofreadingSession:session.get() didUpdateState:WTTextSuggestionStateRejected forSuggestionWithUUID:[secondSuggestion uuid] inContext:context.get()];
    EXPECT_TRUE(Util::waitFor([&] {
        return [bodyText() isEqualToString:@"ZZZZ BBBB CCCC"];
    }));
    EXPECT_TRUE(hasSuggestionMarker());

    [writingToolsDelegate didEndWritingToolsSession:session.get() accepted:YES];
    EXPECT_TRUE(Util::waitFor([&] {
        return !hasSuggestionMarker();
    }));
    EXPECT_WK_STREQ(@"ZZZZ BBBB CCCC", bodyText());
}

TEST(SiteIsolation, CompositionSessionInCrossOriginIframe)
{
    HTTPServer server({
        { "/mainframe"_s, { "<iframe id='iframe' src='https://webkit.org/iframe'></iframe>"_s } },
        { "/iframe"_s, { "<body contenteditable>AAAA BBBB CCCC</body>"_s } }
    }, HTTPServer::Protocol::HttpsProxy);

    auto [webView, navigationDelegate, childFrame] = writingToolsWebViewWithEditableCrossOriginIframe(server);
    auto writingToolsDelegate = writingToolsDelegateForWebView(webView.get());

    auto bodyText = [&] {
        return [webView stringByEvaluatingJavaScript:@"document.body.textContent" inFrame:childFrame.get()];
    };

    RetainPtr session = adoptNS([[WTSession alloc] initWithType:WTSessionTypeComposition textViewDelegate:nil]);

    __block RetainPtr<WTContext> context;
    __block bool didReceiveContexts = false;
    [writingToolsDelegate willBeginWritingToolsSession:session.get() requestContexts:^(NSArray<WTContext *> *contexts) {
        context = contexts.firstObject;
        didReceiveContexts = true;
    }];
    ASSERT_TRUE(Util::runFor(&didReceiveContexts, 5_s));

    ASSERT_NOT_NULL(context.get());
    EXPECT_WK_STREQ(@"AAAA BBBB CCCC", [context attributedText].string);

    [writingToolsDelegate didBeginWritingToolsSession:session.get() contexts:@[ context.get() ]];

    RetainPtr rewrittenText = adoptNS([[NSAttributedString alloc] initWithString:@"ZZZZ BBBB YYYY"]);
    [writingToolsDelegate compositionSession:session.get() didReceiveText:rewrittenText.get() replacementRange:NSMakeRange(0, 14) inContext:context.get() finished:NO];
    EXPECT_TRUE(Util::waitFor([&] {
        return [bodyText() isEqualToString:@"ZZZZ BBBB YYYY"];
    }));

    [writingToolsDelegate compositionSession:session.get() didReceiveText:rewrittenText.get() replacementRange:NSMakeRange(0, 14) inContext:context.get() finished:YES];
    [webView waitForNextPresentationUpdate];

    [writingToolsDelegate didEndWritingToolsSession:session.get() accepted:YES];
    [webView waitForNextPresentationUpdate];
    EXPECT_WK_STREQ(@"ZZZZ BBBB YYYY", bodyText());
}

TEST(SiteIsolation, ProofreadingReviewSessionInCrossOriginIframe)
{
    HTTPServer server({
        { "/mainframe"_s, { "<iframe id='iframe' src='https://webkit.org/iframe'></iframe>"_s } },
        { "/iframe"_s, { "<body contenteditable>AAAA BBBB CCCC</body>"_s } }
    }, HTTPServer::Protocol::HttpsProxy);

    auto [webView, navigationDelegate, childFrame] = writingToolsWebViewWithEditableCrossOriginIframe(server);
    auto writingToolsDelegate = writingToolsDelegateForWebView(webView.get());

    auto bodyText = [&] {
        return [webView stringByEvaluatingJavaScript:@"document.body.textContent" inFrame:childFrame.get()];
    };

    RetainPtr session = adoptNS([[WTSession alloc] initWithType:WTSessionTypeProofreading textViewDelegate:nil]);

    __block RetainPtr<WTContext> context;
    __block bool didReceiveContexts = false;
    [(id)writingToolsDelegate willBeginWritingToolsSession:session.get() forProofreadingReview:YES requestContexts:^(NSArray<WTContext *> *contexts) {
        context = contexts.firstObject;
        didReceiveContexts = true;
    }];
    ASSERT_TRUE(Util::runFor(&didReceiveContexts, 5_s));

    ASSERT_NOT_NULL(context.get());
    EXPECT_WK_STREQ(@"AAAA BBBB CCCC", [context attributedText].string);

    [writingToolsDelegate didBeginWritingToolsSession:session.get() contexts:@[ context.get() ]];

    RetainPtr suggestion = adoptNS([[WTTextSuggestion alloc] initWithOriginalRange:NSMakeRange(0, 4) replacement:@"ZZZZ"]);
    [writingToolsDelegate proofreadingSession:session.get() didReceiveSuggestions:@[ suggestion.get() ] processedRange:NSMakeRange(0, 14) inContext:context.get() finished:YES];

    // In review mode, suggestions do not modify the text until accepted.
    [webView waitForNextPresentationUpdate];
    EXPECT_WK_STREQ(@"AAAA BBBB CCCC", bodyText());

    [writingToolsDelegate proofreadingSession:session.get() didUpdateState:WTTextSuggestionStateAccepted forSuggestionWithUUID:[suggestion uuid] inContext:context.get()];
    EXPECT_TRUE(Util::waitFor([&] {
        return [bodyText() isEqualToString:@"ZZZZ BBBB CCCC"];
    }));

    // Ending a review session routes through willEndWritingToolsSession before didEndWritingToolsSession.
    [writingToolsDelegate didEndWritingToolsSession:session.get() accepted:YES];
    [webView waitForNextPresentationUpdate];
    EXPECT_WK_STREQ(@"ZZZZ BBBB CCCC", bodyText());
}

TEST(SiteIsolation, ProofreadingReviewSessionInCrossOriginIframeAfterFocusMovesToMainFrame)
{
    HTTPServer server({
        { "/mainframe"_s, { "<body><input id='input'><iframe id='iframe' src='https://webkit.org/iframe'></iframe></body>"_s } },
        { "/iframe"_s, { "<body contenteditable>AAAA BBBB CCCC</body>"_s } }
    }, HTTPServer::Protocol::HttpsProxy);

    auto [webView, navigationDelegate, childFrame] = writingToolsWebViewWithEditableCrossOriginIframe(server);
    auto writingToolsDelegate = writingToolsDelegateForWebView(webView.get());

    auto bodyText = [&] {
        return [webView stringByEvaluatingJavaScript:@"document.body.textContent" inFrame:childFrame.get()];
    };
    auto hasSuggestionMarker = [&] {
        return [[webView objectByEvaluatingJavaScript:@"(() => { getSelection().setBaseAndExtent(document.body.firstChild, 0, document.body.firstChild, 0); return internals.hasWritingToolsTextSuggestionMarker(0, 4); })()" inFrame:childFrame.get()] boolValue];
    };

    RetainPtr session = adoptNS([[WTSession alloc] initWithType:WTSessionTypeProofreading textViewDelegate:nil]);

    __block RetainPtr<WTContext> context;
    __block bool didReceiveContexts = false;
    [(id)writingToolsDelegate willBeginWritingToolsSession:session.get() forProofreadingReview:YES requestContexts:^(NSArray<WTContext *> *contexts) {
        context = contexts.firstObject;
        didReceiveContexts = true;
    }];
    ASSERT_TRUE(Util::runFor(&didReceiveContexts, 5_s));

    ASSERT_NOT_NULL(context.get());
    EXPECT_WK_STREQ(@"AAAA BBBB CCCC", [context attributedText].string);

    [writingToolsDelegate didBeginWritingToolsSession:session.get() contexts:@[ context.get() ]];

    RetainPtr suggestion = adoptNS([[WTTextSuggestion alloc] initWithOriginalRange:NSMakeRange(0, 4) replacement:@"ZZZZ"]);
    [writingToolsDelegate proofreadingSession:session.get() didReceiveSuggestions:@[ suggestion.get() ] processedRange:NSMakeRange(0, 14) inContext:context.get() finished:YES];
    EXPECT_TRUE(Util::waitFor([&] {
        return hasSuggestionMarker();
    }));

    [webView objectByEvaluatingJavaScript:@"document.getElementById('input').focus()"];
    EXPECT_TRUE(Util::waitFor([&] {
        return ![[webView firstChildFrame] _isFocused];
    }));

    [writingToolsDelegate proofreadingSession:session.get() didUpdateState:WTTextSuggestionStateAccepted forSuggestionWithUUID:[suggestion uuid] inContext:context.get()];
    EXPECT_TRUE(Util::waitFor([&] {
        return [bodyText() isEqualToString:@"ZZZZ BBBB CCCC"];
    }));

    EXPECT_FALSE([[webView firstChildFrame] _isFocused]);
    [writingToolsDelegate didEndWritingToolsSession:session.get() accepted:YES];
    EXPECT_TRUE(Util::waitFor([&] {
        return !hasSuggestionMarker();
    }));
    EXPECT_WK_STREQ(@"ZZZZ BBBB CCCC", bodyText());
}

TEST(SiteIsolation, ProofreadingSessionInCrossOriginIframeEndsSafelyAfterIframeSwapsProcess)
{
    HTTPServer server({
        { "/mainframe"_s, { "<iframe id='iframe' src='https://webkit.org/iframe'></iframe>"_s } },
        { "/iframe"_s, { "<body contenteditable>AAAA BBBB CCCC</body>"_s } },
        { "/iframe2"_s, { "<body contenteditable>DDDD EEEE FFFF</body>"_s } }
    }, HTTPServer::Protocol::HttpsProxy);

    // Disable the shared process so that navigating the iframe from webkit.org to apple.com swaps it into a new process.
    RetainPtr configuration = configurationWithInternals(server);
    setFeatureEnabled(configuration.get(), @"SiteIsolationSharedProcessEnabled", false);
    auto [webView, navigationDelegate, childFrame] = writingToolsWebViewWithEditableCrossOriginIframe(server, configuration.get());
    auto writingToolsDelegate = writingToolsDelegateForWebView(webView.get());

    RetainPtr session = adoptNS([[WTSession alloc] initWithType:WTSessionTypeProofreading textViewDelegate:nil]);

    __block RetainPtr<WTContext> context;
    __block bool didReceiveContexts = false;
    [(id)writingToolsDelegate willBeginWritingToolsSession:session.get() forProofreadingReview:NO requestContexts:^(NSArray<WTContext *> *contexts) {
        context = contexts.firstObject;
        didReceiveContexts = true;
    }];
    ASSERT_TRUE(Util::runFor(&didReceiveContexts, 5_s));
    ASSERT_NOT_NULL(context.get());
    [writingToolsDelegate didBeginWritingToolsSession:session.get() contexts:@[ context.get() ]];

    [webView objectByEvaluatingJavaScript:@"document.getElementById('iframe').src = 'https://apple.com/iframe2'"];
    EXPECT_TRUE(Util::waitFor([&] {
        return [[webView objectByEvaluatingJavaScript:@"document.body ? document.body.textContent : ''" inFrame:[webView firstChildFrame]] isEqualToString:@"DDDD EEEE FFFF"];
    }));
    EXPECT_NE([childFrame _processIdentifier], [[webView firstChildFrame] _processIdentifier]);

    [writingToolsDelegate didEndWritingToolsSession:session.get() accepted:YES];
    EXPECT_TRUE(Util::waitFor([&] {
        return ![webView isWritingToolsActive];
    }));

    EXPECT_WK_STREQ(@"DDDD EEEE FFFF", [webView stringByEvaluatingJavaScript:@"document.body.textContent" inFrame:[webView firstChildFrame]]);
}

TEST(SiteIsolation, WritingToolsTextEffectsInCrossOriginIframe)
{
    HTTPServer server({
        { "/mainframe"_s, { "<body style='margin: 0'><iframe id='iframe' style='position: absolute; left: 100px; top: 150px; border: none' src='https://webkit.org/iframe'></iframe></body>"_s } },
        { "/iframe"_s, { "<body contenteditable style='margin: 0'>AAAA BBBB CCCC</body>"_s } }
    }, HTTPServer::Protocol::HttpsProxy);

    auto [webView, navigationDelegate, childFrame] = writingToolsWebViewWithEditableCrossOriginIframe(server);
    auto writingToolsDelegate = writingToolsDelegateForWebView(webView.get());

    auto bodyText = [&] {
        return [webView stringByEvaluatingJavaScript:@"document.body.textContent" inFrame:childFrame.get()];
    };

    RetainPtr session = adoptNS([[WTSession alloc] initWithType:WTSessionTypeProofreading textViewDelegate:nil]);

    __block RetainPtr<WTContext> context;
    __block bool didReceiveContexts = false;
    [writingToolsDelegate willBeginWritingToolsSession:session.get() requestContexts:^(NSArray<WTContext *> *contexts) {
        context = contexts.firstObject;
        didReceiveContexts = true;
    }];
    ASSERT_TRUE(Util::runFor(&didReceiveContexts, 5_s));

    ASSERT_NOT_NULL(context.get());
    EXPECT_WK_STREQ(@"AAAA BBBB CCCC", [context attributedText].string);

    [writingToolsDelegate didBeginWritingToolsSession:session.get() contexts:@[ context.get() ]];

    RetainPtr firstSuggestion = adoptNS([[WTTextSuggestion alloc] initWithOriginalRange:NSMakeRange(0, 4) replacement:@"ZZZZ"]);
    RetainPtr secondSuggestion = adoptNS([[WTTextSuggestion alloc] initWithOriginalRange:NSMakeRange(10, 4) replacement:@"YYYY"]);
    [writingToolsDelegate proofreadingSession:session.get() didReceiveSuggestions:@[ firstSuggestion.get(), secondSuggestion.get() ] processedRange:NSMakeRange(0, 14) inContext:context.get() finished:YES];
    EXPECT_TRUE(Util::waitFor([&] {
        return [bodyText() isEqualToString:@"ZZZZ BBBB YYYY"];
    }));
    [webView waitForNextPresentationUpdate];

    auto coordinatorDelegate = (id<WKIntelligenceTextEffectCoordinatorDelegate>)webView.get();
    id<WKIntelligenceTextEffectCoordinating> coordinator = nil;

    __block RetainPtr<NSArray<NSValue *>> rects;
    __block bool gotRects = false;
    [coordinatorDelegate intelligenceTextEffectCoordinator:coordinator rectsForProofreadingSuggestionsInRange:NSMakeRange(0, 14) completion:^(NSArray<NSValue *> *values) {
        rects = values;
        gotRects = true;
    }];
    ASSERT_TRUE(Util::runFor(&gotRects, 5_s));
    ASSERT_EQ([rects count], 2UL);

    RetainPtr<NSArray<NSNumber *>> iframeOrigin = [webView objectByEvaluatingJavaScript:@"(() => { const r = document.getElementById('iframe').getBoundingClientRect(); return [r.left, r.top]; })()"];
    auto iframeOffsetX = [[iframeOrigin objectAtIndex:0] doubleValue];
    auto iframeOffsetY = [[iframeOrigin objectAtIndex:1] doubleValue];
    EXPECT_EQ(iframeOffsetX, 100);
    EXPECT_EQ(iframeOffsetY, 150);

    auto expectRectMatchesTextInIframe = [&](NSValue *value, unsigned start, unsigned length) {
#if PLATFORM(MAC)
        auto actualRect = value.rectValue;
#else
        auto actualRect = value.CGRectValue;
#endif
        NSString *script = [NSString stringWithFormat:@"(() => {"
            "const walker = document.createTreeWalker(document.body, NodeFilter.SHOW_TEXT);"
            "const range = document.createRange();"
            "let offset = 0;"
            "for (let node = walker.nextNode(); node; node = walker.nextNode()) {"
            "    const nodeEnd = offset + node.length;"
            "    if (offset <= %u && %u <= nodeEnd) range.setStart(node, %u - offset);"
            "    if (offset <= %u && %u <= nodeEnd) { range.setEnd(node, %u - offset); break; }"
            "    offset = nodeEnd;"
            "}"
            "const r = range.getBoundingClientRect();"
            "return [r.left, r.top, r.width, r.height];"
            "})()", start, start, start, start + length, start + length, start + length];
        RetainPtr<NSArray<NSNumber *>> rectInIframe = [webView objectByEvaluatingJavaScript:script inFrame:childFrame.get()];
        EXPECT_NEAR(actualRect.origin.x, [[rectInIframe objectAtIndex:0] doubleValue] + iframeOffsetX, 1);
        EXPECT_NEAR(actualRect.origin.y, [[rectInIframe objectAtIndex:1] doubleValue] + iframeOffsetY, 1);
        EXPECT_NEAR(actualRect.size.width, [[rectInIframe objectAtIndex:2] doubleValue], 1);
        EXPECT_NEAR(actualRect.size.height, [[rectInIframe objectAtIndex:3] doubleValue], 1);
    };
    expectRectMatchesTextInIframe([rects objectAtIndex:0], 0, 4);
    expectRectMatchesTextInIframe([rects objectAtIndex:1], 10, 4);

    RetainPtr identifier = [NSUUID UUID];
    __block bool visibilityUpdated = false;
    [coordinatorDelegate intelligenceTextEffectCoordinator:coordinator updateTextVisibilityForRange:NSMakeRange(0, 14) visible:NO identifier:identifier.get() completion:^{
        visibilityUpdated = true;
    }];
    ASSERT_TRUE(Util::runFor(&visibilityUpdated, 5_s));
    EXPECT_TRUE([[webView objectByEvaluatingJavaScript:@"(() => { getSelection().setBaseAndExtent(document.body.firstChild, 0, document.body.firstChild, 0); return internals.hasTransparentContentMarker(0, 14); })()" inFrame:childFrame.get()] boolValue]);

    visibilityUpdated = false;
    [coordinatorDelegate intelligenceTextEffectCoordinator:coordinator updateTextVisibilityForRange:NSMakeRange(0, 14) visible:YES identifier:identifier.get() completion:^{
        visibilityUpdated = true;
    }];
    ASSERT_TRUE(Util::runFor(&visibilityUpdated, 5_s));
    EXPECT_FALSE([[webView objectByEvaluatingJavaScript:@"(() => { getSelection().setBaseAndExtent(document.body.firstChild, 0, document.body.firstChild, 0); return internals.hasTransparentContentMarker(0, 14); })()" inFrame:childFrame.get()] boolValue]);

#if PLATFORM(MAC)
    __block RetainPtr<NSArray<_WKTextPreview *>> previews;
    __block bool gotPreviews = false;
    [coordinatorDelegate intelligenceTextEffectCoordinator:coordinator textPreviewsForRange:NSMakeRange(0, 14) completion:^(NSArray<_WKTextPreview *> *result) {
        previews = result;
        gotPreviews = true;
    }];
    ASSERT_TRUE(Util::runFor(&gotPreviews, 5_s));
    EXPECT_EQ([previews count], 1UL);
#endif

    __block bool decorated = false;
    [coordinatorDelegate intelligenceTextEffectCoordinator:coordinator decorateReplacementsForRange:NSMakeRange(0, 14) completion:^{
        decorated = true;
    }];
    ASSERT_TRUE(Util::runFor(&decorated, 5_s));
    EXPECT_TRUE([[webView objectByEvaluatingJavaScript:@"(() => { getSelection().setBaseAndExtent(document.body.firstChild, 0, document.body.firstChild, 0); return internals.hasWritingToolsTextSuggestionMarker(0, 4); })()" inFrame:childFrame.get()] boolValue]);

    __block bool selectionSet = false;
    [coordinatorDelegate intelligenceTextEffectCoordinator:coordinator setSelectionForRange:NSMakeRange(5, 4) completion:^{
        selectionSet = true;
    }];
    ASSERT_TRUE(Util::runFor(&selectionSet, 5_s));
    EXPECT_WK_STREQ(@"BBBB", [webView stringByEvaluatingJavaScript:@"getSelection().toString()" inFrame:childFrame.get()]);

    [writingToolsDelegate didEndWritingToolsSession:session.get() accepted:YES];
}

TEST(SiteIsolation, TextAnimationTransparencyMarkersInCrossOriginIframe)
{
    HTTPServer server({
        { "/mainframe"_s, { "<iframe id='iframe' src='https://webkit.org/iframe'></iframe>"_s } },
        { "/iframe"_s, { "<body contenteditable>AAAA BBBB CCCC</body>"_s } }
    }, HTTPServer::Protocol::HttpsProxy);

    auto [webView, navigationDelegate, childFrame] = writingToolsWebViewWithEditableCrossOriginIframe(server);
    auto writingToolsDelegate = writingToolsDelegateForWebView(webView.get());

    auto transparentMarkerCount = [&] {
        return [[webView objectByEvaluatingJavaScript:@"internals.markerCountForNode(document.body.childNodes[0], 'transparentcontent')" inFrame:childFrame.get()] unsignedIntegerValue];
    };

    RetainPtr session = adoptNS([[WTSession alloc] initWithType:WTSessionTypeComposition textViewDelegate:nil]);

    __block RetainPtr<WTContext> context;
    __block bool didReceiveContexts = false;
    [writingToolsDelegate willBeginWritingToolsSession:session.get() requestContexts:^(NSArray<WTContext *> *contexts) {
        context = contexts.firstObject;
        didReceiveContexts = true;
    }];
    ASSERT_TRUE(Util::runFor(&didReceiveContexts, 5_s));

    ASSERT_NOT_NULL(context.get());
    EXPECT_WK_STREQ(@"AAAA BBBB CCCC", [context attributedText].string);

    [writingToolsDelegate didBeginWritingToolsSession:session.get() contexts:@[ context.get() ]];

    [writingToolsDelegate writingToolsSession:session.get() didReceiveAction:WTActionCompositionRestart];
    EXPECT_TRUE(Util::waitFor([&] {
        return transparentMarkerCount() == 1U;
    }));

    RetainPtr rewrittenText = adoptNS([[NSAttributedString alloc] initWithString:@"ZZZZ BBBB YYYY"]);
    [writingToolsDelegate compositionSession:session.get() didReceiveText:rewrittenText.get() replacementRange:NSMakeRange(0, 14) inContext:context.get() finished:NO];
    [writingToolsDelegate compositionSession:session.get() didReceiveText:rewrittenText.get() replacementRange:NSMakeRange(0, 14) inContext:context.get() finished:YES];

    [writingToolsDelegate didEndWritingToolsSession:session.get() accepted:YES];
    EXPECT_TRUE(Util::waitFor([&] {
        return transparentMarkerCount() == 0U;
    }));
}

TEST(SiteIsolation, TextAnimationPartialReplacementInCrossOriginIframeAfterFocusMovesToMainFrame)
{
    HTTPServer server({
        { "/mainframe"_s, { "<body><input id='input'><iframe id='iframe' src='https://webkit.org/iframe'></iframe></body>"_s } },
        { "/iframe"_s, { "<body contenteditable>AAAA BBBB CCCC</body>"_s } }
    }, HTTPServer::Protocol::HttpsProxy);

    auto [webView, navigationDelegate, childFrame] = writingToolsWebViewWithEditableCrossOriginIframe(server);
    auto writingToolsDelegate = writingToolsDelegateForWebView(webView.get());

    // FIXME: Partial replacements can leave a non-breaking space at the boundary of the replaced range. This is a
    // pre-existing bug that also happens without site isolation enabled (the WritingTools tests work around it with
    // contentsAsStringWithoutNBSP, which only reads the main frame); remove this normalization once it's fixed.
    auto bodyText = [&] {
        return [webView stringByEvaluatingJavaScript:@"document.body.textContent.replaceAll('\\u00A0', ' ')" inFrame:childFrame.get()];
    };
    auto transparentMarkerCount = [&] {
        return [[webView objectByEvaluatingJavaScript:@"(() => { let count = 0; for (const node of document.body.childNodes) count += internals.markerCountForNode(node, 'transparentcontent'); return count; })()" inFrame:childFrame.get()] unsignedIntegerValue];
    };

    RetainPtr session = adoptNS([[WTSession alloc] initWithType:WTSessionTypeComposition textViewDelegate:nil]);

    __block RetainPtr<WTContext> context;
    __block bool didReceiveContexts = false;
    [writingToolsDelegate willBeginWritingToolsSession:session.get() requestContexts:^(NSArray<WTContext *> *contexts) {
        context = contexts.firstObject;
        didReceiveContexts = true;
    }];
    ASSERT_TRUE(Util::runFor(&didReceiveContexts, 5_s));

    ASSERT_NOT_NULL(context.get());
    EXPECT_WK_STREQ(@"AAAA BBBB CCCC", [context attributedText].string);

    [writingToolsDelegate didBeginWritingToolsSession:session.get() contexts:@[ context.get() ]];

    [writingToolsDelegate writingToolsSession:session.get() didReceiveAction:WTActionCompositionRestart];
    EXPECT_TRUE(Util::waitFor([&] {
        return transparentMarkerCount() > 0U;
    }));

    RetainPtr partialText = adoptNS([[NSAttributedString alloc] initWithString:@"ZZZZ BBBB"]);
    [writingToolsDelegate compositionSession:session.get() didReceiveText:partialText.get() replacementRange:NSMakeRange(0, 9) inContext:context.get() finished:NO];
    EXPECT_TRUE(Util::waitFor([&] {
        return [bodyText() isEqualToString:@"ZZZZ BBBB CCCC"];
    }));

    [webView objectByEvaluatingJavaScript:@"document.getElementById('input').focus()"];
    EXPECT_TRUE(Util::waitFor([&] {
        return ![[webView firstChildFrame] _isFocused];
    }));

    RetainPtr finalText = adoptNS([[NSAttributedString alloc] initWithString:@"ZZZZ BBBB YYYY"]);
    [writingToolsDelegate compositionSession:session.get() didReceiveText:finalText.get() replacementRange:NSMakeRange(0, 14) inContext:context.get() finished:NO];
    [writingToolsDelegate compositionSession:session.get() didReceiveText:finalText.get() replacementRange:NSMakeRange(0, 14) inContext:context.get() finished:YES];

    [writingToolsDelegate didEndWritingToolsSession:session.get() accepted:YES];

    EXPECT_TRUE(Util::waitFor([&] {
        return transparentMarkerCount() == 0U;
    }));
    EXPECT_WK_STREQ(@"ZZZZ BBBB YYYY", bodyText());
    EXPECT_FALSE([[webView firstChildFrame] _isFocused]);
}

#endif // ENABLE(WRITING_TOOLS)

TEST(SiteIsolation, HitTestResultAPI)
{
    HTTPServer server({
        { "/example"_s, { "<meta name='viewport' content='width=device-width,initial-scale=1'>"
            "<body style='margin: 0'>"
            "<a id=mainframelink href='/destination' title='Main frame title' style='display: block; width: 200px; height: 100px'>Main frame <b>link</b></a>"
            "<a id=untitledlink href='/untitled' style='display: block; width: 200px; height: 50px'>Untitled link</a>"
            "<a id=emptylink href='/empty' title='' style='display: block; width: 200px; height: 50px'></a>"
            "<iframe style='position: absolute; left: 0; top: 200px; width: 300px; height: 150px; border: none' src='https://webkit.org/iframe'></iframe>"
            "</body>"_s } },
        { "/iframe"_s, { "<body style='margin: 0'>"
            "<a id=iframelink href='/iframedestination' title='Iframe title' style='display: block; width: 200px; height: 100px'>Iframe link</a>"
            "</body>"_s } },
    }, HTTPServer::Protocol::HttpsProxy);

    auto hitTest = [](WKWebView *webView, CGPoint point, WKContentWorld *world = WKContentWorld.pageWorld) -> RetainPtr<WKHitTestResult> {
        __block bool done { false };
        __block RetainPtr<WKHitTestResult> result;
        [webView hitTestAtPoint:point inCoordinateSpaceOfFrame:nil inContentWorld:world completionHandler:^(WKHitTestResult *hitTestResult, NSError *error) {
            EXPECT_NE(!hitTestResult, !error);
            result = hitTestResult;
            done = true;
        }];
        Util::run(&done);
        return result;
    };

    auto idOfHitElement = [](TestWKWebView *webView, WKHitTestResult *result, WKContentWorld *world = WKContentWorld.pageWorld) -> NSString * {
        RetainPtr handle = [result domNodeHandle];
        if (!handle)
            return @"(no handle)";
        return [webView objectByCallingAsyncFunction:@"return (n.nodeType == Node.ELEMENT_NODE ? n : n.parentElement).id" withArguments:@{ @"n" : handle.get() } inFrame:[handle sourceFrame] inContentWorld:world];
    };

    auto runTest = [&](bool withSiteIsolation) {
        RetainPtr configuration = server.httpsProxyConfiguration();
        if (withSiteIsolation)
            enableSiteIsolation(configuration.get());

        RetainPtr webView = adoptNS([[TestWKWebView alloc] initWithFrame:CGRectMake(0, 0, 400, 400) configuration:configuration.get()]);
        [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/example"]]];
        [webView _test_waitForDidFinishNavigationWhileIgnoringSSLErrors];

        auto mainFrameLinkResult = hitTest(webView.get(), CGPointMake(50, 50));
        EXPECT_NOT_NULL(mainFrameLinkResult.get());
        EXPECT_WK_STREQ([mainFrameLinkResult absoluteLinkURL].absoluteString, "https://example.com/destination");
        EXPECT_WK_STREQ([mainFrameLinkResult linkTitle], "Main frame title");
        EXPECT_WK_STREQ([mainFrameLinkResult linkLabel], "Main frame link");
        EXPECT_EQ([mainFrameLinkResult domNodeHandle].contentWorld, WKContentWorld.pageWorld);
        EXPECT_TRUE([mainFrameLinkResult domNodeHandle].sourceFrame.isMainFrame);
        EXPECT_WK_STREQ(idOfHitElement(webView.get(), mainFrameLinkResult.get()), "mainframelink");

        auto mainFrameNonLinkResult = hitTest(webView.get(), CGPointMake(350, 50));
        EXPECT_NOT_NULL(mainFrameNonLinkResult.get());
        EXPECT_NULL([mainFrameNonLinkResult absoluteLinkURL]);
        EXPECT_NULL([mainFrameNonLinkResult linkTitle]);
        EXPECT_NULL([mainFrameNonLinkResult linkLabel]);
        EXPECT_NOT_NULL([mainFrameNonLinkResult domNodeHandle]);

        // A link without a title attribute has a nil title.
        auto untitledLinkResult = hitTest(webView.get(), CGPointMake(50, 125));
        EXPECT_WK_STREQ([untitledLinkResult absoluteLinkURL].absoluteString, "https://example.com/untitled");
        EXPECT_NULL([untitledLinkResult linkTitle]);
        EXPECT_WK_STREQ([untitledLinkResult linkLabel], "Untitled link");

        // A link with an empty title attribute and no text content has an empty title and label.
        auto emptyLinkResult = hitTest(webView.get(), CGPointMake(50, 175));
        EXPECT_WK_STREQ([emptyLinkResult absoluteLinkURL].absoluteString, "https://example.com/empty");
        EXPECT_NOT_NULL([emptyLinkResult linkTitle]);
        EXPECT_WK_STREQ([emptyLinkResult linkTitle], "");
        EXPECT_NOT_NULL([emptyLinkResult linkLabel]);
        EXPECT_WK_STREQ([emptyLinkResult linkLabel], "");

        // The hit test continues into the iframe, even when it is cross-origin.
        RetainPtr<WKHitTestResult> iframeLinkResult;
        EXPECT_TRUE(Util::waitFor([&] {
            iframeLinkResult = hitTest(webView.get(), CGPointMake(50, 250));
            return [[iframeLinkResult absoluteLinkURL].absoluteString isEqualToString:@"https://webkit.org/iframedestination"];
        }));
        EXPECT_WK_STREQ([iframeLinkResult linkTitle], "Iframe title");
        EXPECT_WK_STREQ([iframeLinkResult linkLabel], "Iframe link");
        EXPECT_FALSE([iframeLinkResult domNodeHandle].sourceFrame.isMainFrame);
        EXPECT_WK_STREQ([iframeLinkResult domNodeHandle].sourceFrame.securityOrigin.host, "webkit.org");
        EXPECT_WK_STREQ(idOfHitElement(webView.get(), iframeLinkResult.get()), "iframelink");

        // The handle can only be used in the content world that was hit tested in.
        RetainPtr<WKContentWorld> world = [WKContentWorld worldWithName:@"HitTestResultAPI"];
        auto worldResult = hitTest(webView.get(), CGPointMake(50, 50), world.get());
        EXPECT_EQ([worldResult domNodeHandle].contentWorld, world.get());
        EXPECT_WK_STREQ([worldResult absoluteLinkURL].absoluteString, "https://example.com/destination");
        EXPECT_WK_STREQ(idOfHitElement(webView.get(), worldResult.get(), world.get()), "mainframelink");

        // A nil content world means the page world.
        auto nilWorldResult = hitTest(webView.get(), CGPointMake(50, 50), nil);
        EXPECT_EQ([nilWorldResult domNodeHandle].contentWorld, WKContentWorld.pageWorld);
        EXPECT_WK_STREQ([nilWorldResult absoluteLinkURL].absoluteString, "https://example.com/destination");
        EXPECT_WK_STREQ(idOfHitElement(webView.get(), nilWorldResult.get()), "mainframelink");
    };
    runTest(true);
    runTest(false);
}

static NSArray<_WKTargetedElementInfo *> *synchronouslyRequestTargetedElementInfo(WKWebView *webView, _WKTargetedElementRequest *request)
{
    __block RetainPtr<NSArray<_WKTargetedElementInfo *>> result;
    __block bool done = false;
    [webView _requestTargetedElementInfo:request completionHandler:^(NSArray<_WKTargetedElementInfo *> *elements) {
        result = elements;
        done = true;
    }];
    Util::run(&done);
    return result.autorelease();
}

static NSArray<_WKTargetedElementInfo *> *synchronouslyRequestTargetedElementInfoWithSelectors(WKWebView *webView, NSArray<NSSet<NSString *> *> *selectors)
{
    RetainPtr request = adoptNS([[_WKTargetedElementRequest alloc] initWithSelectors:selectors]);
    return synchronouslyRequestTargetedElementInfo(webView, request.get());
}

static RetainPtr<CGImageRef> synchronouslyTakeSnapshot(_WKTargetedElementInfo *info)
{
    __block RetainPtr<CGImageRef> result;
    __block bool done = false;
    [info takeSnapshotWithCompletionHandler:^(CGImageRef image) {
        result = image;
        done = true;
    }];
    Util::run(&done);
    return result;
}

// Element targeting only reports top-document elements; content inside an iframe is represented by its
// <iframe> element. These check that the <iframe> element behaves the same when its content is in
// another process. The <p> sibling keeps the <iframe> from being rejected as the page's only content.
static void waitForIframeText(TestWKWebView *webView, NSString *text)
{
    EXPECT_TRUE(Util::waitFor([&] {
        RetainPtr childFrame = [webView firstChildFrame];
        return childFrame && [[webView stringByEvaluatingJavaScript:@"document.body.innerText" inFrame:childFrame.get()] containsString:text];
    }));
    [webView waitForNextPresentationUpdate];
}

TEST(SiteIsolation, TextSearchInCrossOriginIframeTargetsIframeElement)
{
    HTTPServer server({
        { "/mainframe"_s, { "<body style='margin: 0'><p style='margin: 0; height: 20px;'>main frame text</p>"
            "<iframe id='frame' style='display: block; width: 300px; height: 200px; border: none;' src='https://webkit.org/iframe'></iframe></body>"_s } },
        { "/iframe"_s, { "<!DOCTYPE html><body style='margin: 0'><p>unique iframe text</p></body>"_s } }
    }, HTTPServer::Protocol::HttpsProxy);
    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegate(server, CGRectMake(0, 0, 800, 600));
    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/mainframe"]]];
    [navigationDelegate waitForDidFinishNavigation];
    waitForIframeText(webView.get(), @"unique iframe text");
    // The text only exists inside the iframe, which is in another process, so the search reports the <iframe> element itself.
    RetainPtr request = adoptNS([[_WKTargetedElementRequest alloc] initWithSearchText:@"unique iframe text"]);
    RetainPtr targetsFromText = synchronouslyRequestTargetedElementInfo(webView.get(), request.get());
    ASSERT_EQ(1UL, [targetsFromText count]);
    RetainPtr iframeTargets = synchronouslyRequestTargetedElementInfoWithSelectors(webView.get(), @[ [NSSet setWithObject:@"#frame"] ]);
    ASSERT_EQ(1UL, [iframeTargets count]);
    EXPECT_TRUE([[targetsFromText firstObject] isSameElement:[iframeTargets firstObject]]);
}

TEST(SiteIsolation, TextSearchInSameSiteIframeNestedInCrossOriginIframeTargetsIframeElement)
{
    HTTPServer server({
        { "/mainframe"_s, { "<body style='margin: 0'><p style='margin: 0; height: 20px;'>main frame text</p>"
            "<iframe id='frame' style='display: block; width: 300px; height: 200px; border: none;' src='https://webkit.org/iframe'></iframe></body>"_s } },
        { "/iframe"_s, { "<!DOCTYPE html><body style='margin: 0'><iframe src='https://example.com/nested'></iframe></body>"_s } },
        { "/nested"_s, { "<!DOCTYPE html><body style='margin: 0'><p>unique nested text</p></body>"_s } }
    }, HTTPServer::Protocol::HttpsProxy);
    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegate(server, CGRectMake(0, 0, 800, 600));
    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/mainframe"]]];
    [navigationDelegate waitForDidFinishNavigation];
    RetainPtr<_WKFrameTreeNode> nestedFrame;
    EXPECT_TRUE(Util::waitFor([&] {
        nestedFrame = [webView mainFrame].childFrames.firstObject.childFrames.firstObject;
        return nestedFrame && [[webView stringByEvaluatingJavaScript:@"document.body.innerText" inFrame:[nestedFrame info]] containsString:@"unique nested text"];
    }));
    [webView waitForNextPresentationUpdate];
    // The nested frame shares the main frame's process, but the main document can't reach it through the
    // cross-site iframe in between.
    RetainPtr mainFrame = [webView mainFrame];
    EXPECT_EQ([nestedFrame info]._processIdentifier, [mainFrame info]._processIdentifier);
    EXPECT_NE([mainFrame childFrames].firstObject.info._processIdentifier, [mainFrame info]._processIdentifier);
    // The text only exists inside the nested frame, so the search reports the outermost <iframe> element.
    RetainPtr request = adoptNS([[_WKTargetedElementRequest alloc] initWithSearchText:@"unique nested text"]);
    RetainPtr targetsFromText = synchronouslyRequestTargetedElementInfo(webView.get(), request.get());
    ASSERT_EQ(1UL, [targetsFromText count]);
    RetainPtr iframeTargets = synchronouslyRequestTargetedElementInfoWithSelectors(webView.get(), @[ [NSSet setWithObject:@"#frame"] ]);
    ASSERT_EQ(1UL, [iframeTargets count]);
    EXPECT_TRUE([[targetsFromText firstObject] isSameElement:[iframeTargets firstObject]]);
}

TEST(SiteIsolation, TakeSnapshotOfCrossOriginIframeElement)
{
    HTTPServer server({
        { "/mainframe"_s, { "<meta name='viewport' content='width=device-width, initial-scale=1'><p>main frame text</p>"
            "<iframe id='frame' style='width: 301px; height: 201px; border: none;' src='https://webkit.org/iframe'></iframe>"_s } },
        { "/iframe"_s, { "<body style='background: rgb(0, 255, 0);'>iframe content</body>"_s } }
    }, HTTPServer::Protocol::HttpsProxy);
    RetainPtr configuration = server.httpsProxyConfiguration();
    setFeatureEnabled(configuration.get(), @"RemoteSnapshottingEnabled", true);
    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegate(configuration, CGRectMake(0, 0, 800, 600));

    [webView _setOverrideDeviceScaleFactor:1.5];
    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/mainframe"]]];
    [navigationDelegate waitForDidFinishNavigation];
    waitForIframeText(webView.get(), @"iframe content");

    RetainPtr targets = synchronouslyRequestTargetedElementInfoWithSelectors(webView.get(), @[ [NSSet setWithObject:@"#frame"] ]);
    ASSERT_EQ(1UL, [targets count]);

    RetainPtr snapshot = synchronouslyTakeSnapshot([targets firstObject]);
    ASSERT_NOT_NULL(snapshot.get());
    EXPECT_EQ(CGImageGetWidth(snapshot.get()), 452U);
    EXPECT_EQ(CGImageGetHeight(snapshot.get()), 302U);
    CGImagePixelReader reader { snapshot.get() };
    EXPECT_EQ(reader.at(reader.width() / 2, reader.height() / 2), WebCore::Color::green);
}

TEST(SiteIsolation, TakeSnapshotOfNodeInCrossOriginIframe)
{
    HTTPServer server({
        { "/mainframe"_s, { mainFrameTextWithCrossOriginIframe } },
        { "/iframe"_s, { "<div id='box' style='width: 100px; height: 100px; background: rgb(255, 0, 0);'></div>"_s } }
    }, HTTPServer::Protocol::HttpsProxy);

    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegate(server, CGRectMake(0, 0, 800, 600));
    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/mainframe"]]];
    [navigationDelegate waitForDidFinishNavigation];
    RetainPtr childFrame = [webView firstChildFrame];
    EXPECT_NE([webView mainFrame].info._processIdentifier, [childFrame _processIdentifier]);

    RetainPtr worldConfiguration = adoptNS([_WKContentWorldConfiguration new]);
    [worldConfiguration setAllowJSHandleCreation:YES];
    RetainPtr world = [WKContentWorld _worldWithConfiguration:worldConfiguration.get()];
    RetainPtr<_WKJSHandle> box;
    EXPECT_TRUE(Util::waitFor([&] {
        box = [webView querySelector:@"#box" frame:childFrame.get() world:world.get()];
        return !!box;
    }));

    __block RetainPtr<CGImageRef> image;
    __block RetainPtr<NSError> snapshotError;
    __block bool done = false;
    [webView _takeSnapshotOfNode:box.get() completionHandler:^(Util::PlatformImage *snapshotImage, NSError *error) {
        if (snapshotImage)
            image = Util::convertToCGImage(snapshotImage);
        snapshotError = error;
        done = true;
    }];
    Util::run(&done);
    EXPECT_NULL(snapshotError.get());
    ASSERT_NOT_NULL(image.get());
    CGImagePixelReader reader { image.get() };
    EXPECT_WK_STREQ("rgb(255, 0, 0)", reader.cssColorAt(reader.width() / 2, reader.height() / 2));
}

static RetainPtr<_WKTargetedElementInfo> targetedElementInfoForIframe(TestWKWebView *webView)
{
    RetainPtr targets = synchronouslyRequestTargetedElementInfoWithSelectors(webView, @[ [NSSet setWithObject:@"#frame"] ]);
    EXPECT_EQ(1UL, [targets count]);
    return [targets firstObject];
}

static RetainPtr<_WKFrameTreeNode> waitForFrameText(TestWKWebView *webView, std::initializer_list<NSUInteger> path, NSString *text)
{
    RetainPtr<_WKFrameTreeNode> frame;
    EXPECT_TRUE(Util::waitFor([&] {
        frame = [webView mainFrame];
        for (NSUInteger index : path) {
            RetainPtr childFrames = [frame childFrames];
            if (index >= [childFrames count])
                return false;
            frame = [childFrames objectAtIndex:index];
        }
        return !![[webView stringByEvaluatingJavaScript:@"document.body.innerText" inFrame:[frame info]] containsString:text];
    }));
    [webView waitForNextPresentationUpdate];
    return frame;
}

static void playVideoAndWaitForAudio(TestWKWebView *webView, _WKFrameTreeNode *frame)
{
    __block bool done = false;
    [webView callAsyncJavaScript:@"document.querySelector('video').play()" arguments:nil inFrame:[frame info] inContentWorld:WKContentWorld.pageWorld completionHandler:^(id, NSError *error) {
        EXPECT_NULL(error);
        done = true;
    }];
    Util::run(&done);
    EXPECT_TRUE(Util::waitFor([&] {
        return [webView _isPlayingAudio];
    }));
}

TEST(SiteIsolation, TargetedElementInfoOfCrossOriginIframeIncludesAudibleMedia)
{
    RetainPtr<NSData> videoData = [NSData dataWithContentsOfFile:[NSBundle.test_resourcesBundle pathForResource:@"video-with-audio" ofType:@"mp4"] options:0 error:NULL];
    HTTPServer server({
        { "/mainframe"_s, { "<p>main frame text</p><iframe id='frame' src='https://webkit.org/iframe'></iframe>"_s } },
        { "/iframe"_s, { "<p>iframe with video</p><video src='/video-with-audio.mp4' webkit-playsinline loop></video>"_s } },
        { "/video-with-audio.mp4"_s, { videoData.get() } }
    }, HTTPServer::Protocol::HttpsProxy);

    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegate(server, CGRectMake(0, 0, 800, 600));
    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/mainframe"]]];
    [navigationDelegate waitForDidFinishNavigation];
    RetainPtr iframe = waitForFrameText(webView, { 0 }, @"iframe with video");
    EXPECT_NE([webView firstChildFrame]._processIdentifier, [webView mainFrame].info._processIdentifier);

    playVideoAndWaitForAudio(webView, iframe.get());

    RetainPtr target = targetedElementInfoForIframe(webView.get());
    EXPECT_TRUE([target hasAudibleMedia]);
}

static RetainPtr<NSString> activeNowPlayingSessionTitle(TestWKWebView *webView)
{
    __block bool done = false;
    __block RetainPtr<NSString> title;
    [webView _requestActiveNowPlayingSessionInfo:^(BOOL, BOOL, NSString *sessionTitle, double, double, NSInteger, NSUInteger) {
        title = sessionTitle;
        done = true;
    }];
    Util::run(&done);
    return title;
}

// Loads the page with a cross-site iframe, starts the main frame's media with the given script, plays the iframe's
// video, then waits for the expected title. Site isolation must not change which session is reported.
static void expectActiveNowPlayingSessionTitle(const HTTPServer& server, bool siteIsolation, NSString *mainFrameScript, NSString *expectedTitle)
{
    RetainPtr configuration = server.httpsProxyConfiguration();
    [configuration setMediaTypesRequiringUserActionForPlayback:WKAudiovisualMediaTypeNone];
    // The proxy configuration is non-persistent, which otherwise blanks the session's metadata.
    [configuration preferences]._allowPrivacySensitiveOperationsInNonPersistentDataStores = YES;
    // Site isolation can be on by default, so turn it off explicitly too.
    setFeatureEnabled(configuration.get(), @"SiteIsolationEnabled", siteIsolation);
    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegate(configuration, CGRectMake(0, 0, 800, 600), siteIsolation);
    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/mainframe"]]];
    [navigationDelegate waitForDidFinishNavigation];
    RetainPtr iframe = waitForFrameText(webView, { 0 }, @"iframe with video");
    EXPECT_EQ([webView firstChildFrame]._processIdentifier != [webView mainFrame].info._processIdentifier, siteIsolation);

    if (mainFrameScript) {
        __block bool done = false;
        [webView callAsyncJavaScript:mainFrameScript arguments:nil inFrame:nil inContentWorld:WKContentWorld.pageWorld completionHandler:^(id, NSError *error) {
            EXPECT_NULL(error);
            done = true;
        }];
        Util::run(&done);
        EXPECT_TRUE(Util::waitFor([&] {
            return [webView _isPlayingAudio];
        }));
    }

    // Quiet, not muted: muted media can't be Now Playing.
    [webView stringByEvaluatingJavaScript:@"document.querySelector('video').volume = 0.1" inFrame:[iframe info]];
    playVideoAndWaitForAudio(webView, iframe.get());

    RetainPtr<NSString> title;
    EXPECT_TRUE(Util::waitFor([&] {
        title = activeNowPlayingSessionTitle(webView);
        return [title isEqualToString:expectedTitle];
    })) << "site isolation " << (siteIsolation ? "on" : "off") << ", title: " << [title UTF8String];
}

TEST(SiteIsolation, ActiveNowPlayingSessionInfoIncludesCrossOriginIframe)
{
    RetainPtr<NSData> videoData = [NSData dataWithContentsOfFile:[NSBundle.test_resourcesBundle pathForResource:@"video-with-audio" ofType:@"mp4"] options:0 error:NULL];
    HTTPServer server({
        { "/mainframe"_s, { "<p>main frame text</p><iframe id='frame' src='https://webkit.org/iframe'></iframe>"_s } },
        { "/iframe"_s, { "<p>iframe with video</p><video title='Iframe Title' src='/video-with-audio.mp4' webkit-playsinline loop></video>"_s } },
        { "/video-with-audio.mp4"_s, { videoData.get() } },
        { "/favicon.ico"_s, { ""_s } }
    }, HTTPServer::Protocol::HttpsProxy);

    // The main frame has no media, so the title can only come from the iframe.
    for (bool siteIsolation : { false, true })
        expectActiveNowPlayingSessionTitle(server, siteIsolation, nil, @"Iframe Title");
}

TEST(SiteIsolation, ActiveNowPlayingSessionInfoPrefersMainContentSizedVideoInCrossOriginIframe)
{
    RetainPtr<NSData> videoData = [NSData dataWithContentsOfFile:[NSBundle.test_resourcesBundle pathForResource:@"video-with-audio" ofType:@"mp4"] options:0 error:NULL];
    HTTPServer server({
        { "/mainframe"_s, { "<p>main frame text</p><video title='Main Frame Title' src='/video-with-audio.mp4' style='width: 160px; height: 90px' webkit-playsinline loop></video><iframe id='frame' src='https://webkit.org/iframe' style='width: 680px; height: 420px'></iframe>"_s } },
        { "/iframe"_s, { "<p>iframe with video</p><video title='Iframe Title' src='/video-with-audio.mp4' style='width: 640px; height: 360px' webkit-playsinline loop></video>"_s } },
        { "/video-with-audio.mp4"_s, { videoData.get() } },
        { "/favicon.ico"_s, { ""_s } }
    }, HTTPServer::Protocol::HttpsProxy);

    // Both videos play. Only the iframe's is large enough to be main content, which outranks being in the main frame.
    for (bool siteIsolation : { false, true })
        expectActiveNowPlayingSessionTitle(server, siteIsolation, @"const video = document.querySelector('video'); video.volume = 0.1; await video.play();", @"Iframe Title");
}

TEST(SiteIsolation, ActiveNowPlayingSessionInfoPrefersMainContentSizedVideoInMainFrame)
{
    RetainPtr<NSData> videoData = [NSData dataWithContentsOfFile:[NSBundle.test_resourcesBundle pathForResource:@"video-with-audio" ofType:@"mp4"] options:0 error:NULL];
    HTTPServer server({
        { "/mainframe"_s, { "<p>main frame text</p><video title='Main Frame Title' src='/video-with-audio.mp4' style='width: 640px; height: 360px' webkit-playsinline loop></video><iframe id='frame' src='https://webkit.org/iframe' style='width: 200px; height: 130px'></iframe>"_s } },
        { "/iframe"_s, { "<p>iframe with video</p><video title='Iframe Title' src='/video-with-audio.mp4' style='width: 160px; height: 90px' webkit-playsinline loop></video>"_s } },
        { "/video-with-audio.mp4"_s, { videoData.get() } },
        { "/favicon.ico"_s, { ""_s } }
    }, HTTPServer::Protocol::HttpsProxy);

    // Both videos play. Only the main frame's is large enough to be main content, so it wins over the iframe's.
    for (bool siteIsolation : { false, true })
        expectActiveNowPlayingSessionTitle(server, siteIsolation, @"const video = document.querySelector('video'); video.volume = 0.1; await video.play();", @"Main Frame Title");
}

TEST(SiteIsolation, ActiveNowPlayingSessionInfoPrefersCrossOriginIframeVideoOverWebAudio)
{
    RetainPtr<NSData> videoData = [NSData dataWithContentsOfFile:[NSBundle.test_resourcesBundle pathForResource:@"video-with-audio" ofType:@"mp4"] options:0 error:NULL];
    HTTPServer server({
        { "/mainframe"_s, { "<p>main frame text</p><iframe id='frame' src='https://webkit.org/iframe' style='width: 680px; height: 420px'></iframe>"_s } },
        { "/iframe"_s, { "<p>iframe with video</p><video title='Iframe Title' src='/video-with-audio.mp4' style='width: 640px; height: 360px' webkit-playsinline loop></video>"_s } },
        { "/video-with-audio.mp4"_s, { videoData.get() } },
        { "/favicon.ico"_s, { ""_s } }
    }, HTTPServer::Protocol::HttpsProxy);

    // Web Audio in the main frame never counts while any frame has eligible audio or video, even though it is
    // playing and in the main frame. Web Audio is only eligible for Now Playing with a playback audio session.
    NSString *startWebAudio = @"navigator.audioSession.type = 'playback';"
        "window.audioContext = new AudioContext();"
        "const oscillator = audioContext.createOscillator();"
        "const gain = audioContext.createGain();"
        "gain.gain.value = 0.1;"
        "oscillator.connect(gain);"
        "gain.connect(audioContext.destination);"
        "oscillator.start();"
        "await audioContext.resume();";
    for (bool siteIsolation : { false, true })
        expectActiveNowPlayingSessionTitle(server, siteIsolation, startWebAudio, @"Iframe Title");
}

TEST(SiteIsolation, TargetedElementInfoOfCrossOriginIframeHasLargeReplacedDescendant)
{
    HTTPServer server({
        { "/mainframe"_s, { "<p>main frame text</p><iframe id='frame' style='width: 300px; height: 200px; border: none;' src='https://webkit.org/iframe'></iframe>"_s } },
        { "/iframe"_s, { "<body style='margin: 0'><canvas style='display: block; width: 300px; height: 200px;'></canvas><p>iframe with canvas</p></body>"_s } }
    }, HTTPServer::Protocol::HttpsProxy);

    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegate(server, CGRectMake(0, 0, 800, 600));
    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/mainframe"]]];
    [navigationDelegate waitForDidFinishNavigation];
    waitForFrameText(webView, { 0 }, @"iframe with canvas");
    EXPECT_NE([webView firstChildFrame]._processIdentifier, [webView mainFrame].info._processIdentifier);

    RetainPtr target = targetedElementInfoForIframe(webView.get());
    EXPECT_TRUE([target hasLargeReplacedDescendant]);
}

TEST(SiteIsolation, TargetedElementInfoOfNestedCrossOriginIframeIncludesAudibleMedia)
{
    RetainPtr<NSData> videoData = [NSData dataWithContentsOfFile:[NSBundle.test_resourcesBundle pathForResource:@"video-with-audio" ofType:@"mp4"] options:0 error:NULL];
    HTTPServer server({
        { "/mainframe"_s, { "<p>main frame text</p><iframe id='frame' src='https://webkit.org/iframe'></iframe>"_s } },
        { "/iframe"_s, { "<p>middle frame text</p><iframe src='https://apple.com/nested'></iframe>"_s } },
        { "/nested"_s, { "<p>nested frame with video</p><video src='/video-with-audio.mp4' webkit-playsinline loop></video>"_s } },
        { "/video-with-audio.mp4"_s, { videoData.get() } }
    }, HTTPServer::Protocol::HttpsProxy);

    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegate(server, CGRectMake(0, 0, 800, 600));
    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/mainframe"]]];
    [navigationDelegate waitForDidFinishNavigation];
    RetainPtr nestedFrame = waitForFrameText(webView, { 0, 0 }, @"nested frame with video");

    playVideoAndWaitForAudio(webView, nestedFrame);

    RetainPtr target = targetedElementInfoForIframe(webView);
    EXPECT_TRUE([target hasAudibleMedia]);
}

TEST(SiteIsolation, TargetedElementInfoOfNestedCrossOriginIframeHasLargeReplacedDescendant)
{
    HTTPServer server({
        { "/mainframe"_s, { "<p>main frame text</p><iframe id='frame' src='https://webkit.org/iframe'></iframe>"_s } },
        { "/iframe"_s, { "<p>middle frame text</p><iframe src='https://apple.com/nested'></iframe>"_s } },
        { "/nested"_s, { "<body style='margin: 0'><canvas style='display: block; width: 300px; height: 200px;'></canvas><p>nested frame with canvas</p></body>"_s } }
    }, HTTPServer::Protocol::HttpsProxy);

    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegate(server, CGRectMake(0, 0, 800, 600));
    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/mainframe"]]];
    [navigationDelegate waitForDidFinishNavigation];
    waitForFrameText(webView, { 0, 0 }, @"nested frame with canvas");

    RetainPtr target = targetedElementInfoForIframe(webView);
    EXPECT_TRUE([target hasLargeReplacedDescendant]);
}

TEST(SiteIsolation, TargetedElementInfoOfCrossOriginIframeIgnoresAudibleMediaInOtherIframe)
{
    RetainPtr<NSData> videoData = [NSData dataWithContentsOfFile:[NSBundle.test_resourcesBundle pathForResource:@"video-with-audio" ofType:@"mp4"] options:0 error:NULL];
    HTTPServer server({
        { "/mainframe"_s, { "<p>main frame text</p><iframe id='frame' src='https://webkit.org/iframe'></iframe><iframe id='other' src='https://apple.com/other'></iframe>"_s } },
        { "/iframe"_s, { "<p>target iframe without media</p>"_s } },
        { "/other"_s, { "<p>other iframe with video</p><video src='/video-with-audio.mp4' webkit-playsinline loop></video>"_s } },
        { "/video-with-audio.mp4"_s, { videoData.get() } }
    }, HTTPServer::Protocol::HttpsProxy);

    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegate(server, CGRectMake(0, 0, 800, 600));
    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/mainframe"]]];
    [navigationDelegate waitForDidFinishNavigation];
    waitForFrameText(webView, { 0 }, @"target iframe without media");
    RetainPtr otherFrame = waitForFrameText(webView, { 1 }, @"other iframe with video");

    playVideoAndWaitForAudio(webView, otherFrame);

    RetainPtr target = targetedElementInfoForIframe(webView);
    EXPECT_FALSE([target hasAudibleMedia]);
}

TEST(SiteIsolation, TargetedElementInfoOfCrossOriginIframeIgnoresLargeReplacedContentInOtherIframe)
{
    HTTPServer server({
        { "/mainframe"_s, { "<p>main frame text</p><iframe id='frame' src='https://webkit.org/iframe'></iframe><iframe id='other' src='https://apple.com/other'></iframe>"_s } },
        { "/iframe"_s, { "<p>target iframe without canvas</p>"_s } },
        { "/other"_s, { "<body style='margin: 0'><canvas style='display: block; width: 300px; height: 200px;'></canvas><p>other iframe with canvas</p></body>"_s } }
    }, HTTPServer::Protocol::HttpsProxy);

    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegate(server, CGRectMake(0, 0, 800, 600));
    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/mainframe"]]];
    [navigationDelegate waitForDidFinishNavigation];
    waitForFrameText(webView, { 0 }, @"target iframe without canvas");
    waitForFrameText(webView, { 1 }, @"other iframe with canvas");

    RetainPtr target = targetedElementInfoForIframe(webView);
    EXPECT_FALSE([target hasLargeReplacedDescendant]);
}

TEST(SiteIsolation, TargetedElementInfoOfCrossOriginIframeWithoutMediaOrReplacedContent)
{
    HTTPServer server({
        { "/mainframe"_s, { "<p>main frame text</p><iframe id='frame' src='https://webkit.org/iframe'></iframe>"_s } },
        { "/iframe"_s, { "<p>middle frame text</p><iframe src='https://apple.com/nested'></iframe>"_s } },
        { "/nested"_s, { "<body style='margin: 0'><p>nested frame with only text</p></body>"_s } }
    }, HTTPServer::Protocol::HttpsProxy);

    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegate(server, CGRectMake(0, 0, 800, 600));
    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/mainframe"]]];
    [navigationDelegate waitForDidFinishNavigation];
    waitForFrameText(webView, { 0, 0 }, @"nested frame with only text");

    RetainPtr target = targetedElementInfoForIframe(webView);
    EXPECT_FALSE([target hasAudibleMedia]);
    EXPECT_FALSE([target hasLargeReplacedDescendant]);
}

TEST(SiteIsolation, TargetedElementInfoOfCrossOriginIframeIncludesMediaAndLinkURLs)
{
    RetainPtr<NSData> videoData = [NSData dataWithContentsOfFile:[NSBundle.test_resourcesBundle pathForResource:@"video-with-audio" ofType:@"mp4"] options:0 error:NULL];
    HTTPServer server({
        { "/mainframe"_s, { "<p>main frame text</p><a href='/main-frame-destination'>main frame link</a><iframe id='frame' src='https://webkit.org/iframe'></iframe>"_s } },
        { "/iframe"_s, { "<p>iframe with video</p><a href='/destination'>link</a><video src='/video-with-audio.mp4' webkit-playsinline loop></video>"_s } },
        { "/video-with-audio.mp4"_s, { videoData.get() } }
    }, HTTPServer::Protocol::HttpsProxy);

    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegate(server, CGRectMake(0, 0, 800, 600));
    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/mainframe"]]];
    [navigationDelegate waitForDidFinishNavigation];
    waitForFrameText(webView, { 0 }, @"link");
    EXPECT_NE([webView firstChildFrame]._processIdentifier, [webView mainFrame].info._processIdentifier);

    RetainPtr target = targetedElementInfoForIframe(webView);
    EXPECT_EQ(2U, [[target mediaAndLinkURLs] count]);
    EXPECT_TRUE([[target mediaAndLinkURLs] containsObject:[NSURL URLWithString:@"https://webkit.org/destination"]]);
    EXPECT_TRUE([[target mediaAndLinkURLs] containsObject:[NSURL URLWithString:@"https://webkit.org/video-with-audio.mp4"]]);
    EXPECT_FALSE([[target mediaAndLinkURLs] containsObject:[NSURL URLWithString:@"https://example.com/main-frame-destination"]]);
}

TEST(SiteIsolation, TargetedElementInfoOfNestedCrossOriginIframeIncludesMediaAndLinkURLs)
{
    RetainPtr<NSData> videoData = [NSData dataWithContentsOfFile:[NSBundle.test_resourcesBundle pathForResource:@"video-with-audio" ofType:@"mp4"] options:0 error:NULL];
    HTTPServer server({
        { "/mainframe"_s, { "<p>main frame text</p><iframe id='frame' src='https://webkit.org/iframe'></iframe>"_s } },
        { "/iframe"_s, { "<p>middle frame text</p><iframe src='https://apple.com/nested'></iframe>"_s } },
        { "/nested"_s, { "<p>nested frame with video</p><a href='/destination'>link</a><video src='/video-with-audio.mp4' webkit-playsinline loop></video>"_s } },
        { "/video-with-audio.mp4"_s, { videoData.get() } }
    }, HTTPServer::Protocol::HttpsProxy);

    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegate(server, CGRectMake(0, 0, 800, 600));
    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/mainframe"]]];
    [navigationDelegate waitForDidFinishNavigation];
    waitForFrameText(webView, { 0 }, @"middle frame text");
    RetainPtr nestedFrame = waitForFrameText(webView, { 0, 0 }, @"nested frame with video");
    EXPECT_NE([nestedFrame info]._processIdentifier, [webView mainFrame].info._processIdentifier);

    RetainPtr target = targetedElementInfoForIframe(webView);
    EXPECT_TRUE([[target mediaAndLinkURLs] containsObject:[NSURL URLWithString:@"https://apple.com/destination"]]);
    EXPECT_TRUE([[target mediaAndLinkURLs] containsObject:[NSURL URLWithString:@"https://apple.com/video-with-audio.mp4"]]);
}

TEST(SiteIsolation, TargetedElementInfoOfCrossOriginIframeIgnoresMediaAndLinkURLsInOtherIframe)
{
    RetainPtr<NSData> videoData = [NSData dataWithContentsOfFile:[NSBundle.test_resourcesBundle pathForResource:@"video-with-audio" ofType:@"mp4"] options:0 error:NULL];
    HTTPServer server({
        { "/mainframe"_s, { "<p>main frame text</p><iframe id='frame' src='https://webkit.org/iframe'></iframe><iframe id='other' src='https://apple.com/other'></iframe>"_s } },
        { "/iframe"_s, { "<p>target iframe without media or links</p>"_s } },
        { "/other"_s, { "<p>other iframe with video</p><a href='/destination'>link</a><video src='/video-with-audio.mp4' webkit-playsinline loop></video>"_s } },
        { "/video-with-audio.mp4"_s, { videoData.get() } }
    }, HTTPServer::Protocol::HttpsProxy);

    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegate(server, CGRectMake(0, 0, 800, 600));
    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/mainframe"]]];
    [navigationDelegate waitForDidFinishNavigation];
    waitForFrameText(webView, { 0 }, @"target iframe without media or links");
    waitForFrameText(webView, { 1 }, @"link");

    RetainPtr target = targetedElementInfoForIframe(webView);
    EXPECT_FALSE([[target mediaAndLinkURLs] containsObject:[NSURL URLWithString:@"https://apple.com/destination"]]);
    EXPECT_FALSE([[target mediaAndLinkURLs] containsObject:[NSURL URLWithString:@"https://apple.com/video-with-audio.mp4"]]);
}

TEST(SiteIsolation, TargetedElementInfoOfCrossOriginIframeIncludesRenderedTextAndScreenReaderText)
{
    HTTPServer server({
        { "/mainframe"_s, { "<p>main frame text</p><iframe id='iframe' src='https://webkit.org/iframe'></iframe>"_s } },
        { "/iframe"_s, { "<p>iframe text</p>"_s } }
    }, HTTPServer::Protocol::HttpsProxy);

    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegate(server, CGRectMake(0, 0, 800, 600));
    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/mainframe"]]];
    [navigationDelegate waitForDidFinishNavigation];
    waitForFrameText(webView, { 0 }, @"iframe text");

    RetainPtr targets = synchronouslyRequestTargetedElementInfoWithSelectors(webView.get(), @[ [NSSet setWithObject:@"#iframe"] ]);
    EXPECT_EQ(1UL, [targets count]);
    EXPECT_WK_STREQ([[targets firstObject] renderedText], "iframe text");
    EXPECT_WK_STREQ([[targets firstObject] screenReaderText], "iframe text");
}

TEST(SiteIsolation, TargetedElementInfoOfCrossOriginIframeMergesRenderedTextAndScreenReaderTextFromNestedIframe)
{
    HTTPServer server({
        { "/mainframe"_s, { "<p>main frame text</p><iframe id='iframeWebKit' src='https://webkit.org/iframeWebKit'></iframe>"_s } },
        { "/iframeWebKit"_s, { "<p>webkit iframe text</p><iframe src='https://apple.com/nestedInWebKit'></iframe>"_s } },
        { "/nestedInWebKit"_s, { "<p>apple nested in webkit text</p>"_s } }
    }, HTTPServer::Protocol::HttpsProxy);

    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegate(server, CGRectMake(0, 0, 800, 600));
    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/mainframe"]]];
    [navigationDelegate waitForDidFinishNavigation];
    waitForFrameText(webView, { 0 }, @"webkit iframe text");
    waitForFrameText(webView, { 0, 0 }, @"apple nested in webkit text");

    RetainPtr targets = synchronouslyRequestTargetedElementInfoWithSelectors(webView.get(), @[ [NSSet setWithObject:@"#iframeWebKit"] ]);
    EXPECT_EQ(1UL, [targets count]);
    EXPECT_WK_STREQ([[targets firstObject] renderedText], "webkit iframe text apple nested in webkit text");
    EXPECT_WK_STREQ([[targets firstObject] screenReaderText], "webkit iframe text apple nested in webkit text");
}

#if PLATFORM(MAC) && ENABLE(MEDIA_CONTROLS_CONTEXT_MENUS)

static WebAVPlayerLayer *findWebAVPlayerLayerInLayerTree(CALayer *layer)
{
    if (auto *playerLayer = dynamic_objc_cast<WebAVPlayerLayer>(layer))
        return playerLayer;
    for (CALayer *sublayer in layer.sublayers) {
        if (auto *playerLayer = findWebAVPlayerLayerInLayerTree(sublayer))
            return playerLayer;
    }
    return nil;
}

TEST(SiteIsolation, CaptionDisplaySettingsPreviewInCrossSiteIframe)
{
    RetainPtr<NSData> videoData = [NSData dataWithContentsOfFile:[NSBundle.test_resourcesBundle pathForResource:@"video-with-audio" ofType:@"mp4"] options:0 error:NULL];
    HTTPServer server({
        { "/mainframe"_s, { "<iframe src='https://webkit.org/iframe'></iframe>"_s } },
        { "/iframe"_s, { { { "Content-Type"_s, "text/html"_s } }, "<video id='video' controls muted autoplay src='/video-with-audio.mp4'></video>"_s } },
        { "/video-with-audio.mp4"_s, { videoData.get() } }
    }, HTTPServer::Protocol::HttpsProxy);

    RetainPtr configuration = [WKWebViewConfiguration _test_configurationWithTestPlugInClassName:@"WebProcessPlugInWithInternals" configureJSCForTesting:YES];
    RetainPtr storeConfiguration = adoptNS([[_WKWebsiteDataStoreConfiguration alloc] initNonPersistentConfiguration]);
    [storeConfiguration setHTTPSProxy:[NSURL URLWithString:[NSString stringWithFormat:@"https://127.0.0.1:%d/", server.port()]]];
    [configuration setWebsiteDataStore:adoptNS([[WKWebsiteDataStore alloc] _initWithConfiguration:storeConfiguration.get()]).get()];

    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegate(configuration, CGRectMake(0, 0, 800, 600));
    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/mainframe"]]];
    [navigationDelegate waitForDidFinishNavigation];

    // The UI process hosts the iframe's video in a WebAVPlayerLayer, which AVKit asks to preview caption styles.
    RetainPtr<WebAVPlayerLayer> playerLayer;
    EXPECT_TRUE(Util::waitFor([&] {
        playerLayer = findWebAVPlayerLayerInLayerTree([webView layer]);
        return !!playerLayer;
    }));

    RetainPtr childFrame = [webView firstChildFrame];
    NSString *previewCueCountScript = @"String(internals.shadowRoot(document.getElementById('video')).querySelectorAll('[useragentpart=\"-internal-cue-background\"]').length)";
    EXPECT_WK_STREQ("0", [webView stringByEvaluatingJavaScript:previewCueCountScript inFrame:childFrame.get()]);

    [playerLayer setCaptionPreviewProfileID:@"TestProfile" position:CGPointZero text:nil];
    EXPECT_TRUE(Util::waitFor([&] {
        return [[webView stringByEvaluatingJavaScript:previewCueCountScript inFrame:childFrame.get()] isEqualToString:@"1"];
    }));

    [playerLayer stopShowingCaptionPreview];
    EXPECT_TRUE(Util::waitFor([&] {
        return [[webView stringByEvaluatingJavaScript:previewCueCountScript inFrame:childFrame.get()] isEqualToString:@"0"];
    }));
}

#endif // PLATFORM(MAC) && ENABLE(MEDIA_CONTROLS_CONTEXT_MENUS)

#if PLATFORM(MAC)

static bool didShowCaptionDisplaySettingsMenu = false;
static NSPoint capturedCaptionDisplaySettingsMenuLocation = NSZeroPoint;

using CaptionDisplaySettingsTestBlock = void (^)(TestWKWebView *, WKFrameInfo *);

static NSPoint loadAndCaptureCaptionDisplaySettingsMenuLocation(TestWKWebView *webView, TestNavigationDelegate *navigationDelegate, NSString *url, CaptionDisplaySettingsTestBlock prepare, CaptionDisplaySettingsTestBlock showCaptionDisplaySettings)
{
    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:url]]];
    [navigationDelegate waitForDidFinishNavigation];
    RetainPtr childFrame = [webView firstChildFrame];

    if (prepare)
        prepare(webView, childFrame.get());

    didShowCaptionDisplaySettingsMenu = false;
    capturedCaptionDisplaySettingsMenuLocation = NSZeroPoint;
    showCaptionDisplaySettings(webView, childFrame.get());
    EXPECT_TRUE(Util::runFor(&didShowCaptionDisplaySettingsMenu, 5_s));
    return capturedCaptionDisplaySettingsMenuLocation;
}

static void checkCaptionDisplaySettingsMenuLocationInCrossOriginIframe(const String& mainframeHTML, const String& subframeHTML, NSPoint expectedLocation, CaptionDisplaySettingsTestBlock showCaptionDisplaySettings, CaptionDisplaySettingsTestBlock prepare = nil)
{
    HTTPServer server({
        { "/control"_s, { makeStringByReplacingAll(mainframeHTML, "domain2.com"_s, "domain1.com"_s) } },
        { "/mainframe"_s, { mainframeHTML } },
        { "/subframe"_s, { subframeHTML } },
    }, HTTPServer::Protocol::HttpsProxy);
    RetainPtr configuration = server.httpsProxyConfiguration();
    setFeatureEnabled(configuration.get(), @"CaptionDisplaySettingsEnabled", true);
    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegate(configuration, CGRectMake(0, 0, 800, 600));

    InstanceMethodSwizzler popUpSwizzler {
        [NSMenu class],
        @selector(popUpMenuPositioningItem:atLocation:inView:),
        imp_implementationWithBlock(^(NSMenu *, NSMenuItem *, NSPoint location, NSView *) {
            capturedCaptionDisplaySettingsMenuLocation = location;
            didShowCaptionDisplaySettingsMenu = true;
            return NO;
        })
    };

    // The control page uses a same-origin iframe, which is in the main frame's process.
    NSPoint controlLocation = loadAndCaptureCaptionDisplaySettingsMenuLocation(webView.get(), navigationDelegate.get(), @"https://domain1.com/control", prepare, showCaptionDisplaySettings);
    EXPECT_NEAR(controlLocation.x, expectedLocation.x, 1);
    EXPECT_NEAR(controlLocation.y, expectedLocation.y, 1);

    NSPoint location = loadAndCaptureCaptionDisplaySettingsMenuLocation(webView.get(), navigationDelegate.get(), @"https://domain1.com/mainframe", prepare, showCaptionDisplaySettings);

    // If the anchor bounds were left in the iframe's local root-view coordinates instead of being
    // converted to main-frame view coordinates, the menu would be offset by the iframe's position.
    EXPECT_NEAR(location.x, expectedLocation.x, 1);
    EXPECT_NEAR(location.y, expectedLocation.y, 1);
}

static ASCIILiteral captionDisplaySettingsMainFrameHTML = "<body style='margin: 0'><iframe style='margin: 100px; width: 500px; height: 300px; border: none;' src='https://domain2.com/subframe'></iframe></body>"_s;
static ASCIILiteral captionDisplaySettingsSubframeHTML = "<body style='margin: 0'><div id='target' style='position: absolute; left: 10px; top: 20px; width: 30px; height: 40px;'></div><video id='video'></video></body>"_s;

// "bottom right" places the menu at the bottom-right corner of the anchor bounds regardless of the menu's size.
static NSString * const showCaptionDisplaySettingsScript = @"video.showCaptionDisplaySettings({ positionArea: 'bottom right' }); true";

// The bottom-right corner of #target: the iframe's offset (100, 100) plus the target's (10, 20) and size (30, 40).
static constexpr NSPoint captionDisplaySettingsTargetBottomRightInWebView { 140, 160 };

// A point inside the iframe, in window coordinates, and the same point in the (flipped) web view's coordinates.
static constexpr NSPoint captionDisplaySettingsMousePointInWindow { 300, 350 };
static constexpr NSPoint captionDisplaySettingsMousePointInWebView { 300, 250 };

TEST(SiteIsolation, CaptionDisplaySettingsAnchorNodeInCrossOriginIframe)
{
    checkCaptionDisplaySettingsMenuLocationInCrossOriginIframe(captionDisplaySettingsMainFrameHTML, captionDisplaySettingsSubframeHTML, captionDisplaySettingsTargetBottomRightInWebView, ^(TestWKWebView *webView, WKFrameInfo *childFrame) {
        [webView objectByEvaluatingJavaScript:@"video.showCaptionDisplaySettings({ anchorNode: target, positionArea: 'bottom right' }); true" inFrame:childFrame];
    });
}

TEST(SiteIsolation, CaptionDisplaySettingsAnchorNodeInScrolledCrossOriginIframeWithScrolledMainFrame)
{
    checkCaptionDisplaySettingsMenuLocationInCrossOriginIframe(
        "<body style='margin: 0; height: 2000px'><iframe style='display: block; margin-left: 100px; margin-top: 500px; width: 500px; height: 300px; border: none;' src='https://domain2.com/subframe'></iframe></body>"_s,
        "<body style='margin: 0; height: 2000px'><div id='target' style='position: absolute; left: 10px; top: 520px; width: 30px; height: 40px;'></div><video id='video'></video></body>"_s,
        captionDisplaySettingsTargetBottomRightInWebView,
        ^(TestWKWebView *webView, WKFrameInfo *childFrame) {
            [webView objectByEvaluatingJavaScript:@"video.showCaptionDisplaySettings({ anchorNode: target, positionArea: 'bottom right' }); true" inFrame:childFrame];
        },
        ^(TestWKWebView *webView, WKFrameInfo *childFrame) {
            [webView objectByEvaluatingJavaScript:@"window.scrollTo(0, 400)"];
            EXPECT_TRUE(Util::waitFor([&] {
                return [[webView objectByEvaluatingJavaScript:@"window.scrollY"] intValue] == 400;
            }));
            [webView objectByEvaluatingJavaScript:@"window.scrollTo(0, 500)" inFrame:childFrame];
            EXPECT_TRUE(Util::waitFor([&] {
                return [[webView objectByEvaluatingJavaScript:@"window.scrollY" inFrame:childFrame] intValue] == 500;
            }));
            [webView waitForNextPresentationUpdate];
        }
    );
}

TEST(SiteIsolation, CaptionDisplaySettingsEventTargetInCrossOriginIframe)
{
    // Without an anchor node, the target of the current non-mouse event is used as the anchor.
    checkCaptionDisplaySettingsMenuLocationInCrossOriginIframe(captionDisplaySettingsMainFrameHTML, captionDisplaySettingsSubframeHTML, captionDisplaySettingsTargetBottomRightInWebView, ^(TestWKWebView *webView, WKFrameInfo *childFrame) {
        [webView objectByEvaluatingJavaScript:[NSString stringWithFormat:@"target.addEventListener('custom', () => { %@ }); target.dispatchEvent(new Event('custom')); true", showCaptionDisplaySettingsScript] inFrame:childFrame];
    });
}

TEST(SiteIsolation, CaptionDisplaySettingsMouseEventLocationInCrossOriginIframe)
{
    // Without an anchor node, the location of the current mouse event is used as the anchor.
    checkCaptionDisplaySettingsMenuLocationInCrossOriginIframe(captionDisplaySettingsMainFrameHTML, captionDisplaySettingsSubframeHTML, captionDisplaySettingsMousePointInWebView, ^(TestWKWebView *webView, WKFrameInfo *childFrame) {
        [webView objectByEvaluatingJavaScript:[NSString stringWithFormat:@"addEventListener('mousedown', () => { %@ }); true", showCaptionDisplaySettingsScript] inFrame:childFrame];
        [webView mouseDownAtPoint:captionDisplaySettingsMousePointInWindow simulatePressure:NO];
        [webView mouseUpAtPoint:captionDisplaySettingsMousePointInWindow];
    });
}

TEST(SiteIsolation, CaptionDisplaySettingsLastKnownMousePositionInCrossOriginIframe)
{
    // Without an anchor node or a current event, the last known mouse position is used as the anchor.
    checkCaptionDisplaySettingsMenuLocationInCrossOriginIframe(captionDisplaySettingsMainFrameHTML, captionDisplaySettingsSubframeHTML, captionDisplaySettingsMousePointInWebView, ^(TestWKWebView *webView, WKFrameInfo *childFrame) {
        [webView objectByEvaluatingJavaScript:@"window.didReceiveMouseMove = false; addEventListener('mousemove', () => { didReceiveMouseMove = true; }); true" inFrame:childFrame];
        [webView mouseMoveToPoint:NSMakePoint(10, 10) withFlags:0];
        [webView mouseMoveToPoint:captionDisplaySettingsMousePointInWindow withFlags:0];
        EXPECT_TRUE(Util::waitFor([&] {
            return [[webView objectByEvaluatingJavaScript:@"didReceiveMouseMove" inFrame:childFrame] boolValue];
        }));
        [webView objectByEvaluatingJavaScript:showCaptionDisplaySettingsScript inFrame:childFrame];
    });
}

TEST(SiteIsolation, TranslatePopoverInCrossOriginIframe)
{
    static constexpr NSRect iframeFrame { { 100, 120 }, { 400, 300 } };
    HTTPServer server({
        { "/mainframe"_s, { "<body style='margin: 0'><iframe style='position: absolute; left: 100px; top: 120px; width: 400px; height: 300px; border: none' src='https://webkit.org/iframe'></iframe></body>"_s } },
        { "/iframe"_s, { "<body style='margin: 0; font-size: 32px'><span id='text'>Hello world</span></body>"_s } }
    }, HTTPServer::Protocol::HttpsProxy);

    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegate(server, CGRectMake(0, 0, 800, 600));
    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/mainframe"]]];
    [navigationDelegate waitForDidFinishNavigation];

    // Right of the selection's center, so the popover should open on its right.
    RetainPtr<NSArray> pointInIframe = [webView objectByEvaluatingJavaScript:@"(() => {"
        "  getSelection().selectAllChildren(text);"
        "  const rect = text.getBoundingClientRect();"
        "  return [rect.x + rect.width * 3 / 4, rect.y + rect.height / 2];"
        "})()" inFrame:[webView firstChildFrame]];
    auto pointInWebView = NSMakePoint(iframeFrame.origin.x + [[pointInIframe firstObject] doubleValue], iframeFrame.origin.y + [[pointInIframe lastObject] doubleValue]);
    [webView waitForNextPresentationUpdate];

    ClassMethodSwizzler translationAvailabilitySwizzler {
        PAL::getLTUITranslationViewControllerClassSingleton(),
        @selector(isAvailable),
        imp_implementationWithBlock(^BOOL {
            return YES;
        })
    };

    ClassMethodSwizzler popUpSwizzler {
        NSMenu.class,
        @selector(popUpContextMenu:withEvent:forView:),
        imp_implementationWithBlock(^(Class, NSMenu *menu, NSEvent *, NSView *) {
            NSUInteger index = [menu.itemArray indexOfObjectPassingTest:^BOOL(NSMenuItem *item, NSUInteger, BOOL *) {
                return [item.identifier isEqualToString:_WKMenuItemIdentifierTranslate];
            }];
            if (index != NSNotFound)
                [menu performActionForItemAtIndex:index];
        })
    };

    __block bool showedPopover = false;
    __block NSRect popoverRect = NSZeroRect;
    __block NSRectEdge popoverEdge = NSRectEdgeMinX;
    __block RetainPtr<NSView> popoverView;
    InstanceMethodSwizzler popoverSwizzler {
        NSPopover.class,
        @selector(showRelativeToRect:ofView:preferredEdge:),
        imp_implementationWithBlock(^(NSPopover *, NSRect rect, NSView *view, NSRectEdge edge) {
            popoverRect = rect;
            popoverView = view;
            popoverEdge = edge;
            showedPopover = true;
        })
    };

    [webView rightClickAtPoint:[webView convertPoint:pointInWebView toView:nil]];
    EXPECT_TRUE(Util::runFor(&showedPopover, 5_s));

    EXPECT_EQ(popoverView, webView);
    EXPECT_TRUE(NSPointInRect(pointInWebView, popoverRect));
    EXPECT_TRUE(NSContainsRect(iframeFrame, popoverRect));
    EXPECT_EQ(popoverEdge, NSRectEdgeMaxX);
}

#endif // PLATFORM(MAC)

TEST(SiteIsolation, NavigationJoiningPrefetchWhoseResponseHasDocumentIsolationPolicy)
{
    auto speculationRules = "<script type='speculationrules'>{\"prefetch\":[{\"source\":\"list\",\"urls\":[\"/destination\"]}]}</script>"_s;
    std::optional<Connection> prefetchConnection;
    size_t navigationRequests = 0;
    HTTPServer server(HTTPServer::UseCoroutines::Yes, [&](Connection connection) -> ConnectionTask {
        while (1) {
            auto request = co_await connection.awaitableReceiveHTTPRequest();
            auto path = HTTPServer::parsePath(request);
            if (path == "/plain"_s) {
                co_await connection.awaitableSend(HTTPResponse(speculationRules).serialize());
                continue;
            }
            if (path == "/destination"_s) {
                // Hold the prefetch, so the navigation finds it still loading.
                if (contains(request.span(), "Sec-Purpose: prefetch"_span)) {
                    prefetchConnection = connection;
                    co_return;
                }
                navigationRequests++;
                co_await connection.awaitableSend(documentIsolationPolicyResponse("destination"_s).serialize());
                continue;
            }
            EXPECT_FALSE(true);
        }
    }, HTTPServer::Protocol::HttpsProxy);

    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegateWithDocumentIsolationPolicy(server);

    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/plain"]]];
    [navigationDelegate waitForDidFinishNavigation];
    pid_t plainProcess = [webView _webProcessIdentifier];
    EXPECT_TRUE(Util::waitFor([&] {
        return !!prefetchConnection;
    }));

    WKWebView *view = webView.get();
    unsigned responseDecisions = 0;
    std::optional<pid_t> provisionalProcessAtResponse;
    navigationDelegate.get().decidePolicyForNavigationResponse = makeBlockPtr([&](WKNavigationResponse *, void (^decisionHandler)(WKNavigationResponsePolicy)) {
        responseDecisions++;
        provisionalProcessAtResponse = view._provisionalWebProcessIdentifier;
        decisionHandler(WKNavigationResponsePolicyAllow);
    }).get();

    // The navigation joins the prefetch in the same task that reports its start, so the prefetch's response reaches it.
    [webView evaluateJavaScript:@"location.href = '/destination'" completionHandler:nil];
    [navigationDelegate waitForDidStartProvisionalNavigation];
    prefetchConnection->send(HTTPResponse({ { "Content-Type"_s, "text/html"_s }, { "Document-Isolation-Policy"_s, "isolate-and-require-corp"_s }, { "Connection"_s, "close"_s } }, "prefetch"_s).serialize());
    [navigationDelegate waitForDidFinishNavigation];

    // The prefetch can't serve the navigation, so the navigation makes its own request, whose response moves it to a
    // cross-origin isolated process before the delegate decides on it.
    EXPECT_EQ(navigationRequests, 1u);
    EXPECT_EQ(responseDecisions, 1u);
    pid_t destinationProcess = [webView _webProcessIdentifier];
    EXPECT_NE(destinationProcess, plainProcess);
    EXPECT_EQ(provisionalProcessAtResponse.value_or(-1), destinationProcess);
    EXPECT_WK_STREQ([webView objectByEvaluatingJavaScript:@"document.body.textContent"], "destination");
    EXPECT_TRUE([[webView objectByEvaluatingJavaScript:@"crossOriginIsolated"] boolValue]);
}

using MainFramePolicy = void (^)(WKWebpagePreferences *);

static void setMainFramePolicy(TestNavigationDelegate *navigationDelegate, MainFramePolicy policy)
{
    navigationDelegate.decidePolicyForNavigationActionWithPreferences = ^(WKNavigationAction *action, WKWebpagePreferences *preferences, void (^completionHandler)(WKNavigationActionPolicy, WKWebpagePreferences *)) {
        if (policy && action.targetFrame.mainFrame)
            policy(preferences);
        completionHandler(WKNavigationActionPolicyAllow, preferences);
    };
}

static std::pair<WebViewAndDelegates, WebViewAndDelegates> openerAndOpenedViewsWithMainFramePolicies(WKWebViewConfiguration *configuration, MainFramePolicy openerPolicy, MainFramePolicy openedPolicy)
{
    __block WebViewAndDelegates opener;
    __block WebViewAndDelegates opened;
    opener.webView = adoptNS([[TestWKWebView alloc] initWithFrame:NSMakeRect(0, 0, 800, 600) configuration:configuration]);
    opener.navigationDelegate = adoptNS([TestNavigationDelegate new]);
    [opener.navigationDelegate allowAnyTLSCertificate];
    setMainFramePolicy(opener.navigationDelegate.get(), openerPolicy);
    opener.webView.get().navigationDelegate = opener.navigationDelegate.get();
    opener.uiDelegate = adoptNS([TestUIDelegate new]);
    opener.uiDelegate.get().createWebViewWithConfiguration = ^(WKWebViewConfiguration *configuration, WKNavigationAction *, WKWindowFeatures *) {
        opened.webView = adoptNS([[TestWKWebView alloc] initWithFrame:CGRectZero configuration:configuration]);
        opened.navigationDelegate = adoptNS([TestNavigationDelegate new]);
        [opened.navigationDelegate allowAnyTLSCertificate];
        setMainFramePolicy(opened.navigationDelegate.get(), openedPolicy);
        opened.uiDelegate = adoptNS([TestUIDelegate new]);
        opened.webView.get().navigationDelegate = opened.navigationDelegate.get();
        opened.webView.get().UIDelegate = opened.uiDelegate.get();
        return opened.webView.get();
    };
    opener.webView.get().UIDelegate = opener.uiDelegate.get();
    opener.webView.get().configuration.preferences.javaScriptCanOpenWindowsAutomatically = YES;
    [opener.webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/opener"]]];
    while (!opened.webView)
        Util::spinRunLoop();
    [opened.navigationDelegate waitForDidFinishNavigation];
    return { WTF::move(opener), WTF::move(opened) };
}

static RetainPtr<WKWebsiteDataStore> nonPersistentDataStoreWithHTTPSProxy(const HTTPServer& server)
{
    RetainPtr storeConfiguration = adoptNS([[_WKWebsiteDataStoreConfiguration alloc] initNonPersistentConfiguration]);
    [storeConfiguration setHTTPSProxy:[NSURL URLWithString:[NSString stringWithFormat:@"https://127.0.0.1:%d/", server.port()]]];
    return adoptNS([[WKWebsiteDataStore alloc] _initWithConfiguration:storeConfiguration.get()]);
}

static bool dataStoreHasCookieNamed(WKWebsiteDataStore *dataStore, NSString *name)
{
    bool hasCookie = false;
    bool done = false;
    [dataStore.httpCookieStore getAllCookies:[&](NSArray<NSHTTPCookie *> *cookies) {
        for (NSHTTPCookie *cookie in cookies) {
            if ([cookie.name isEqualToString:name])
                hasCookie = true;
        }
        done = true;
    }];
    Util::run(&done);
    return hasCookie;
}

static HTTPServer popupDataStoreServer()
{
    return HTTPServer({
        { "/opener"_s, { "<script>w = window.open('https://example.com/popup')</script>"_s } },
        { "/popup"_s, { "popup"_s } },
    }, HTTPServer::Protocol::HttpsProxy);
}

static void checkPopupUsesWebsiteDataStoreOfOpener(bool siteIsolationEnabled)
{
    auto server = popupDataStoreServer();
    RetainPtr dataStore = nonPersistentDataStoreWithHTTPSProxy(server);
    RetainPtr configuration = server.httpsProxyConfiguration();
    if (siteIsolationEnabled)
        enableSiteIsolation(configuration.get());

    // The opener's navigation switches it to another data store, which its popup starts out in.
    auto [opener, opened] = openerAndOpenedViewsWithMainFramePolicies(configuration.get(), ^(WKWebpagePreferences *preferences) {
        preferences._websiteDataStore = dataStore.get();
    }, nil);

    EXPECT_EQ(opened.webView.get().configuration.websiteDataStore, opener.webView.get().configuration.websiteDataStore);
    EXPECT_EQ([opened.webView _webProcessIdentifier], [opener.webView _webProcessIdentifier]);
    [opened.webView evaluateJavaScript:@"alert(!!window.opener)" completionHandler:nil];
    EXPECT_WK_STREQ([opened.uiDelegate waitForAlert], "true");

    [opened.webView objectByEvaluatingJavaScript:@"document.cookie = 'popup=1'"];
    // The web process doesn't wait for the network process to store the cookie.
    EXPECT_TRUE(Util::waitFor([&] {
        return dataStoreHasCookieNamed(dataStore.get(), @"popup");
    }));
    EXPECT_FALSE(dataStoreHasCookieNamed(opener.webView.get().configuration.websiteDataStore, @"popup"));
}

TEST(SiteIsolation, PopupUsesWebsiteDataStoreOfOpener)
{
    checkPopupUsesWebsiteDataStoreOfOpener(true);
}

TEST(SiteIsolation, PopupUsesWebsiteDataStoreOfOpenerWithoutSiteIsolation)
{
    checkPopupUsesWebsiteDataStoreOfOpener(false);
}

static NSString * const lockdownModeSettingsCheck = @"(!!window.WebGL2RenderingContext) + ',' + (!!window.Gamepad)";

TEST(SiteIsolation, PopupWithOtherLockdownModeStartsNewBrowsingContextGroup)
{
    HTTPServer server({
        { "/opener"_s, { "<script>w = window.open('https://webkit.org/popup')</script>"_s } },
        { "/popup"_s, { "popup"_s } },
    }, HTTPServer::Protocol::HttpsProxy);

    RetainPtr configuration = server.httpsProxyConfiguration();
    enableSiteIsolation(configuration.get());
    auto [opener, opened] = openerAndOpenedViewsWithMainFramePolicies(configuration.get(), nil, ^(WKWebpagePreferences *preferences) {
        preferences.lockdownModeEnabled = YES;
    });
    EXPECT_WK_STREQ([opened.webView stringByEvaluatingJavaScript:lockdownModeSettingsCheck], "false,false");

    [opened.webView evaluateJavaScript:@"alert(!!window.opener)" completionHandler:nil];
    EXPECT_WK_STREQ([opened.uiDelegate waitForAlert], "false");

    [opener.webView evaluateJavaScript:@"alert(w.closed)" completionHandler:nil];
    EXPECT_WK_STREQ([opener.uiDelegate waitForAlert], "true");
}

TEST(SiteIsolation, PopupWithSameLockdownModeKeepsOpener)
{
    HTTPServer server({
        { "/opener"_s, { "<script>w = window.open('https://webkit.org/popup')</script>"_s } },
        { "/popup"_s, { "popup"_s } },
    }, HTTPServer::Protocol::HttpsProxy);

    RetainPtr configuration = server.httpsProxyConfiguration();
    enableSiteIsolation(configuration.get());
    MainFramePolicy enableLockdownMode = ^(WKWebpagePreferences *preferences) {
        preferences.lockdownModeEnabled = YES;
    };
    auto [opener, opened] = openerAndOpenedViewsWithMainFramePolicies(configuration.get(), enableLockdownMode, enableLockdownMode);
    EXPECT_WK_STREQ([opened.webView stringByEvaluatingJavaScript:lockdownModeSettingsCheck], "false,false");

    [opened.webView evaluateJavaScript:@"alert(!!window.opener)" completionHandler:nil];
    EXPECT_WK_STREQ([opened.uiDelegate waitForAlert], "true");

    [opener.webView evaluateJavaScript:@"alert(w.closed)" completionHandler:nil];
    EXPECT_WK_STREQ([opener.uiDelegate waitForAlert], "false");
}

TEST(SiteIsolation, PopupInLockdownModeDoesNotUseSharedProcessOfOpener)
{
    HTTPServer server({
        { "/opener"_s, { "<iframe src='https://apple.com/frame' onload='w = window.open(`https://webkit.org/popup`)'></iframe>"_s } },
        { "/popup"_s, { "<iframe src='https://apple.com/frame'></iframe>"_s } },
        { "/frame"_s, { "frame"_s } },
    }, HTTPServer::Protocol::HttpsProxy);

    RetainPtr configuration = server.httpsProxyConfiguration();
    [[configuration websiteDataStore] _setHighValueFraudTargetDomainsForTesting:@[]];
    enableSiteIsolation(configuration.get());
    setFeatureEnabled(configuration.get(), @"SiteIsolationSharedProcessEnabled", true);
    auto [opener, opened] = openerAndOpenedViewsWithMainFramePolicies(configuration.get(), nil, ^(WKWebpagePreferences *preferences) {
        preferences.lockdownModeEnabled = YES;
    });
    while (![[opened.webView firstChildFrame].securityOrigin.host isEqualToString:@"apple.com"])
        Util::spinRunLoop();

    EXPECT_NE([opened.webView firstChildFrame]._processIdentifier, [opener.webView firstChildFrame]._processIdentifier);
    EXPECT_WK_STREQ([opened.webView stringByEvaluatingJavaScript:lockdownModeSettingsCheck inFrame:[opened.webView firstChildFrame]], "false,false");
}

TEST(SiteIsolation, GoingBackInLockdownModeDoesNotRestorePageWithoutLockdownMode)
{
    HTTPServer server({
        { "/first"_s, { "first"_s } },
        { "/second"_s, { "second"_s } },
    }, HTTPServer::Protocol::HttpsProxy);

    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegate(server);
    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/first"]]];
    [navigationDelegate waitForDidFinishNavigation];
    auto firstProcess = [webView _webProcessIdentifier];
    [webView objectByEvaluatingJavaScript:@"window.marker = 'first'"];

    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://webkit.org/second"]]];
    [navigationDelegate waitForDidFinishNavigation];

    setMainFramePolicy(navigationDelegate.get(), ^(WKWebpagePreferences *preferences) {
        preferences.lockdownModeEnabled = YES;
    });
    [webView goBack];
    [navigationDelegate waitForDidFinishNavigation];

    EXPECT_WK_STREQ([webView URL].absoluteString, "https://example.com/first");
    EXPECT_NE([webView _webProcessIdentifier], firstProcess);
    EXPECT_WK_STREQ([webView stringByEvaluatingJavaScript:lockdownModeSettingsCheck], "false,false");
    EXPECT_WK_STREQ([webView stringByEvaluatingJavaScript:@"typeof window.marker"], "undefined");
}

TEST(SiteIsolation, PopupNavigationWithWebsiteDataStoreOfOpenerKeepsOpener)
{
    auto server = popupDataStoreServer();
    RetainPtr dataStore = nonPersistentDataStoreWithHTTPSProxy(server);
    RetainPtr configuration = server.httpsProxyConfiguration();
    enableSiteIsolation(configuration.get());

    auto useDataStore = ^(WKWebpagePreferences *preferences) {
        preferences._websiteDataStore = dataStore.get();
    };
    auto [opener, opened] = openerAndOpenedViewsWithMainFramePolicies(configuration.get(), useDataStore, useDataStore);

    EXPECT_EQ([opened.webView _webProcessIdentifier], [opener.webView _webProcessIdentifier]);
    [opened.webView evaluateJavaScript:@"alert(!!window.opener)" completionHandler:nil];
    EXPECT_WK_STREQ([opened.uiDelegate waitForAlert], "true");
}

#if PLATFORM(MAC)

TEST(SiteIsolation, IgnoresNonWheelEventsAppliesToCrossOriginIframe)
{
    HTTPServer server({
        { "/mainframe"_s, { "<iframe src='https://webkit.org/iframe'></iframe>"_s } },
        { "/iframe"_s, { "<body style='height: 2000px'>subframe text</body>"_s } }
    }, HTTPServer::Protocol::HttpsProxy);

    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegate(server, CGRectMake(0, 0, 800, 600));
    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/mainframe"]]];
    [navigationDelegate waitForDidFinishNavigation];

    RetainPtr childFrame = [webView firstChildFrame];
    [webView objectByEvaluatingJavaScript:@"window.mouseMoveCount = 0; window.lastMouseMoveX = 0; addEventListener('mousemove', event => { window.mouseMoveCount++; window.lastMouseMoveX = event.clientX; }); true" inFrame:childFrame.get()];

    [webView mouseMoveToPoint:[webView convertPoint:NSMakePoint(100, 100) toView:nil] withFlags:0];
    EXPECT_TRUE(Util::waitFor([&] {
        return [[webView objectByEvaluatingJavaScript:@"window.mouseMoveCount" inFrame:childFrame.get()] intValue] > 0;
    }));

    int countBeforeScroll = [[webView objectByEvaluatingJavaScript:@"window.mouseMoveCount" inFrame:childFrame.get()] intValue];
    int xForMoveTo100 = [[webView objectByEvaluatingJavaScript:@"window.lastMouseMoveX" inFrame:childFrame.get()] intValue];

    [webView _setIgnoresNonWheelEvents:YES];

    [webView objectByEvaluatingJavaScript:@"scrollTo(0, 500); true" inFrame:childFrame.get()];
    EXPECT_TRUE(Util::waitFor([&] {
        return [[webView objectByEvaluatingJavaScript:@"window.scrollY" inFrame:childFrame.get()] intValue] == 500;
    }));

    [webView mouseMoveToPoint:[webView convertPoint:NSMakePoint(150, 100) toView:nil] withFlags:0];
    [webView _setIgnoresNonWheelEvents:NO];
    [webView mouseMoveToPoint:[webView convertPoint:NSMakePoint(200, 100) toView:nil] withFlags:0];
    EXPECT_TRUE(Util::waitFor([&] {
        return [[webView objectByEvaluatingJavaScript:@"window.lastMouseMoveX" inFrame:childFrame.get()] intValue] == xForMoveTo100 + 100;
    }));

    EXPECT_EQ(countBeforeScroll + 1, [[webView objectByEvaluatingJavaScript:@"window.mouseMoveCount" inFrame:childFrame.get()] intValue]);
}

#endif // PLATFORM(MAC)

#if PLATFORM(IOS_FAMILY)

static void sendInspectorNodeSearchGesture(WKContentView *contentView, CGPoint location, UIGestureRecognizerState state)
{
    RetainPtr gestureRecognizer = adoptNS([[SiteIsolationInspectorNodeSearchGestureRecognizer alloc] init]);
    [gestureRecognizer setTestLocation:location];
    [gestureRecognizer setTestState:state];
    [contentView _inspectorNodeSearchRecognized:gestureRecognizer.get()];
}

static NSUInteger countInspectorNodeSearchGestureRecognizers(UIView *view)
{
    NSUInteger count = 0;
    for (UIGestureRecognizer *recognizer in view.gestureRecognizers) {
        if ([NSStringFromClass([recognizer class]) isEqualToString:@"WKInspectorNodeSearchGestureRecognizer"])
            ++count;
    }
    return count;
}

TEST(SiteIsolation, InspectorNodeSearchMovesMouseInCrossOriginIframe)
{
    HTTPServer server({
        { "/mainframe"_s, { "<meta name='viewport' content='width=device-width, initial-scale=1'><body style='margin: 0'>"
            "<div id='mainTarget' style='width: 100px; height: 100px;'></div>"
            "<iframe style='position: absolute; left: 100px; top: 100px; width: 300px; height: 100px; border: none;' src='https://domain2.com/subframe'></iframe>"
            "<iframe style='position: absolute; left: 100px; top: 200px; width: 300px; height: 100px; border: none;' src='https://domain1.com/middle'></iframe>"
            "<script>window.mouseMoveTarget = ''; addEventListener('mousemove', event => { window.mouseMoveTarget = event.target.id; });</script></body>"_s } },
        { "/subframe"_s, { "<body style='margin: 0'><div id='target' style='width: 300px; height: 100px;'></div><script>window.mouseMoveTarget = ''; addEventListener('mousemove', event => { window.mouseMoveTarget = event.target.id; });</script></body>"_s } },
        { "/middle"_s, { "<body style='margin: 0'><iframe style='position: absolute; left: 0; top: 0; width: 300px; height: 100px; border: none;' src='https://domain3.com/nested'></iframe></body>"_s } },
        { "/nested"_s, { "<body style='margin: 0'><div id='nestedTarget' style='width: 300px; height: 100px;'></div><script>window.mouseMoveTarget = ''; addEventListener('mousemove', event => { window.mouseMoveTarget = event.target.id; });</script></body>"_s } },
    }, HTTPServer::Protocol::HttpsProxy);

    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegate(server, CGRectMake(0, 0, 400, 400));
    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://domain1.com/mainframe"]]];
    [navigationDelegate waitForDidFinishNavigation];
    [webView waitForNextPresentationUpdate];

    RetainPtr<WKFrameInfo> directCrossOriginFrame;
    RetainPtr<WKFrameInfo> nestedCrossOriginFrame;
    EXPECT_TRUE(Util::waitFor([&] {
        for (_WKFrameTreeNode *child in [webView mainFrame].childFrames) {
            if ([child.info.request.URL.host isEqualToString:@"domain2.com"])
                directCrossOriginFrame = child.info;
            else if ([child.info.request.URL.host isEqualToString:@"domain1.com"] && child.childFrames.count)
                nestedCrossOriginFrame = child.childFrames.firstObject.info;
        }
        return directCrossOriginFrame && nestedCrossOriginFrame
            && [[webView objectByEvaluatingJavaScript:@"!!document.getElementById('target')" inFrame:directCrossOriginFrame.get()] boolValue]
            && [[webView objectByEvaluatingJavaScript:@"!!document.getElementById('nestedTarget')" inFrame:nestedCrossOriginFrame.get()] boolValue];
    }));

    RetainPtr contentView = [webView wkContentView];
    [contentView _enableInspectorNodeSearch];
    [contentView _enableInspectorNodeSearch];
    EXPECT_EQ(countInspectorNodeSearchGestureRecognizers(contentView.get()), 1u);

    sendInspectorNodeSearchGesture(contentView.get(), CGPointMake(50, 50), UIGestureRecognizerStateChanged);
    EXPECT_TRUE(Util::waitFor([&] {
        return [[webView objectByEvaluatingJavaScript:@"window.mouseMoveTarget"] isEqualToString:@"mainTarget"];
    }));

    sendInspectorNodeSearchGesture(contentView.get(), CGPointMake(250, 150), UIGestureRecognizerStateChanged);
    EXPECT_TRUE(Util::waitFor([&] {
        return [[webView objectByEvaluatingJavaScript:@"window.mouseMoveTarget" inFrame:directCrossOriginFrame.get()] isEqualToString:@"target"];
    }));

    sendInspectorNodeSearchGesture(contentView.get(), CGPointMake(250, 250), UIGestureRecognizerStateChanged);
    EXPECT_TRUE(Util::waitFor([&] {
        return [[webView objectByEvaluatingJavaScript:@"window.mouseMoveTarget" inFrame:nestedCrossOriginFrame.get()] isEqualToString:@"nestedTarget"];
    }));

    sendInspectorNodeSearchGesture(contentView.get(), CGPointMake(250, 150), UIGestureRecognizerStateEnded);
    [contentView _disableInspectorNodeSearch];
    EXPECT_EQ(countInspectorNodeSearchGestureRecognizers(contentView.get()), 0u);
}

#endif // PLATFORM(IOS_FAMILY)

#if PLATFORM(IOS_FAMILY) && ENABLE(IPC_TESTING_API)

// When a web process's hit test reaches a frame hosted by another process, it replies with that frame and the point in
// its coordinates, and the UI process re-sends the request there. A web process controls that reply, so the UI process
// must only follow it to a frame inside the part of this page that the replying process hosts.

static RetainPtr<WKWebViewConfiguration> ipcTestingConfiguration(const HTTPServer& server)
{
    RetainPtr configuration = server.httpsProxyConfiguration();
    setFeatureEnabled(configuration.get(), @"IPCTestingAPIEnabled", true);
    setFeatureEnabled(configuration.get(), @"IgnoreInvalidMessageWhenIPCTestingAPIEnabled", true);
    return configuration;
}

static RetainPtr<NSString> ipcFrameIdentifier(TestWKWebView *webView, WKFrameInfo *frame = nil)
{
    return [webView stringByEvaluatingJavaScript:@"IPC.frameID[0].toString()" inFrame:frame];
}

// Counts the requests with the given message name that the frame's process receives. If a target frame is given, answers
// each one as if the point were over that frame, hosted by another process. The reply arguments are a JavaScript array
// expression in which `remote` stands for the encoded RemoteUserInputEventData.
static void countRequestsAndForgeRedispatch(TestWKWebView *webView, NSString *messageName, NSString *forgedTargetFrameID = nil, NSString *replyArguments = nil)
{
    [webView objectByEvaluatingJavaScript:[NSString stringWithFormat:@"window.requestCounts = window.requestCounts ?? { };"
        "window.requestCounts['%1$@'] = 0;"
        "IPC.addIncomingMessageListener('UI', message => {"
        "    if (message.name !== IPC.messages['%1$@'].name)"
        "        return;"
        "    ++window.requestCounts['%1$@'];"
        "    const target = '%2$@';"
        "    if (!target || message.listenerID === undefined)"
        "        return;"
        "    const remote = ["
        "        { type: 'FrameID', value: [BigInt(target)] },"
        "        { type: 'double', value: 10 },"
        "        { type: 'double', value: 10 },"
        "    ];"
        "    IPC.sendMessage('UI', message.listenerID, IPC.messages['%1$@Reply'].name, %3$@);"
        "}); true", messageName, forgedTargetFrameID ?: @"", replyArguments ?: @"[]"]];
}

static int redispatchRequestCount(TestWKWebView *webView, NSString *messageName)
{
    return [[webView objectByEvaluatingJavaScript:[NSString stringWithFormat:@"window.requestCounts['%@']", messageName]] intValue];
}

static NSString * const positionInformationRequest = @"WebPage_RequestPositionInformation";
static NSString * const positionInformationRedispatchReply = @"[{ type: 'uint8_t', value: 1 }, ...remote]";

static RetainPtr<NSString> takeInvalidMessageStringForTesting(TestWKWebView *webView)
{
    return [webView stringByEvaluatingJavaScript:@"(() => {"
        "const reply = IPC.sendSyncMessage('UI', 0, IPC.messages.WebProcessProxy_TakeInvalidMessageStringForTesting.name, 1000, []);"
        "return reply?.arguments?.[0]?.value ?? '';"
        "})()"];
}

TEST(SiteIsolation, PositionInformationRedispatchToTheSourceFrameIsRejected)
{
    HTTPServer server({
        { "/mainframe"_s, { mainFrameTextWithCrossOriginIframe } },
        { "/iframe"_s, { "<body>subframe text</body>"_s } }
    }, HTTPServer::Protocol::HttpsProxy);

    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegate(ipcTestingConfiguration(server), CGRectMake(0, 0, 800, 600));
    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/mainframe"]]];
    [navigationDelegate waitForDidFinishNavigation];

    // Following this reply would send the same request back to the same process, forever.
    countRequestsAndForgeRedispatch(webView.get(), positionInformationRequest, ipcFrameIdentifier(webView.get()).get(), positionInformationRedispatchReply);
    [webView _requestActivatedElementAtPosition:CGPointMake(10, 10) completionBlock:^(_WKActivatedElementInfo *) { }];

    EXPECT_TRUE(Util::waitFor([&] {
        return redispatchRequestCount(webView.get(), positionInformationRequest) >= 1;
    }));
    Util::runFor(0.5_s);
    EXPECT_EQ(1, redispatchRequestCount(webView.get(), positionInformationRequest));
    EXPECT_TRUE([takeInvalidMessageStringForTesting(webView.get()) containsString:@"Message check failed"]);
}

TEST(SiteIsolation, PositionInformationRedispatchToFrameInAnotherPageIsRejected)
{
    HTTPServer server({
        { "/mainframe"_s, { mainFrameTextWithCrossOriginIframe } },
        { "/iframe"_s, { "<body>subframe text</body>"_s } },
        { "/other"_s, { "<body>another page</body>"_s } }
    }, HTTPServer::Protocol::HttpsProxy);

    RetainPtr configuration = ipcTestingConfiguration(server);
    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegate(configuration, CGRectMake(0, 0, 800, 600));
    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/mainframe"]]];
    [navigationDelegate waitForDidFinishNavigation];

    auto [otherWebView, otherNavigationDelegate] = siteIsolatedViewAndDelegate(configuration, CGRectMake(0, 0, 800, 600));
    [otherWebView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://apple.com/other"]]];
    [otherNavigationDelegate waitForDidFinishNavigation];
    EXPECT_NE([webView _webProcessIdentifier], [otherWebView _webProcessIdentifier]);

    countRequestsAndForgeRedispatch(otherWebView.get(), positionInformationRequest);
    countRequestsAndForgeRedispatch(webView.get(), positionInformationRequest, ipcFrameIdentifier(otherWebView.get()).get(), positionInformationRedispatchReply);
    [webView _requestActivatedElementAtPosition:CGPointMake(10, 10) completionBlock:^(_WKActivatedElementInfo *) { }];

    EXPECT_TRUE(Util::waitFor([&] {
        return redispatchRequestCount(webView.get(), positionInformationRequest) >= 1;
    }));
    Util::runFor(0.5_s);
    EXPECT_EQ(0, redispatchRequestCount(otherWebView.get(), positionInformationRequest));
    EXPECT_TRUE([takeInvalidMessageStringForTesting(webView.get()) containsString:@"Message check failed"]);
}

using SendRedispatchRequest = void (^)(TestWKWebView *);

// Each request below is answered with the frame it was sent to. Following that reply would send the
// same request back to the same process, forever.
static void expectRedispatchToTheSourceFrameIsRejected(NSString *messageName, NSString *replyArguments, SendRedispatchRequest sendRequest)
{
    HTTPServer server({
        { "/mainframe"_s, { mainFrameTextWithCrossOriginIframe } },
        { "/iframe"_s, { "<body>subframe text</body>"_s } }
    }, HTTPServer::Protocol::HttpsProxy);

    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegate(ipcTestingConfiguration(server), CGRectMake(0, 0, 800, 600));
    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/mainframe"]]];
    [navigationDelegate waitForDidFinishNavigation];

    countRequestsAndForgeRedispatch(webView.get(), messageName, ipcFrameIdentifier(webView.get()).get(), replyArguments);
    sendRequest(webView.get());

    EXPECT_TRUE(Util::waitFor([&] {
        return redispatchRequestCount(webView.get(), messageName) >= 1;
    }));
    Util::runFor(0.5_s);
    EXPECT_EQ(1, redispatchRequestCount(webView.get(), messageName));
    EXPECT_TRUE([takeInvalidMessageStringForTesting(webView.get()) containsString:@"Message check failed"]);
}

// IntPoint, GestureType, GestureRecognizerState and OptionSet<SelectionFlags>, then std::optional<RemoteUserInputEventData>.
static NSString * const gestureSelectionRedispatchReply = @"[{ type: 'int32_t', value: 0 }, { type: 'int32_t', value: 0 }, { type: 'uint8_t', value: 0 }, { type: 'uint8_t', value: 0 }, { type: 'uint8_t', value: 0 }, { type: 'bool', value: 1 }, ...remote]";
static NSString * const optionalRedispatchReply = @"[{ type: 'bool', value: 1 }, ...remote]";
static NSString * const optionalFrameIDRedispatchReply = @"[{ type: 'bool', value: 1 }, remote[0]]";

TEST(SiteIsolation, SelectWithGestureRedispatchToTheSourceFrameIsRejected)
{
    expectRedispatchToTheSourceFrameIsRejected(@"WebPage_SelectWithGesture", gestureSelectionRedispatchReply, ^(TestWKWebView *webView) {
        [[webView textInputContentView] changeSelectionWithGestureAt:CGPointMake(10, 10) withGesture:UIWKGestureLoupe withState:UIGestureRecognizerStateBegan];
    });
}

TEST(SiteIsolation, SelectPositionAtPointRedispatchToTheSourceFrameIsRejected)
{
    expectRedispatchToTheSourceFrameIsRejected(@"WebPage_SelectPositionAtPoint", optionalRedispatchReply, ^(TestWKWebView *webView) {
        [[webView textInputContentView] selectPositionAtPoint:CGPointMake(10, 10) completionHandler:^{ }];
    });
}

TEST(SiteIsolation, SelectTextWithGranularityAtPointRedispatchToTheSourceFrameIsRejected)
{
    expectRedispatchToTheSourceFrameIsRejected(@"WebPage_SelectTextWithGranularityAtPoint", @"[{ type: 'bool', value: 1 }, ...remote, { type: 'bool', value: 0 }]", ^(TestWKWebView *webView) {
        [[webView textInputContentView] selectTextWithGranularity:UITextGranularityWord atPoint:CGPointMake(10, 10) completionHandler:^{ }];
    });
}

TEST(SiteIsolation, SelectPositionAtBoundaryWithDirectionRedispatchToTheSourceFrameIsRejected)
{
    expectRedispatchToTheSourceFrameIsRejected(@"WebPage_SelectPositionAtBoundaryWithDirection", optionalRedispatchReply, ^(TestWKWebView *webView) {
        [[webView textInputContentView] selectPositionAtBoundary:UITextGranularityWord inDirection:UITextStorageDirectionForward fromPoint:CGPointMake(10, 10) completionHandler:^{ }];
    });
}

TEST(SiteIsolation, PrepareSelectionForContextMenuRedispatchToTheSourceFrameIsRejected)
{
    expectRedispatchToTheSourceFrameIsRejected(@"WebPage_PrepareSelectionForContextMenuWithLocationInView", @"[{ type: 'uint8_t', value: 1 }, ...remote]", ^(TestWKWebView *webView) {
        [webView selectTextForContextMenuWithLocationInView:CGPointMake(10, 10) completion:^(BOOL) { }];
    });
}

TEST(SiteIsolation, SelectWithTwoTouchesRedispatchToTheSourceFrameIsRejected)
{
    expectRedispatchToTheSourceFrameIsRejected(@"WebPage_SelectWithTwoTouches", gestureSelectionRedispatchReply, ^(TestWKWebView *webView) {
        [[webView textInputContentView] changeSelectionWithTouchesFrom:CGPointMake(10, 10) to:CGPointMake(20, 10) withGesture:UIWKGestureLoupe withState:UIGestureRecognizerStateEnded];
    });
}

// The tap tests that WebKitTestRunner can drive are layout tests in http/tests/site-isolation/ios. It can't make a highlight
// long press click an element, and a window it opens takes the taps meant for its opener, so these stay here.

TEST(SiteIsolation, SyntheticClickRedispatchToTheSourceFrameIsRejected)
{
    expectRedispatchToTheSourceFrameIsRejected(@"WebPage_AttemptSyntheticClick", optionalRedispatchReply, ^(TestWKWebView *webView) {
        [webView _simulateElementAction:_WKElementActionTypeOpen atLocation:CGPointMake(10, 10)];
    });
}

TEST(SiteIsolation, InspectorNodeSearchMovedToPositionRedispatchToTheSourceFrameIsRejected)
{
    expectRedispatchToTheSourceFrameIsRejected(@"WebPage_InspectorNodeSearchMovedToPosition", optionalRedispatchReply, ^(TestWKWebView *webView) {
        [[webView wkContentView] _enableInspectorNodeSearch];
        sendInspectorNodeSearchGesture([webView wkContentView], CGPointMake(10, 10), UIGestureRecognizerStateChanged);
    });
}

TEST(SiteIsolation, InspectorNodeSearchEndedAtPositionRedispatchToTheSourceFrameIsRejected)
{
    expectRedispatchToTheSourceFrameIsRejected(@"WebPage_InspectorNodeSearchEndedAtPosition", optionalRedispatchReply, ^(TestWKWebView *webView) {
        [[webView wkContentView] _enableInspectorNodeSearch];
        sendInspectorNodeSearchGesture([webView wkContentView], CGPointMake(10, 10), UIGestureRecognizerStateEnded);
    });
}

// Each request below is answered with another web view's main frame. Following that reply would send the request on with
// the other page's frame, and a tap commit would also mark that frame as user activated.
static void expectRedispatchToFrameInAnotherPageIsRejected(NSString *messageName, NSString *replyArguments, SendRedispatchRequest sendRequest)
{
    HTTPServer server({
        { "/mainframe"_s, { mainFrameTextWithCrossOriginIframe } },
        { "/iframe"_s, { "<body>subframe text</body>"_s } },
        { "/other"_s, { "<body>another page</body>"_s } }
    }, HTTPServer::Protocol::HttpsProxy);

    RetainPtr configuration = ipcTestingConfiguration(server);
    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegate(configuration, CGRectMake(0, 0, 800, 600));
    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/mainframe"]]];
    [navigationDelegate waitForDidFinishNavigation];

    auto [otherWebView, otherNavigationDelegate] = siteIsolatedViewAndDelegate(configuration, CGRectMake(0, 0, 800, 600));
    [otherWebView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://apple.com/other"]]];
    [otherNavigationDelegate waitForDidFinishNavigation];
    EXPECT_NE([webView _webProcessIdentifier], [otherWebView _webProcessIdentifier]);

    countRequestsAndForgeRedispatch(otherWebView.get(), messageName);
    countRequestsAndForgeRedispatch(webView.get(), messageName, ipcFrameIdentifier(otherWebView.get()).get(), replyArguments);
    sendRequest(webView.get());

    EXPECT_TRUE(Util::waitFor([&] {
        return redispatchRequestCount(webView.get(), messageName) >= 1;
    }));
    Util::runFor(0.5_s);
    EXPECT_EQ(1, redispatchRequestCount(webView.get(), messageName));
    EXPECT_EQ(0, redispatchRequestCount(otherWebView.get(), messageName));
    EXPECT_TRUE([takeInvalidMessageStringForTesting(webView.get()) containsString:@"Message check failed"]);
}

static void sendPotentialTap(TestWKWebView *webView)
{
    [[webView wkContentView] _singleTapIdentified:[webView _singleTapGestureRecognizer]];
}

TEST(SiteIsolation, PotentialTapRedispatchToFrameInAnotherPageIsRejected)
{
    expectRedispatchToFrameInAnotherPageIsRejected(@"WebPage_PotentialTapAtPosition", optionalRedispatchReply, ^(TestWKWebView *webView) {
        sendPotentialTap(webView);
    });
}

TEST(SiteIsolation, CommitPotentialTapRedispatchToFrameInAnotherPageIsRejected)
{
    expectRedispatchToFrameInAnotherPageIsRejected(@"WebPage_CommitPotentialTap", optionalFrameIDRedispatchReply, ^(TestWKWebView *webView) {
        RetainPtr gestureRecognizer = [webView _singleTapGestureRecognizer];
        // A tap commit needs the layer tree transaction from the start of the interaction, which a touch would have recorded.
        [webView _simulateDoubleClickAtLocation:CGPointMake(10, 10)];
        sendPotentialTap(webView);
        [[webView wkContentView] _singleTapRecognized:gestureRecognizer.get()];
    });
}

TEST(SiteIsolation, InspectorNodeSearchMovedToPositionRedispatchToFrameInAnotherPageIsRejected)
{
    expectRedispatchToFrameInAnotherPageIsRejected(@"WebPage_InspectorNodeSearchMovedToPosition", optionalRedispatchReply, ^(TestWKWebView *webView) {
        [[webView wkContentView] _enableInspectorNodeSearch];
        sendInspectorNodeSearchGesture([webView wkContentView], CGPointMake(10, 10), UIGestureRecognizerStateChanged);
    });
}

TEST(SiteIsolation, InspectorNodeSearchEndedAtPositionRedispatchToFrameInAnotherPageIsRejected)
{
    expectRedispatchToFrameInAnotherPageIsRejected(@"WebPage_InspectorNodeSearchEndedAtPosition", optionalRedispatchReply, ^(TestWKWebView *webView) {
        [[webView wkContentView] _enableInspectorNodeSearch];
        sendInspectorNodeSearchGesture([webView wkContentView], CGPointMake(10, 10), UIGestureRecognizerStateEnded);
    });
}

#if ENABLE(DRAG_SUPPORT) && !PLATFORM(MACCATALYST)

// The drag starting from a layout test is covered by http/tests/site-isolation/ios/drag-start-redispatch-to-the-source-frame-is-rejected.html.
// A layout test can't add items to a drag in progress, so this one stays here.
TEST(SiteIsolation, RequestAdditionalItemsForDragSessionRedispatchToTheSourceFrameIsRejected)
{
    HTTPServer server({
        { "/mainframe"_s, { "<body style='margin: 0'><div draggable='true' style='width: 100px; height: 100px;' ondragstart='event.dataTransfer.setData(\"text/plain\", \"dragged\")'>drag me</div></body>"_s } }
    }, HTTPServer::Protocol::HttpsProxy);

    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegate(ipcTestingConfiguration(server), CGRectMake(0, 0, 800, 600));
    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/mainframe"]]];
    [navigationDelegate waitForDidFinishNavigation];

    // DragInitiationResult's RemoteFrameData (variant index 1): the target frame, then the client and global positions.
    static NSString * const additionalItemsRequest = @"WebPage_RequestAdditionalItemsForDragSession";
    static NSString * const dragRedispatchReply = @"[{ type: 'uint8_t', value: 1 }, remote[0], { type: 'int32_t', value: 10 }, { type: 'int32_t', value: 10 }, { type: 'int32_t', value: 10 }, { type: 'int32_t', value: 10 }]";

    // Additional items can only be requested once a drag has started, so only that request gets a forged reply.
    countRequestsAndForgeRedispatch(webView.get(), additionalItemsRequest, ipcFrameIdentifier(webView.get()).get(), dragRedispatchReply);
    RetainPtr simulator = adoptNS([[DragAndDropSimulator alloc] initWithWebView:webView.get()]);
    [simulator runFrom:CGPointMake(50, 50) to:CGPointMake(50, 300) additionalItemRequestLocations:@{ @0.5: [NSValue valueWithCGPoint:CGPointMake(50, 50)] }];

    EXPECT_TRUE(Util::waitFor([&] {
        return redispatchRequestCount(webView.get(), additionalItemsRequest) >= 1;
    }));
    Util::runFor(0.5_s);
    EXPECT_EQ(1, redispatchRequestCount(webView.get(), additionalItemsRequest));
    EXPECT_TRUE([takeInvalidMessageStringForTesting(webView.get()) containsString:@"Message check failed"]);
}

#endif // ENABLE(DRAG_SUPPORT) && !PLATFORM(MACCATALYST)

#endif // PLATFORM(IOS_FAMILY) && ENABLE(IPC_TESTING_API)

//  Tests for frame-targeted data queries
#if PLATFORM(MAC)

struct CrossSiteChildFrame {
    RetainPtr<TestWKWebView> webView;
    RetainPtr<TestNavigationDelegate> navigationDelegate;
    WKRetainPtr<WKFrameRef> frame;
    bool mainFrameFinished { false };
};

static bool loadCrossSiteChildFrame(CrossSiteChildFrame& child, const HTTPServer& server)
{
    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegate(server, CGRectMake(0, 0, 800, 600));
    child.webView = webView;
    child.navigationDelegate = navigationDelegate;

    WKPageLoaderClientV0 loaderClient;
    zeroBytes(loaderClient);
    loaderClient.base.version = 0;
    loaderClient.base.clientInfo = &child;
    loaderClient.didFinishLoadForFrame = [](WKPageRef, WKFrameRef frame, WKTypeRef, const void* clientInfo) {
        auto* child = static_cast<CrossSiteChildFrame*>(const_cast<void*>(clientInfo));
        if (WKFrameIsMainFrame(frame))
            child->mainFrameFinished = true;
        else
            child->frame = frame;
    };
    WKPageSetPageLoaderClient([webView _pageRefForTransitionToWKWebView], &loaderClient.base);

    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/mainframe"]]];
    return Util::waitFor([&] {
        return child.mainFrameFinished && !!child.frame;
    });
}

TEST(SiteIsolation, GetSourceForFrameInCrossSiteIframe)
{
    HTTPServer server({
        { "/mainframe"_s, { "<iframe src='https://webkit.org/iframe'></iframe>"_s } },
        { "/iframe"_s, { "<html><body><!-- iframe-source-marker --><p>iframe</p></body></html>"_s } }
    }, HTTPServer::Protocol::HttpsProxy);

    CrossSiteChildFrame child;
    ASSERT_TRUE(loadCrossSiteChildFrame(child, server));

    struct Result {
        bool done { false };
        RetainPtr<NSString> string;
    } result;
    WKPageGetSourceForFrame([child.webView _pageRefForTransitionToWKWebView], child.frame.get(), &result, [](WKStringRef string, WKErrorRef, void* context) {
        auto* result = static_cast<Result*>(context);
        if (string)
            result->string = bridge_cast(adoptCF(WKStringCopyCFString(kCFAllocatorDefault, string)).get());
        result->done = true;
    });
    EXPECT_TRUE(Util::runFor(&result.done, 10_s));
    EXPECT_TRUE([result.string containsString:@"iframe-source-marker"]);
}

TEST(SiteIsolation, GetMainResourceDataOfCrossSiteIframe)
{
    HTTPServer server({
        { "/mainframe"_s, { "<iframe src='https://webkit.org/iframe'></iframe>"_s } },
        { "/iframe"_s, { "<html><body><!-- iframe-main-resource-marker --><p>iframe</p></body></html>"_s } }
    }, HTTPServer::Protocol::HttpsProxy);

    CrossSiteChildFrame child;
    ASSERT_TRUE(loadCrossSiteChildFrame(child, server));
    pid_t mainFrameProcess = [child.webView _webProcessIdentifier];

    struct Result {
        bool done { false };
        bool hasData { false };
        RetainPtr<NSData> data;
    } result;
    WKFrameGetMainResourceData(child.frame.get(), [](WKDataRef data, WKErrorRef, void* context) {
        auto* result = static_cast<Result*>(context);
        if (data) {
            result->hasData = true;
            result->data = adoptNS([[NSData alloc] initWithBytes:WKDataGetBytes(data) length:WKDataGetSize(data)]);
        }
        result->done = true;
    }, &result);
    EXPECT_TRUE(Util::runFor(&result.done, 10_s));
    EXPECT_TRUE(result.hasData);
    RetainPtr resourceString = adoptNS([[NSString alloc] initWithData:result.data.get() encoding:NSUTF8StringEncoding]);
    EXPECT_TRUE([resourceString containsString:@"iframe-main-resource-marker"]);

    EXPECT_EQ(mainFrameProcess, [child.webView _webProcessIdentifier]);
    EXPECT_WK_STREQ("2", [child.webView stringByEvaluatingJavaScript:@"String(1 + 1)"]);
}

TEST(SiteIsolation, GetResourceDataFromCrossSiteIframe)
{
    HTTPServer server({
        { "/mainframe"_s, { "<iframe src='https://webkit.org/iframe'></iframe>"_s } },
        { "/iframe"_s, { "<script src='/iframe-resource.js'></script>"_s } },
        { "/iframe-resource.js"_s, { { { "Content-Type"_s, "text/javascript"_s } }, "// iframe-subresource-marker"_s } }
    }, HTTPServer::Protocol::HttpsProxy);

    CrossSiteChildFrame child;
    ASSERT_TRUE(loadCrossSiteChildFrame(child, server));
    pid_t mainFrameProcess = [child.webView _webProcessIdentifier];

    struct Result {
        bool done { false };
        bool hasData { false };
        RetainPtr<NSData> data;
    } result;
    WKRetainPtr<WKURLRef> resourceURL = adoptWK(WKURLCreateWithUTF8CString("https://webkit.org/iframe-resource.js"));
    WKFrameGetResourceData(child.frame.get(), resourceURL.get(), [](WKDataRef data, WKErrorRef, void* context) {
        auto* result = static_cast<Result*>(context);
        if (data) {
            result->hasData = true;
            result->data = adoptNS([[NSData alloc] initWithBytes:WKDataGetBytes(data) length:WKDataGetSize(data)]);
        }
        result->done = true;
    }, &result);
    EXPECT_TRUE(Util::runFor(&result.done, 10_s));
    EXPECT_TRUE(result.hasData);
    RetainPtr resourceString = adoptNS([[NSString alloc] initWithData:result.data.get() encoding:NSUTF8StringEncoding]);
    EXPECT_TRUE([resourceString containsString:@"iframe-subresource-marker"]);

    EXPECT_EQ(mainFrameProcess, [child.webView _webProcessIdentifier]);
    EXPECT_WK_STREQ("2", [child.webView stringByEvaluatingJavaScript:@"String(1 + 1)"]);
}

#endif // PLATFORM(MAC)

TEST(SiteIsolation, TopCloseFromCrossOriginIframeRunsMainFrameBeforeUnload)
{
    HTTPServer server({
        { "/mainframe"_s, { "<body><script>onbeforeunload = () => { window.ranBeforeUnload = true }</script><iframe src='https://webkit.org/iframe'></iframe></body>"_s } },
        { "/iframe"_s, { "<body>iframe</body>"_s } },
    }, HTTPServer::Protocol::HttpsProxy);

    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegate(server);
    RetainPtr uiDelegate = adoptNS([BeforeUnloadUIDelegate new]);
    __block bool didClose = false;
    [uiDelegate setWebViewDidClose:^(WKWebView *) {
        didClose = true;
    }];
    [webView setUIDelegate:uiDelegate.get()];

    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/mainframe"]]];
    [navigationDelegate waitForDidFinishNavigation];
    RetainPtr childFrame = [webView firstChildFrame];
    EXPECT_NE(childFrame.get()._processIdentifier, [webView _webProcessIdentifier]);

    [webView objectByEvaluatingJavaScriptWithUserGesture:@"top.close(); true" inFrame:childFrame.get()];
    Util::run(&didClose);
    EXPECT_TRUE([[webView objectByEvaluatingJavaScript:@"!!window.ranBeforeUnload"] boolValue]);
}

TEST(SiteIsolation, BeforeUnloadPanelBlockedForFrameNestedInCrossOriginIframe)
{
    HTTPServer server({
        { "/mainframe"_s, { "<iframe src='https://webkit.org/middle'></iframe>"_s } },
        { "/middle"_s, { "<iframe src='https://example.com/inner'></iframe>"_s } },
        { "/inner"_s, { "<body><script>onbeforeunload = event => { event.preventDefault(); }</script>inner</body>"_s } },
        { "/next"_s, { "next"_s } },
    }, HTTPServer::Protocol::HttpsProxy);

    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegate(server);
    RetainPtr uiDelegate = adoptNS([SiteIsolationBeforeUnloadPanelCounter new]);
    [webView setUIDelegate:uiDelegate.get()];

    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/mainframe"]]];
    [navigationDelegate waitForDidFinishNavigation];

    RetainPtr mainFrame = [webView mainFrame];
    ASSERT_EQ(mainFrame.get().childFrames.count, 1u);
    _WKFrameTreeNode *middleFrame = mainFrame.get().childFrames[0];
    ASSERT_EQ(middleFrame.childFrames.count, 1u);
    _WKFrameTreeNode *innerFrame = middleFrame.childFrames[0];
    EXPECT_WK_STREQ(innerFrame.info.securityOrigin.host, "example.com");
    EXPECT_NE(middleFrame.info._processIdentifier, mainFrame.get().info._processIdentifier);
    EXPECT_EQ(innerFrame.info._processIdentifier, mainFrame.get().info._processIdentifier);

    [webView objectByEvaluatingJavaScriptWithUserGesture:@"location.href = '/next'; true"];
    [navigationDelegate waitForDidFinishNavigation];
    EXPECT_WK_STREQ([webView URL].path, "/next");
    EXPECT_EQ([uiDelegate panelCount], 0u);
}

TEST(SiteIsolation, CrossOriginEmbedderPolicyBlocksMemoryCachedNavigationInFrameNestedInCrossSiteIframe)
{
    HTTPServer server({
        { "/mainframe"_s, { "<iframe src='https://webkit.org/target'></iframe><iframe src='https://apple.com/embedder'></iframe>"_s } },
        { "/target"_s, { { { "Content-Type"_s, "text/html"_s }, { "Cache-Control"_s, "max-age=3600"_s } }, "target"_s } },
        { "/embedder"_s, { { { "Content-Type"_s, "text/html"_s }, { "Cross-Origin-Embedder-Policy"_s, "require-corp"_s } }, "<body>embedder</body>"_s } },
    }, HTTPServer::Protocol::HttpsProxy);

    RetainPtr configuration = server.httpsProxyConfiguration();
    setFeatureEnabled(configuration.get(), @"SiteIsolationSharedProcessEnabled", false);
    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegate(configuration);
    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/mainframe"]]];
    [navigationDelegate waitForDidFinishNavigation];

    RetainPtr mainFrame = [webView mainFrame];
    ASSERT_EQ(mainFrame.get().childFrames.count, 2u);
    RetainPtr<WKFrameInfo> embedderFrame = mainFrame.get().childFrames[1].info;
    EXPECT_WK_STREQ(embedderFrame.get().securityOrigin.host, "apple.com");
    EXPECT_NE(embedderFrame.get()._processIdentifier, mainFrame.get().childFrames[0].info._processIdentifier);
    size_t requestsBeforeNestedNavigation = server.totalRequests();

    __block bool nestedFrameFinishedLoad = false;
    __block RetainPtr<NSURL> nestedFrameFinishedURL;
    navigationDelegate.get().didFinishLoadWithRequestInFrame = ^(WKWebView *, NSURLRequest *request, WKFrameInfo *frame) {
        if (![frame._parentFrameHandle isEqual:embedderFrame.get()._handle])
            return;
        nestedFrameFinishedURL = request.URL;
        nestedFrameFinishedLoad = true;
    };
    [webView objectByEvaluatingJavaScript:@"let iframe = document.createElement('iframe'); iframe.src = 'https://webkit.org/target'; document.body.appendChild(iframe); true" inFrame:embedderFrame.get()];
    Util::run(&nestedFrameFinishedLoad);

    EXPECT_WK_STREQ([nestedFrameFinishedURL absoluteString], "about:blank");
    _WKFrameTreeNode *nestedFrame = [webView mainFrame].childFrames[1].childFrames.firstObject;
    EXPECT_WK_STREQ(nestedFrame.info.securityOrigin.host, "");
    EXPECT_EQ(server.totalRequests(), requestsBeforeNestedNavigation);
}

#if ENABLE(IPC_TESTING_API)

TEST(SiteIsolation, ClosePageFromIframeProcessIsCheckedAgainstClosePolicy)
{
    HTTPServer server({
        { "/first"_s, { "<body>first</body>"_s } },
        { "/mainframe"_s, { "<body><iframe src='https://webkit.org/iframe'></iframe></body>"_s } },
        { "/iframe"_s, { "<body>iframe</body>"_s } },
    }, HTTPServer::Protocol::HttpsProxy);

    RetainPtr configuration { server.httpsProxyConfiguration() };
    setFeatureEnabled(configuration.get(), @"IPCTestingAPIEnabled", true);
    setFeatureEnabled(configuration.get(), @"IgnoreInvalidMessageWhenIPCTestingAPIEnabled", true);
    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegate(configuration);
    RetainPtr uiDelegate = adoptNS([TestUIDelegate new]);
    __block bool didClose = false;
    [uiDelegate setWebViewDidClose:^(WKWebView *) {
        didClose = true;
    }];
    [webView setUIDelegate:uiDelegate.get()];

    // Script may not close a page that it didn't open once the page has history.
    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/first"]]];
    [navigationDelegate waitForDidFinishNavigation];
    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/mainframe"]]];
    [navigationDelegate waitForDidFinishNavigation];
    RetainPtr childFrame = [webView firstChildFrame];
    EXPECT_NE(childFrame.get()._processIdentifier, [webView _webProcessIdentifier]);

    auto sendClosePage = [&](WKFrameInfo *sender) {
        [webView objectByEvaluatingJavaScript:@"IPC.sendMessage('UI', IPC.pageID, IPC.messages.WebPageProxy_ClosePage.name, []);"
            "IPC.sendSyncMessage('UI', 0, IPC.messages.WebProcessProxy_TakeInvalidMessageStringForTesting.name, 1000, []); true" inFrame:sender];
    };

    sendClosePage(childFrame.get());
    // The main frame's process decides whether to close, and a close it allows is sent from a queued task.
    [webView objectByCallingAsyncFunction:@"await new Promise(resolve => setTimeout(resolve, 0)); return true" withArguments:nil];
    EXPECT_FALSE(didClose);

    sendClosePage(nil);
    Util::run(&didClose);
}

#endif // ENABLE(IPC_TESTING_API)

#if PLATFORM(IOS_FAMILY)

TEST(SiteIsolation, PageScaleReachesCrossOriginIframesAfterZooming)
{
    static constexpr auto iframeHTML = "<body>iframe</body>"_s;
    HTTPServer server({
        { "/mainframe"_s, { "<meta name='viewport' content='width=device-width, initial-scale=1'><body><iframe src='https://webkit.org/iframe'></iframe></body>"_s } },
        { "/iframe"_s, { iframeHTML } },
        { "/iframe2"_s, { iframeHTML } }
    }, HTTPServer::Protocol::HttpsProxy);

    // Give each site its own process, so the iframe added below needs a new one.
    RetainPtr configuration = configurationWithInternals(server);
    setFeatureEnabled(configuration.get(), @"SiteIsolationSharedProcessEnabled", false);
    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegate(configuration, CGRectMake(0, 0, 400, 600));
    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/mainframe"]]];
    [navigationDelegate waitForDidFinishNavigation];
    RetainPtr childFrame = [webView firstChildFrame];
    EXPECT_NE(childFrame.get()._processIdentifier, [webView _webProcessIdentifier]);

    auto pageScale = [&](WKFrameInfo *frame) {
        return [[webView objectByEvaluatingJavaScript:@"internals.pageScaleFactor()" inFrame:frame] doubleValue];
    };

    // Zooming only takes effect once the first layer tree commit has set the scroll view's zoom range.
    [webView waitForNextPresentationUpdate];
    EXPECT_TRUE(Util::waitFor([&] {
        if (std::abs(pageScale(nil) - 2) < 0.01)
            return true;
        [[webView scrollView] setZoomScale:2 animated:NO];
        return false;
    }));
    EXPECT_TRUE(Util::waitFor([&] {
        return std::abs(pageScale(childFrame.get()) - 2) < 0.01;
    }));

    // A process created after zooming has to start out with the page's scale.
    [webView objectByEvaluatingJavaScript:@"let iframe = document.createElement('iframe'); iframe.onload = () => window.addedIframeLoaded = true; iframe.src = 'https://apple.com/iframe'; document.body.appendChild(iframe); true"];
    EXPECT_TRUE(Util::waitFor([&] {
        return [[webView objectByEvaluatingJavaScript:@"!!window.addedIframeLoaded"] boolValue];
    }));
    RetainPtr newChildFrame = [webView secondChildFrame];
    EXPECT_NE(newChildFrame.get()._processIdentifier, childFrame.get()._processIdentifier);
    EXPECT_TRUE(Util::waitFor([&] {
        return std::abs(pageScale(newChildFrame.get()) - 2) < 0.01;
    }));

    // A load committing in an iframe's process keeps the page's scale.
    [webView objectByEvaluatingJavaScript:@"location.href = '/iframe2'; true" inFrame:childFrame.get()];
    EXPECT_TRUE(Util::waitFor([&] {
        return [[webView firstChildFrame].request.URL.path isEqualToString:@"/iframe2"];
    }));
    RetainPtr navigatedChildFrame = [webView firstChildFrame];
    EXPECT_EQ(navigatedChildFrame.get()._processIdentifier, childFrame.get()._processIdentifier);
    EXPECT_TRUE(Util::waitFor([&] {
        return std::abs(pageScale(navigatedChildFrame.get()) - 2) < 0.01;
    }));
}

static UIView *findSiteIsolationContentView(WKWebView *webView)
{
    for (UIView *subview in webView.scrollView.subviews) {
        if ([subview isKindOfClass:NSClassFromString(@"WKContentView")])
            return subview;
    }
    return nil;
}

TEST(SiteIsolation, AnimatedResizeWaitsForCrossSiteIframeToPresent)
{
    HTTPServer server({
        { "/mainframe"_s, { "<body style='margin: 0'><iframe style='width: 50vw; height: 50vh; border: none' src='https://webkit.org/iframe'></iframe></body>"_s } },
        { "/iframe"_s, { "<script>addEventListener('resize', () => { if (!window.resizeTime) window.resizeTime = Date.now(); })</script><body>iframe</body>"_s } },
    }, HTTPServer::Protocol::HttpsProxy);

    RetainPtr configuration = server.httpsProxyConfiguration();
    enableSiteIsolation(configuration.get());
    RetainPtr webView = adoptNS([[SiteIsolationAnimatedResizeWebView alloc] initWithFrame:CGRectMake(0, 0, 800, 600) configuration:configuration.get()]);
    RetainPtr navigationDelegate = adoptNS([TestNavigationDelegate new]);
    [navigationDelegate allowAnyTLSCertificate];
    [webView setNavigationDelegate:navigationDelegate.get()];
    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/mainframe"]]];
    [navigationDelegate waitForDidFinishNavigation];
    [webView waitForNextPresentationUpdate];
    RetainPtr childFrame = [webView firstChildFrame];
    EXPECT_NE(childFrame.get()._processIdentifier, [webView _webProcessIdentifier]);

    // Keep the iframe's process busy long enough to finish well after the main frame's commit,
    // but within the remote frame presentation timeout.
    [webView evaluateJavaScript:@"let end = Date.now() + 200; while (Date.now() < end) { }" inFrame:childFrame.get() inContentWorld:WKContentWorld.pageWorld completionHandler:nil];

    [webView _beginAnimatedResizeWithUpdates:^{
        [webView setFrame:CGRectMake(0, 0, 600, 800)];
    }];
    dispatch_async(mainDispatchQueueSingleton(), ^{
        [webView _endAnimatedResize];
    });
    EXPECT_TRUE(Util::waitFor([&] {
        return [webView animatedResizeCompletionTime];
    }));

    double iframeResizeTime = 0;
    EXPECT_TRUE(Util::waitFor([&] {
        iframeResizeTime = [[webView objectByEvaluatingJavaScript:@"window.resizeTime ?? 0" inFrame:childFrame.get()] doubleValue];
        return iframeResizeTime;
    }));

    EXPECT_LE(iframeResizeTime, [webView animatedResizeCompletionTime]);
}

TEST(SiteIsolation, ResizeWhileHidingContentWaitsForCrossSiteIframeToPresent)
{
    HTTPServer server({
        { "/mainframe"_s, { "<body style='margin: 0'><iframe style='width: 50vw; height: 50vh; border: none' src='https://webkit.org/iframe'></iframe></body>"_s } },
        { "/iframe"_s, { "<script>addEventListener('resize', () => { if (!window.resizeTime) window.resizeTime = Date.now(); })</script><body>iframe</body>"_s } },
    }, HTTPServer::Protocol::HttpsProxy);

    RetainPtr configuration = server.httpsProxyConfiguration();
    enableSiteIsolation(configuration.get());
    RetainPtr webView = adoptNS([[SiteIsolationAnimatedResizeWebView alloc] initWithFrame:CGRectMake(0, 0, 800, 600) configuration:configuration.get()]);
    RetainPtr navigationDelegate = adoptNS([TestNavigationDelegate new]);
    [navigationDelegate allowAnyTLSCertificate];
    [webView setNavigationDelegate:navigationDelegate.get()];
    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/mainframe"]]];
    [navigationDelegate waitForDidFinishNavigation];
    [webView waitForNextPresentationUpdate];
    RetainPtr childFrame = [webView firstChildFrame];
    EXPECT_NE(childFrame.get()._processIdentifier, [webView _webProcessIdentifier]);

    [webView evaluateJavaScript:@"let end = Date.now() + 200; while (Date.now() < end) { }" inFrame:childFrame.get() inContentWorld:WKContentWorld.pageWorld completionHandler:nil];

    [webView _resizeWhileHidingContentWithUpdates:^{
        [webView setFrame:CGRectMake(0, 0, 600, 800)];
    }];
    EXPECT_TRUE(Util::waitFor([&] {
        return [webView animatedResizeCompletionTime];
    }));

    double iframeResizeTime = 0;
    EXPECT_TRUE(Util::waitFor([&] {
        iframeResizeTime = [[webView objectByEvaluatingJavaScript:@"window.resizeTime ?? 0" inFrame:childFrame.get()] doubleValue];
        return iframeResizeTime;
    }));

    EXPECT_LE(iframeResizeTime, [webView animatedResizeCompletionTime]);
    UIView *contentView = findSiteIsolationContentView(webView.get());
    EXPECT_NOT_NULL(contentView);
    EXPECT_FALSE(contentView.hidden);
}

TEST(SiteIsolation, AnimatedResizeCompletesWhenCrossSiteIframeProcessTerminates)
{
    HTTPServer server({
        { "/mainframe"_s, { "<body style='margin: 0'><iframe style='width: 50vw; height: 50vh; border: none' src='https://webkit.org/iframe'></iframe></body>"_s } },
        { "/iframe"_s, { "<body>iframe</body>"_s } },
    }, HTTPServer::Protocol::HttpsProxy);

    RetainPtr configuration = server.httpsProxyConfiguration();
    enableSiteIsolation(configuration.get());
    RetainPtr webView = adoptNS([[SiteIsolationAnimatedResizeWebView alloc] initWithFrame:CGRectMake(0, 0, 800, 600) configuration:configuration.get()]);
    RetainPtr navigationDelegate = adoptNS([TestNavigationDelegate new]);
    [navigationDelegate allowAnyTLSCertificate];
    [webView setNavigationDelegate:navigationDelegate.get()];
    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/mainframe"]]];
    [navigationDelegate waitForDidFinishNavigation];
    [webView waitForNextPresentationUpdate];
    RetainPtr childFrame = [webView firstChildFrame];
    pid_t childFramePID = childFrame.get()._processIdentifier;
    EXPECT_NE(childFramePID, [webView _webProcessIdentifier]);

    [webView evaluateJavaScript:@"let end = Date.now() + 2000; while (Date.now() < end) { }" inFrame:childFrame.get() inContentWorld:WKContentWorld.pageWorld completionHandler:nil];

    [webView _beginAnimatedResizeWithUpdates:^{
        [webView setFrame:CGRectMake(0, 0, 600, 800)];
    }];
    kill(childFramePID, SIGKILL);
    dispatch_async(mainDispatchQueueSingleton(), ^{
        [webView _endAnimatedResize];
    });
    EXPECT_TRUE(Util::waitFor([&] {
        return [webView animatedResizeCompletionTime];
    }));
}

TEST(SiteIsolation, AnimatedResizeCompletesWhenCrossSiteIframeNavigatesCrossSite)
{
    HTTPServer server({
        { "/mainframe"_s, { "<meta name='viewport' content='width=device-width, initial-scale=1'><body style='margin: 0'><iframe style='width: 50vw; height: 50vh; border: none' src='https://webkit.org/iframe'></iframe></body>"_s } },
        { "/iframe"_s, { "<body>iframe</body>"_s } },
        { "/iframe2"_s, { "<body>iframe2</body>"_s } },
    }, HTTPServer::Protocol::HttpsProxy);

    RetainPtr configuration = server.httpsProxyConfiguration();
    enableSiteIsolation(configuration.get());
    setFeatureEnabled(configuration.get(), @"SiteIsolationSharedProcessEnabled", false);
    RetainPtr webView = adoptNS([[SiteIsolationAnimatedResizeWebView alloc] initWithFrame:CGRectMake(0, 0, 800, 600) configuration:configuration.get()]);
    RetainPtr navigationDelegate = adoptNS([TestNavigationDelegate new]);
    [navigationDelegate allowAnyTLSCertificate];
    [webView setNavigationDelegate:navigationDelegate.get()];
    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/mainframe"]]];
    [navigationDelegate waitForDidFinishNavigation];
    [webView waitForNextPresentationUpdate];
    RetainPtr childFrame = [webView firstChildFrame];
    EXPECT_NE(childFrame.get()._processIdentifier, [webView _webProcessIdentifier]);

    [webView _beginAnimatedResizeWithUpdates:^{
        [webView setFrame:CGRectMake(0, 0, 600, 800)];
    }];
    [webView evaluateJavaScript:@"document.querySelector('iframe').src = 'https://apple.com/iframe2'" completionHandler:nil];
    dispatch_async(mainDispatchQueueSingleton(), ^{
        [webView _endAnimatedResize];
    });
    EXPECT_TRUE(Util::waitFor([&] {
        return [webView animatedResizeCompletionTime];
    }));

    RetainPtr<WKFrameInfo> newChildFrame;
    EXPECT_TRUE(Util::waitFor([&] {
        newChildFrame = [webView firstChildFrame];
        return [newChildFrame.get().request.URL.host isEqualToString:@"apple.com"]
            && newChildFrame.get()._processIdentifier != childFrame.get()._processIdentifier
            && newChildFrame.get()._processIdentifier != [webView _webProcessIdentifier];
    }));

    EXPECT_TRUE(Util::waitFor([&] {
        NSArray<NSNumber *> *dimensions = [webView objectByEvaluatingJavaScript:@"[innerWidth, innerHeight]" inFrame:newChildFrame.get()];
        return dimensions.count == 2 && dimensions[0].intValue == 300 && dimensions[1].intValue == 400;
    }));
}

TEST(SiteIsolation, AnimatedResizeTimesOutWaitingForHungCrossSiteIframe)
{
    HTTPServer server({
        { "/mainframe"_s, { "<body style='margin: 0'><iframe style='width: 50vw; height: 50vh; border: none' src='https://webkit.org/iframe'></iframe></body>"_s } },
        { "/iframe"_s, { "<script>addEventListener('resize', () => { if (!window.resizeTime) window.resizeTime = Date.now(); })</script><body>iframe</body>"_s } },
    }, HTTPServer::Protocol::HttpsProxy);

    RetainPtr configuration = server.httpsProxyConfiguration();
    enableSiteIsolation(configuration.get());
    RetainPtr webView = adoptNS([[SiteIsolationAnimatedResizeWebView alloc] initWithFrame:CGRectMake(0, 0, 800, 600) configuration:configuration.get()]);
    RetainPtr navigationDelegate = adoptNS([TestNavigationDelegate new]);
    [navigationDelegate allowAnyTLSCertificate];
    [webView setNavigationDelegate:navigationDelegate.get()];
    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/mainframe"]]];
    [navigationDelegate waitForDidFinishNavigation];
    [webView waitForNextPresentationUpdate];
    RetainPtr childFrame = [webView firstChildFrame];
    EXPECT_NE(childFrame.get()._processIdentifier, [webView _webProcessIdentifier]);

    // Keep the iframe's process busy longer than the remote frame presentation timeout so the
    // resize reveals the view rather than staying hidden indefinitely.
    [webView evaluateJavaScript:@"let end = Date.now() + 1500; while (Date.now() < end) { }" inFrame:childFrame.get() inContentWorld:WKContentWorld.pageWorld completionHandler:nil];

    [webView _resizeWhileHidingContentWithUpdates:^{
        [webView setFrame:CGRectMake(0, 0, 600, 800)];
    }];
    EXPECT_TRUE(Util::waitFor([&] {
        return [webView animatedResizeCompletionTime];
    }));

    UIView *contentView = findSiteIsolationContentView(webView.get());
    EXPECT_NOT_NULL(contentView);
    EXPECT_FALSE(contentView.hidden);

    double iframeResizeTime = 0;
    EXPECT_TRUE(Util::waitFor([&] {
        iframeResizeTime = [[webView objectByEvaluatingJavaScript:@"window.resizeTime ?? 0" inFrame:childFrame.get()] doubleValue];
        return iframeResizeTime;
    }));

    EXPECT_LT([webView animatedResizeCompletionTime], iframeResizeTime);
}

#endif // PLATFORM(IOS_FAMILY)

#if ENABLE(GPU_PROCESS_MODEL)

TEST(SiteIsolation, ModelElementLoadsInCrossOriginIframe)
{
    RetainPtr cube = [NSData dataWithContentsOfURL:[NSBundle.test_resourcesBundle URLForResource:@"cube" withExtension:@"usdz"]];
    ASSERT_TRUE(cube);
    HTTPResponse modelResponse { cube.get() };
    modelResponse.setHeaderField("Content-Type"_s, "model/vnd.usdz+zip"_s);

    HTTPServer server({
        { "/mainframe"_s, { { { "Content-Type"_s, "text/html"_s } }, "<iframe width=400 height=400 src='https://webkit.org/iframe'></iframe>"_s } },
        { "/iframe"_s, { { { "Content-Type"_s, "text/html"_s } }, "<script>window.internals?.disableModelLoadDelaysForTesting();</script>"
            "<model style='width: 300px; height: 300px'><source src='/cube.usdz'></model>"
            "<script>"
            "document.querySelector('model').ready.then(() => { window.modelState = 'ready'; }, (error) => { window.modelState = 'failed: ' + error; });"
            "</script>"_s } },
        { "/cube.usdz"_s, modelResponse },
    }, HTTPServer::Protocol::HttpsProxy);

    RetainPtr configuration = configurationWithInternals(server);
    setFeatureEnabled(configuration.get(), @"ModelElementEnabled", true);
    setFeatureEnabled(configuration.get(), @"WebGPUEnabled", true);

    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegate(configuration, CGRectMake(0, 0, 800, 600));
    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/mainframe"]]];
    [navigationDelegate waitForDidFinishNavigation];

    RetainPtr childFrame = [webView firstChildFrame];
    ASSERT_TRUE(childFrame);
    EXPECT_NE([webView mainFrame].info._processIdentifier, [childFrame _processIdentifier]);

    EXPECT_TRUE(Util::waitFor([&] {
        return [[webView stringByEvaluatingJavaScript:@"window.modelState ?? ''" inFrame:childFrame.get()] length] > 0;
    }));
    EXPECT_WK_STREQ("ready", [webView stringByEvaluatingJavaScript:@"window.modelState ?? ''" inFrame:childFrame.get()]);

    double initialScale = [[webView objectByEvaluatingJavaScript:@"document.querySelector('model').entityTransform.m11" inFrame:childFrame.get()] doubleValue];
    EXPECT_GT(initialScale, 0);

    [webView objectByEvaluatingJavaScript:@"const model = document.querySelector('model'); model.style.width = '150px'; model.style.height = '150px'; true" inFrame:childFrame.get()];
    EXPECT_TRUE(Util::waitFor([&] {
        double scale = [[webView objectByEvaluatingJavaScript:@"document.querySelector('model').entityTransform.m11" inFrame:childFrame.get()] doubleValue];
        return std::abs(scale - initialScale * 0.5) < 0.001;
    }));
}

#endif // ENABLE(GPU_PROCESS_MODEL)

TEST(SiteIsolation, LoginStatusSetStatusRejectedInCrossOriginIframe)
{
    HTTPServer server({
        { "/mainframe"_s, { "<!DOCTYPE html><iframe src='https://webkit.org/iframe'></iframe>"_s } },
        { "/iframe"_s, { "<!DOCTYPE html><body>iframe</body>"_s } }
    }, HTTPServer::Protocol::HttpsProxy);

    RetainPtr configuration = server.httpsProxyConfiguration();
    setFeatureEnabled(configuration.get(), @"LoginStatusAPIEnabled", true);
    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegate(configuration, CGRectMake(0, 0, 800, 600));
    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/mainframe"]]];
    [navigationDelegate waitForDidFinishNavigation];

    RetainPtr childFrame = [webView firstChildFrame];
    EXPECT_WK_STREQ([webView objectByEvaluatingJavaScript:@"typeof navigator.setStatus" inFrame:childFrame.get()], "function");

    NSString *setStatus = @"try { await navigator.setStatus('logged-in'); return 'resolved'; } catch (e) { return 'rejected'; }";
    EXPECT_WK_STREQ([webView objectByCallingAsyncFunction:setStatus withArguments:nil inFrame:childFrame.get() inContentWorld:WKContentWorld.pageWorld], "rejected");
}

#if PLATFORM(IOS_FAMILY) && ENABLE(IPC_TESTING_API) && ENABLE(DRAG_SUPPORT) && !PLATFORM(MACCATALYST)

// DidConcludeDrop clears the drop snapshot state of the process that took the drop, so that an image finishing its load
// after the drop doesn't send a stray edit drag snapshot. A drop into a cross-site iframe leaves that state in the
// iframe's process.
TEST(SiteIsolation, DidConcludeDropReachesCrossOriginIframeProcess)
{
    HTTPServer server({
        { "/mainframe"_s, { "<meta name='viewport' content='width=device-width, initial-scale=1'><body style='margin: 0'><iframe style='position: absolute; left: 100px; top: 100px; width: 300px; height: 200px; border: none;' src='https://webkit.org/iframe'></iframe></body>"_s } },
        { "/iframe"_s, { "<body style='margin: 0'><div id='editor' contenteditable style='width: 300px; height: 100px;'></div></body>"_s } }
    }, HTTPServer::Protocol::HttpsProxy);

    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegate(ipcTestingConfiguration(server), CGRectMake(0, 0, 400, 400));
    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/mainframe"]]];
    [navigationDelegate waitForDidFinishNavigation];
    [webView waitForNextPresentationUpdate];
    RetainPtr childFrame = [webView firstChildFrame];
    EXPECT_NE(childFrame.get()._processIdentifier, [webView _webProcessIdentifier]);

    // Look up the message name once: the lookup is slow in debug builds, and the listener sees every message.
    NSString *countConcludeDrops = @"window.concludeDropCount = 0;"
        "const didConcludeDrop = IPC.messages.WebPage_DidConcludeDrop.name;"
        "IPC.addIncomingMessageListener('UI', message => {"
        "    if (message.name === didConcludeDrop)"
        "        ++window.concludeDropCount;"
        "}); true";
    [webView objectByEvaluatingJavaScript:countConcludeDrops];
    [webView objectByEvaluatingJavaScript:countConcludeDrops inFrame:childFrame.get()];
    auto concludeDropCount = [&](WKFrameInfo *frame) {
        return [[webView objectByEvaluatingJavaScript:@"window.concludeDropCount" inFrame:frame] intValue];
    };

    RetainPtr itemProvider = adoptNS([[NSItemProvider alloc] init]);
    [itemProvider registerObject:@"Hello" visibility:NSItemProviderRepresentationVisibilityAll];
    RetainPtr simulator = adoptNS([[DragAndDropSimulator alloc] initWithWebView:webView.get()]);
    [simulator setExternalItemProviders:@[ itemProvider.get() ]];
    [simulator runFrom:CGPointMake(250, 150) to:CGPointMake(250, 150)];
    EXPECT_WK_STREQ("Hello", [webView stringByEvaluatingJavaScript:@"editor.textContent" inFrame:childFrame.get()]);
    // Like a drop into the main frame, the drop leaves the caret after the dropped text instead of selecting it.
    EXPECT_TRUE([[webView objectByEvaluatingJavaScript:@"getSelection().isCollapsed" inFrame:childFrame.get()] boolValue]);

    EXPECT_TRUE(Util::waitFor([&] {
        return concludeDropCount(childFrame.get()) == 1;
    }));
    EXPECT_EQ(0, concludeDropCount(nil));
}

// On a device, UIKit can conclude a drop after the drag ended, which resets the current drag information. An image that
// finishes loading after that mustn't send a drop snapshot from the iframe's process.
TEST(SiteIsolation, DidConcludeDropAfterDragEndReachesCrossOriginIframeProcess)
{
    std::optional<Connection> heldImageConnection;
    Function<void(Connection)> respond;
    respond = [&](Connection connection) {
        connection.receiveHTTPRequest([&, connection](Vector<char>&& request) {
            if (request.isEmpty())
                return;
            auto path = HTTPServer::parsePath(request);
            if (path == "/image.png"_s) {
                heldImageConnection = connection;
                return;
            }
            auto body = path == "/mainframe"_s
                ? "<meta name='viewport' content='width=device-width, initial-scale=1'><body style='margin: 0'><iframe style='position: absolute; left: 100px; top: 100px; width: 300px; height: 200px; border: none;' src='https://webkit.org/iframe'></iframe></body>"_s
                : "<body style='margin: 0'><div id='editor' contenteditable style='width: 300px; height: 100px;'></div></body>"_s;
            connection.send(HTTPResponse(body).serialize(), [&, connection] {
                respond(connection);
            });
        });
    };
    HTTPServer server([&](Connection connection) {
        respond(connection);
    }, HTTPServer::Protocol::HttpsProxy);

    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegate(ipcTestingConfiguration(server), CGRectMake(0, 0, 400, 400));
    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/mainframe"]]];
    [navigationDelegate waitForDidFinishNavigation];
    [webView waitForNextPresentationUpdate];
    RetainPtr childFrame = [webView firstChildFrame];
    EXPECT_NE(childFrame.get()._processIdentifier, [webView _webProcessIdentifier]);

    // Look up the message names once: the lookup is slow in debug builds, and the listeners see every message.
    NSString *countMessages = @"window.concludeDropCount = 0;"
        "window.editDragSnapshotCount = 0;"
        "const didConcludeDrop = IPC.messages.WebPage_DidConcludeDrop.name;"
        "const didReceiveEditDragSnapshot = IPC.messages.WebPageProxy_DidReceiveEditDragSnapshot.name;"
        "IPC.addIncomingMessageListener('UI', message => {"
        "    if (message.name === didConcludeDrop)"
        "        ++window.concludeDropCount;"
        "});"
        "IPC.addOutgoingMessageListener('UI', message => {"
        "    if (message.name === didReceiveEditDragSnapshot)"
        "        ++window.editDragSnapshotCount;"
        "}); true";
    [webView objectByEvaluatingJavaScript:countMessages];
    [webView objectByEvaluatingJavaScript:countMessages inFrame:childFrame.get()];
    auto count = [&](NSString *name, WKFrameInfo *frame) {
        return [[webView objectByEvaluatingJavaScript:[NSString stringWithFormat:@"window.%@", name] inFrame:frame] intValue];
    };

    // The dropped image keeps loading, so the iframe's process waits for it before sending the drop snapshot.
    RetainPtr itemProvider = adoptNS([[NSItemProvider alloc] init]);
    RetainPtr markup = [@"<img src='https://webkit.org/image.png' width='50' height='50'>" dataUsingEncoding:NSUTF8StringEncoding];
    [itemProvider registerDataRepresentationForTypeIdentifier:UTTypeHTML.identifier visibility:NSItemProviderRepresentationVisibilityAll loadHandler:[markup](void (^completionHandler)(NSData *, NSError *)) -> NSProgress * {
        completionHandler(markup.get(), nil);
        return nil;
    }];
    RetainPtr simulator = adoptNS([[DragAndDropSimulator alloc] initWithWebView:webView.get()]);
    [simulator setDropAnimationTiming:DropAnimationShouldFinishWhenConcludeDropIsCalled];
    [simulator setExternalItemProviders:@[ itemProvider.get() ]];
    [simulator runFrom:CGPointMake(250, 150) to:CGPointMake(250, 150)];
    EXPECT_EQ(1, [[webView objectByEvaluatingJavaScript:@"editor.querySelectorAll('img').length" inFrame:childFrame.get()] intValue]);
    EXPECT_TRUE(Util::waitFor([&] {
        return heldImageConnection.has_value();
    }));

    // The drag ends once the main frame's process, then the iframe's process, replies to DragEnded. Replies arrive in
    // order, so a round trip to each process after that means the drag information has been reset.
    [webView objectByEvaluatingJavaScript:@"true"];
    [webView objectByEvaluatingJavaScript:@"true" inFrame:childFrame.get()];
    [simulator concludeDrop];
    EXPECT_TRUE(Util::waitFor([&] {
        return count(@"concludeDropCount", childFrame.get()) == 1;
    }));
    EXPECT_EQ(0, count(@"concludeDropCount", nil));

    RetainPtr imageData = [NSData dataWithContentsOfURL:[NSBundle.test_resourcesBundle URLForResource:@"400x400-green" withExtension:@"png"]];
    heldImageConnection->send(HTTPResponse({ { "Content-Type"_s, "image/png"_s } }, imageData.get()).serialize());
    EXPECT_TRUE(Util::waitFor([&] {
        return [[webView objectByEvaluatingJavaScript:@"editor.querySelector('img').complete" inFrame:childFrame.get()] boolValue];
    }));
    [webView waitForNextPresentationUpdate];
    EXPECT_EQ(0, count(@"editDragSnapshotCount", childFrame.get()));
}

#endif // PLATFORM(IOS_FAMILY) && ENABLE(IPC_TESTING_API) && ENABLE(DRAG_SUPPORT) && !PLATFORM(MACCATALYST)

TEST(SiteIsolation, FindStringMatchCountOverMaximumSaturates)
{
    HTTPServer server({
        { "/mainframe"_s, { "<p>word</p><iframe src='https://webkit.org/iframe'></iframe>"_s } },
        { "/iframe"_s, { "<p>word word word</p>"_s } }
    }, HTTPServer::Protocol::HttpsProxy);
    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegate(server);
    RetainPtr findDelegate = adoptNS([[WKWebViewFindStringFindDelegate alloc] init]);
    [webView _setFindDelegate:findDelegate.get()];
    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/mainframe"]]];
    [navigationDelegate waitForDidFinishNavigation];
    EXPECT_NE([webView firstChildFrame]._processIdentifier, [webView _webProcessIdentifier]);

    auto matchCountForFind = [&](NSUInteger maxCount) {
        [webView _findString:@"word" options:_WKFindOptionsCaseInsensitive | _WKFindOptionsWrapAround | _WKFindOptionsDetermineMatchIndex maxCount:maxCount];
        [findDelegate waitForFindResult];
        return [findDelegate matchesCount];
    };
    EXPECT_EQ(4u, matchCountForFind(100));

    // Only the iframe's process has more matches than the maximum.
    EXPECT_EQ(static_cast<uint32_t>(kWKMoreThanMaximumMatchCount), matchCountForFind(2));

    // Neither process has more than the maximum, but together they do.
    EXPECT_EQ(static_cast<uint32_t>(kWKMoreThanMaximumMatchCount), matchCountForFind(3));
}

TEST(SiteIsolation, MainFrameCommitsInProcessOfIframeWithProvisionalChildFrame)
{
    std::optional<Connection> grandchildDestinationConnection;
    HTTPServer server(HTTPServer::UseCoroutines::Yes, [&](Connection connection) -> ConnectionTask {
        while (1) {
            auto request = co_await connection.awaitableReceiveHTTPRequest();
            auto path = HTTPServer::parsePath(request);
            if (path == "/mainframe"_s) {
                co_await connection.awaitableSend(HTTPResponse("<iframe src='https://webkit.org/child'></iframe><script>window.open('https://example.com/popup')</script>"_s).serialize());
                continue;
            }
            if (path == "/child"_s) {
                co_await connection.awaitableSend(HTTPResponse("<iframe src='https://example.com/grandchild'></iframe>"_s).serialize());
                continue;
            }
            if (path == "/popup"_s || path == "/grandchild"_s || path == "/destination"_s) {
                co_await connection.awaitableSend(HTTPResponse("<body>loaded</body>"_s).serialize());
                continue;
            }
            if (path == "/grandchild-destination"_s) {
                grandchildDestinationConnection = connection;
                co_return;
            }
            EXPECT_FALSE(true);
        }
    }, HTTPServer::Protocol::HttpsProxy);

    RetainPtr configuration = server.httpsProxyConfiguration();
    configuration.get().preferences.javaScriptCanOpenWindowsAutomatically = YES;
    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegate(configuration);
    __block bool webProcessTerminated = false;
    navigationDelegate.get().webContentProcessDidTerminate = ^(WKWebView *, _WKProcessTerminationReason) {
        webProcessTerminated = true;
    };

    // With another page in its browsing context group, the main frame's cross-site navigation stays in the group.
    __block RetainPtr<TestWKWebView> popup;
    RetainPtr popupNavigationDelegate = adoptNS([TestNavigationDelegate new]);
    [popupNavigationDelegate allowAnyTLSCertificate];
    RetainPtr uiDelegate = adoptNS([TestUIDelegate new]);
    uiDelegate.get().createWebViewWithConfiguration = ^(WKWebViewConfiguration *configuration, WKNavigationAction *, WKWindowFeatures *) {
        popup = adoptNS([[TestWKWebView alloc] initWithFrame:CGRectZero configuration:configuration]);
        popup.get().navigationDelegate = popupNavigationDelegate.get();
        return popup.get();
    };
    [webView setUIDelegate:uiDelegate.get()];

    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/mainframe"]]];
    [navigationDelegate waitForDidFinishNavigation];
    EXPECT_TRUE(Util::waitFor(^{
        return !!popup;
    }));
    RetainPtr<WKFrameInfo> childFrame;
    EXPECT_TRUE(Util::waitFor([&] {
        RetainPtr<_WKFrameTreeNode> child = [webView mainFrame].childFrames.firstObject;
        RetainPtr<_WKFrameTreeNode> grandchild = child.get().childFrames.firstObject;
        childFrame = child.get().info;
        return grandchild && [[webView objectByEvaluatingJavaScript:@"document.body.textContent" inFrame:grandchild.get().info] isEqualToString:@"loaded"];
    }));
    pid_t childFrameProcess = childFrame.get()._processIdentifier;
    EXPECT_NE(childFrameProcess, [webView _webProcessIdentifier]);

    // A pending policy decision keeps the iframe alive in its process after the main frame leaves the frame tree.
    __block BlockPtr<void(WKNavigationActionPolicy)> heldChildFrameDecision;
    navigationDelegate.get().decidePolicyForNavigationAction = ^(WKNavigationAction *action, void (^decisionHandler)(WKNavigationActionPolicy)) {
        if ([action.request.URL.path isEqualToString:@"/child-destination"]) {
            heldChildFrameDecision = makeBlockPtr(decisionHandler);
            return;
        }
        decisionHandler(WKNavigationActionPolicyAllow);
    };
    [webView evaluateJavaScript:@"location.href = '/child-destination'" inFrame:childFrame.get() completionHandler:nil];
    EXPECT_TRUE(Util::waitFor(^{
        return !!heldChildFrameDecision;
    }));

    // The grandchild's navigation creates a provisional frame in the iframe's process, where the main frame is remote.
    [webView evaluateJavaScript:@"document.querySelector('iframe').src = 'https://webkit.org/grandchild-destination'" inFrame:childFrame.get() completionHandler:nil];
    EXPECT_TRUE(Util::waitFor([&] {
        return !!grandchildDestinationConnection;
    }));

    __block bool finishedMainFrameNavigation = false;
    navigationDelegate.get().didFinishNavigation = ^(WKWebView *, WKNavigation *) {
        finishedMainFrameNavigation = true;
    };
    [webView evaluateJavaScript:@"location.href = 'https://webkit.org/destination'" completionHandler:nil];
    EXPECT_TRUE(Util::waitFor(^{
        return finishedMainFrameNavigation || webProcessTerminated;
    }));
    EXPECT_EQ([webView _webProcessIdentifier], childFrameProcess);
    EXPECT_WK_STREQ([webView objectByEvaluatingJavaScript:@"document.body.textContent"], "loaded");

    heldChildFrameDecision(WKNavigationActionPolicyCancel);
    EXPECT_WK_STREQ([webView objectByEvaluatingJavaScript:@"document.body.textContent"], "loaded");
    EXPECT_FALSE(webProcessTerminated);

    auto liveDocumentsCount = [&] {
        __block NSUInteger count = 0;
        __block bool done = false;
        [webView _numberOfLiveDocumentsForTesting:^(NSUInteger value) {
            count = value;
            done = true;
        }];
        Util::run(&done);
        return count;
    };
    EXPECT_TRUE(Util::waitFor([&] {
        [[webView configuration].processPool _garbageCollectJavaScriptObjectsForTesting];
        return liveDocumentsCount() == 1;
    }));
}

static bool loadsCrossOriginIframeInSeparateProcess(RetainPtr<WKWebViewConfiguration>&& configuration, const Function<void(TestWKWebView *)>& beforeLoading = { })
{
    RetainPtr navigationDelegate = adoptNS([TestNavigationDelegate new]);
    [navigationDelegate allowAnyTLSCertificate];
    RetainPtr webView = adoptNS([[TestWKWebView alloc] initWithFrame:CGRectZero configuration:configuration.get()]);
    [webView setNavigationDelegate:navigationDelegate.get()];
    if (beforeLoading)
        beforeLoading(webView.get());

    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/mainframe"]]];
    [navigationDelegate waitForDidFinishNavigation];

    pid_t childFrameProcess = [[webView firstChildFrame] _processIdentifier];
    EXPECT_NE(childFrameProcess, 0);
    EXPECT_NE([webView _webProcessIdentifier], 0);
    return childFrameProcess != [webView _webProcessIdentifier];
}

TEST(SiteIsolation, EnableSiteIsolationLoadsCrossOriginIframeInSeparateProcess)
{
    HTTPServer server({
        { "/mainframe"_s, { mainFrameTextWithCrossOriginIframe } },
        { "/iframe"_s, { "subframe text"_s } }
    }, HTTPServer::Protocol::HttpsProxy);

    RetainPtr configuration = server.httpsProxyConfiguration();
    setFeatureEnabled(configuration.get(), @"SiteIsolationEnabled", false);
    [configuration enableSiteIsolation];
    EXPECT_TRUE([configuration isSiteIsolationEnabled]);

    EXPECT_TRUE(loadsCrossOriginIframeInSeparateProcess(WTF::move(configuration)));
}

TEST(SiteIsolation, EnableSiteIsolationOnExistingWebViewHasNoEffect)
{
    HTTPServer server({
        { "/mainframe"_s, { mainFrameTextWithCrossOriginIframe } },
        { "/iframe"_s, { "subframe text"_s } }
    }, HTTPServer::Protocol::HttpsProxy);

    RetainPtr configuration = server.httpsProxyConfiguration();
    setFeatureEnabled(configuration.get(), @"SiteIsolationEnabled", false);

    EXPECT_FALSE(loadsCrossOriginIframeInSeparateProcess(WTF::move(configuration), [](TestWKWebView *webView) {
        [[webView configuration] enableSiteIsolation];
        EXPECT_FALSE([[webView configuration] isSiteIsolationEnabled]);
    }));
}

TEST(SiteIsolation, FrameInfoTopOrigin)
{
    HTTPServer server({
        { "/mainframe"_s, { "<iframe src='https://webkit.org/iframe'></iframe>"_s } },
        { "/iframe"_s, { "<a id='link' href='https://webkit.org/destination'>link</a>"_s } },
        { "/destination"_s, { "destination"_s } }
    }, HTTPServer::Protocol::HttpsProxy);

    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegate(server, CGRectMake(0, 0, 800, 600));
    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/mainframe"]]];
    [navigationDelegate waitForDidFinishNavigation];

    RetainPtr<WKFrameInfo> mainFrame = [webView mainFrame].info;
    RetainPtr childFrame = [webView firstChildFrame];
    EXPECT_NE([mainFrame _processIdentifier], [childFrame _processIdentifier]);
    EXPECT_WK_STREQ([mainFrame topOrigin].host, "example.com");
    EXPECT_WK_STREQ([childFrame securityOrigin].host, "webkit.org");
    EXPECT_WK_STREQ([childFrame topOrigin].host, "example.com");

    __block bool decidedPolicy = false;
    navigationDelegate.get().decidePolicyForNavigationAction = ^(WKNavigationAction *action, void (^completionHandler)(WKNavigationActionPolicy)) {
        EXPECT_WK_STREQ(action.sourceFrame.securityOrigin.host, "webkit.org");
        EXPECT_WK_STREQ(action.sourceFrame.topOrigin.host, "example.com");
        EXPECT_FALSE(action.targetFrame.isMainFrame);
        EXPECT_WK_STREQ(action.targetFrame.topOrigin.host, "example.com");
        decidedPolicy = true;
        completionHandler(WKNavigationActionPolicyCancel);
    };
    [webView evaluateJavaScript:@"document.getElementById('link').click()" inFrame:childFrame.get() inContentWorld:WKContentWorld.pageWorld completionHandler:nil];
    Util::run(&decidedPolicy);
}

} // namespace TestWebKitAPI
