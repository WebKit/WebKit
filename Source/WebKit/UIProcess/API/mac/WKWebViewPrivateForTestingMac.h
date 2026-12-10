/*
 * Copyright (C) 2014-2019 Apple Inc. All rights reserved.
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

#import <WebKit/WKBase.h>
#import <WebKit/WKWebView.h>

#if !TARGET_OS_IPHONE

@class _WKFrameHandle;

@interface WKWebView (WKTestingMac)

@property (nonatomic, readonly) BOOL _hasActiveVideoForControlsManager;
@property (nonatomic, readonly) BOOL _shouldRequestCandidates;
@property (nonatomic, readonly) BOOL _allowsInlinePredictions;
@property (nonatomic, readonly) NSMenu *_activeMenu;

- (void)_requestControlledElementID;
- (void)_handleControlledElementIDResponse:(NSString *)identifier;

- (void)_handleAcceptedCandidate:(NSTextCheckingResult *)candidate;
- (void)_didHandleAcceptedCandidate;

- (void)_forceRequestCandidates;
- (void)_didUpdateCandidateListVisibility:(BOOL)visible;

- (void)_insertText:(id)string replacementRange:(NSRange)replacementRange;
- (NSRect)_candidateRect;

@property (nonatomic, readonly) NSRect _caretRectForTesting;
@property (nonatomic, readonly) NSArray<NSValue *> *_selectionRectsForTesting;

- (NSSet<NSView *> *)_pdfHUDs;

- (void)_retrieveAccessibilityTreeData:(void (^)(NSData *, NSError *))completionHandler;

- (void)_setSelectedColorForColorPicker:(NSColor *)color;

// The looked-up text and highlight rect, in root view coordinates. Pass nil to clear.
- (void)_setDidPerformDictionaryLookupHandlerForTesting:(void (^)(NSString *text, CGRect textBoundingRect))handler;
// Looks up the text at a point in view coordinates, as the Look Up gesture does.
- (void)_performDictionaryLookupAtLocationForTesting:(CGPoint)point;

@property (nonatomic, readonly) BOOL _secureEventInputEnabledForTesting;
@property (nonatomic, readonly) NSRect _windowRelativeBoundsForCustomSwipeViewsForTesting;

- (void)_createFlagsChangedEventMonitorForTesting;
- (BOOL)_hasFlagsChangedEventMonitorForTesting;

@property (nonatomic, readonly) CGFloat _fullScreenTitlebarOverlayHeightForTesting;

// The value NSRefreshControl reads through the NSRefreshControlHosting protocol to decide
// whether a pull may commit to a refresh. False during momentum so a flick cannot refresh.
@property (nonatomic, readonly) BOOL _refreshControlHostIsTrackingForTesting;

@property (nonatomic, readonly) NSRect _clickHighlightRectForTesting;
@property (nonatomic, readonly) BOOL _isShowingClickHighlightForTesting;
@property (nonatomic, readonly) NSColor *_clickHighlightColorForTesting;

// The bounds of the element whose click was handled as hover, in view coordinates, or NSZeroRect if there is none.
@property (nonatomic, readonly) NSRect _hoverActivatedByClickBoundsForTesting;

- (BOOL)isPointInScrollbar:(NSPoint)locationInView;

// An NSScrollerStyle, or nil for the system setting. Calls back once every web process of the page uses the style,
// and the UI process draws scroll bars with it.
- (void)_setScrollerStyleOverrideForTesting:(NSNumber *)scrollerStyle completionHandler:(void (^)(void))completionHandler;

// Calls back with the page's answer to the last drag update.
- (void)_doAfterProcessingAllPendingDragUpdates:(void (^)(NSDragOperation currentDragOperation))completionHandler;

- (void)_requestContextMenuForTouchDragAtPointForTesting:(NSPoint)point completionHandler:(NS_SWIFT_UI_ACTOR void (^)(NSMenu *))completionHandler;

@end

#endif // !TARGET_OS_IPHONE
