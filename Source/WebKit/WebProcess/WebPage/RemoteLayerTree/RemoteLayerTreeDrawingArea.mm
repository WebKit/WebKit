/*
 * Copyright (C) 2012-2023 Apple Inc. All rights reserved.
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
#import "RemoteLayerTreeDrawingArea.h"

#import "DrawingAreaProxyMessages.h"
#import "GraphicsLayerCARemote.h"
#import "MessageSenderInlines.h"
#import "PlatformCALayerRemote.h"
#import "RemoteImageBufferSetProxy.h"
#import "RemoteLayerBackingStoreCollection.h"
#import "RemoteLayerTreeCommitBundle.h"
#import "RemoteLayerTreeContext.h"
#import "RemoteLayerTreeDrawingAreaProxyMessages.h"
#import "RemoteScrollingCoordinator.h"
#import "RemoteScrollingCoordinatorTransaction.h"
#import "WebFrame.h"
#import "WebPage.h"
#import "WebPageCreationParameters.h"
#import "WebPageProxyMessages.h"
#import "WebPreferencesKeys.h"
#import "WebProcess.h"
#import <QuartzCore/QuartzCore.h>
#import <WebCore/DebugPageOverlays.h>
#import <WebCore/FrameInlines.h>
#import <WebCore/LocalFrame.h>
#import <WebCore/LocalFrameView.h>
#import <WebCore/PageOverlayController.h>
#import <WebCore/RenderLayerCompositor.h>
#import <WebCore/RenderView.h>
#import <WebCore/RunLoopObserver.h>
#import <WebCore/ScrollView.h>
#import <WebCore/Settings.h>
#import <WebCore/TiledBacking.h>
#import <pal/spi/cocoa/QuartzCoreSPI.h>
#import <wtf/BlockPtr.h>
#import <wtf/Borrow.h>
#import <wtf/SetForScope.h>
#import <wtf/SystemTracing.h>
#import <wtf/TZoneMallocInlines.h>
#import <wtf/WorkQueue.h>
#import <wtf/text/MakeString.h>

namespace WebKit {
using namespace WebCore;

WTF_MAKE_TZONE_ALLOCATED_IMPL(RemoteLayerTreeDrawingArea);

constexpr FramesPerSecond DefaultPreferredFramesPerSecond = 60;

RemoteLayerTreeDrawingArea::RemoteLayerTreeDrawingArea(WebPage& webPage, const WebPageCreationParameters& parameters)
    : DrawingArea(parameters.drawingAreaIdentifier, webPage)
    , m_remoteLayerTreeContext(RemoteLayerTreeContext::create(webPage))
    , m_updateRenderingTimer(*this, &RemoteLayerTreeDrawingArea::updateRendering)
    , m_commitQueue(WorkQueue::create("com.apple.WebKit.WebContent.RemoteLayerTreeDrawingArea.CommitQueue"_s, WorkQueue::QOS::UserInteractive))
    , m_backingStoreFlusher(BackingStoreFlusher::create(*WebProcess::singleton().parentProcessConnection()))
    , m_scheduleRenderingTimer(*this, &RemoteLayerTreeDrawingArea::scheduleRenderingUpdateTimerFired)
    , m_preferredFramesPerSecond(DefaultPreferredFramesPerSecond)
{
    lazyInitialize(m_postRenderingUpdateRunLoopObserver, makeUnique<RunLoopObserver>(RunLoopObserver::WellKnownOrder::PostRenderingUpdate, [weakThis = WeakPtr { *this }] {
        if (RefPtr protectedThis = weakThis)
            protectedThis->postRenderingUpdateRunLoopCallback();
    }));

    if (auto viewExposedRect = parameters.viewExposedRect)
        setViewExposedRect(viewExposedRect);
}

RemoteLayerTreeDrawingArea::~RemoteLayerTreeDrawingArea() = default;

void RemoteLayerTreeDrawingArea::setNeedsDisplay()
{
}

void RemoteLayerTreeDrawingArea::setNeedsDisplayInRect(const IntRect&)
{
}

void RemoteLayerTreeDrawingArea::scroll(const IntRect& scrollRect, const IntSize& scrollDelta)
{
}

GraphicsLayerFactory* RemoteLayerTreeDrawingArea::graphicsLayerFactory()
{
    return m_remoteLayerTreeContext.ptr();
}

RefPtr<DisplayRefreshMonitor> RemoteLayerTreeDrawingArea::createDisplayRefreshMonitor(PlatformDisplayID displayID)
{
    ASSERT_NOT_REACHED();
    return nullptr;
}

void RemoteLayerTreeDrawingArea::setPreferredFramesPerSecond(FramesPerSecond preferredFramesPerSecond)
{
    send(Messages::RemoteLayerTreeDrawingAreaProxy::SetPreferredFramesPerSecond(preferredFramesPerSecond));
}

void RemoteLayerTreeDrawingArea::gpuProcessConnectionWasDestroyed()
{
    m_remoteLayerTreeContext->gpuProcessConnectionWasDestroyed();
}

void RemoteLayerTreeDrawingArea::updateRootLayers()
{
    for (auto& rootLayer : borrow(m_rootLayers)) {
        Vector<Ref<GraphicsLayer>> children;
        if (rootLayer.contentLayer) {
            children.append(Ref { *rootLayer.contentLayer });
            if (rootLayer.viewOverlayRootLayer)
                children.append(Ref { *rootLayer.viewOverlayRootLayer });
        }
        protect(rootLayer.layer)->setChildren(WTF::move(children));
    }
}

void RemoteLayerTreeDrawingArea::attachViewOverlayGraphicsLayer(WebCore::FrameIdentifier mainFrameID, GraphicsLayer* viewOverlayRootLayer)
{
    if (auto* layerInfo = rootLayerInfoWithFrameIdentifier(mainFrameID)) {
        layerInfo->viewOverlayRootLayer = viewOverlayRootLayer;
        updateRootLayers();
    }
}

void RemoteLayerTreeDrawingArea::addRootFrame(WebCore::FrameIdentifier frameID)
{
    ASSERT(Frame::isRootFrameIdentifier(frameID));
    auto layer = GraphicsLayer::create(graphicsLayerFactory(), *this);
    layer->setName(makeString("drawing area root "_s, frameID));
    m_rootLayers.append(RootLayerInfo {
        WTF::move(layer),
        nullptr,
        nullptr,
        frameID
    });
}

void RemoteLayerTreeDrawingArea::removeRootFrame(WebCore::FrameIdentifier frameID)
{
    auto count = m_rootLayers.removeAllMatching([frameID] (const auto& layer) {
        return layer.frameID == frameID;
    });
    ASSERT_UNUSED(count, count == 1);
}

void RemoteLayerTreeDrawingArea::setRootCompositingLayer(WebCore::Frame& frame, GraphicsLayer* rootGraphicsLayer)
{
    for (auto& rootLayer : borrow(m_rootLayers)) {
        if (rootLayer.frameID == frame.frameID())
            rootLayer.contentLayer = rootGraphicsLayer;
    }
    updateRootLayers();
    triggerRenderingUpdate();
}

void RemoteLayerTreeDrawingArea::updateGeometry(const IntSize& viewSize, bool flushSynchronously, const WTF::MachSendRight&, CompletionHandler<void()>&& completionHandler)
{
    IntSize size = viewSize;
    IntSize contentSize = IntSize(-1, -1);

    Ref webPage = m_webPage.get();
    if (!webPage->minimumSizeForAutoLayout().width() || webPage->autoSizingShouldExpandToViewHeight() || (!webPage->sizeToContentAutoSizeMaximumSize().width() && !webPage->sizeToContentAutoSizeMaximumSize().height()))
        webPage->setSize(size);

    RefPtr frameView = webPage->localMainFrameView();

    if (webPage->autoSizingShouldExpandToViewHeight() && frameView)
        frameView->setAutoSizeFixedMinimumHeight(viewSize.height());

    webPage->layoutIfNeeded();

    if (frameView && (webPage->minimumSizeForAutoLayout().width() || (webPage->sizeToContentAutoSizeMaximumSize().width() && webPage->sizeToContentAutoSizeMaximumSize().height()))) {
        contentSize = frameView->autoSizingIntrinsicContentSize();
        size = contentSize;
    }

    triggerRenderingUpdate();
    completionHandler();
}

bool RemoteLayerTreeDrawingArea::shouldUseTiledBackingForFrameView(const LocalFrameView& frameView) const
{
    return frameView.frame().isMainFrame()
        || m_webPage->corePage()->settings().asyncFrameScrollingEnabled();
}

void RemoteLayerTreeDrawingArea::updatePreferences(const WebPreferencesStore& preferences)
{
    Ref page = *m_webPage->corePage();
    Settings& settings = page->settings();

    // Fixed position elements need to be composited and create stacking contexts
    // in order to be scrolled by the ScrollingCoordinator.
    settings.setAcceleratedCompositingForFixedPositionEnabled(true);

    for (auto& rootLayer : borrow(m_rootLayers))
        protect(rootLayer.layer)->setShowDebugBorder(settings.showDebugBorders());

    m_remoteLayerTreeContext->setUseDynamicContentScalingDisplayListsForDOMRendering(preferences.getBoolValueForKey(WebPreferencesKey::useCGDisplayListsForDOMRenderingKey()));

    DebugPageOverlays::settingsChanged(page);
}

void RemoteLayerTreeDrawingArea::setDeviceScaleFactor(float deviceScaleFactor, CompletionHandler<void()>&& completionHandler)
{
    Ref { m_webPage.get() }->setDeviceScaleFactor(deviceScaleFactor);
    completionHandler();
}

DelegatedScrollingMode RemoteLayerTreeDrawingArea::delegatedScrollingMode() const
{
    return DelegatedScrollingMode::DelegatedToNativeScrollView;
}

bool RemoteLayerTreeDrawingArea::usesUIProcessFindOverlay() const
{
    Ref webPage { m_webPage };
    RefPtr page { webPage->corePage() };
    if (!page)
        return false;
    if (!page->settings().findOverlayInUIProcessEnabled() || !(page->settings().siteIsolationEnabled() || page->settings().alwaysUseFindOverlayInUIProcess()))
        return false;
#if ENABLE(PDF_PLUGIN)
    if (webPage->mainFramePlugIn())
        return false;
#endif
    return true;
}

void RemoteLayerTreeDrawingArea::willCommitFindOverlayState(MainFrameData& data)
{
    data.usesUIProcessFindOverlay = usesUIProcessFindOverlay();
    if (!data.usesUIProcessFindOverlay)
        return;

    RefPtr frameView { protect(m_webPage)->localMainFrameView() };
    if (!frameView)
        return;

    if (CheckedPtr renderView = frameView->frame().contentRenderer()) {
        if (RefPtr rootContentsLayer = renderView->compositor().rootContentsLayer()) {
            data.findOverlayRootContentsLayerID = rootContentsLayer->primaryLayerID();
            RefPtr page { m_webPage->corePage() };
            RefPtr documentOverlayRootLayer { page ? page->pageOverlayController().documentOverlayRootLayer() : nullptr };
            if (documentOverlayRootLayer && documentOverlayRootLayer->parent() == rootContentsLayer)
                data.documentOverlayRootLayerID = documentOverlayRootLayer->primaryLayerID();
        }
    }
}

void RemoteLayerTreeDrawingArea::setLayerTreeStateIsFrozen(bool isFrozen)
{
    if (m_isRenderingSuspended == isFrozen)
        return;

    tracePoint(isFrozen ? LayerTreeFreezeStart : LayerTreeFreezeEnd);

    m_isRenderingSuspended = isFrozen;

    if (!m_isRenderingSuspended && m_hasDeferredRenderingUpdate) {
        m_hasDeferredRenderingUpdate = false;
        startRenderingUpdateTimer();
    }
}

void RemoteLayerTreeDrawingArea::updateRenderingWithForcedRepaint()
{
    if (m_isRenderingSuspended)
        return;

    protect(protect(m_webPage)->corePage())->forceRepaintAllFrames();
    updateRendering();
}

void RemoteLayerTreeDrawingArea::updateRenderingWithForcedRepaintAsync(WebPage& page, CompletionHandler<void()>&& completionHandler)
{
    updateRenderingWithForcedRepaint();
    completionHandler();
}

void RemoteLayerTreeDrawingArea::buildFullLayerTreeState()
{
    ASSERT(!m_hasPendingFullStateRequest);

    m_hasPendingFullStateRequest = true;
    triggerRenderingUpdate();
}

void RemoteLayerTreeDrawingArea::encodeFullState(IPC::Encoder& commitEncoder, const RemoteLayerTreeCommitBundle& bundle)
{
    if (bundle.transactions.isEmpty() || !std::exchange(m_hasPendingFullStateRequest, false)) {
        commitEncoder << RemoteLayerTreeFullState { };
        return;
    }

    RemoteLayerTreeContext::FullStateEncodingScope scope(m_remoteLayerTreeContext);
    bool isFirstTransaction = true;
    auto transactions = WTF::map(bundle.transactions, [&](auto& rootFrameData) {
        auto transaction = std::exchange(isFirstTransaction, false) ? scope.buildLayersTransaction(m_remoteLayerTreeContext) : makeUniqueRef<RemoteLayerTreeTransaction>();
        transaction->copyRootStateFrom(protect(rootFrameData.first));
        return transaction;
    });

    commitEncoder << transactions;
}

void RemoteLayerTreeDrawingArea::acceleratedAnimationDidStart(WebCore::PlatformLayerIdentifier layerID, const String& key, MonotonicTime startTime)
{
    m_remoteLayerTreeContext->animationDidStart(layerID, key, startTime);
}

void RemoteLayerTreeDrawingArea::acceleratedAnimationDidEnd(WebCore::PlatformLayerIdentifier layerID, const String& key)
{
    m_remoteLayerTreeContext->animationDidEnd(layerID, key);
}

void RemoteLayerTreeDrawingArea::setViewExposedRect(std::optional<WebCore::FloatRect> viewExposedRect)
{
    m_viewExposedRect = viewExposedRect;

    if (RefPtr frameView = protect(m_webPage)->localMainFrameView())
        frameView->setViewExposedRect(m_viewExposedRect.transform(inViewSpace<FloatRect>));
}

WebCore::FloatRect RemoteLayerTreeDrawingArea::exposedContentRect() const
{
    RefPtr frameView = protect(m_webPage)->localMainFrameView();
    if (!frameView)
        return FloatRect();

    return frameView->exposedContentRect().raw();
}

void RemoteLayerTreeDrawingArea::setExposedContentRect(const FloatRect& exposedContentRect)
{
    RefPtr frameView = protect(m_webPage)->localMainFrameView();
    if (!frameView)
        return;
    if (frameView->exposedContentRect() == inContentsSpace(exposedContentRect))
        return;

    frameView->setExposedViewRect(frameView->contentsToView(inContentsSpace(exposedContentRect)));
    triggerRenderingUpdate();
}

void RemoteLayerTreeDrawingArea::startRenderingUpdateTimer()
{
    if (m_updateRenderingTimer.isActive())
        return;
    if (!m_updateStartTime)
        m_updateStartTime = MonotonicTime::now();
    m_updateRenderingTimer.startOneShot(0_s);
}

void RemoteLayerTreeDrawingArea::triggerRenderingUpdate()
{
    if (m_isRenderingSuspended) {
        m_hasDeferredRenderingUpdate = true;
        // The deferred update runs when rendering resumes, not on this display refresh.
        m_displayLinkTimestampForNextRenderingUpdate = std::nullopt;
        return;
    }

    startRenderingUpdateTimer();
}

void RemoteLayerTreeDrawingArea::updateRendering()
{
    // Take the display refresh time up front so it can't be left behind for a later, unrelated update
    // if this one bails out early. An update deferred below is restarted by a later display refresh.
    auto displayLinkTimestamp = std::exchange(m_displayLinkTimestampForNextRenderingUpdate, std::nullopt);

    if (m_isRenderingSuspended) {
        m_hasDeferredRenderingUpdate = true;
        return;
    }

    if (m_waitingForBackingStoreSwap) {
        m_deferredRenderingUpdateWhileWaitingForBackingStoreSwap = true;
        return;
    }

    // This function is not reentrant, e.g. a rAF callback may force repaint.
    if (m_inUpdateRendering)
        return;

    if (!m_updateStartTime)
        m_updateStartTime = MonotonicTime::now();

    Ref webPage = m_webPage.get();
    if (!webPage->hasRootFrames())
        return;

    scaleViewToFitDocumentIfNeeded();

    SetForScope change(m_inUpdateRendering, true);
    if (displayLinkTimestamp) {
        if (RefPtr page = webPage->corePage())
            page->setDisplayLinkTimestampForNextRenderingUpdate(*displayLinkTimestamp);
    }
    webPage->updateRendering();
    webPage->flushPendingIntrinsicContentSizeUpdate();

    auto size = webPage->size();
    FloatRect visibleRect(FloatPoint(), size);
    if (RefPtr mainFrameView = webPage->localMainFrameView()) {
        if (auto exposedRect = mainFrameView->viewExposedRect())
            visibleRect.intersect(exposedRect->raw());
    }

    webPage->finalizeRenderingUpdate({ });

    willStartRenderingUpdateDisplay();

    // Because our view-relative overlay root layer is not attached to the FrameView's GraphicsLayer tree, we need to flush it manually.
    for (auto& rootLayer : borrow(m_rootLayers)) {
        if (RefPtr layer = rootLayer.viewOverlayRootLayer)
            layer->flushCompositingState(visibleRect);
    }

    Ref backingStoreCollection = m_remoteLayerTreeContext->backingStoreCollection();
    backingStoreCollection->willFlushLayers();

    // FIXME: Minimize these transactions if nothing changed.
    auto transactionID = takeNextTransactionID();
    send(Messages::RemoteLayerTreeDrawingAreaProxy::NotifyPendingCommitLayerTree(transactionID, webPage->identifier()));

    bool samplesFixedContainerEdges = webPage->samplesFixedContainerEdges();
    Vector<WebCore::FrameIdentifier> rootsWithLayerChanges;

    auto transactions = WTF::map(m_rootLayers, [&](RootLayerInfo& rootLayer) -> RemoteLayerTreeCommitBundle::RootFrameData {
        backingStoreCollection->willBuildTransaction();
        rootLayer.layer->flushCompositingStateForThisLayerOnly();

        auto layerTransaction = makeUniqueRef<RemoteLayerTreeTransaction>();

        RefPtr layer = downcast<GraphicsLayerCARemote>(rootLayer.layer.get()).platformCALayer();
        m_remoteLayerTreeContext->buildTransaction(layerTransaction, *layer, rootLayer.frameID);

        webPage->willCommitLayerTree(layerTransaction, rootLayer.frameID);

        if (samplesFixedContainerEdges && layerTransaction->hasAnyLayerChanges())
            rootsWithLayerChanges.append(rootLayer.frameID);

        m_waitingForBackingStoreSwap = true;

        RemoteScrollingCoordinatorTransaction scrollingTransaction;
#if ENABLE(ASYNC_SCROLLING)
        if (webPage->scrollingCoordinator())
            scrollingTransaction = downcast<RemoteScrollingCoordinator>(*protect(webPage->scrollingCoordinator())).buildTransaction(rootLayer.frameID);
        scrollingTransaction.setFrameIdentifier(rootLayer.frameID);
#endif

        return { WTF::move(layerTransaction), WTF::move(scrollingTransaction) };
    });

    webPage->serviceCanvasPaintEvents();

    for (auto& transaction : borrow(transactions))
        backingStoreCollection->willCommitLayerTree(CheckedRef { transaction.first.get() });

    RemoteLayerTreeCommitBundle bundle { WTF::move(transactions), { WTF::move(m_pendingCallbackIDs), protect(webPage->corePage())->renderTreeSize() }, std::nullopt, std::nullopt, transactionID, webPage->identifier() };

    if (webPage->localMainFrame()) {
        bundle.mainFrameData = MainFrameData { };
        auto& mainFrameData = *bundle.mainFrameData;
        mainFrameData.newlyReachedPaintingMilestones = std::exchange(m_pendingNewlyReachedPaintingMilestones, { });
        mainFrameData.activityStateChangeID = std::exchange(m_activityStateChangeID, ActivityStateChangeAsynchronous);

        webPage->willCommitMainFrameData(mainFrameData, transactionID);
        willCommitFindOverlayState(mainFrameData);
        willCommitMainFrameData(mainFrameData);
    }

    bundle.editorState = webPage->editorStateIfUpdateNeeded();

    if (samplesFixedContainerEdges)
        bundle.fixedContainerEdges = webPage->sampleFixedContainerEdges(rootsWithLayerChanges);

    bundle.startTime = *std::exchange(m_updateStartTime, std::nullopt);

    auto commitEncoder = makeUniqueRef<IPC::Encoder>(Messages::RemoteLayerTreeDrawingAreaProxy::CommitLayerTree::name(), m_identifier.toUInt64());
    commitEncoder.get() << bundle;

    encodeFullState(commitEncoder.get(), bundle);

    Vector<std::unique_ptr<ThreadSafeImageBufferSetFlusher>> flushers;
    for (auto& transaction : borrow(bundle.transactions))
        flushers.appendVector(backingStoreCollection->didFlushLayers(CheckedRef { transaction.first.get() }));

    OptionSet<WebPage::DidUpdateRenderingFlags> didUpdateRenderingFlags;
    if (flushers.size())
        didUpdateRenderingFlags.add(WebPage::DidUpdateRenderingFlags::PaintedLayers);
    webPage->didUpdateRendering(didUpdateRenderingFlags);

    m_backingStoreFlusher->markHasPendingFlush();

    send(Messages::RemoteLayerTreeDrawingAreaProxy::NotifyFlushingLayerTree(transactionID, webPage->identifier()));

    auto pageID = webPage->identifier();
    m_commitQueue->dispatch([backingStoreFlusher = m_backingStoreFlusher, commitEncoder = WTF::move(commitEncoder), flushers = WTF::move(flushers), pageID] () mutable {
        bool flushSucceeded = backingStoreFlusher->flush(WTF::move(commitEncoder), WTF::move(flushers));

        RunLoop::mainSingleton().dispatch([pageID, flushSucceeded] () mutable {
            if (RefPtr webPage = WebProcess::singleton().webPage(pageID)) {
                if (RefPtr drawingArea = dynamicDowncast<RemoteLayerTreeDrawingArea>(webPage->drawingArea()))
                    drawingArea->didCompleteRenderingUpdateDisplayFlush(flushSucceeded);
            }
        });
    });

    didCompleteRenderingUpdateDisplay();

    if (!m_postRenderingUpdateRunLoopObserver->isScheduled())
        m_postRenderingUpdateRunLoopObserver->schedule();
}

void RemoteLayerTreeDrawingArea::postRenderingUpdateRunLoopCallback()
{
    didCompleteRenderingFrame();
    m_postRenderingUpdateRunLoopObserver->invalidate();
}

void RemoteLayerTreeDrawingArea::didCompleteRenderingUpdateDisplayFlush(bool flushSucceeded)
{
    protect(m_webPage)->didFlushLayerTreeAtTime(MonotonicTime::now(), flushSucceeded);
}

void RemoteLayerTreeDrawingArea::displayDidRefresh(MonotonicTime start, std::optional<MonotonicTime> displayLinkTimestamp)
{
    // FIXME: This should use a counted replacement for setLayerTreeStateIsFrozen, but
    // the callers of that function are not strictly paired.

    auto wasWaitingForBackingStoreSwap = std::exchange(m_waitingForBackingStoreSwap, false);

    if (m_deferredRenderingUpdateWhileWaitingForBackingStoreSwap || (m_isScheduled && !m_scheduleRenderingTimer.isActive())) {
        m_updateStartTime = start;
        if (displayLinkTimestamp)
            m_displayLinkTimestampForNextRenderingUpdate = *displayLinkTimestamp;
        else
            m_displayLinkTimestampForNextRenderingUpdate = std::nullopt;
        triggerRenderingUpdate();
        m_deferredRenderingUpdateWhileWaitingForBackingStoreSwap = false;
        m_isScheduled = false;
        return;
    }

    // This refresh doesn't start an update. Drop any saved refresh time so an update started some other
    // way (resize, input after idle, a timer) uses the current time instead of a stale refresh time.
    m_displayLinkTimestampForNextRenderingUpdate = std::nullopt;

    if (wasWaitingForBackingStoreSwap && m_updateRenderingTimer.isActive())
        m_deferredRenderingUpdateWhileWaitingForBackingStoreSwap = true;
    else
        send(Messages::RemoteLayerTreeDrawingAreaProxy::NotifyPendingCommitLayerTree(std::nullopt, protect(m_webPage)->identifier()));
}

auto RemoteLayerTreeDrawingArea::rootLayerInfoWithFrameIdentifier(WebCore::FrameIdentifier frameID) -> RootLayerInfo*
{
    auto index = m_rootLayers.findIf([&] (const auto& layer) {
        return layer.frameID == frameID;
    });
    if (index == WTF::notFound) {
        ASSERT_NOT_REACHED();
        return nullptr;
    }
    return &m_rootLayers[index];
}

void RemoteLayerTreeDrawingArea::mainFrameContentSizeChanged(WebCore::FrameIdentifier frameID, const IntSize& contentsSize)
{
    if (auto* layerInfo = rootLayerInfoWithFrameIdentifier(frameID))
        layerInfo->layer->setSize(contentsSize);
}

void RemoteLayerTreeDrawingArea::tryMarkLayersVolatile(CompletionHandler<void(bool)>&& completionFunction)
{
    m_remoteLayerTreeContext->backingStoreCollection().tryMarkAllBackingStoreVolatile(WTF::move(completionFunction));
}

Ref<RemoteLayerTreeDrawingArea::BackingStoreFlusher> RemoteLayerTreeDrawingArea::BackingStoreFlusher::create(Ref<IPC::Connection>&& connection)
{
    return adoptRef(*new RemoteLayerTreeDrawingArea::BackingStoreFlusher(WTF::move(connection)));
}

RemoteLayerTreeDrawingArea::BackingStoreFlusher::BackingStoreFlusher(Ref<IPC::Connection>&& connection)
    : m_connection(WTF::move(connection))
{
}

bool RemoteLayerTreeDrawingArea::BackingStoreFlusher::flush(UniqueRef<IPC::Encoder>&& commitEncoder, Vector<std::unique_ptr<ThreadSafeImageBufferSetFlusher>>&& flushersMoveIn)
{
    const auto flushers = WTF::move(flushersMoveIn);
    ASSERT(m_pendingFlushes);

    TraceScope tracingScope(BackingStoreFlushStart, BackingStoreFlushEnd);
    bool flushSucceeded = true;
    HashMap<ImageBufferSetIdentifier, std::unique_ptr<BufferSetBackendHandle>> handles;
    for (auto& flusher : flushers) {
        flushSucceeded = flusher->flushAndCollectHandles(handles);
        if (!flushSucceeded)
            break;
    }
    // FIXME: Currently we send the transaction even if the flush timed out.
    commitEncoder.get() << WTF::move(handles);

    m_pendingFlushes--;

    m_connection->sendMessage(WTF::move(commitEncoder), { });
    return flushSucceeded;
}

void RemoteLayerTreeDrawingArea::activityStateDidChange(OptionSet<WebCore::ActivityState>, ActivityStateChangeID activityStateChangeID, CompletionHandler<void()>&& callback)
{
    // FIXME: Should we suspend painting while not visible, like TiledCoreAnimationDrawingArea? Probably.

    if (activityStateChangeID != ActivityStateChangeAsynchronous) {
        m_activityStateChangeID = activityStateChangeID;
        startRenderingUpdateTimer();
    }

    // FIXME: We may want to match behavior in TiledCoreAnimationDrawingArea by firing these callbacks after the next compositing flush, rather than immediately after
    // handling an activity state change.
    callback();
}

void RemoteLayerTreeDrawingArea::dispatchAfterEnsuringDrawing(IPC::AsyncReplyID callbackID)
{
    // Assume that if someone is listening for this transaction's completion, that they want it to
    // be a "complete" paint (including images that would normally be asynchronously decoding).
    m_pendingCallbackIDs.append(callbackID);
    triggerRenderingUpdate();
}

void RemoteLayerTreeDrawingArea::adoptLayersFromDrawingArea(DrawingArea& oldDrawingArea)
{
    Ref oldArea = downcast<RemoteLayerTreeDrawingArea>(oldDrawingArea);
    m_remoteLayerTreeContext->adoptLayersFromContext(oldArea->m_remoteLayerTreeContext);

    // RenderLayerCompositor::setIsInWindow() bails out while m_rootLayerAttachment is set, so a page that already
    // attached to the old drawing area never attaches to the new one; take the attachment over here.
    for (auto& oldRootLayer : borrow(oldArea->m_rootLayers)) {
        auto* rootLayerInfo = rootLayerInfoWithFrameIdentifier(oldRootLayer.frameID);
        if (!rootLayerInfo)
            continue;
        ASSERT(!rootLayerInfo->contentLayer);
        rootLayerInfo->contentLayer = std::exchange(oldRootLayer.contentLayer, nullptr);

        // Unlike the root layer, a view overlay can already be attached here: updatePreferences() runs
        // first and DebugPageOverlays::settingsChanged() reaches the chrome client synchronously.
        if (RefPtr viewOverlayRootLayer = std::exchange(oldRootLayer.viewOverlayRootLayer, nullptr))
            rootLayerInfo->viewOverlayRootLayer = WTF::move(viewOverlayRootLayer);
        // The size comes from mainFrameContentSizeChanged(), which a restore need not produce again.
        rootLayerInfo->layer->setSize(oldRootLayer.layer->size());

        // The UI process asked for a full scrolling tree commit when it dropped our subtree, but that request can
        // arrive before CreateWebPage and be consumed by a commit from the drawing area being replaced.
#if ENABLE(ASYNC_SCROLLING)
        if (RefPtr scrollingCoordinator = dynamicDowncast<RemoteScrollingCoordinator>(protect(m_webPage)->scrollingCoordinator()))
            scrollingCoordinator->requestFullScrollingTreeCommit(rootLayerInfo->frameID);
#endif
    }

    updateRootLayers();
    triggerRenderingUpdate();
}

void RemoteLayerTreeDrawingArea::scheduleRenderingUpdateTimerFired()
{
    triggerRenderingUpdate();
    m_isScheduled = false;
}

bool RemoteLayerTreeDrawingArea::scheduleRenderingUpdate()
{
    if (m_isScheduled)
        return true;

    tracePoint(RemoteLayerTreeScheduleRenderingUpdate, m_waitingForBackingStoreSwap);

    m_isScheduled = true;

    if (m_preferredFramesPerSecond) {
        if (displayDidRefreshIsPending())
            return true;

        callOnMainRunLoop([weakThis = WeakPtr { *this }] () {
            if (RefPtr protectedThis = weakThis) {
                protectedThis->m_isScheduled = false;
                protectedThis->triggerRenderingUpdate();
            }
        });
    } else
        m_scheduleRenderingTimer.startOneShot(m_preferredRenderingUpdateInterval);

    return true;
}

void RemoteLayerTreeDrawingArea::renderingUpdateFramesPerSecondChanged()
{
    RefPtr page = m_webPage->corePage();
    auto preferredFramesPerSecond = page->preferredRenderingUpdateFramesPerSecond();

    if (preferredFramesPerSecond && preferredFramesPerSecond != m_preferredFramesPerSecond)
        setPreferredFramesPerSecond(*preferredFramesPerSecond);

    m_preferredFramesPerSecond = preferredFramesPerSecond;
    m_preferredRenderingUpdateInterval = page->preferredRenderingUpdateInterval();
}

} // namespace WebKit
