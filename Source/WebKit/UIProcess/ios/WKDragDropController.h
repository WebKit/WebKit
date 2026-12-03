/*
 * Copyright (C) 2012-2026 Apple Inc. All rights reserved.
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

#if PLATFORM(IOS_FAMILY) && ENABLE(DRAG_SUPPORT)

#import <UIKit/UIKit.h>
#import <WebCore/FrameIdentifier.h>
#import <WebCore/NodeIdentifier.h>
#import <pal/spi/ios/BrowserEngineKitSPI.h>
#import <wtf/RefPtr.h>
#import <wtf/RetainPtr.h>

@class BEDragInteraction;
@class WKActionSheetAssistant;
@class WKContentView;
@class WKTextInteractionWrapper;
@protocol BEDragInteractionDelegate;
@protocol WKUIDelegatePrivate;

namespace WebCore {
class TextIndicator;
struct DragItem;
}

namespace WebKit {
enum class ProceedWithTextSelectionInImage : bool;
}

// WKContentView stays the delegate of its drag and drop interactions and forwards their delegate methods to the controller,
// which reaches the content view through these methods.
@protocol WKDragDropControllerDelegate <UITextInput, UIDropInteractionDelegate
#if USE(BROWSERENGINEKIT)
    , BEDragInteractionDelegate
#else
    , UIDragInteractionDelegate
#endif
#if HAVE(UI_TEXT_CURSOR_DROP_POSITION_ANIMATOR)
    , UITextSelectionDisplayInteractionDelegate
#endif
>
@property (nonatomic, readonly) WKTextInteractionWrapper *textInteractionWrapper;
@property (nonatomic, readonly) WKActionSheetAssistant *actionSheetAssistant;
- (RefPtr<WebCore::TextIndicator>)takePositionInformationLinkIndicator;
- (id<WKUIDelegatePrivate>)webViewUIDelegate;
- (BOOL)shouldUseAsyncInteractions;
- (BOOL)_shouldUseTextCursorDragAnimator;
- (BOOL)_isSuppressingSelectionAssistant;
- (UIView *)unscaledView;
- (UIScrollView *)_scroller;
- (CGRect)unobscuredContentRect;
- (UIView *)textEffectsWindow;
- (UIView *)containerForDropPreviews;
- (void)_removeContainerForDropPreviews;
- (UIView *)containerForDragPreviews;
- (void)_removeContainerForDragPreviews;
- (void)_cancelLongPressGestureRecognizer;
- (void)cancelActiveTextInteractionGestures;
- (void)_didHandleDragStartRequest:(BOOL)started;
- (void)_didHandleAdditionalDragItemsRequest:(BOOL)added;
#if ENABLE(IMAGE_ANALYSIS)
- (void)_doAfterPendingImageAnalysis:(void(^)(WebKit::ProceedWithTextSelectionInImage))block;
#endif
@end

@interface WKDragDropController : NSObject

- (instancetype)initWithContentView:(WKContentView<WKDragDropControllerDelegate> *)contentView NS_DESIGNATED_INITIALIZER;
- (instancetype)init NS_UNAVAILABLE;

- (void)setUpDragAndDropInteractions;
- (void)cleanUp;
- (void)teardownDragAndDropInteractions;

@property (nonatomic, readonly) UIDragInteraction *dragInteraction;
@property (nonatomic, readonly) UIDropInteraction *dropInteraction;
@property (nonatomic, readonly) id<UIDragSession> dragSession;
@property (nonatomic, readonly, getter=isAnimatingDragCancel) BOOL animatingDragCancel;

- (void)_didChangeDragInteractionPolicy;
- (void)_startDrag:(RetainPtr<CGImageRef>)image item:(const WebCore::DragItem&)item nodeID:(std::optional<WebCore::NodeIdentifier>)nodeID frameID:(std::optional<WebCore::FrameIdentifier>)frameID;
- (void)_didHandleAdditionalDragItemsRequest:(BOOL)added;
- (void)_didHandleDragStartRequest:(BOOL)started;
- (void)_willReceiveEditDragSnapshot;
- (void)_didReceiveEditDragSnapshot:(RefPtr<WebCore::TextIndicator>&&)textIndicator;
- (void)_didPerformDragOperation:(BOOL)handled;
- (void)_didChangeDragCaretRect:(CGRect)previousRect currentRect:(CGRect)rect;
- (void)_doAfterReceivingEditDragSnapshotForTesting:(dispatch_block_t)action;

// UIDragInteractionDelegate
- (NSInteger)_dragInteraction:(UIDragInteraction *)interaction dataOwnerForSession:(id<UIDragSession>)session;
- (void)_dragInteraction:(UIDragInteraction *)interaction itemsForAddingToSession:(id<UIDragSession>)session withTouchAtPoint:(CGPoint)point completion:(void(^)(NSArray<UIDragItem *> *))completion;
- (void)_dragInteraction:(UIDragInteraction *)interaction prepareForSession:(id<UIDragSession>)session completion:(dispatch_block_t)completion;
- (NSArray<UIDragItem *> *)dragInteraction:(UIDragInteraction *)interaction itemsForBeginningSession:(id<UIDragSession>)session;
- (UITargetedDragPreview *)dragInteraction:(UIDragInteraction *)interaction previewForLiftingItem:(UIDragItem *)item session:(id<UIDragSession>)session;
- (void)dragInteraction:(UIDragInteraction *)interaction willAnimateLiftWithAnimator:(id<UIDragAnimating>)animator session:(id<UIDragSession>)session;
- (void)dragInteraction:(UIDragInteraction *)interaction sessionWillBegin:(id<UIDragSession>)session;
- (void)dragInteraction:(UIDragInteraction *)interaction session:(id<UIDragSession>)session didEndWithOperation:(UIDropOperation)operation;
- (UITargetedDragPreview *)dragInteraction:(UIDragInteraction *)interaction previewForCancellingItem:(UIDragItem *)item withDefault:(UITargetedDragPreview *)defaultPreview;
- (void)dragInteraction:(UIDragInteraction *)interaction item:(UIDragItem *)item willAnimateCancelWithAnimator:(id<UIDragAnimating>)animator;
- (void)dragInteraction:(UIDragInteraction *)interaction sessionDidTransferItems:(id<UIDragSession>)session;

#if USE(BROWSERENGINEKIT)
// BEDragInteractionDelegate
- (void)dragInteraction:(BEDragInteraction *)interaction prepareDragSession:(id<UIDragSession>)session completion:(BOOL(^)(void))completion;
- (void)dragInteraction:(BEDragInteraction *)interaction itemsForAddingToSession:(id<UIDragSession>)session forTouchAtPoint:(CGPoint)point completion:(BOOL(^)(NSArray<UIDragItem *> *))completion;
#endif

// UIDropInteractionDelegate
- (NSInteger)_dropInteraction:(UIDropInteraction *)interaction dataOwnerForSession:(id<UIDropSession>)session;
- (BOOL)dropInteraction:(UIDropInteraction *)interaction canHandleSession:(id<UIDropSession>)session;
- (void)dropInteraction:(UIDropInteraction *)interaction sessionDidEnter:(id<UIDropSession>)session;
- (UIDropProposal *)dropInteraction:(UIDropInteraction *)interaction sessionDidUpdate:(id<UIDropSession>)session;
- (void)dropInteraction:(UIDropInteraction *)interaction sessionDidExit:(id<UIDropSession>)session;
- (void)dropInteraction:(UIDropInteraction *)interaction performDrop:(id<UIDropSession>)session;
- (void)dropInteraction:(UIDropInteraction *)interaction item:(UIDragItem *)item willAnimateDropWithAnimator:(id<UIDragAnimating>)animator;
- (void)dropInteraction:(UIDropInteraction *)interaction concludeDrop:(id<UIDropSession>)session;
- (UITargetedDragPreview *)dropInteraction:(UIDropInteraction *)interaction previewForDroppingItem:(UIDragItem *)item withDefault:(UITargetedDragPreview *)defaultPreview;
- (void)dropInteraction:(UIDropInteraction *)interaction sessionDidEnd:(id<UIDropSession>)session;

@end

#endif // PLATFORM(IOS_FAMILY) && ENABLE(DRAG_SUPPORT)
