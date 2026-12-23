/*
 * Copyright (C) 2013-2026 Apple Inc. All rights reserved.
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
#import "WKContentViewInteraction.h"

#if PLATFORM(IOS_FAMILY)

#import "APIPageConfiguration.h"
#import "BrowsingContextGroup.h"
#import "Connection.h"
#import "FrameProcess.h"
#import "FullscreenClient.h"
#import "GPUProcessProxy.h"
#import "LayerHostingVisibilityPropagator.h"
#import "Logging.h"
#import "ModelProcessProxy.h"
#import "PDFDisplayMode.h"
#import "PageClientImplIOS.h"
#import "PendingSnapshotDrawing.h"
#import "PickerDismissalReason.h"
#import "PrintInfo.h"
#import "RemoteLayerTreeCommitBundle.h"
#import "RemoteLayerTreeDrawingAreaProxyIOS.h"
#import "RemotePageProxy.h"
#import "SmartMagnificationController.h"
#import "UIKitSPI.h"
#import "UIKitUtilities.h"
#import "VisibleContentRectUpdateInfo.h"
#import "WKAPICast.h"
#import "WKBrowsingContextGroupPrivate.h"
#import "WKInspectorHighlightView.h"
#import "WKPickerPresenter.h"
#import "WKPreferencesInternal.h"
#import "WKUIDelegatePrivate.h"
#import "WKVisibilityPropagationView.h"
#import "WKWebViewConfiguration.h"
#import "WKWebViewIOS.h"
#import "WebFrameProxy.h"
#import "WebKit2Initialize.h"
#import "WebPageGroup.h"
#import "WebPageMessages.h"
#import "WebPageProxy.h"
#import "WebPageProxyMessages.h"
#import "WebProcessPool.h"
#import "_WKFrameHandleInternal.h"
#import "_WKWebViewPrintFormatterInternal.h"
#import <CoreGraphics/CoreGraphics.h>
#import <WebCore/AXObjectCache.h>
#import <WebCore/AXRemoteTokenIOS.h>
#import <WebCore/AccessibilityObject.h>
#import <WebCore/FloatConversion.h>
#import <WebCore/FloatQuad.h>
#import <WebCore/FloatRect.h>
#import <WebCore/InspectorOverlay.h>
#import <WebCore/LocalFrameView.h>
#import <WebCore/NotImplemented.h>
#import <WebCore/PlatformScreen.h>
#import <WebCore/ProcessIdentifier.h>
#import <WebCore/Quirks.h>
#import <WebCore/Site.h>
#import <WebCore/ViewportSegments.h>
#import <pal/cocoa/SPIConstants.h>
#import <pal/spi/cocoa/NSAccessibilitySPI.h>
#import <pal/spi/cocoa/QuartzCoreSPI.h>
#import <wtf/Borrow.h>
#import <wtf/Condition.h>
#import <wtf/RetainPtr.h>
#import <wtf/UUID.h>
#import <wtf/cocoa/RuntimeApplicationChecksCocoa.h>
#import <wtf/cocoa/SpanCocoa.h>
#import <wtf/cocoa/VectorCocoa.h>
#import <wtf/darwin/DispatchExtras.h>
#import <wtf/text/MakeString.h>
#import <wtf/text/TextStream.h>
#import <wtf/threads/BinarySemaphore.h>

#if USE(EXTENSIONKIT)
#import <UIKit/UIInteraction.h>
#import "ExtensionKitSPI.h"
#endif

#if ENABLE(MODEL_PROCESS)
#import "PortalPresentationManagerProxy.h"
#endif

#import "AppKitSoftLink.h"

#if HAVE(UIKIT_PRINTING)

@interface _WKPrintFormattingAttributes : NSObject
@property (nonatomic, readonly) size_t pageCount;
@property (nonatomic, readonly) WebCore::FloatBoxExtent computedPageMargin;
@property (nonatomic, readonly) Markable<WebCore::FrameIdentifier> frameID;
@property (nonatomic, readonly) WebKit::PrintInfo printInfo;
@end

@implementation _WKPrintFormattingAttributes

- (instancetype)initWithPageCount:(size_t)pageCount computedPageMargin:(WebCore::FloatBoxExtent)computedPageMargin frameID:(WebCore::FrameIdentifier)frameID printInfo:(WebKit::PrintInfo)printInfo
{
    if (!(self = [super init]))
        return nil;

    _pageCount = pageCount;
    _computedPageMargin = computedPageMargin;
    _frameID = frameID;
    _printInfo = printInfo;

    return self;
}

@end

typedef NS_ENUM(NSInteger, _WKPrintRenderingCallbackType) {
    _WKPrintRenderingCallbackTypePreview,
    _WKPrintRenderingCallbackTypePrint,
};

#endif // HAVE(UIKIT_PRINTING)

@interface WKInspectorIndicationView : UIView
@end

@implementation WKInspectorIndicationView

- (instancetype)initWithFrame:(CGRect)frame
{
    if (!(self = [super initWithFrame:frame]))
        return nil;
    self.userInteractionEnabled = NO;
    self.backgroundColor = [UIColor colorWithRed:(111.0 / 255.0) green:(168.0 / 255.0) blue:(220.0 / 255.0) alpha:0.66f];
    return self;
}

@end

@interface WKNSUndoManager : NSUndoManager
@property (readonly, weak) WKContentView *contentView;
@end

@implementation WKNSUndoManager {
    BOOL _isRegisteringUndoCommand;
}

- (instancetype)initWithContentView:(WKContentView *)contentView
{
    if (!(self = [super init]))
        return nil;

    _isRegisteringUndoCommand = NO;
    _contentView = contentView;
    return self;
}

- (void)beginUndoGrouping
{
    if (!_isRegisteringUndoCommand)
        [protect(_contentView) _closeCurrentTypingCommand];

    [super beginUndoGrouping];
}

- (void)registerUndoWithTarget:(id)target selector:(SEL)selector object:(id)object
{
    SetForScope registrationScope { _isRegisteringUndoCommand, YES };

    [super registerUndoWithTarget:target selector:selector object:object];
}

- (void)registerUndoWithTarget:(id)target handler:(void (^)(id))undoHandler
{
    SetForScope registrationScope { _isRegisteringUndoCommand, YES };

    [super registerUndoWithTarget:target handler:undoHandler];
}

@end

@interface WKNSKeyEventSimulatorUndoManager : WKNSUndoManager

@end

@implementation WKNSKeyEventSimulatorUndoManager

- (BOOL)canUndo 
{
    return YES;
}

- (BOOL)canRedo 
{
    return YES;
}

- (void)undo 
{
    [self.contentView generateSyntheticEditingCommand:WebKit::SyntheticEditingCommandType::Undo];
}

- (void)redo 
{
    [self.contentView generateSyntheticEditingCommand:WebKit::SyntheticEditingCommandType::Redo];
}

@end

@implementation WKContentView {
    const std::unique_ptr<WebKit::PageClientImpl> _pageClient;

    RetainPtr<UIView> _rootContentView;
    RetainPtr<UIView> _fixedClippingView;
    RetainPtr<WKInspectorIndicationView> _inspectorIndicationView;
    RetainPtr<WKInspectorHighlightView> _inspectorHighlightView;

#if HAVE(SPATIAL_TRACKING_LABEL)
    String _spatialTrackingLabel;
    RetainPtr<UIView> _spatialTrackingView;
#endif

#if HAVE(VISIBILITY_PROPAGATION_VIEW)
    RetainPtr<NSMutableSet<WKVisibilityPropagationView *>> _visibilityPropagationViews;
#if ENABLE(ENDOWMENT_BASED_APPLICATION_STATE_TRACKING)
    WeakHashSet<WebKit::LayerHostingVisibilityPropagator> _layerHostingVisibilityPropagators;
#endif
#endif // HAVE(VISIBILITY_PROPAGATION_VIEW)

    __weak UIScreen *_screen;

    RetainPtr<WKNSUndoManager> _undoManager;
    RetainPtr<WKNSKeyEventSimulatorUndoManager> _undoManagerForSimulatingKeyEvents;

#if HAVE(UIKIT_PRINTING)
    Lock _pendingBackgroundPrintFormattersLock;
    RetainPtr<NSMutableSet> _pendingBackgroundPrintFormatters;
    Markable<IPC::Connection::AsyncReplyID> _printRenderingCallbackID;
    _WKPrintRenderingCallbackType _printRenderingCallbackType;
#endif

    Vector<RetainPtr<NSURL>> _temporaryURLsToDeleteWhenDeallocated;

#if HAVE(UIVIEW_RESERVED_REGION)
    RetainPtr<NSArray<NSValue *>> _viewportFoldRectsForTesting;
#endif
}

- (instancetype)_commonInitializationWithProcessPool:(WebKit::WebProcessPool&)processPool configuration:(Ref<API::PageConfiguration>&&)configuration
{
    ASSERT(_pageClient);

    _page = processPool.createWebPage(*_pageClient, WTF::move(configuration));
    Ref page = *_page;

    auto& pageConfiguration = page->configuration();
    page->initializeWebPage(pageConfiguration.openedSite(), pageConfiguration.initialSandboxFlags(), pageConfiguration.initialReferrerPolicy());

    [self _updateRuntimeProtocolConformanceIfNeeded];

    page->setIntrinsicDeviceScaleFactor([self intrinsicDeviceScaleFactor]);
    page->setUseFixedLayout(true);
    page->setScreenIsBeingCaptured([self screenIsBeingCaptured]);

    page->windowScreenDidChange(WebCore::displayID(self.window.screen));

#if ENABLE(FULLSCREEN_API)
    page->setFullscreenClient(makeUnique<WebKit::FullscreenClient>(self.webView));
#endif

    WebKit::WebProcessPool::statistics().wkViewCount++;

    _fixedClippingView = adoptNS([[UIView alloc] init]);
    [_fixedClippingView layer].name = @"FixedClipping";
    [_fixedClippingView layer].masksToBounds = YES;
    [_fixedClippingView layer].anchorPoint = CGPointZero;
    [self addSubview:_fixedClippingView.get()];

    _rootContentView = adoptNS([[UIView alloc] init]);
    [_rootContentView layer].name = @"RootContent";
    [_rootContentView layer].masksToBounds = NO;
    [_rootContentView layer].anchorPoint = CGPointZero;
    [_fixedClippingView addSubview:_rootContentView.get()];

    _pickerPresenter = adoptNS([[WKPickerPresenter alloc] initWithContentView:self]);
#if HAVE(PEPPER_UI_CORE)
    _quickboardPresenter = adoptNS([[WKQuickboardPresenter alloc] initWithContentView:self]);
#endif

    if (!linkedOnOrAfterSDKWithBehavior(SDKAlignedBehavior::LazyGestureRecognizerInstallation))
        [self setUpInteraction];
    [self setUserInteractionEnabled:YES];

    self.layer.hitTestsAsOpaque = YES;

#if HAVE(UI_FOCUS_EFFECT)
    if ([self respondsToSelector:@selector(setFocusEffect:)])
        self.focusEffect = nil;
#endif

#if HAVE(VISIBILITY_PROPAGATION_VIEW)
    [self addSubview:[self _createVisibilityPropagationView].get()];
    [self _setupVisibilityPropagation];
#endif

#if HAVE(SPATIAL_TRACKING_LABEL)
#if HAVE(SPATIAL_AUDIO_EXPERIENCE)
    if (!_page->preferences().preferSpatialAudioExperience()) {
#endif
        _spatialTrackingView = adoptNS([[UIView alloc] init]);
        [_spatialTrackingView layer].separatedState = kCALayerSeparatedStateTracked;
        _spatialTrackingLabel = makeString("WKContentView Label: "_s, createVersion4UUIDString());
        [[_spatialTrackingView layer] setValue:_spatialTrackingLabel.createNSString().get() forKeyPath:@"separatedOptions.STSLabel"];
        [_spatialTrackingView setAutoresizingMask:UIViewAutoresizingFlexibleLeftMargin | UIViewAutoresizingFlexibleRightMargin | UIViewAutoresizingFlexibleTopMargin | UIViewAutoresizingFlexibleBottomMargin];
        [_spatialTrackingView setFrame:CGRectMake(CGRectGetMidX(self.bounds), CGRectGetMidY(self.bounds), 0, 0)];
        [_spatialTrackingView setUserInteractionEnabled:NO];
        [self addSubview:_spatialTrackingView.get()];
#if HAVE(SPATIAL_AUDIO_EXPERIENCE)
    }
#endif
#endif

    [[NSNotificationCenter defaultCenter] addObserver:self selector:@selector(_applicationWillResignActive:) name:UIApplicationWillResignActiveNotification object:[UIApplication sharedApplication]];
    [[NSNotificationCenter defaultCenter] addObserver:self selector:@selector(_applicationDidBecomeActive:) name:UIApplicationDidBecomeActiveNotification object:[UIApplication sharedApplication]];
    [[NSNotificationCenter defaultCenter] addObserver:self selector:@selector(_applicationDidEnterBackground:) name:UIApplicationDidEnterBackgroundNotification object:[UIApplication sharedApplication]];
    [[NSNotificationCenter defaultCenter] addObserver:self selector:@selector(_applicationWillEnterForeground:) name:UIApplicationWillEnterForegroundNotification object:[UIApplication sharedApplication]];

    [self registerForTraitChanges:@[ UITraitDisplayScale.class ] withTarget:self action:@selector(_displayScaleDidChange)];
    [self registerForTraitChanges:@[ UITraitSceneCaptureState.class ] withTarget:self action:@selector(_sceneCaptureStateDidChange)];
    [self registerForTraitChanges:@[ UITraitHorizontalSizeClass.class ] withTarget:self action:@selector(_horizontalSizeClassDidChange)];

    return self;
}

#if HAVE(UIVIEW_RESERVED_REGION)

- (void)layoutSubviews
{
    [super layoutSubviews];
    [self _updateViewportSegments];
}

- (RetainPtr<NSArray<NSValue *>>)_viewportFoldRects
{
    if (_viewportFoldRectsForTesting)
        return _viewportFoldRectsForTesting;

    RetainPtr regions = [self reservedRegionsOfKind:[UIViewReservedRegionKind divisionRegionKind]];
    RetainPtr<NSMutableArray<NSValue *>> foldRects = [NSMutableArray arrayWithCapacity:[regions count]];
    for (UIViewReservedRegion *region in regions.get())
        [foldRects addObject:[NSValue valueWithCGRect:UIEdgeInsetsInsetRect(region.frame, region.margins)]];
    return foldRects;
}

- (void)_updateViewportSegments
{
    RefPtr page = _page.get();
    if (!page || !protect(page->preferences())->viewportSegmentsAPIEnabled())
        return;

    RetainPtr foldRects = [self _viewportFoldRects];

    if (![foldRects count]) {
        page->setViewportSegments(WebCore::ViewportSegments { });
        return;
    }

    RetainPtr<NSMutableArray<NSValue *>> verticalFolds = [NSMutableArray array];
    RetainPtr<NSMutableArray<NSValue *>> horizontalFolds = [NSMutableArray array];

    for (NSValue *foldRectValue in foldRects.get()) {
        CGRect foldRect = foldRectValue.CGRectValue;

        if (foldRect.size.width < 1.0f)
            [verticalFolds addObject:foldRectValue];
        else if (foldRect.size.height < 1.0f)
            [horizontalFolds addObject:foldRectValue];
    }

    [verticalFolds sortUsingComparator:^(NSValue *a, NSValue *b) {
        return a.CGRectValue.origin.x < b.CGRectValue.origin.x ? NSOrderedAscending : NSOrderedDescending;
    }];
    [horizontalFolds sortUsingComparator:^(NSValue *a, NSValue *b) {
        return a.CGRectValue.origin.y < b.CGRectValue.origin.y ? NSOrderedAscending : NSOrderedDescending;
    }];

    unsigned columns = static_cast<unsigned>([verticalFolds count]) + 1;
    unsigned rows = static_cast<unsigned>([horizontalFolds count]) + 1;

    if (columns == 1 && rows == 1) {
        page->setViewportSegments(WebCore::ViewportSegments { });
        return;
    }

    CGFloat viewWidth = self.bounds.size.width;
    CGFloat viewHeight = self.bounds.size.height;

    Vector<std::pair<CGFloat, CGFloat>> columnRanges(ReserveCapacityTag { }, columns);
    CGFloat xStart = 0;
    for (NSValue *value in verticalFolds.get()) {
        CGRect fold = value.CGRectValue;
        columnRanges.append({ xStart, CGRectGetMinX(fold) });
        xStart = CGRectGetMaxX(fold);
    }
    columnRanges.append({ xStart, viewWidth });

    Vector<std::pair<CGFloat, CGFloat>> rowRanges(ReserveCapacityTag { }, rows);
    CGFloat yStart = 0;
    for (NSValue *value in horizontalFolds.get()) {
        CGRect fold = value.CGRectValue;
        rowRanges.append({ yStart, CGRectGetMinY(fold) });
        yStart = CGRectGetMaxY(fold);
    }
    rowRanges.append({ yStart, viewHeight });

    WebCore::ViewportSegments segments;
    segments.columns = columns;
    segments.rows = rows;
    segments.segmentRects.reserveInitialCapacity(columns * rows);
    for (unsigned y = 0; y < rows; ++y) {
        for (unsigned x = 0; x < columns; ++x) {
            auto [x0, x1] = columnRanges[x];
            auto [y0, y1] = rowRanges[y];
            segments.segmentRects.append(WebCore::FloatRect(x0, y0, x1 - x0, y1 - y0));
        }
    }

    page->setViewportSegments(segments);
}

- (void)_setViewportFoldRectsForTesting:(NSArray<NSValue *> *)foldRects
{
    _viewportFoldRectsForTesting = foldRects;
    [self _updateViewportSegments];
}

#endif // HAVE(UIVIEW_RESERVED_REGION)

#if HAVE(VISIBILITY_PROPAGATION_VIEW)

- (void)_setupVisibilityPropagationForWebProcess:(WebKit::WebProcessProxy&)process contextID:(WebKit::LayerHostingContextID)contextID
{
    for (RetainPtr visibilityPropagationView : makeVector<RetainPtr<WKVisibilityPropagationView>>([_visibilityPropagationViews allObjects]))
        [visibilityPropagationView propagateVisibilityToProcess:process contextID:contextID];
#if ENABLE(ENDOWMENT_BASED_APPLICATION_STATE_TRACKING)
    for (auto& propagator : _layerHostingVisibilityPropagators)
        propagator.propagateVisibilityToProcess(process);
#endif
}

- (void)_removeVisibilityPropagationForWebProcess:(WebKit::WebProcessProxy&)process
{
    for (RetainPtr visibilityPropagationView : makeVector<RetainPtr<WKVisibilityPropagationView>>([_visibilityPropagationViews allObjects]))
        [visibilityPropagationView stopPropagatingVisibilityToProcess:process];
#if ENABLE(ENDOWMENT_BASED_APPLICATION_STATE_TRACKING)
    for (auto& propagator : _layerHostingVisibilityPropagators)
        propagator.stopPropagatingVisibilityToProcess(process);
#endif
}

- (void)_setupVisibilityPropagationForAllWebProcesses
{
    RefPtr page = _page.get();
    if (!page)
        return;

    if (!page->hasRunningProcess())
        return;

    Ref mainFrameProcess = page->siteIsolatedProcess();
    [self _setupVisibilityPropagationForWebProcess:mainFrameProcess contextID:page->contextIDForVisibilityPropagationInWebProcess()];

    protect(page->browsingContextGroup())->forEachRemotePage(*page, [&](auto& remotePage) {
        [self _setupVisibilityPropagationForWebProcess:protect(remotePage.process()) contextID:remotePage.contextIDForVisibilityPropagationInWebProcess()];
    });
}

#if ENABLE(GPU_PROCESS)
- (void)_setupVisibilityPropagationForGPUProcess
{
    RefPtr page = _page.get();
    if (!page)
        return;

    RefPtr gpuProcess = page->configuration().processPool().gpuProcess();
    if (!gpuProcess)
        return;

    for (RetainPtr visibilityPropagationView : makeVector<RetainPtr<WKVisibilityPropagationView>>([_visibilityPropagationViews allObjects]))
        [visibilityPropagationView propagateVisibilityToProcess:*gpuProcess contextID:page->contextIDForVisibilityPropagationInGPUProcess()];
#if ENABLE(ENDOWMENT_BASED_APPLICATION_STATE_TRACKING)
    for (auto& propagator : _layerHostingVisibilityPropagators)
        propagator.propagateVisibilityToProcess(*gpuProcess);
#endif
}
#endif // ENABLE(GPU_PROCESS)

#if ENABLE(MODEL_PROCESS)
- (void)_setupVisibilityPropagationForModelProcess
{
    RefPtr page = _page.get();
    if (!page)
        return;

    RefPtr modelProcess = page->configuration().processPool().modelProcess();
    if (!modelProcess)
        return;

    for (RetainPtr visibilityPropagationView : makeVector<RetainPtr<WKVisibilityPropagationView>>([_visibilityPropagationViews allObjects]))
        [visibilityPropagationView propagateVisibilityToProcess:*modelProcess contextID:page->contextIDForVisibilityPropagationInModelProcess()];
#if ENABLE(ENDOWMENT_BASED_APPLICATION_STATE_TRACKING)
    for (auto& propagator : _layerHostingVisibilityPropagators)
        propagator.propagateVisibilityToProcess(*modelProcess);
#endif
}
#endif // ENABLE(MODEL_PROCESS)

- (void)_removeVisibilityPropagationViewForWebProcess
{
    RefPtr page = _page.get();
    if (!page)
        return;

    Ref mainFrameProcess = page->siteIsolatedProcess();
    [self _removeVisibilityPropagationForWebProcess:mainFrameProcess];

    protect(page->browsingContextGroup())->forEachRemotePage(*page, [&](auto& remotePage) {
        [self _removeVisibilityPropagationForWebProcess:protect(remotePage.process())];
    });
}

- (void)_removeVisibilityPropagationViewForGPUProcess
{
    RefPtr page = _page.get();
    if (!page)
        return;

    RefPtr gpuProcess = page->configuration().processPool().gpuProcess();
    if (!gpuProcess)
        return;

    for (RetainPtr visibilityPropagationView : makeVector<RetainPtr<WKVisibilityPropagationView>>([_visibilityPropagationViews allObjects]))
        [visibilityPropagationView stopPropagatingVisibilityToProcess:*gpuProcess];
#if ENABLE(ENDOWMENT_BASED_APPLICATION_STATE_TRACKING)
    for (auto& propagator : _layerHostingVisibilityPropagators)
        propagator.stopPropagatingVisibilityToProcess(*gpuProcess);
#endif
}

#if ENABLE(MODEL_PROCESS)
- (void)_removeVisibilityPropagationViewForModelProcess
{
    RefPtr page = _page.get();
    if (!page)
        return;

    RefPtr modelProcess = page->configuration().processPool().modelProcess();
    if (!modelProcess)
        return;

    for (RetainPtr visibilityPropagationView : makeVector<RetainPtr<WKVisibilityPropagationView>>([_visibilityPropagationViews allObjects]))
        [visibilityPropagationView stopPropagatingVisibilityToProcess:*modelProcess];
#if ENABLE(ENDOWMENT_BASED_APPLICATION_STATE_TRACKING)
    for (auto& propagator : _layerHostingVisibilityPropagators)
        propagator.stopPropagatingVisibilityToProcess(*modelProcess);
#endif
}
#endif // ENABLE(MODEL_PROCESS)

#endif // HAVE(VISIBILITY_PROPAGATION_VIEW)

- (instancetype)initWithFrame:(CGRect)frame processPool:(std::reference_wrapper<WebKit::WebProcessPool>)processPool configuration:(Ref<API::PageConfiguration>&&)configuration webView:(WKWebView *)webView
{
    if (!(self = [super initWithFrame:frame webView:webView]))
        return nil;

    WebKit::InitializeWebKit2();

    lazyInitialize(_pageClient, makeUniqueWithoutRefCountedCheck<WebKit::PageClientImpl>(self, webView));
    _webView = webView;

    return [self _commonInitializationWithProcessPool:processPool configuration:WTF::move(configuration)];
}

- (void)dealloc
{
    [self cleanUpInteraction];

    [[NSNotificationCenter defaultCenter] removeObserver:self];

    protect(_page)->close();

    WebKit::WebProcessPool::statistics().wkViewCount--;

    [self _removeTemporaryFilesIfNecessary];
    
    [super dealloc];
}

- (void)_removeTemporaryFilesIfNecessary
{
    if (_temporaryURLsToDeleteWhenDeallocated.isEmpty())
        return;
    
    auto deleteTemporaryFiles = makeBlockPtr([urls = std::exchange(_temporaryURLsToDeleteWhenDeallocated, { })] {
        ASSERT(!RunLoop::isMain());
        auto manager = adoptNS([[NSFileManager alloc] init]);
        auto coordinator = adoptNS([[NSFileCoordinator alloc] init]);
        for (auto& url : borrow(urls)) {
            if (![manager fileExistsAtPath:[url path]])
                continue;
            NSError *error = nil;
            [coordinator coordinateWritingItemAtURL:url.get() options:NSFileCoordinatorWritingForDeleting error:&error byAccessor:^(NSURL *coordinatedURL) {
                NSError *error = nil;
                if (![manager removeItemAtURL:coordinatedURL error:&error] || error)
                    LOG_ERROR("WKContentViewInteraction failed to remove file at path %@ with error %@", coordinatedURL.path, error);
            }];
            if (error)
                LOG_ERROR("WKContentViewInteraction failed to coordinate removal of temporary file at path %@ with error %@", url.get(), error);
        }
    });

    dispatch_async(globalDispatchQueueSingleton(DISPATCH_QUEUE_PRIORITY_DEFAULT, 0), deleteTemporaryFiles.get());
}

- (void)_removeTemporaryDirectoriesWhenDeallocated:(Vector<RetainPtr<NSURL>>&&)urls
{
    _temporaryURLsToDeleteWhenDeallocated.appendVector(WTF::move(urls));
}

- (WebKit::WebPageProxy*)page
{
    return _page.get();
}

- (WKWebView *)webView
{
    return _webView.getAutoreleased();
}

- (UIView *)rootContentView
{
    return _rootContentView.get();
}

- (void)willMoveToWindow:(UIWindow *)newWindow
{
    [super willMoveToWindow:newWindow];

    NSNotificationCenter *defaultCenter = [NSNotificationCenter defaultCenter];
    UIWindow *window = self.window;

    if (window)
        [defaultCenter removeObserver:self name:PAL::UIWindowDidMoveToScreenNotification object:window];

    if (newWindow) {
        [defaultCenter addObserver:self selector:@selector(_windowDidMoveToScreenNotification:) name:PAL::UIWindowDidMoveToScreenNotification object:newWindow];

        [self _updateForScreen:newWindow.screen];
    }

    if (window && !newWindow)
        [self dismissPickersIfNeededWithReason:WebKit::PickerDismissalReason::ViewRemoved];
}

- (void)didMoveToWindow
{
    [super didMoveToWindow];

    _cachedHasCustomTintColor = std::nullopt;

    if (!self.window) {
        [self cleanUpInteractionPreviewContainers];
        return;
    }

    [self setUpInteraction];

#if ENABLE(CONTENT_INSET_BACKGROUND_FILL)
    RunLoop::mainSingleton().dispatch([strongSelf = retainPtr(self)] {
        if (![strongSelf window])
            return;

        // FIXME: This is only necessary to work around rdar://153991882.
        [strongSelf->_webView.get() _updateHiddenScrollPocketEdges];
    });
#endif // ENABLE(CONTENT_INSET_BACKGROUND_FILL)
}

- (WKPageRef)_pageRef
{
    return toAPI(_page.get());
}

- (BOOL)isFocusingElement
{
    return [self isEditable];
}

- (void)_showInspectorHighlight:(const WebCore::InspectorOverlay::Highlight&)highlight
{
    if (!_inspectorHighlightView) {
        _inspectorHighlightView = adoptNS([[WKInspectorHighlightView alloc] initWithFrame:CGRectZero]);
        [self insertSubview:_inspectorHighlightView.get() aboveSubview:_rootContentView.get()];
    }
    [_inspectorHighlightView update:highlight deviceScale:[self intrinsicDeviceScaleFactor] zoomScale:[self _contentZoomScale] frame:protect(_page)->unobscuredContentRect()];
}

- (void)_hideInspectorHighlight
{
    if (_inspectorHighlightView) {
        [_inspectorHighlightView removeFromSuperview];
        _inspectorHighlightView = nil;
    }
}

- (BOOL)isShowingInspectorIndication
{
    return !!_inspectorIndicationView;
}

- (void)setShowingInspectorIndication:(BOOL)show
{
    if (show) {
        if (!_inspectorIndicationView) {
            _inspectorIndicationView = adoptNS([[WKInspectorIndicationView alloc] initWithFrame:[self bounds]]);
            [_inspectorIndicationView setAutoresizingMask:UIViewAutoresizingFlexibleWidth | UIViewAutoresizingFlexibleHeight];
            [self insertSubview:_inspectorIndicationView.get() aboveSubview:_rootContentView.get()];
        }
    } else {
        if (_inspectorIndicationView) {
            [_inspectorIndicationView removeFromSuperview];
            _inspectorIndicationView = nil;
        }
    }
}

- (void)updateFixedClippingView:(WebCore::FloatRect)fixedPositionRectForUI
{
    WebCore::FloatRect clippingBounds = [self bounds];
    clippingBounds.unite(fixedPositionRectForUI);

    [_fixedClippingView setCenter:clippingBounds.location()];
    [_fixedClippingView setBounds:clippingBounds];

    [_rootContentView setCenter:clippingBounds.location()];
    [_rootContentView setBounds:clippingBounds];
}

- (CGRect)_fixedClippingViewBoundsForTesting
{
    return [_fixedClippingView bounds];
}

- (NSArray<NSNumber *> *)_processIdentifiersWithVisibilityPropagationForTesting
{
    RetainPtr processIdentifiers = adoptNS([[NSMutableOrderedSet alloc] init]);
#if HAVE(VISIBILITY_PROPAGATION_VIEW)
    for (RetainPtr visibilityPropagationView : makeVector<RetainPtr<WKVisibilityPropagationView>>([_visibilityPropagationViews allObjects]))
        [processIdentifiers addObjectsFromArray:[visibilityPropagationView processIdentifiersForTesting]];
#endif
    return [processIdentifiers array];
}

- (void)_didExitStableState
{
    _needsDeferredEndScrollingSelectionUpdate = self.shouldHideSelectionInFixedPositionWhenScrolling;
    if (!_needsDeferredEndScrollingSelectionUpdate)
        return;

    [protect(_textInteractionWrapper) deactivateSelection];
}

- (CGRect)_computeUnobscuredContentRectRespectingInputViewBounds:(CGRect)unobscuredContentRect inputViewBounds:(CGRect)inputViewBounds
{
    // The input view bounds are in window coordinates, but the unobscured rect is in content coordinates. Account for this by converting input view bounds to content coordinates.
    CGRect inputViewBoundsInContentCoordinates = [self.window convertRect:inputViewBounds toView:self];
    if (CGRectGetHeight(inputViewBoundsInContentCoordinates))
        unobscuredContentRect.size.height = std::min<float>(CGRectGetHeight(unobscuredContentRect), CGRectGetMinY(inputViewBoundsInContentCoordinates) - CGRectGetMinY(unobscuredContentRect));
    return unobscuredContentRect;
}

- (void)didUpdateVisibleRect:(const WebKit::VisibleContentRectUpdateInfo &)visibleContentRectUpdateInfo sendEvenIfUnchanged:(BOOL)sendEvenIfUnchanged
{
    RefPtr drawingArea = _page->drawingArea();
    if (!drawingArea)
        return;

    Ref page = *_page;

    LOG_WITH_STREAM(VisibleRects, stream << "-[WKContentView didUpdateVisibleRect]" << visibleContentRectUpdateInfo.dump());

    bool wasStableState = page->inStableState();

    auto layoutViewport = page->updateVisibleContentRectsAndAdjustLayers(visibleContentRectUpdateInfo, sendEvenIfUnchanged);

    if (_inspectorHighlightView)
        [_inspectorHighlightView updateDeviceScale:[self intrinsicDeviceScaleFactor] zoomScale:visibleContentRectUpdateInfo.scale() frame:visibleContentRectUpdateInfo.unobscuredContentRect()];

    _sizeChangedSinceLastVisibleContentRectUpdate = NO;
    self.webView->_needsScrollend = NO;

    drawingArea->updateDebugIndicator();

    [self updateFixedClippingView:layoutViewport];

    bool inStableState = visibleContentRectUpdateInfo.viewStability().isEmpty();
    if (wasStableState && !inStableState)
        [self _didExitStableState];
}

- (void)didFinishScrolling
{
    self.webView->_needsScrollend = YES;
    [self _didEndScrollingOrZooming];
}

- (void)willStartZoomOrScroll
{
    [self _willStartScrollingOrZooming];
}

- (void)didZoomToScale:(CGFloat)scale
{
    [self _didEndScrollingOrZooming];
}

- (CGFloat)intrinsicDeviceScaleFactor
{
    auto scaleFactor = self.traitCollection.displayScale;
    if (!scaleFactor)
        return WebCore::screenScaleFactor();

    return scaleFactor;
}

- (BOOL)screenIsBeingCaptured
{
    return self.traitCollection.sceneCaptureState == UISceneCaptureStateActive;
}

- (NSUndoManager *)undoManagerForWebView
{
    if (self.focusedElementInformation.shouldSynthesizeKeyEventsForEditing && self.hasHiddenContentEditable) {
        if (!_undoManagerForSimulatingKeyEvents)
            _undoManagerForSimulatingKeyEvents = adoptNS([[WKNSKeyEventSimulatorUndoManager alloc] initWithContentView:self]);
        return _undoManagerForSimulatingKeyEvents.get();
    }
    if (!_undoManager)
        _undoManager = adoptNS([[WKNSUndoManager alloc] initWithContentView:self]);
    return _undoManager.get();
}

- (UIInterfaceOrientation)interfaceOrientation
{
    return self.window.windowScene.effectiveGeometry.interfaceOrientation;
}

#if HAVE(SPATIAL_TRACKING_LABEL)
- (const String&)spatialTrackingLabel
{
    return _spatialTrackingLabel;
}
#endif

- (BOOL)canBecomeFocused
{
    auto delegate = static_cast<id <WKUIDelegatePrivate>>(self.webView.UIDelegate);
    if ([delegate respondsToSelector:@selector(_webViewCanBecomeFocused:)])
        return [delegate _webViewCanBecomeFocused:self.webView];

    return [delegate respondsToSelector:@selector(_webView:takeFocus:)];
}

- (void)didUpdateFocusInContext:(UIFocusUpdateContext *)context withAnimationCoordinator:(UIFocusAnimationCoordinator *)coordinator
{
    if (context.nextFocusedView == self) {
        if (context.focusHeading & UIFocusHeadingNext)
            [self _becomeFirstResponderWithSelectionMovingForward:YES completionHandler:nil];
        else if (context.focusHeading & UIFocusHeadingPrevious)
            [self _becomeFirstResponderWithSelectionMovingForward:NO completionHandler:nil];
    }
}

#pragma mark Internal

- (void)_windowDidMoveToScreenNotification:(NSNotification *)notification
{
    ASSERT(notification.object == self.window);

    UIScreen *screen = notification.userInfo[PAL::UIWindowNewScreenUserInfoKey];
    [self _updateForScreen:screen];
}

- (void)_updateForScreen:(UIScreen *)screen
{
    ASSERT(screen);

    _screen = screen;

    if (RefPtr page = _page)
        page->windowScreenDidChange(WebCore::displayID(screen));

    [self _accessibilityRegisterUIProcessTokens];
}

- (void)_setAccessibilityWebProcessToken:(NSData *)data
{
    // This means the web process has checked in and we should send information back to that process.
    [self _accessibilityRegisterUIProcessTokens];
}

static void storeAccessibilityRemoteConnectionInformation(id element, pid_t pid, WTF::UUID uuid)
{
    // The accessibility bundle needs to know the uuid, pid and mach_port that this object will refer to.
    objc_setAssociatedObject(element, (void*)[@"ax-uuid" hash], uuid.createNSUUID().get(), OBJC_ASSOCIATION_RETAIN_NONATOMIC);
    objc_setAssociatedObject(element, (void*)[@"ax-pid" hash], @(pid), OBJC_ASSOCIATION_RETAIN_NONATOMIC);
}


- (void)_updateRemoteAccessibilityRegistration:(BOOL)registerProcess
{
#if PLATFORM(MACCATALYST)
    pid_t pid = 0;
    if (registerProcess)
        pid = _page->legacyMainFrameProcess().processID();
    else
        pid = [objc_getAssociatedObject(self, (void*)[@"ax-pid" hash]) intValue];
    if (!pid)
        return;

    if (registerProcess)
        [WebKit::getNSAccessibilityRemoteUIElementClassSingleton() registerRemoteUIProcessIdentifier:pid];
    else
        [WebKit::getNSAccessibilityRemoteUIElementClassSingleton() unregisterRemoteUIProcessIdentifier:pid];
#endif
}

- (void)_accessibilityRegisterUIProcessTokens
{
        // Store information about the WebProcess that can later be retrieved by the iOS Accessibility runtime.
    if (_page->legacyMainFrameProcess().state() == WebKit::WebProcessProxy::State::Running) {
        [self _updateRemoteAccessibilityRegistration:YES];
        auto elementToken = WebCore::AccessibilityRemoteToken(WTF::UUID::createVersion4(), getpid());

        storeAccessibilityRemoteConnectionInformation(self, _page->legacyMainFrameProcess().processID(), elementToken.uuid);
        protect(_page)->registerUIProcessAccessibilityTokens(elementToken, elementToken);
    }
}

- (void)_webViewDestroyed
{
    _webView = nil;
}

#if HAVE(UIKIT_PRINTING)
- (void)_resetPrintingState
{
    _printRenderingCallbackID = std::nullopt;

    Locker locker { _pendingBackgroundPrintFormattersLock };
    for (RetainPtr printFormatter : makeVector<RetainPtr<_WKWebViewPrintFormatter>>([_pendingBackgroundPrintFormatters allObjects]))
        [printFormatter _invalidatePrintRenderingState];
    [_pendingBackgroundPrintFormatters removeAllObjects];
}
#endif

#pragma mark PageClientImpl methods

- (Ref<WebKit::DrawingAreaProxy>)_createDrawingAreaProxy:(WebKit::WebProcessProxy&)webProcessProxy
{
    return WebKit::RemoteLayerTreeDrawingAreaProxyIOS::create(protect(*_page), webProcessProxy);
}

- (void)_processDidExit
{
    [self _updateRemoteAccessibilityRegistration:NO];
    [self cleanUpInteraction];

    [self setShowingInspectorIndication:NO];
    [self _hideInspectorHighlight];

#if HAVE(VISIBILITY_PROPAGATION_VIEW)
    [self _removeVisibilityPropagationViewForWebProcess];
#endif

#if HAVE(UIKIT_PRINTING)
    [self _resetPrintingState];
#endif
}

#if ENABLE(GPU_PROCESS)
- (void)_gpuProcessDidExit
{
#if HAVE(VISIBILITY_PROPAGATION_VIEW)
    [self _removeVisibilityPropagationViewForGPUProcess];
#endif
}
#endif

#if ENABLE(MODEL_PROCESS)
- (void)_modelProcessDidExit
{
#if HAVE(VISIBILITY_PROPAGATION_VIEW)
    [self _removeVisibilityPropagationViewForModelProcess];
#endif
}
#endif

- (void)_processWillSwap
{
    // FIXME: Should we do something differently?
    [self _processDidExit];
}

- (void)_resetVisibilityPropagation
{
    for (RetainPtr visibilityPropagationView : makeVector<RetainPtr<WKVisibilityPropagationView>>([_visibilityPropagationViews allObjects]))
        [visibilityPropagationView clear];
#if ENABLE(ENDOWMENT_BASED_APPLICATION_STATE_TRACKING)
    for (auto& propagator : _layerHostingVisibilityPropagators)
        propagator.clear();
#endif
}

- (void)_setupVisibilityPropagation
{
    [self _resetVisibilityPropagation];
#if HAVE(VISIBILITY_PROPAGATION_VIEW)
    [self _setupVisibilityPropagationForAllWebProcesses];
#if ENABLE(GPU_PROCESS)
    [self _setupVisibilityPropagationForGPUProcess];
#endif
#if ENABLE(MODEL_PROCESS)
    [self _setupVisibilityPropagationForModelProcess];
#endif
#endif
}

- (void)_didRelaunchProcess
{
    [self _accessibilityRegisterUIProcessTokens];
    [self setUpInteraction];
    [self _setupVisibilityPropagation];
}

- (void)_didStartUsingProcessForSiteIsolation:(WebKit::WebProcessProxy&)process contextID:(WebKit::LayerHostingContextID)contextID
{
#if HAVE(VISIBILITY_PROPAGATION_VIEW)
    [self _setupVisibilityPropagationForWebProcess:process contextID:contextID];
#endif
}

- (void)_didStopUsingProcessForSiteIsolation:(WebKit::WebProcessProxy&)process
{
#if HAVE(VISIBILITY_PROPAGATION_VIEW)
    [self _removeVisibilityPropagationForWebProcess:process];
#endif
}

#if HAVE(VISIBILITY_PROPAGATION_VIEW)

- (void)_webProcessDidCreateContextForVisibilityPropagation
{
    [self _setupVisibilityPropagationForAllWebProcesses];
}

- (void)_gpuProcessDidCreateContextForVisibilityPropagation
{
    [self _setupVisibilityPropagationForGPUProcess];
}

#if ENABLE(MODEL_PROCESS)
- (void)_modelProcessDidCreateContextForVisibilityPropagation
{
    [self _setupVisibilityPropagationForModelProcess];
}
#endif

- (RetainPtr<UIView>)_createVisibilityPropagationView
{
    if (!_visibilityPropagationViews)
        _visibilityPropagationViews = adoptNS([[NSMutableSet alloc] init]);

    RetainPtr visibilityPropagationView = adoptNS([[WKVisibilityPropagationView alloc] init]);
    [_visibilityPropagationViews addObject:visibilityPropagationView.get()];

    return visibilityPropagationView;
}

- (void)_removeVisibilityPropagationView:(UIView *)view
{
    if (RetainPtr visibilityPropagationView = dynamic_objc_cast<WKVisibilityPropagationView>(view))
        [_visibilityPropagationViews removeObject:visibilityPropagationView.get()];
}

#if ENABLE(ENDOWMENT_BASED_APPLICATION_STATE_TRACKING)
- (RefPtr<WebKit::LayerHostingVisibilityPropagator>)_createLayerHostingVisibilityPropagator
{
    Ref propagator = WebKit::LayerHostingVisibilityPropagator::create();
    _layerHostingVisibilityPropagators.add(propagator.get());
    [self _setupVisibilityPropagation];
    return propagator.ptr();
}
#endif // ENABLE(ENDOWMENT_BASED_APPLICATION_STATE_TRACKING)

#endif // HAVE(VISIBILITY_PROPAGATION_VIEW)

- (void)_didCommitLayerTree:(const WebKit::RemoteLayerTreeTransaction&)layerTreeTransaction mainFrameData:(const std::optional<WebKit::MainFrameData>&)mainFrameData pageData:(const WebKit::PageData&)pageData transactionID:(const WebKit::TransactionID&)transactionID
{
    BOOL transactionMayChangeBounds = mainFrameData.has_value();
    CGSize contentsSize = layerTreeTransaction.contentsSize();
    CGPoint scrollOrigin = -layerTreeTransaction.scrollOrigin();
    CGRect contentBounds = { scrollOrigin, contentsSize };

    LOG_WITH_STREAM(VisibleRects, stream << "-[WKContentView _didCommitLayerTree:] transactionID " << transactionID << " contentBounds " << WebCore::FloatRect(contentBounds));

    BOOL boundsChanged = transactionMayChangeBounds && !CGRectEqualToRect([self bounds], contentBounds);
    if (boundsChanged)
        [self setBounds:contentBounds];

    [_webView.get() _didCommitLayerTree:layerTreeTransaction mainFrameData:mainFrameData pageData:pageData transactionID:transactionID];

    if (_interactionViewsContainerView) {
        WebCore::FloatPoint scaledOrigin = layerTreeTransaction.scrollOrigin();
        float scale = self.webView.scrollView.zoomScale;
        scaledOrigin.scale(scale);
        [_interactionViewsContainerView setFrame:CGRectMake(scaledOrigin.x(), scaledOrigin.y(), 0, 0)];
    }

    Ref page = *_page;

    if (boundsChanged) {
        // FIXME: factor computeLayoutViewportRect() into something that gives us this rect.
        WebCore::FloatRect fixedPositionRect = page->computeLayoutViewportRect(page->unobscuredContentRect(), page->unobscuredContentRectRespectingInputViewBounds(), page->layoutViewportRect(), self.webView.scrollView.zoomScale, WebCore::LayoutViewportConstraint::Unconstrained);
        [self updateFixedClippingView:fixedPositionRect];

        // We need to push the new content bounds to the webview to update fixed position rects.
        [_webView.get() _scheduleVisibleContentRectUpdate];
    }
    
    // Updating the selection requires a full editor state. If the editor state is missing post layout
    // data then it means there is a layout pending and we're going to be called again after the layout
    // so we delay the selection update.
    if (page->editorState().hasPostLayoutAndVisualData()) {
        _cachedSelectionContainerView = nil;
        [self _updateChangedSelection];
    }
}

- (void)_layerTreeCommitComplete
{
    [_webView.get() _layerTreeCommitComplete];
}

- (void)_setAcceleratedCompositingRootView:(UIView *)rootView
{
    for (UIView* subview in [_rootContentView subviews])
        [subview removeFromSuperview];

    [_rootContentView addSubview:rootView];
}

- (BOOL)_scrollToRect:(CGRect)targetRect withOrigin:(CGPoint)origin minimumScrollDistance:(CGFloat)minimumScrollDistance
{
    return [_webView.get() _scrollToRect:targetRect origin:origin minimumScrollDistance:minimumScrollDistance];
}

- (void)_zoomToFocusRect:(CGRect)rectToFocus selectionRect:(CGRect)selectionRect fontSize:(float)fontSize minimumScale:(double)minimumScale maximumScale:(double)maximumScale allowScaling:(BOOL)allowScaling forceScroll:(BOOL)forceScroll
{
    [_webView.get() _zoomToFocusRect:rectToFocus
                 selectionRect:selectionRect
                      fontSize:fontSize
                  minimumScale:minimumScale
                  maximumScale:maximumScale
              allowScaling:allowScaling
                   forceScroll:forceScroll];
}

- (BOOL)_zoomToRect:(CGRect)targetRect withOrigin:(CGPoint)origin fitEntireRect:(BOOL)fitEntireRect minimumScale:(double)minimumScale maximumScale:(double)maximumScale minimumScrollDistance:(CGFloat)minimumScrollDistance
{
    return [_webView.get() _zoomToRect:targetRect withOrigin:origin fitEntireRect:fitEntireRect minimumScale:minimumScale maximumScale:maximumScale minimumScrollDistance:minimumScrollDistance];
}

- (void)_zoomOutWithOrigin:(CGPoint)origin
{
    return [_webView.get() _zoomOutWithOrigin:origin animated:YES];
}

- (void)_zoomToInitialScaleWithOrigin:(CGPoint)origin
{
    return [_webView.get() _zoomToInitialScaleWithOrigin:origin animated:YES];
}

- (double)_initialScaleFactor
{
    return [_webView.get() _initialScaleFactor];
}

- (double)_contentZoomScale
{
    return [_webView.get() _contentZoomScale];
}

- (double)_targetContentZoomScaleForRect:(const WebCore::FloatRect&)targetRect currentScale:(double)currentScale fitEntireRect:(BOOL)fitEntireRect minimumScale:(double)minimumScale maximumScale:(double)maximumScale
{
    return [_webView.get() _targetContentZoomScaleForRect:targetRect currentScale:currentScale fitEntireRect:fitEntireRect minimumScale:minimumScale maximumScale:maximumScale];
}

- (UIScreen *)_screen
{
    return _screen;
}

#if ENABLE(MODEL_PROCESS)
- (void)_setTransform3DForModelViews:(CGFloat)newScale
{
    if (RefPtr portalPresentationManager = _page->portalPresentationManagerProxy())
        portalPresentationManager->pageScaleDidChange(newScale);
}
#endif

- (void)_applicationWillResignActive:(NSNotification*)notification
{
    protect(_page)->applicationWillResignActive();
}

- (void)_applicationDidBecomeActive:(NSNotification*)notification
{
    protect(_page)->applicationDidBecomeActive();
}

- (void)_applicationDidEnterBackground:(NSNotification*)notification
{
    if (!self.window)
        protect(_page)->applicationDidEnterBackgroundForMedia();
}

- (void)_applicationWillEnterForeground:(NSNotification*)notification
{
    if (!self.window)
        protect(_page)->applicationWillEnterForegroundForMedia();
}

- (void)_displayScaleDidChange
{
    protect(_page)->setIntrinsicDeviceScaleFactor([self intrinsicDeviceScaleFactor]);
}

- (void)_sceneCaptureStateDidChange
{
    protect(_page)->setScreenIsBeingCaptured([self screenIsBeingCaptured]);
}

#if ENABLE(UNIFIED_PDF)
- (void)_updatePDFDisplayModeForHorizontalSizeClassChangeIfNeeded
{
    if (![_webView.get() _isDisplayingPDF])
        return;

    RefPtr page = _page.get();

    if (!protect(page->preferences())->twoUpPDFDisplayModeSupportEnabled())
        return;

    BOOL isSinglePage = WebKit::isSinglePagePDFDisplayMode(page->pdfDisplayMode());
    if (isSinglePage)
        return;

    if (self.traitCollection.horizontalSizeClass == UIUserInterfaceSizeClassRegular)
        return;

    page->requestPDFDisplayMode(WebKit::PDFPluginDisplayMode::SinglePageContinuous);
}
#endif

- (void)_horizontalSizeClassDidChange
{
#if ENABLE(UNIFIED_PDF)
    [self _updatePDFDisplayModeForHorizontalSizeClassChangeIfNeeded];
#endif
}

- (BOOL)_shouldExposeRollAngleAsTwist
{
    return protect(protect(_page)->preferences())->exposeRollAngleAsTwistEnabled();
}

@end

#pragma mark Printing

#if HAVE(UIKIT_PRINTING)

static std::optional<UIEdgeInsets> explicitPageMarginForPrinting(_WKPrintFormattingAttributes *attributes)
{
    auto printInfo = attributes.printInfo;
    if (printInfo.snapshotFirstPage || attributes.computedPageMargin == printInfo.margin)
        return std::nullopt;
    return WebKit::uiEdgeInsets(attributes.computedPageMargin);
}

static UIEdgeInsets edgeInsetsBetween(CGRect outerRect, CGRect innerRect)
{
    return UIEdgeInsetsMake(CGRectGetMinY(innerRect) - CGRectGetMinY(outerRect), CGRectGetMinX(innerRect) - CGRectGetMinX(outerRect), CGRectGetMaxY(outerRect) - CGRectGetMaxY(innerRect), CGRectGetMaxX(outerRect) - CGRectGetMaxX(innerRect));
}

@implementation WKContentView (_WKWebViewPrintFormatter)

- (std::optional<WebCore::FrameIdentifier>)_frameIdentifierForPrintFormatter:(_WKWebViewPrintFormatter *)printFormatter
{
    ASSERT(isMainRunLoop());

    if (_WKFrameHandle *handle = printFormatter.frameToPrint) {
        if (!printFormatter.snapshotFirstPage)
            return handle._frameHandle.frameID();
        RELEASE_LOG(Printing, "Ignoring frameToPrint because snapshotFirstPage is set");
    }

    if (auto mainFrame = _page->mainFrame())
        return mainFrame->frameID();

    ASSERT_NOT_REACHED();
    return std::nullopt;
}

- (RetainPtr<_WKPrintFormattingAttributes>)_attributesForPrintFormatter:(_WKWebViewPrintFormatter *)printFormatter
{
    bool isPrintingOnBackgroundThread = !isMainRunLoop();
    
    [self _waitForDrawToImageCallbackForPrintFormatterIfNeeded:printFormatter];
    [self _waitForDrawToPDFCallbackForPrintFormatterIfNeeded:printFormatter];

    // The first page can have a smaller content rect than subsequent pages if a top content inset
    // is specified. Since WebKit requires a uniform content rect for each page during layout, use
    // the intersection of the first and non-first page rects.
    // FIXME: Teach WebCore::PrintContext to accept an initial content offset when paginating.
    CGRect printingRect = CGRectIntersection([printFormatter _pageContentRect:YES], [printFormatter _pageContentRect:NO]);
    if (CGRectIsEmpty(printingRect))
        return nil;

    WebKit::PrintInfo printInfo;
    printInfo.pageSetupScaleFactor = 1;
    printInfo.snapshotFirstPage = printFormatter.snapshotFirstPage;

    // FIXME: Paginate when exporting PDFs taller than 200"
    if (printInfo.snapshotFirstPage) {
        static const CGFloat maximumPDFHeight = 200 * 72; // maximum PDF height for a single page is 200 inches
        CGSize contentSize = self.bounds.size;
        printingRect = (CGRect) { CGPointZero, { contentSize.width, std::min(contentSize.height, maximumPDFHeight) } };
        [printFormatter _setSnapshotPaperRect:printingRect];
    } else if (UIPrintPageRenderer *printPageRenderer = printFormatter.printPageRenderer; !CGRectIsEmpty(printPageRenderer.paperRect)) {
        // Explicit @page margins replace this gap between the paper and the content rect.
        CGRect paperRect = printPageRenderer.paperRect;
        printInfo.margin = WebKit::floatBoxExtent(edgeInsetsBetween(paperRect, printingRect));

        // UIKit draws the header and footer inside the printable rect.
        CGRect printableRect = printPageRenderer.printableRect;
        if (CGFloat headerHeight = printPageRenderer.headerHeight; headerHeight > 0)
            printInfo.minimumTopMargin = CGRectGetMinY(printableRect) - CGRectGetMinY(paperRect) + headerHeight;
        if (CGFloat footerHeight = printPageRenderer.footerHeight; footerHeight > 0)
            printInfo.minimumBottomMargin = CGRectGetMaxY(paperRect) - CGRectGetMaxY(printableRect) + footerHeight;
    }
    printInfo.availablePaperWidth = CGRectGetWidth(printingRect);
    printInfo.availablePaperHeight = CGRectGetHeight(printingRect);

    Markable<WebCore::FrameIdentifier> frameID;
    size_t pageCount = printInfo.snapshotFirstPage ? 1 : 0;
    auto computedPageMargin = printInfo.margin;

    if (isPrintingOnBackgroundThread) {
        BinarySemaphore computePagesSemaphore;
        // Silencing lambda capture warnings here since the lambda actually runs synchronously thanks
        // to the BinarySemaphore.
        SUPPRESS_UNCOUNTED_LAMBDA_CAPTURE callOnMainRunLoop([self, printFormatter, printInfo, &frameID, &pageCount, &computedPageMargin, &computePagesSemaphore] mutable {
            auto identifier = [self _frameIdentifierForPrintFormatter:printFormatter];
            if (!identifier) {
                computePagesSemaphore.signal();
                return;
            }

            frameID = *identifier;
            if (pageCount) {
                computePagesSemaphore.signal();
                return;
            }

            // This has the side effect of calling `WebPage::beginPrinting`. It is important that all calls
            // of `WebPage::beginPrinting` are matched with a corresponding call to `WebPage::endPrinting`.
            protect(_page)->computePagesForPrinting(*frameID, printInfo, [&pageCount, &computedPageMargin, &computePagesSemaphore](const Vector<WebCore::IntRect>& pageRects, double /* totalScaleFactorForPrinting */, const WebCore::FloatBoxExtent& margin) mutable {
                ASSERT(pageRects.size() >= 1);
                pageCount = pageRects.size();
                computedPageMargin = margin;
                RELEASE_LOG(Printing, "Computed pages for printing on background thread. Page count = %zu", pageCount);
                computePagesSemaphore.signal();
            });
        });
        computePagesSemaphore.wait();
    } else {
        auto identifier = [self _frameIdentifierForPrintFormatter:printFormatter];
        if (!identifier)
            return nil;

        frameID = *identifier;

        if (!pageCount) {
            auto pageInfo = protect(_page)->computePageInfoForPrintingiOS(*frameID, printInfo);
            pageCount = pageInfo.count;
            computedPageMargin = pageInfo.margin;
        }
    }

    if (!pageCount)
        return nil;

    RetainPtr attributes = adoptNS([[_WKPrintFormattingAttributes alloc] initWithPageCount:pageCount computedPageMargin:computedPageMargin frameID:*frameID printInfo:printInfo]);

    RELEASE_LOG(Printing, "Computed attributes for print formatter. Computed page count = %zu", pageCount);

    return attributes;
}

- (NSUInteger)_wk_pageCountForPrintFormatter:(_WKWebViewPrintFormatter *)printFormatter
{
    auto attributes = [self _attributesForPrintFormatter:printFormatter];
    if (!attributes)
        return 0;

    // rectForPageAtIndex: needs the margin before the document is drawn.
    [printFormatter _setExplicitPageMargin:explicitPageMarginForPrinting(attributes.get())];

    return [attributes pageCount];
}

- (void)_createImage:(_WKPrintFormattingAttributes *)formatterAttributes printFormatter:(_WKWebViewPrintFormatter *)printFormatter
{
    bool isPrintingOnBackgroundThread = !isMainRunLoop();

    ensureOnMainRunLoop([formatterAttributes = retainPtr(formatterAttributes), isPrintingOnBackgroundThread, printFormatter = retainPtr(printFormatter), retainedSelf = retainPtr(self)] {
        RELEASE_LOG(Printing, "Beginning to generate print preview image. Page count = %zu", [formatterAttributes pageCount]);

        // Begin generating the image in expectation of a (eventual) request for the drawn data.
        auto callbackID = protect(retainedSelf->_page)->drawToImage(*[formatterAttributes frameID], [formatterAttributes printInfo], [isPrintingOnBackgroundThread, printFormatter, retainedSelf](std::optional<WebCore::ShareableBitmap::Handle>&& imageHandle) mutable {
            if (!isPrintingOnBackgroundThread)
                retainedSelf->_printRenderingCallbackID = std::nullopt;
            else {
                Locker locker { retainedSelf->_pendingBackgroundPrintFormattersLock };
                [retainedSelf->_pendingBackgroundPrintFormatters removeObject:printFormatter.get()];
            }

            if (!imageHandle) {
                [printFormatter _setPrintPreviewImage:nullptr];
                return;
            }

            auto bitmap = WebCore::ShareableBitmap::create(WTF::move(*imageHandle), WebCore::SharedMemory::Protection::ReadOnly);
            if (!bitmap) {
                [printFormatter _setPrintPreviewImage:nullptr];
                return;
            }

            RetainPtr image = bitmap->createPlatformImage();
            [printFormatter _setPrintPreviewImage:image.get()];
        });

        if (!isPrintingOnBackgroundThread) {
            retainedSelf->_printRenderingCallbackID = callbackID;
            retainedSelf->_printRenderingCallbackType = _WKPrintRenderingCallbackTypePreview;
        }
    });
}

- (void)_createPDF:(_WKPrintFormattingAttributes *)formatterAttributes printFormatter:(_WKWebViewPrintFormatter *)printFormatter
{
    bool isPrintingOnBackgroundThread = !isMainRunLoop();

    ensureOnMainRunLoop([formatterAttributes = retainPtr(formatterAttributes), isPrintingOnBackgroundThread, printFormatter = retainPtr(printFormatter), retainedSelf = retainPtr(self)] {
        auto explicitPageMargin = explicitPageMarginForPrinting(formatterAttributes.get());
        auto completionHandler = [isPrintingOnBackgroundThread, printFormatter, retainedSelf, explicitPageMargin](RefPtr<WebCore::SharedBuffer>&& pdfData) mutable {
            if (!isPrintingOnBackgroundThread)
                retainedSelf->_printRenderingCallbackID = std::nullopt;
            else {
                Locker locker { retainedSelf->_pendingBackgroundPrintFormattersLock };
                [retainedSelf->_pendingBackgroundPrintFormatters removeObject:printFormatter.get()];
            }

            [printFormatter _setExplicitPageMargin:explicitPageMargin];
            if (!pdfData || pdfData->isEmpty())
                [printFormatter _setPrintedDocument:nullptr];
            else {
                auto data = pdfData->createCFData();
                auto dataProvider = adoptCF(CGDataProviderCreateWithCFData(data.get()));
                [printFormatter _setPrintedDocument:adoptCF(CGPDFDocumentCreateWithProvider(dataProvider.get())).get()];
            }
        };

        // Begin generating the PDF in expectation of a (eventual) request for the drawn data.
        if (isPrintingOnBackgroundThread) {
            protect(retainedSelf->_page)->drawToPDFWhenPrintProcessIsReady(*[formatterAttributes frameID], [formatterAttributes printInfo], [formatterAttributes pageCount], WTF::move(completionHandler));
            return;
        }

        retainedSelf->_printRenderingCallbackID = protect(retainedSelf->_page)->drawToPDFiOS(*[formatterAttributes frameID], [formatterAttributes printInfo], [formatterAttributes pageCount], WTF::move(completionHandler));
        retainedSelf->_printRenderingCallbackType = _WKPrintRenderingCallbackTypePrint;
    });
}

- (void)_waitForDrawToPDFCallbackForPrintFormatterIfNeeded:(_WKWebViewPrintFormatter *)printFormatter
{
    if (isMainRunLoop()) {
        if (_printRenderingCallbackType != _WKPrintRenderingCallbackTypePrint)
            return;

        auto callbackID = std::exchange(_printRenderingCallbackID, std::nullopt);
        if (!callbackID)
            return;

        WebKit::PendingSnapshotDrawing::wait(*callbackID);
        return;
    }

    {
        Locker locker { _pendingBackgroundPrintFormattersLock };
        if (![_pendingBackgroundPrintFormatters containsObject:printFormatter])
            return;
    }

    [printFormatter _waitForPrintedDocumentOrImage];
}

- (void)_wk_requestDocumentForPrintFormatter:(_WKWebViewPrintFormatter *)printFormatter
{
    bool isPrintingOnBackgroundThread = !isMainRunLoop();

    auto attributes = [self _attributesForPrintFormatter:printFormatter];
    if (!attributes)
        return;

    if (isPrintingOnBackgroundThread) {
        Locker locker { _pendingBackgroundPrintFormattersLock };

        if (!_pendingBackgroundPrintFormatters)
            _pendingBackgroundPrintFormatters = adoptNS([[NSMutableSet alloc] init]);

        [_pendingBackgroundPrintFormatters addObject:printFormatter];
    }

    [self _createPDF:attributes.get() printFormatter:printFormatter];
    [self _waitForDrawToPDFCallbackForPrintFormatterIfNeeded:printFormatter];
}

- (void)_waitForDrawToImageCallbackForPrintFormatterIfNeeded:(_WKWebViewPrintFormatter *)printFormatter
{
    if (isMainRunLoop()) {
        if (_printRenderingCallbackType != _WKPrintRenderingCallbackTypePreview)
            return;

        auto callbackID = std::exchange(_printRenderingCallbackID, std::nullopt);
        if (!callbackID)
            return;

        WebKit::PendingSnapshotDrawing::wait(*callbackID);
        return;
    }

    {
        Locker locker { _pendingBackgroundPrintFormattersLock };
        if (![_pendingBackgroundPrintFormatters containsObject:printFormatter])
            return;
    }

    [printFormatter _waitForPrintedDocumentOrImage];
}

- (void)_wk_requestImageForPrintFormatter:(_WKWebViewPrintFormatter *)printFormatter
{
    bool isPrintingOnBackgroundThread = !isMainRunLoop();

    auto attributes = [self _attributesForPrintFormatter:printFormatter];
    if (!attributes)
        return;

    if (isPrintingOnBackgroundThread) {
        Locker locker { _pendingBackgroundPrintFormattersLock };

        if (!_pendingBackgroundPrintFormatters)
            _pendingBackgroundPrintFormatters = adoptNS([[NSMutableSet alloc] init]);

        [_pendingBackgroundPrintFormatters addObject:printFormatter];
    }

    [self _createImage:attributes.get() printFormatter:printFormatter];
    [self _waitForDrawToImageCallbackForPrintFormatterIfNeeded:printFormatter];
}

@end

#endif // HAVE(UIKIT_PRINTING)

#endif // PLATFORM(IOS_FAMILY)
