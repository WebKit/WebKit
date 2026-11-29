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

#import "config.h"
#import "WKDragDropController.h"

#if PLATFORM(IOS_FAMILY) && ENABLE(DRAG_SUPPORT)

#import "APIAttachment.h"
#import "DragDropInteractionState.h"
#import "Logging.h"
#import "PageClient.h"
#import "SandboxExtension.h"
#import "UIKitSPI.h"
#import "WKActionSheetAssistant.h"
#import "WKContentView.h"
#import "WKError.h"
#import "WKTextInteractionWrapper.h"
#import "WKTextRange.h"
#import "WKUIDelegatePrivate.h"
#import "WKWebViewConfigurationPrivate.h"
#import "WKWebViewPrivate.h"
#import "WebPageProxy.h"
#import "_WKDragActionsInternal.h"
#import <WebCore/DragData.h>
#import <WebCore/DragItem.h>
#import <WebCore/MIMETypeRegistry.h>
#import <WebCore/Pasteboard.h>
#import <WebCore/PromisedAttachmentInfo.h>
#import <WebCore/TextIndicator.h>
#import <WebCore/UTIUtilities.h>
#import <WebCore/WebItemProviderPasteboard.h>
#import <wtf/BlockPtr.h>
#import <wtf/Borrow.h>
#import <wtf/FileSystem.h>
#import <wtf/RetainPtr.h>
#import <wtf/WeakObjCPtr.h>
#import <wtf/cocoa/TypeCastsCocoa.h>
#import <wtf/cocoa/VectorCocoa.h>

#if ENABLE(MODEL_PROCESS)
#import "PortalPresentationManagerProxy.h"
#endif

@interface WKDragSessionContext : NSObject
- (void)addTemporaryDirectory:(NSString *)temporaryDirectory;
- (void)cleanUpTemporaryDirectories;
@end

@implementation WKDragSessionContext {
    RetainPtr<NSMutableArray> _temporaryDirectories;
}

- (void)addTemporaryDirectory:(NSString *)temporaryDirectory
{
    if (!_temporaryDirectories)
        _temporaryDirectories = adoptNS([NSMutableArray new]);
    [_temporaryDirectories addObject:temporaryDirectory];
}

- (void)cleanUpTemporaryDirectories
{
    for (RetainPtr directory : makeVector<RetainPtr<NSString>>(_temporaryDirectories.get())) {
        NSError *error = nil;
        [[NSFileManager defaultManager] removeItemAtPath:directory error:&error];
        RELEASE_LOG(DragAndDrop, "Removed temporary download directory: %@ with error: %@", directory.get(), error);
    }
    _temporaryDirectories = nil;
}

@end

static WKDragSessionContext *existingLocalDragSessionContext(id<UIDragSession> session)
{
    return dynamic_objc_cast<WKDragSessionContext>(session.localContext);
}

static WKDragSessionContext *ensureLocalDragSessionContext(id<UIDragSession> session)
{
    if (WKDragSessionContext *existingContext = existingLocalDragSessionContext(session))
        return existingContext;

    if (session.localContext) {
        RELEASE_LOG(DragAndDrop, "Overriding existing local context: %@ on session: %@", session.localContext, session);
        ASSERT_NOT_REACHED();
    }
    session.localContext = adoptNS([[WKDragSessionContext alloc] init]).get();
    return existingLocalDragSessionContext(session);
}

@implementation WKDragDropController {
    WeakObjCPtr<WKContentView<WKDragDropControllerDelegate>> _contentView;
    RefPtr<WebKit::WebPageProxy> _page;
    WebKit::DragDropInteractionState _dragDropInteractionState;
    RetainPtr<UIDragInteraction> _dragInteraction;
    RetainPtr<UIDropInteraction> _dropInteraction;
    BOOL _isAnimatingDragCancel;
    BOOL _shouldRestoreEditMenuAfterDrop;
    RetainPtr<UIView> _visibleContentViewSnapshot;
    RetainPtr<UIView> _unselectedContentSnapshot;
    RetainPtr<_UITextDragCaretView> _editDropCaretView;
    BlockPtr<void()> _actionToPerformAfterReceivingEditDragSnapshot;
#if HAVE(UI_TEXT_CURSOR_DROP_POSITION_ANIMATOR)
    RetainPtr<UIView<UITextCursorView>> _editDropTextCursorView;
    RetainPtr<UITextCursorDropPositionAnimator> _editDropCaretAnimator;
#endif
    BOOL _waitingForEditDragSnapshot;
    NSInteger _dropAnimationCount;
}

- (instancetype)initWithContentView:(WKContentView<WKDragDropControllerDelegate> *)contentView
{
    if (!(self = [super init]))
        return nil;

    _contentView = contentView;
    _page = contentView.page;
    return self;
}

- (UIDragInteraction *)dragInteraction
{
    return _dragInteraction.get();
}

- (UIDropInteraction *)dropInteraction
{
    return _dropInteraction.get();
}

- (id<UIDragSession>)dragSession
{
    return _dragDropInteractionState.dragSession();
}

- (BOOL)isAnimatingDragCancel
{
    return _isAnimatingDragCancel;
}

static BOOL shouldEnableDragInteractionForPolicy(_WKDragInteractionPolicy policy)
{
    switch (policy) {
    case _WKDragInteractionPolicyAlwaysEnable:
        return YES;
    case _WKDragInteractionPolicyAlwaysDisable:
        return NO;
    default:
        return [UIDragInteraction isEnabledByDefault];
    }
}

- (void)_didChangeDragInteractionPolicy
{
    [_dragInteraction setEnabled:shouldEnableDragInteractionForPolicy([_contentView.get() webView]._dragInteractionPolicy)];
}

- (NSTimeInterval)dragLiftDelay
{
    static const NSTimeInterval mediumDragLiftDelay = 0.5;
    static const NSTimeInterval longDragLiftDelay = 0.65;
    auto dragLiftDelay = [_contentView.get() webView].configuration._dragLiftDelay;
    if (dragLiftDelay == _WKDragLiftDelayMedium)
        return mediumDragLiftDelay;
    if (dragLiftDelay == _WKDragLiftDelayLong)
        return longDragLiftDelay;
    return _UIDragInteractionDefaultLiftDelay();
}

- (Class)_dragInteractionClass
{
#if USE(BROWSERENGINEKIT)
    if ([_contentView.get() shouldUseAsyncInteractions])
        return [BEDragInteraction class];
#endif
    return UIDragInteraction.class;
}

- (void)setUpDragAndDropInteractions
{
    RetainPtr contentView = _contentView.get();
    _dragInteraction = adoptNS([[self._dragInteractionClass alloc] initWithDelegate:contentView.get()]);
    _dropInteraction = adoptNS([[UIDropInteraction alloc] initWithDelegate:contentView.get()]);
    [_dragInteraction setEnabled:shouldEnableDragInteractionForPolicy([contentView webView]._dragInteractionPolicy)];
#if HAVE(UIKIT_WITH_MOUSE_SUPPORT)
    if (![contentView shouldUseAsyncInteractions]) {
        [_dragInteraction _setLiftDelay:self.dragLiftDelay];
        ALLOW_DEPRECATED_DECLARATIONS_BEGIN
        // FIXME: rdar://174059449 ('_setAllowsPointerDragBeforeLiftDelay:' is deprecated)
        [_dragInteraction _setAllowsPointerDragBeforeLiftDelay:NO];
        ALLOW_DEPRECATED_DECLARATIONS_END
    }
#endif
}

- (void)cleanUp
{
    _waitingForEditDragSnapshot = NO;
    [protect(existingLocalDragSessionContext(protect(_dragDropInteractionState.dragSession()))) cleanUpTemporaryDirectories];
}

- (void)teardownDragAndDropInteractions
{
    _dragInteraction = nil;
    _dropInteraction = nil;

    [self cleanUpDragSourceSessionState];
}

- (void)_startDrag:(RetainPtr<CGImageRef>)image item:(const WebCore::DragItem&)item nodeID:(std::optional<WebCore::NodeIdentifier>)nodeID frameID:(std::optional<WebCore::FrameIdentifier>)frameID
{
    ASSERT(item.sourceAction);

#if ENABLE(MODEL_PROCESS)
    _dragDropInteractionState.setElementIdentifier(nodeID);
    if (item.modelLayerID && _page) {
        if (RefPtr portalPresentationManager = _page->portalPresentationManagerProxy()) {
            if (RetainPtr viewForDragPreview = portalPresentationManager->startDragForModel(*item.modelLayerID)) {
                _dragDropInteractionState.stageDragItem(item, viewForDragPreview, frameID);
                return;
            }
        }
    }
#endif

    if (item.promisedAttachmentInfo)
        [self _prepareToDragPromisedAttachment:item.promisedAttachmentInfo];

    RetainPtr dragImage = adoptNS([[UIImage alloc] initWithCGImage:image.get() scale:protect(_page)->deviceScaleFactor() orientation:UIImageOrientationUp]);
    _dragDropInteractionState.stageDragItem(item, dragImage.get(), frameID);
}

- (void)_didHandleAdditionalDragItemsRequest:(BOOL)added
{
    auto completion = _dragDropInteractionState.takeAddDragItemCompletionBlock();
    if (!completion)
        return;

    auto *registrationLists = [[WebItemProviderPasteboard sharedInstance] takeRegistrationLists];
    if (!added || ![registrationLists count] || !_dragDropInteractionState.hasStagedDragSource()) {
        _dragDropInteractionState.clearStagedDragSource();
        completion(@[ ]);
        return;
    }

    auto stagedDragSource = _dragDropInteractionState.stagedDragSource();
    NSArray *dragItemsToAdd = [self _itemsForBeginningOrAddingToSessionWithRegistrationLists:registrationLists stagedDragSource:stagedDragSource];

    RELEASE_LOG(DragAndDrop, "Drag session: %p adding %tu items", _dragDropInteractionState.dragSession(), dragItemsToAdd.count);
    _dragDropInteractionState.clearStagedDragSource(dragItemsToAdd.count ? WebKit::DragDropInteractionState::DidBecomeActive::Yes : WebKit::DragDropInteractionState::DidBecomeActive::No);

    completion(dragItemsToAdd);

    if (dragItemsToAdd.count)
        protect(_page)->didStartDrag(stagedDragSource.frameID);
}

- (void)_didHandleDragStartRequest:(BOOL)started
{
    BlockPtr<void()> savedCompletionBlock = _dragDropInteractionState.takeDragStartCompletionBlock();
    ASSERT(savedCompletionBlock);

    RELEASE_LOG(DragAndDrop, "Handling drag start request (started: %d, completion block: %p)", started, savedCompletionBlock.get());
    if (savedCompletionBlock)
        savedCompletionBlock();

    if (!protect(_dragDropInteractionState.dragSession()).get().items.count) {
        auto positionForDragEnd = WebCore::roundedIntPoint(_dragDropInteractionState.adjustedPositionForDragEnd());
        [self cleanUpDragSourceSessionState];
        if (started) {
            // A client of the Objective C SPI or UIKit might have prevented the drag from beginning entirely in the UI process, in which case
            // we need to balance the `dragstart` event with a `dragend`.
            protect(_page)->dragEnded(positionForDragEnd, positionForDragEnd, { });
        }
    }
}

- (void)computeClientAndGlobalPointsForDropSession:(id<UIDropSession>)session outClientPoint:(CGPoint *)outClientPoint outGlobalPoint:(CGPoint *)outGlobalPoint
{
    // FIXME: This makes the behavior of drag events on iOS consistent with other synthetic mouse events on iOS (see WebPage::completeSyntheticClick).
    // However, we should experiment with making the client position relative to the window and the global position in document coordinates. See
    // https://bugs.webkit.org/show_bug.cgi?id=173855 for more details.
    auto locationInContentView = [session locationInView:_contentView.get().get()];
    if (outClientPoint)
        *outClientPoint = locationInContentView;

    if (outGlobalPoint)
        *outGlobalPoint = locationInContentView;
}

static UIDropOperation dropOperationForWebCoreDragOperation(std::optional<WebCore::DragOperation> operation)
{
    if (operation) {
        if (*operation == WebCore::DragOperation::Move)
            return UIDropOperationMove;
        if (*operation == WebCore::DragOperation::Copy)
            return UIDropOperationCopy;
    }
    return UIDropOperationCancel;
}

static std::optional<WebCore::DragOperation> coreDragOperationForUIDropOperation(UIDropOperation dropOperation)
{
    switch (dropOperation) {
    case UIDropOperationCancel:
        return std::nullopt;
    case UIDropOperationForbidden:
        return WebCore::DragOperation::Private;
    case UIDropOperationCopy:
        return WebCore::DragOperation::Copy;
    case UIDropOperationMove:
        return WebCore::DragOperation::Move;
    }
    ASSERT_NOT_REACHED();
    return std::nullopt;
}

- (WebCore::DragData)dragDataForDropSession:(id<UIDropSession>)session dragDestinationAction:(WKDragDestinationAction)dragDestinationAction
{
    CGPoint global;
    CGPoint client;
    [self computeClientAndGlobalPointsForDropSession:session outClientPoint:&client outGlobalPoint:&global];

    auto dragOperationMask = WebCore::anyDragOperation();
    if (!session.allowsMoveOperation)
        dragOperationMask.remove(WebCore::DragOperation::Move);

    OptionSet<WebCore::DragApplicationFlags> flags;
    if (session.localDragSession && session.localDragSession == _dragDropInteractionState.dragSession())
        flags.add(WebCore::DragApplicationFlags::IsSource);

    return {
        session,
        WebCore::roundedIntPoint(client),
        WebCore::roundedIntPoint(global),
        dragOperationMask,
        flags,
        WebKit::coreDragDestinationActionMask(dragDestinationAction),
        _page->webPageIDInMainFrameProcess()
    };
}

- (void)cleanUpDragSourceSessionState
{
    if (_waitingForEditDragSnapshot)
        return;

    if (_dragDropInteractionState.dragSession() || _dragDropInteractionState.isPerformingDrop())
        RELEASE_LOG(DragAndDrop, "Cleaning up dragging state (has pending operation: %d)", [[WebItemProviderPasteboard sharedInstance] hasPendingOperation]);

    if (![[WebItemProviderPasteboard sharedInstance] hasPendingOperation]) {
        // If we're performing a drag operation, don't clear out the pasteboard yet, since another web view may still require access to it.
        // The pasteboard will be cleared after the last client is finished performing a drag operation using the item providers.
        [[WebItemProviderPasteboard sharedInstance] setItemProviders:nil];
    }

    [[WebItemProviderPasteboard sharedInstance] clearRegistrationLists];
    [self _restoreEditMenuIfNeeded];

#if ENABLE(MODEL_PROCESS)
    if (_page) {
        if (RefPtr portalPresentationManager = _page->portalPresentationManagerProxy())
            portalPresentationManager->doneWithCurrentDragSession();

        if (_dragDropInteractionState.nodeIdentifier())
            _page->modelDragEnded(_dragDropInteractionState.nodeIdentifier().value());
    }
#endif

    [_contentView.get() _removeContainerForDragPreviews];
    [std::exchange(_visibleContentViewSnapshot, nil) removeFromSuperview];
    [self _removeDropCaret];
    _shouldRestoreEditMenuAfterDrop = NO;

    _dragDropInteractionState.dragAndDropSessionsDidBecomeInactive();
    _dragDropInteractionState = { };
}

- (void)_insertDropCaret:(CGRect)rect
{
    RetainPtr contentView = _contentView.get();
#if HAVE(UI_TEXT_CURSOR_DROP_POSITION_ANIMATOR)
    if ([contentView _shouldUseTextCursorDragAnimator]) {
        _editDropTextCursorView = [adoptNS([[UITextSelectionDisplayInteraction alloc] initWithTextInput:contentView.get() delegate:contentView.get()]) cursorView];
        [contentView addSubview:_editDropTextCursorView.get()];
        [_editDropTextCursorView setFrame:rect];
        _editDropCaretAnimator = adoptNS([[UITextCursorDropPositionAnimator alloc] initWithTextCursorView:_editDropTextCursorView.get() textInput:contentView.get()]);
        [_editDropCaretAnimator setCursorVisible:YES animated:YES];
        [_editDropCaretAnimator placeCursorAtPosition:[WKTextPosition textPositionWithRect:rect] animated:NO];
        return;
    }
#endif // HAVE(UI_TEXT_CURSOR_DROP_POSITION_ANIMATOR)
    _editDropCaretView = adoptNS([[_UITextDragCaretView alloc] initWithTextInputView:contentView.get()]);
    [_editDropCaretView insertAtPosition:[WKTextPosition textPositionWithRect:rect]];
}

- (void)_removeDropCaret
{
    [std::exchange(_editDropCaretView, nil) remove];
#if HAVE(UI_TEXT_CURSOR_DROP_POSITION_ANIMATOR)
    [std::exchange(_editDropCaretAnimator, nil) setCursorVisible:NO animated:NO];
    [std::exchange(_editDropTextCursorView, nil) removeFromSuperview];
#endif
}

static NSArray<NSItemProvider *> *extractItemProvidersFromDragItems(NSArray<UIDragItem *> *dragItems)
{
    NSMutableArray<NSItemProvider *> *providers = [NSMutableArray array];
    for (UIDragItem *item in dragItems) {
        if (NSItemProvider *provider = item.itemProvider)
            [providers addObject:provider];
    }
    return providers;
}

static NSArray<NSItemProvider *> *extractItemProvidersFromDropSession(id<UIDropSession> session)
{
    return extractItemProvidersFromDragItems(session.items);
}

- (void)_willReceiveEditDragSnapshot
{
    _waitingForEditDragSnapshot = YES;
}

- (void)_didReceiveEditDragSnapshot:(RefPtr<WebCore::TextIndicator>&&)textIndicator
{
    _waitingForEditDragSnapshot = NO;

    [self _deliverDelayedDropPreviewIfPossible:WTF::move(textIndicator)];
    [self cleanUpDragSourceSessionState];

    if (auto action = WTF::move(_actionToPerformAfterReceivingEditDragSnapshot))
        action();
}

- (void)_deliverDelayedDropPreviewIfPossible:(RefPtr<WebCore::TextIndicator>&&)textIndicator
{
    if (!_visibleContentViewSnapshot)
        return;

    if (!textIndicator)
        return;

    if (!textIndicator->contentImage())
        return;

    RefPtr unselectedSnapshotImage = textIndicator->contentImageWithoutSelection();
    if (!unselectedSnapshotImage)
        return;

    if (!_dropAnimationCount)
        return;

    RetainPtr unselectedContentImageForEditDrag = adoptNS([[UIImage alloc] initWithCGImage:unselectedSnapshotImage->platformImage().get() scale:protect(_page)->deviceScaleFactor() orientation:UIImageOrientationUp]);
    _unselectedContentSnapshot = adoptNS([[UIImageView alloc] initWithImage:unselectedContentImageForEditDrag.get()]);
    [_unselectedContentSnapshot setFrame:textIndicator->contentImageWithoutSelectionRectInRootViewCoordinates()];

    RetainPtr contentView = _contentView.get();
    [contentView insertSubview:_unselectedContentSnapshot.get() belowSubview:_visibleContentViewSnapshot.get()];
    _dragDropInteractionState.deliverDelayedDropPreview(contentView.get(), [contentView containerForDropPreviews], WTF::move(textIndicator));
}

- (void)_didPerformDragOperation:(BOOL)handled
{
    RetainPtr contentView = _contentView.get();
    RELEASE_LOG(DragAndDrop, "Finished performing drag controller operation (handled: %d)", handled);
    [[WebItemProviderPasteboard sharedInstance] decrementPendingOperationCount];
    RetainPtr dropSession = _dragDropInteractionState.dropSession();
    if ([[contentView webViewUIDelegate] respondsToSelector:@selector(_webView:dataInteractionOperationWasHandled:forSession:itemProviders:)])
        [[contentView webViewUIDelegate] _webView:[contentView webView] dataInteractionOperationWasHandled:handled forSession:dropSession.get() itemProviders:[WebItemProviderPasteboard sharedInstance].itemProviders];

    CGPoint global;
    CGPoint client;
    [self computeClientAndGlobalPointsForDropSession:dropSession.get() outClientPoint:&client outGlobalPoint:&global];
    [self cleanUpDragSourceSessionState];
    auto currentDragOperation = _page->currentDragOperation();
    protect(_page)->dragEnded(WebCore::roundedIntPoint(client), WebCore::roundedIntPoint(global), currentDragOperation ? *currentDragOperation : OptionSet<WebCore::DragOperation>({ }));
}

- (void)_didChangeDragCaretRect:(CGRect)previousRect currentRect:(CGRect)rect
{
    BOOL previousRectIsEmpty = CGRectIsEmpty(previousRect);
    BOOL currentRectIsEmpty = CGRectIsEmpty(rect);
    if (previousRectIsEmpty && currentRectIsEmpty)
        return;

    if (previousRectIsEmpty) {
        [self _insertDropCaret:rect];
        return;
    }

    if (currentRectIsEmpty) {
        [self _removeDropCaret];
        return;
    }

    RetainPtr caretPosition = [WKTextPosition textPositionWithRect:rect];
#if HAVE(UI_TEXT_CURSOR_DROP_POSITION_ANIMATOR)
    [_editDropCaretAnimator placeCursorAtPosition:caretPosition.get() animated:YES];
#endif
    [_editDropCaretView updateToPosition:caretPosition.get()];
}

- (void)_prepareToDragPromisedAttachment:(const WebCore::PromisedAttachmentInfo&)info
{
    auto session = retainPtr(_dragDropInteractionState.dragSession());
    if (!session) {
        ASSERT_NOT_REACHED();
        return;
    }

    RELEASE_LOG(DragAndDrop, "Drag session: %p preparing to drag with attachment identifier: %s", session.get(), makeUTF8CString(info.attachmentIdentifier));

    RetainPtr<NSString> utiType;
    RetainPtr<NSString> fileName;
    if (auto attachment = protect(_page)->attachmentForIdentifier(info.attachmentIdentifier)) {
        utiType = attachment->utiType().createNSString();
        fileName = attachment->fileName().createNSString();
    }

    RetainPtr registrationList = adoptNS([[WebItemProviderRegistrationInfoList alloc] init]);
    [registrationList setPreferredPresentationStyle:WebPreferredPresentationStyleAttachment];
    if ([fileName length])
        [registrationList setSuggestedName:fileName.get()];
    for (size_t index = 0; index < info.additionalTypesAndData.size(); ++index) {
        auto nsData = protect(info.additionalTypesAndData[index].second)->createNSData();
        [registrationList addData:nsData.get() forType:info.additionalTypesAndData[index].first.createNSString().get()];
    }

    [registrationList addPromisedType:utiType.get() fileCallback:[session = WTF::move(session), weakContentView = WeakObjCPtr<WKContentView>(_contentView.get().get()), info](WebItemProviderFileCallback callback) {
        auto strongContentView = weakContentView.get();
        if (!strongContentView) {
            callback(nil, [NSError errorWithDomain:WKErrorDomain code:WKErrorWebViewInvalidated userInfo:nil]);
            return;
        }

        RetainPtr temporaryBlobDirectory = FileSystem::createTemporaryDirectory(@"blobs");
        RetainPtr destinationURL = [NSURL fileURLWithPath:[temporaryBlobDirectory.get() stringByAppendingPathComponent:[NSUUID UUID].UUIDString] isDirectory:NO];

        if (auto attachment = protect([strongContentView page])->attachmentForIdentifier(info.attachmentIdentifier); attachment && !attachment->isEmpty()) {
            attachment->doWithFileWrapper([&](NSFileWrapper *fileWrapper) {
                RELEASE_LOG(DragAndDrop, "Drag session: %p delivering promised attachment: %s at path: %@", session.get(), makeUTF8CString(info.attachmentIdentifier), destinationURL.get().path);
                NSError *fileWrapperError = nil;
                if ([fileWrapper writeToURL:destinationURL.get() options:0 originalContentsURL:nil error:&fileWrapperError])
                    callback(destinationURL.get(), nil);
                else
                    callback(nil, fileWrapperError);
            });
        } else
            callback(nil, [NSError errorWithDomain:WKErrorDomain code:WKErrorWebViewInvalidated userInfo:nil]);

        [protect(ensureLocalDragSessionContext(session.get())) addTemporaryDirectory:temporaryBlobDirectory.get()];
    }];

    WebItemProviderPasteboard *pasteboard = [WebItemProviderPasteboard sharedInstance];
    pasteboard.itemProviders = @[ [registrationList itemProvider] ];
    [pasteboard stageRegistrationLists:@[ registrationList.get() ]];
}

- (WKDragDestinationAction)_dragDestinationActionForDropSession:(id<UIDropSession>)session
{
    RetainPtr contentView = _contentView.get();
    id<WKUIDelegatePrivate> uiDelegate = [contentView webViewUIDelegate];
    if ([uiDelegate respondsToSelector:@selector(_webView:dragDestinationActionMaskForDraggingInfo:)])
        return [uiDelegate _webView:[contentView webView] dragDestinationActionMaskForDraggingInfo:session];

    return WKDragDestinationActionAny & ~WKDragDestinationActionLoad;
}

- (OptionSet<WebCore::DragSourceAction>)_allowedDragSourceActions
{
    RetainPtr contentView = _contentView.get();
    auto allowedActions = WebCore::anyDragSourceAction();
    if (![contentView isFirstResponder] || [contentView _isSuppressingSelectionAssistant]) {
        // Don't allow starting a drag on a selection when selection views are not visible.
        allowedActions.remove(WebCore::DragSourceAction::Selection);
    }
    return allowedActions;
}

- (id<UIDragDropSession>)currentDragOrDropSession
{
    if (_dragDropInteractionState.dropSession())
        return _dragDropInteractionState.dropSession();
    return _dragDropInteractionState.dragSession();
}

- (void)_restoreEditMenuIfNeeded
{
    if (!_shouldRestoreEditMenuAfterDrop)
        return;

    [[_contentView.get() textInteractionWrapper] didConcludeDrop];
    _shouldRestoreEditMenuAfterDrop = NO;
}

- (NSArray<UIDragItem *> *)_itemsForBeginningOrAddingToSessionWithRegistrationLists:(NSArray<WebItemProviderRegistrationInfoList *> *)registrationLists stagedDragSource:(const WebKit::DragSourceState&)stagedDragSource
{
    if (!registrationLists.count)
        return @[ ];

    RetainPtr contentView = _contentView.get();
    NSMutableArray *adjustedItemProviders = [NSMutableArray array];
    id<WKUIDelegatePrivate> uiDelegate = [contentView webViewUIDelegate];
    if ([uiDelegate respondsToSelector:@selector(_webView:adjustedDataInteractionItemProvidersForItemProvider:representingObjects:additionalData:)]) {
        // FIXME: We should consider a new UI delegate hook that accepts a list of item providers, so we don't need to invoke this delegate method repeatedly for multiple items.
        for (WebItemProviderRegistrationInfoList *list in registrationLists) {
            NSItemProvider *defaultItemProvider = list.itemProvider;
            if (!defaultItemProvider)
                continue;

            RetainPtr representingObjects = adoptNS([[NSMutableArray alloc] init]);
            RetainPtr additionalData = adoptNS([[NSMutableDictionary alloc] init]);
            [list enumerateItems:[representingObjects, additionalData](id<WebItemProviderRegistrar> item, NSUInteger) {
                if ([item respondsToSelector:@selector(representingObjectForClient)])
                    [representingObjects addObject:item.representingObjectForClient];
                if ([item respondsToSelector:@selector(typeIdentifierForClient)] && [item respondsToSelector:@selector(dataForClient)])
                    [additionalData setObject:item.dataForClient forKey:item.typeIdentifierForClient];
            }];
            NSArray *adjustedItems = [uiDelegate _webView:[contentView webView] adjustedDataInteractionItemProvidersForItemProvider:defaultItemProvider representingObjects:representingObjects.get() additionalData:additionalData.get()];
            if (adjustedItems.count)
                [adjustedItemProviders addObjectsFromArray:adjustedItems];
        }
    } else {
        for (WebItemProviderRegistrationInfoList *list in registrationLists) {
            if (auto *defaultItemProvider = list.itemProvider)
                [adjustedItemProviders addObject:defaultItemProvider];
        }
    }

    NSMutableArray *dragItems = [NSMutableArray arrayWithCapacity:adjustedItemProviders.count];
    for (RetainPtr itemProvider : makeVector<RetainPtr<NSItemProvider>>(adjustedItemProviders)) {
        RetainPtr item = adoptNS([[UIDragItem alloc] initWithItemProvider:itemProvider.get()]);
        [item _setPrivateLocalContext:@(stagedDragSource.itemIdentifier)];
        [dragItems addObject:item.get()];
    }

    return dragItems;
}

static Vector<WebCore::IntSize> sizesOfPlaceholderElementsToInsertWhenDroppingItems(NSArray<NSItemProvider *> *itemProviders)
{
    Vector<WebCore::IntSize> sizes;
    for (NSItemProvider *item in itemProviders) {
        if (!WebCore::MIMETypeRegistry::isSupportedImageMIMEType(WebCore::MIMETypeFromUTI(item.web_fileUploadContentTypes.firstObject)))
            return { };

        WebCore::IntSize presentationSize(item.preferredPresentationSize);
        if (presentationSize.isEmpty())
            return { };

        sizes.append(WTF::move(presentationSize));
    }
    return sizes;
}

- (BOOL)_handleDropByInsertingImagePlaceholders:(NSArray<NSItemProvider *> *)itemProviders session:(id<UIDropSession>)session
{
    RetainPtr contentView = _contentView.get();
    if (![contentView webView]._editable)
        return NO;

    if (_dragDropInteractionState.dragSession())
        return NO;

    if (session.items.count != itemProviders.count)
        return NO;

    auto imagePlaceholderSizes = sizesOfPlaceholderElementsToInsertWhenDroppingItems(itemProviders);
    if (imagePlaceholderSizes.isEmpty())
        return NO;

    RELEASE_LOG(DragAndDrop, "Inserting dropped image placeholders for session: %p", session);

    protect(_page)->insertDroppedImagePlaceholders(imagePlaceholderSizes, [protectedSelf = retainPtr(self), contentView, dragItems = retainPtr(session.items)](auto& placeholderRects, auto&& textIndicator) {
        auto& state = protectedSelf->_dragDropInteractionState;
        if (!textIndicator || !protectedSelf->_dropAnimationCount) {
            RELEASE_LOG(DragAndDrop, "Failed to animate image placeholders: missing text indicator data.");
            return;
        }

        RefPtr unselectedSnapshotImage = textIndicator->contentImageWithoutSelection();
        if (!unselectedSnapshotImage) {
            RELEASE_LOG(DragAndDrop, "Failed to animate image placeholders: missing unselected content image.");
            return;
        }

        RetainPtr unselectedContentImageForEditDrag = adoptNS([[UIImage alloc] initWithCGImage:unselectedSnapshotImage->platformImage().get() scale:protect(protectedSelf->_page)->deviceScaleFactor() orientation:UIImageOrientationUp]);
        RetainPtr snapshotView = adoptNS([[UIImageView alloc] initWithImage:unselectedContentImageForEditDrag.get()]);
        [snapshotView setFrame:textIndicator->contentImageWithoutSelectionRectInRootViewCoordinates()];
        [contentView addSubview:snapshotView.get()];
        protectedSelf->_unselectedContentSnapshot = WTF::move(snapshotView);
        state.deliverDelayedDropPreview(contentView.get(), [contentView unobscuredContentRect], dragItems.get(), placeholderRects);
    });

    return YES;
}

#pragma mark - UIDragInteractionDelegate

- (NSInteger)_dragInteraction:(UIDragInteraction *)interaction dataOwnerForSession:(id<UIDragSession>)session
{
    RetainPtr contentView = _contentView.get();
    id<WKUIDelegatePrivate> uiDelegate = [contentView webViewUIDelegate];
    NSInteger dataOwner = 0;
    if ([uiDelegate respondsToSelector:@selector(_webView:dataOwnerForDragSession:)])
        dataOwner = [uiDelegate _webView:[contentView webView] dataOwnerForDragSession:session];
    return dataOwner;
}

- (void)_dragInteraction:(UIDragInteraction *)interaction itemsForAddingToSession:(id<UIDragSession>)session withTouchAtPoint:(CGPoint)point completion:(void(^)(NSArray<UIDragItem *> *))completion
{
    if (!_dragDropInteractionState.shouldRequestAdditionalItemForDragSession(session)) {
        completion(@[ ]);
        return;
    }

    _dragDropInteractionState.dragSessionWillRequestAdditionalItem(completion);
    protect(_page)->requestAdditionalItemsForDragSession(std::nullopt, WebCore::roundedIntPoint(point), WebCore::roundedIntPoint(point), self._allowedDragSourceActions, [weakContentView = _contentView](bool handled) {
        [weakContentView.get() _didHandleAdditionalDragItemsRequest:handled];
    });
}

- (void)_dragInteraction:(UIDragInteraction *)interaction prepareForSession:(id<UIDragSession>)session completion:(dispatch_block_t)completion
{
    RELEASE_LOG(DragAndDrop, "Preparing for drag session: %p", session);
    if (self.currentDragOrDropSession) {
        // FIXME: Support multiple simultaneous drag sessions in the future.
        RELEASE_LOG(DragAndDrop, "Drag session failed: %p (a current drag session already exists)", session);
        completion();
        return;
    }

    [self cleanUpDragSourceSessionState];

    auto prepareForSession = [weakSelf = WeakObjCPtr<WKDragDropController>(self), weakContentView = _contentView, session = retainPtr(session), completion = makeBlockPtr(completion)](WebKit::ProceedWithTextSelectionInImage proceedWithTextSelectionInImage) {
        auto strongSelf = weakSelf.get();
        auto contentView = weakContentView.get();
        if (!strongSelf || !contentView || proceedWithTextSelectionInImage == WebKit::ProceedWithTextSelectionInImage::Yes) {
            completion();
            return;
        }

        auto dragOrigin = [session locationInView:contentView.get()];
        strongSelf->_dragDropInteractionState.prepareForDragSession(session.get(), completion.get());
        protect(strongSelf->_page)->requestDragStart(std::nullopt, WebCore::roundedIntPoint(dragOrigin), WebCore::roundedIntPoint([contentView convertPoint:dragOrigin toView:[contentView window]]), [strongSelf _allowedDragSourceActions], [weakContentView = WeakObjCPtr { contentView.get() }](bool started) {
            [weakContentView.get() _didHandleDragStartRequest:started];
        });
        RELEASE_LOG(DragAndDrop, "Drag session requested: %p at origin: {%.0f, %.0f}", session.get(), dragOrigin.x, dragOrigin.y);
    };

#if ENABLE(IMAGE_ANALYSIS)
    [_contentView.get() _doAfterPendingImageAnalysis:prepareForSession];
#else
    prepareForSession(WebKit::ProceedWithTextSelectionInImage::No);
#endif
}

- (NSArray<UIDragItem *> *)dragInteraction:(UIDragInteraction *)interaction itemsForBeginningSession:(id<UIDragSession>)session
{
    ASSERT(interaction == _dragInteraction);
    RELEASE_LOG(DragAndDrop, "Drag items requested for session: %p", session);
    if (_dragDropInteractionState.dragSession() != session) {
        RELEASE_LOG(DragAndDrop, "Drag session failed: %p (delegate session does not match %p)", session, _dragDropInteractionState.dragSession());
        return @[ ];
    }

    if (!_dragDropInteractionState.hasStagedDragSource()) {
        RELEASE_LOG(DragAndDrop, "Drag session failed: %p (missing staged drag source)", session);
        return @[ ];
    }

    auto stagedDragSource = _dragDropInteractionState.stagedDragSource();
    auto *registrationLists = [[WebItemProviderPasteboard sharedInstance] takeRegistrationLists];
    NSArray *dragItems = [self _itemsForBeginningOrAddingToSessionWithRegistrationLists:registrationLists stagedDragSource:stagedDragSource];
    if (![dragItems count])
        protect(_page)->dragCancelled(stagedDragSource.frameID);
    else
        [_contentView.get() _cancelLongPressGestureRecognizer];

    RELEASE_LOG(DragAndDrop, "Drag session: %p starting with %tu items", session, [dragItems count]);
    _dragDropInteractionState.clearStagedDragSource([dragItems count] ? WebKit::DragDropInteractionState::DidBecomeActive::Yes : WebKit::DragDropInteractionState::DidBecomeActive::No);

    return dragItems;
}

- (UITargetedDragPreview *)dragInteraction:(UIDragInteraction *)interaction previewForLiftingItem:(UIDragItem *)item session:(id<UIDragSession>)session
{
    RetainPtr contentView = _contentView.get();
    id<WKUIDelegatePrivate> uiDelegate = [contentView webViewUIDelegate];
    if ([uiDelegate respondsToSelector:@selector(_webView:previewForLiftingItem:session:)]) {
        UITargetedDragPreview *overriddenPreview = [uiDelegate _webView:[contentView webView] previewForLiftingItem:item session:session];
        if (overriddenPreview)
            return overriddenPreview;
    }
    return _dragDropInteractionState.previewForLifting(item, contentView.get(), [contentView containerForDragPreviews], [contentView _scroller], [contentView takePositionInformationLinkIndicator]);
}

- (void)dragInteraction:(UIDragInteraction *)interaction willAnimateLiftWithAnimator:(id<UIDragAnimating>)animator session:(id<UIDragSession>)session
{
    RetainPtr contentView = _contentView.get();
    RELEASE_LOG(DragAndDrop, "Drag session willAnimateLiftWithAnimator: %p", session);
    if (_dragDropInteractionState.anyActiveDragSourceContainsSelection()) {
        [contentView cancelActiveTextInteractionGestures];
        if (!_shouldRestoreEditMenuAfterDrop) {
            [protect([contentView textInteractionWrapper]) willBeginDragLift];
            _shouldRestoreEditMenuAfterDrop = YES;
        }
    }

    auto positionForDragEnd = WebCore::roundedIntPoint(_dragDropInteractionState.adjustedPositionForDragEnd());
    RetainPtr<WKDragDropController> protectedSelf(self);
    [animator addCompletion:[session = RetainPtr { session }, positionForDragEnd, protectedSelf, protectedContentView = WTF::move(contentView), page = protect(_page)](UIViewAnimatingPosition finalPosition) {
#if RELEASE_LOG_DISABLED
        UNUSED_PARAM(session);
#endif
        if (finalPosition == UIViewAnimatingPositionStart) {
            RELEASE_LOG(DragAndDrop, "Drag session ended at start: %p", session.get());
            // The lift was canceled, so -dropInteraction:sessionDidEnd: will never be invoked. This is the last chance to clean up.
            [protectedSelf cleanUpDragSourceSessionState];
            page->dragEnded(positionForDragEnd, positionForDragEnd, { });
        }
#if !RELEASE_LOG_DISABLED
        else
            RELEASE_LOG(DragAndDrop, "Drag session did not end at start: %p", session.get());
#endif
    }];
}

- (void)dragInteraction:(UIDragInteraction *)interaction sessionWillBegin:(id<UIDragSession>)session
{
    RetainPtr contentView = _contentView.get();
    RELEASE_LOG(DragAndDrop, "Drag session beginning: %p", session);
    id<WKUIDelegatePrivate> uiDelegate = [contentView webViewUIDelegate];
    if ([uiDelegate respondsToSelector:@selector(_webView:dataInteraction:sessionWillBegin:)])
        [uiDelegate _webView:[contentView webView] dataInteraction:interaction sessionWillBegin:session];

    [protect([contentView actionSheetAssistant]) cleanupSheet];
    _dragDropInteractionState.dragSessionWillBegin();
    protect(_page)->didStartDrag(_dragDropInteractionState.initialDragSourceFrameID());
}

- (void)dragInteraction:(UIDragInteraction *)interaction session:(id<UIDragSession>)session didEndWithOperation:(UIDropOperation)operation
{
    RetainPtr contentView = _contentView.get();
    RELEASE_LOG(DragAndDrop, "Drag session ended: %p (with operation: %tu, performing operation: %d, began dragging: %d)", session, operation, _dragDropInteractionState.isPerformingDrop(), _dragDropInteractionState.didBeginDragging());

    [self _restoreEditMenuIfNeeded];

    id<WKUIDelegatePrivate> uiDelegate = [contentView webViewUIDelegate];
    if ([uiDelegate respondsToSelector:@selector(_webView:dataInteraction:session:didEndWithOperation:)])
        [uiDelegate _webView:[contentView webView] dataInteraction:interaction session:session didEndWithOperation:operation];

    if (_dragDropInteractionState.isPerformingDrop())
        return;

    [self cleanUpDragSourceSessionState];
    protect(_page)->dragEnded(WebCore::roundedIntPoint(_dragDropInteractionState.adjustedPositionForDragEnd()), WebCore::roundedIntPoint(_dragDropInteractionState.adjustedPositionForDragEnd()), coreDragOperationForUIDropOperation(operation));
}

- (UITargetedDragPreview *)dragInteraction:(UIDragInteraction *)interaction previewForCancellingItem:(UIDragItem *)item withDefault:(UITargetedDragPreview *)defaultPreview
{
    RetainPtr contentView = _contentView.get();
    id<WKUIDelegatePrivate> uiDelegate = [contentView webViewUIDelegate];
    if ([uiDelegate respondsToSelector:@selector(_webView:previewForCancellingItem:withDefault:)]) {
        UITargetedDragPreview *overriddenPreview = [uiDelegate _webView:[contentView webView] previewForCancellingItem:item withDefault:defaultPreview];
        if (overriddenPreview)
            return overriddenPreview;
    }
    return _dragDropInteractionState.previewForCancelling(item, contentView.get(), [contentView unscaledView], [contentView _scroller]);
}

- (void)dragInteraction:(UIDragInteraction *)interaction item:(UIDragItem *)item willAnimateCancelWithAnimator:(id<UIDragAnimating>)animator
{
    _isAnimatingDragCancel = YES;
    RELEASE_LOG(DragAndDrop, "Drag interaction willAnimateCancelWithAnimator");
    auto previewViews = _dragDropInteractionState.takePreviewViewsForDragCancel();
    for (auto& previewView : borrow(previewViews))
        [previewView setAlpha:0];

    auto frameID = _dragDropInteractionState.dragSourceFrameIDForItem(item);
    [animator addCompletion:[protectedSelf = retainPtr(self), protectedContentView = _contentView.get(), previewViews = WTF::move(previewViews), page = protect(_page), frameID](UIViewAnimatingPosition finalPosition) mutable {
        RELEASE_LOG(DragAndDrop, "Drag interaction willAnimateCancelWithAnimator (animation completion block fired)");
        for (auto& previewView : borrow(previewViews))
            [previewView setAlpha:1];

        page->dragCancelled(frameID);

        page->callAfterNextPresentationUpdate([previewViews = WTF::move(previewViews), protectedSelf = WTF::move(protectedSelf), protectedContentView = WTF::move(protectedContentView)] {
            for (auto& previewView : borrow(previewViews))
                [previewView removeFromSuperview];

            protectedSelf->_isAnimatingDragCancel = NO;
        });
    }];
}

- (void)dragInteraction:(UIDragInteraction *)interaction sessionDidTransferItems:(id<UIDragSession>)session
{
    [protect(existingLocalDragSessionContext(session)) cleanUpTemporaryDirectories];
}

#if USE(BROWSERENGINEKIT)

#pragma mark - BEDragInteractionDelegate

- (void)dragInteraction:(BEDragInteraction *)interaction prepareDragSession:(id<UIDragSession>)session completion:(BOOL(^)(void))completion
{
    [self _dragInteraction:interaction prepareForSession:session completion:[completion = makeBlockPtr(completion)] {
        completion();
    }];
}

- (void)dragInteraction:(BEDragInteraction *)interaction itemsForAddingToSession:(id<UIDragSession>)session forTouchAtPoint:(CGPoint)point completion:(BOOL(^)(NSArray<UIDragItem *> *))completion
{
    [self _dragInteraction:interaction itemsForAddingToSession:session withTouchAtPoint:point completion:[completion = makeBlockPtr(completion)](NSArray<UIDragItem *> *items) {
        completion(items);
    }];
}

#endif // USE(BROWSERENGINEKIT)

#pragma mark - UIDropInteractionDelegate

- (NSInteger)_dropInteraction:(UIDropInteraction *)interaction dataOwnerForSession:(id<UIDropSession>)session
{
    RetainPtr contentView = _contentView.get();
    id<WKUIDelegatePrivate> uiDelegate = [contentView webViewUIDelegate];
    NSInteger dataOwner = 0;
    if ([uiDelegate respondsToSelector:@selector(_webView:dataOwnerForDropSession:)])
        dataOwner = [uiDelegate _webView:[contentView webView] dataOwnerForDropSession:session];
    return dataOwner;
}

- (BOOL)dropInteraction:(UIDropInteraction *)interaction canHandleSession:(id<UIDropSession>)session
{
    // FIXME: Support multiple simultaneous drop sessions in the future.
    id<UIDragDropSession> dragOrDropSession = self.currentDragOrDropSession;
    RELEASE_LOG(DragAndDrop, "Can handle drag session: %p with local session: %p existing session: %p?", session, session.localDragSession, dragOrDropSession);

    return !dragOrDropSession || session.localDragSession == dragOrDropSession;
}

- (void)dropInteraction:(UIDropInteraction *)interaction sessionDidEnter:(id<UIDropSession>)session
{
    RELEASE_LOG(DragAndDrop, "Drop session entered: %p with %tu items", session, session.items.count);
    auto dragData = [self dragDataForDropSession:session dragDestinationAction:[self _dragDestinationActionForDropSession:session]];

    _dragDropInteractionState.dropSessionDidEnterOrUpdate(session, dragData);

    [[WebItemProviderPasteboard sharedInstance] setItemProviders:protect(extractItemProvidersFromDropSession(session)) dropSession:session];
    protect(_page)->dragEntered(dragData, WebCore::Pasteboard::nameOfDragPasteboard());
}

- (UIDropProposal *)dropInteraction:(UIDropInteraction *)interaction sessionDidUpdate:(id<UIDropSession>)session
{
    RetainPtr contentView = _contentView.get();
    [[WebItemProviderPasteboard sharedInstance] setItemProviders:protect(extractItemProvidersFromDropSession(session)) dropSession:session];

    Ref page = *_page;
    auto dragData = [self dragDataForDropSession:session dragDestinationAction:[self _dragDestinationActionForDropSession:session]];
    page->dragUpdated(dragData, WebCore::Pasteboard::nameOfDragPasteboard());
    _dragDropInteractionState.dropSessionDidEnterOrUpdate(session, dragData);

    auto delegate = [contentView webViewUIDelegate];
    auto operation = dropOperationForWebCoreDragOperation(page->currentDragOperation());
    if ([delegate respondsToSelector:@selector(_webView:willUpdateDataInteractionOperationToOperation:forSession:)])
        operation = static_cast<UIDropOperation>([delegate _webView:[contentView webView] willUpdateDataInteractionOperationToOperation:operation forSession:session]);

    RetainPtr proposal = adoptNS([[UIDropProposal alloc] initWithDropOperation:static_cast<UIDropOperation>(operation)]);
    auto dragHandlingMethod = page->currentDragHandlingMethod();
    if (dragHandlingMethod == WebCore::DragHandlingMethod::EditPlainText || dragHandlingMethod == WebCore::DragHandlingMethod::EditRichText) {
        // When dragging near the top or bottom edges of an editable element, enabling precision drop mode may result in the drag session hit-testing outside of the editable
        // element, causing the drag to no longer be accepted. This in turn disables precision drop mode, which causes the drag session to hit-test inside of the editable
        // element again, which enables precision mode, thus continuing the cycle. To avoid precision mode thrashing, we forbid precision mode when dragging near the top or
        // bottom of the editable element.
        auto minimumDistanceFromVerticalEdgeForPreciseDrop = 25 / [contentView webView].scrollView.zoomScale;
        [proposal setPrecise:CGRectContainsPoint(CGRectInset(page->currentDragCaretEditableElementRect(), 0, minimumDistanceFromVerticalEdgeForPreciseDrop), [session locationInView:contentView.get()])];
    } else
        [proposal setPrecise:NO];

    if ([delegate respondsToSelector:@selector(_webView:willUpdateDropProposalToProposal:forSession:)])
        proposal = [delegate _webView:[contentView webView] willUpdateDropProposalToProposal:proposal.get() forSession:session];

    return proposal.autorelease();
}

- (void)dropInteraction:(UIDropInteraction *)interaction sessionDidExit:(id<UIDropSession>)session
{
    RELEASE_LOG(DragAndDrop, "Drop session exited: %p with %tu items", session, session.items.count);
    [[WebItemProviderPasteboard sharedInstance] setItemProviders:protect(extractItemProvidersFromDropSession(session)) dropSession:session];

    Ref page = *_page;
    auto dragData = [self dragDataForDropSession:session dragDestinationAction:WKDragDestinationActionAny];
    page->dragExited(dragData);
    page->resetCurrentDragInformation();

    _dragDropInteractionState.dropSessionDidExit();
}

- (void)dropInteraction:(UIDropInteraction *)interaction performDrop:(id<UIDropSession>)session
{
    RetainPtr contentView = _contentView.get();
    RetainPtr itemProviders = extractItemProvidersFromDropSession(session);
    id<WKUIDelegatePrivate> uiDelegate = [contentView webViewUIDelegate];
    if ([uiDelegate respondsToSelector:@selector(_webView:performDataInteractionOperationWithItemProviders:)]) {
        if ([uiDelegate _webView:[contentView webView] performDataInteractionOperationWithItemProviders:itemProviders.get()])
            return;
    }

    if ([uiDelegate respondsToSelector:@selector(_webView:willPerformDropWithSession:)]) {
        itemProviders = extractItemProvidersFromDragItems([uiDelegate _webView:[contentView webView] willPerformDropWithSession:session]);
        if (!itemProviders.get().count)
            return;
    }

    _dragDropInteractionState.dropSessionWillPerformDrop();

    [[WebItemProviderPasteboard sharedInstance] setItemProviders:itemProviders.get() dropSession:session];
    [[WebItemProviderPasteboard sharedInstance] incrementPendingOperationCount];
    auto dragData = [self dragDataForDropSession:session dragDestinationAction:WKDragDestinationActionAny];
    BOOL shouldSnapshotView = ![self _handleDropByInsertingImagePlaceholders:itemProviders.get() session:session];

    RELEASE_LOG(DragAndDrop, "Loading data from %tu item providers for session: %p", itemProviders.get().count, session);
    // Always loading content from the item provider ensures that the web process will be allowed to call back in to the UI
    // process to access pasteboard contents at a later time. Ideally, we only need to do this work if we're over a file input
    // or the page prevented default on `dragover`, but without this, dropping into a normal editable areas will fail due to
    // item providers not loading any data.
    RetainPtr<WKDragDropController> retainedSelf(self);
    [[WebItemProviderPasteboard sharedInstance] doAfterLoadingProvidedContentIntoFileURLs:[retainedSelf, contentView, capturedDragData = WTF::move(dragData), shouldSnapshotView](NSArray *fileURLs) mutable {
        RELEASE_LOG(DragAndDrop, "Loaded data into %tu files", fileURLs.count);
        Vector<String> filenames;
        for (NSURL *fileURL in fileURLs)
            filenames.append([fileURL path]);
        capturedDragData.setFileNames(filenames);

        Ref page = *retainedSelf->_page;
        if (!page->hasRunningProcess()) {
            if (RefPtr pageClient = page->pageClient())
                pageClient->didPerformDragOperation(false);
            return;
        }

        WebKit::SandboxExtensionHandle sandboxExtensionHandle;
        Vector<WebKit::SandboxExtensionHandle> sandboxExtensionForUpload;
        auto dragPasteboardName = WebCore::Pasteboard::nameOfDragPasteboard();
        page->createSandboxExtensionsIfNeeded(filenames, sandboxExtensionHandle, sandboxExtensionForUpload);
        page->performDragOperation(capturedDragData, dragPasteboardName, WTF::move(sandboxExtensionHandle), WTF::move(sandboxExtensionForUpload));
        if (shouldSnapshotView) {
            retainedSelf->_visibleContentViewSnapshot = [contentView snapshotViewAfterScreenUpdates:NO];
            [retainedSelf->_visibleContentViewSnapshot setFrame:[contentView bounds]];
            [contentView addSubview:retainedSelf->_visibleContentViewSnapshot.get()];
        }
    }];
}

- (void)dropInteraction:(UIDropInteraction *)interaction item:(UIDragItem *)item willAnimateDropWithAnimator:(id<UIDragAnimating>)animator
{
    _dropAnimationCount++;
    [animator addCompletion:[strongSelf = retainPtr(self), protectedContentView = _contentView.get()](UIViewAnimatingPosition) {
        if (!--strongSelf->_dropAnimationCount)
            [std::exchange(strongSelf->_unselectedContentSnapshot, nil) removeFromSuperview];
    }];
}

- (void)dropInteraction:(UIDropInteraction *)interaction concludeDrop:(id<UIDropSession>)session
{
    [_contentView.get() _removeContainerForDropPreviews];
    [std::exchange(_visibleContentViewSnapshot, nil) removeFromSuperview];
    [std::exchange(_unselectedContentSnapshot, nil) removeFromSuperview];
    protect(_page)->didConcludeDrop();
}

- (UITargetedDragPreview *)dropInteraction:(UIDropInteraction *)interaction previewForDroppingItem:(UIDragItem *)item withDefault:(UITargetedDragPreview *)defaultPreview
{
    if (auto preview = _dragDropInteractionState.finalDropPreview(item))
        return preview;

    _dragDropInteractionState.addDefaultDropPreview(item, defaultPreview);

    CGRect caretRect = protect(_page)->currentDragCaretRect();
    if (CGRectIsEmpty(caretRect))
        return nil;

    RetainPtr contentView = _contentView.get();
    UIView *textEffectsWindow = [contentView textEffectsWindow];
    auto caretRectInWindowCoordinates = [contentView convertRect:caretRect toCoordinateSpace:textEffectsWindow];
    auto caretCenterInWindowCoordinates = CGPointMake(CGRectGetMidX(caretRectInWindowCoordinates), CGRectGetMidY(caretRectInWindowCoordinates));
    auto targetPreviewCenterInWindowCoordinates = CGPointMake(caretCenterInWindowCoordinates.x + defaultPreview.size.width / 2, caretCenterInWindowCoordinates.y + defaultPreview.size.height / 2);
    RetainPtr target = adoptNS([[UIDragPreviewTarget alloc] initWithContainer:textEffectsWindow center:targetPreviewCenterInWindowCoordinates transform:CGAffineTransformIdentity]);
    return [defaultPreview retargetedPreviewWithTarget:target.get()];
}

- (void)dropInteraction:(UIDropInteraction *)interaction sessionDidEnd:(id<UIDropSession>)session
{
    RELEASE_LOG(DragAndDrop, "Drop session ended: %p (performing operation: %d, began dragging: %d)", session, _dragDropInteractionState.isPerformingDrop(), _dragDropInteractionState.didBeginDragging());
    if (_dragDropInteractionState.isPerformingDrop()) {
        // In the case where we are performing a drop, wait until after the drop is handled in the web process to reset drag and drop interaction state.
        return;
    }

    if (_dragDropInteractionState.didBeginDragging()) {
        // In the case where the content view is a source of drag items, wait until -dragInteraction:session:didEndWithOperation: to reset drag and drop interaction state.
        return;
    }

    CGPoint global;
    CGPoint client;
    [self computeClientAndGlobalPointsForDropSession:session outClientPoint:&client outGlobalPoint:&global];
    [self cleanUpDragSourceSessionState];
    protect(_page)->dragEnded(WebCore::roundedIntPoint(client), WebCore::roundedIntPoint(global), { });
}

- (void)_doAfterReceivingEditDragSnapshotForTesting:(dispatch_block_t)action
{
    ASSERT(!_actionToPerformAfterReceivingEditDragSnapshot);
    if (_waitingForEditDragSnapshot) {
        _actionToPerformAfterReceivingEditDragSnapshot = action;
        return;
    }
    action();
}

@end

#endif // PLATFORM(IOS_FAMILY) && ENABLE(DRAG_SUPPORT)
