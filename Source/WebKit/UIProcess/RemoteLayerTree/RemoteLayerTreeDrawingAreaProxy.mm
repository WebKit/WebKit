/*
 * Copyright (C) 2012-2025 Apple Inc. All rights reserved.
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
#import "RemoteLayerTreeDrawingAreaProxy.h"

#import "DrawingAreaMessages.h"
#import "DrawingAreaProxyMessages.h"
#import "LayerProperties.h"
#import "Logging.h"
#import "MessageSenderInlines.h"
#import "ProcessThrottler.h"
#import "RemoteLayerTreeCommitBundle.h"
#import "RemoteLayerTreeDrawingAreaProxyMessages.h"
#import "RemoteLayerTreeMirror.h"
#import "RemotePageDrawingAreaProxy.h"
#import "RemotePageProxy.h"
#import "RemoteScrollingCoordinatorProxy.h"
#import "RemoteScrollingCoordinatorTransaction.h"
#import "RemoteScrollingTreeCocoa.h"
#if ENABLE(VIDEO_PRESENTATION_MODE)
#import "VideoPresentationManagerProxy.h"
#endif
#if PLATFORM(IOS_FAMILY) && ENABLE(OVERLAY_REGIONS_IN_EVENT_REGION)
#import "RemoteScrollingCoordinatorProxyIOS.h"
#endif
#import "WebFindOptions.h"
#import "WebFrameProxy.h"
#import "WebPageMessages.h"
#import "WebPageProxy.h"
#import "WebProcessProxy.h"
#import "WindowKind.h"
#import <QuartzCore/CATextLayer.h>
#import <QuartzCore/QuartzCore.h>
#import <WebCore/AnimationFrameRate.h>
#import <WebCore/GraphicsContextCG.h>
#import <WebCore/IOSurfacePool.h>
#import <WebCore/ScrollTypes.h>
#import <WebCore/ScrollView.h>
#import <WebCore/WebActionDisablingCALayerDelegate.h>
#import <pal/spi/cocoa/QuartzCoreSPI.h>
#import <wtf/Borrow.h>
#import <wtf/CallbackAggregator.h>
#import <wtf/MachSendRight.h>
#import <wtf/StdLibExtras.h>
#import <wtf/SystemTracing.h>
#import <wtf/TZoneMallocInlines.h>

@interface _WKSlowFrameHUDLayer : CALayer {
    WeakPtr<WebKit::RemoteLayerTreeDrawingAreaProxy> _drawingArea;
}
- (id)initWithDrawingArea:(WebKit::RemoteLayerTreeDrawingAreaProxy*)drawingArea;
@end

@implementation _WKSlowFrameHUDLayer
- (id)initWithDrawingArea:(WebKit::RemoteLayerTreeDrawingAreaProxy*)drawingArea
{
    self = [super init];
    if (!self)
        return nil;
    _drawingArea = drawingArea;
    return self;
}

- (void)drawInContext:(CGContextRef)cgContext
{
    WebCore::GraphicsContextCG context { cgContext, WebCore::GraphicsContextCG::CGContextFromCALayer };
    if (RefPtr drawingArea = _drawingArea.get())
        drawingArea->drawSlowFrameIndicator(context);
}
@end

namespace WebKit {
using namespace IPC;
using namespace WebCore;

static constexpr size_t kSlowFrameIndicatorWidth = 180;
static constexpr size_t kSlowFrameIndicatorHeight = 40;


WTF_MAKE_TZONE_ALLOCATED_IMPL(RemoteLayerTreeDrawingAreaProxy);

RemoteLayerTreeDrawingAreaProxy::RemoteLayerTreeDrawingAreaProxy(WebPageProxy& pageProxy, WebProcessProxy& webProcessProxy, FindOverlayOwnerType findOverlayOwnerType)
    : DrawingAreaProxy(pageProxy, webProcessProxy)
    , m_remoteLayerTreeHost(makeUnique<RemoteLayerTreeHost>(*this, RemoteLayerTreeHost::Role::Primary))
    , m_findOverlay { makeUniqueRef<RemoteLayerTreeFindOverlay>(*this, findOverlayOwnerType) }
    , m_webPageProxyProcessState(webProcessProxy)
{
    // We don't want to pool surfaces in the UI process.
    // FIXME: We should do this somewhere else.
    IOSurfacePool::sharedPoolSingleton().setPoolSize(0);

    if (protect(pageProxy.preferences())->tiledScrollingIndicatorVisible())
        initializeDebugIndicator();

    if (protect(pageProxy.preferences())->slowFrameIndicatorVisible())
        initializeSlowFrameIndicator();
}

RemoteLayerTreeDrawingAreaProxy::~RemoteLayerTreeDrawingAreaProxy()
{
    if (m_mirrorInvalidationProducer)
        m_mirrorInvalidationProducer->resolve();
}

std::span<IPC::ReceiverName> RemoteLayerTreeDrawingAreaProxy::messageReceiverNames() const
{
    static std::array<IPC::ReceiverName, 2> names { Messages::DrawingAreaProxy::messageReceiverName(), Messages::RemoteLayerTreeDrawingAreaProxy::messageReceiverName() };
    return { names };
}

void RemoteLayerTreeDrawingAreaProxy::addRemotePageDrawingAreaProxy(RemotePageDrawingAreaProxy& proxy)
{
    auto processIdentifier = proxy.process().coreProcessIdentifier();
    if (m_remoteLayerTreeHost) {
        RefPtr scrollingCoordinator = page() ? page()->scrollingCoordinatorProxy() : nullptr;
        if (scrollingCoordinator)
            scrollingCoordinator->willCommitLayerAndScrollingTrees();
        m_remoteLayerTreeHost->removeLayersFromProcess(processIdentifier);
        if (scrollingCoordinator) {
            // The process will send its layers again, but the scrolling tree nodes it sent earlier still refer to the
            // layers removed above.
            scrollingCoordinator->removeHostedSubtreesFromProcess(processIdentifier);
            scrollingCoordinator->didCommitLayerAndScrollingTrees();
        }
    }
    m_remotePageProcessState.add(processIdentifier, ProcessState(proxy.process(), proxy.webPageID()));
}

void RemoteLayerTreeDrawingAreaProxy::removeRemotePageDrawingAreaProxy(RemotePageDrawingAreaProxy& proxy)
{
    ASSERT(m_remotePageProcessState.contains(proxy.process().coreProcessIdentifier()));
    m_remotePageProcessState.remove(proxy.process().coreProcessIdentifier());

    // The process may outlive its part in this page.
    if (m_remoteLayerTreeHost)
        m_remoteLayerTreeHost->removeDisplayOnlyImagesForProcess(proxy.process().coreProcessIdentifier());

    if (proxy.process().hasConnection())
        flushOutstandingPresentationUpdateCallbacks(protect(proxy.process().connection()));

    if (m_mirror) {
        m_mirror->processDidLeavePage(proxy.process().coreProcessIdentifier());
        completeMirrorAttachIfReady();
    }
}

ProcessState::ProcessState(WebProcessProxy& webProcess, std::optional<WebCore::PageIdentifier> webPageID)
    : webPageID(webPageID)
    , nextLayerTreeTransactionID(TransactionID(TransactionIdentifier(), webProcess.coreProcessIdentifier()).next())
{
    pendingCommits.insert(0, { nextLayerTreeTransactionID, PendingCommitMessage::NotifyPendingCommitLayerTree, CommitDelayState::IntentionallyDeferred });
    nextLayerTreeTransactionID.increment();
}

std::unique_ptr<RemoteLayerTreeHost> RemoteLayerTreeDrawingAreaProxy::detachRemoteLayerTreeHost()
{
    m_remoteLayerTreeHost->detachFromDrawingArea();
    return WTF::move(m_remoteLayerTreeHost);
}

void RemoteLayerTreeDrawingAreaProxy::sizeDidChange()
{
    RefPtr page = this->page();
    if (!page || !page->hasRunningProcess())
        return;
    if (RefPtr scrollingCoordinator = page->scrollingCoordinatorProxy())
        scrollingCoordinator->viewSizeDidChange();

    viewSizeDidChange();

    if (m_isWaitingForDidUpdateGeometry)
        return;
    sendUpdateGeometry();
}

TransactionID RemoteLayerTreeDrawingAreaProxy::nextMainFrameLayerTreeTransactionID() const
{
    auto& state = m_webPageProxyProcessState;
    if (!state.pendingCommits.isEmpty() && state.pendingCommits[0].pendingMessage == PendingCommitMessage::NotifyPendingCommitLayerTree)
        return state.pendingCommits[0].transactionID;
    return state.nextLayerTreeTransactionID;
}

TransactionID RemoteLayerTreeDrawingAreaProxy::lastCommittedMainFrameLayerTreeTransactionID() const
{
    return m_webPageProxyProcessState.committedLayerTreeTransactionID.value_or(TransactionID(TransactionIdentifier(), webProcessProxy().coreProcessIdentifier()));
}

void RemoteLayerTreeDrawingAreaProxy::remotePageProcessDidTerminate(WebCore::ProcessIdentifier processIdentifier)
{
    if (!m_remoteLayerTreeHost)
        return;

    m_remoteLayerTreeHost->removeDisplayOnlyImagesForProcess(processIdentifier);

    if (RefPtr scrollingCoordinator = page() ? page()->scrollingCoordinatorProxy() : nullptr) {
        scrollingCoordinator->willCommitLayerAndScrollingTrees();
#if ENABLE(THREADED_ANIMATIONS)
        scrollingCoordinator->removeTimelines(processIdentifier);
#endif
        m_remoteLayerTreeHost->remotePageProcessDidTerminate(processIdentifier);
        if (m_mirror)
            m_mirror->processDidTerminate(processIdentifier);
        scrollingCoordinator->didCommitLayerAndScrollingTrees();
        layerTreeDidChangeOutsideCommit();
    }

    completeMirrorAttachIfReady();
}

void RemoteLayerTreeDrawingAreaProxy::viewWillStartLiveResize()
{
    if (RefPtr scrollingCoordinator = page() ? page()->scrollingCoordinatorProxy() : nullptr)
        scrollingCoordinator->viewWillStartLiveResize();
}

void RemoteLayerTreeDrawingAreaProxy::viewWillEndLiveResize()
{
    if (RefPtr scrollingCoordinator = page() ? page()->scrollingCoordinatorProxy() : nullptr)
        scrollingCoordinator->viewWillEndLiveResize();
}

void RemoteLayerTreeDrawingAreaProxy::deviceScaleFactorDidChange(CompletionHandler<void()>&& completionHandler)
{
    Ref aggregator = CallbackAggregator::create(WTF::move(completionHandler));
    forEachProcessState([&](ProcessState& state, WebProcessProxy& webProcess) {
        if (RefPtr page = this->page())
            webProcess.sendWithAsyncReply(Messages::DrawingArea::SetDeviceScaleFactor(page->deviceScaleFactor()), [aggregator] { }, identifier());
    });
}

void RemoteLayerTreeDrawingAreaProxy::didUpdateGeometry()
{
    ASSERT(m_isWaitingForDidUpdateGeometry);

    m_isWaitingForDidUpdateGeometry = false;

    RefPtr page = this->page();
    if (!page)
        return;

    IntSize minimumSizeForAutoLayout = page->minimumSizeForAutoLayout();
    IntSize sizeToContentAutoSizeMaximumSize = page->sizeToContentAutoSizeMaximumSize();

    // If the WKView was resized while we were waiting for a DidUpdateGeometry reply from the web process,
    // we need to resend the new size here.
    if (m_lastSentSize != size() || m_lastSentMinimumSizeForAutoLayout != minimumSizeForAutoLayout || m_lastSentSizeToContentAutoSizeMaximumSize != sizeToContentAutoSizeMaximumSize)
        sendUpdateGeometry();
}

void RemoteLayerTreeDrawingAreaProxy::sendUpdateGeometry()
{
    RefPtr page = this->page();
    if (!page)
        return;

    m_lastSentMinimumSizeForAutoLayout = page->minimumSizeForAutoLayout();
    m_lastSentSizeToContentAutoSizeMaximumSize = page->sizeToContentAutoSizeMaximumSize();
    m_lastSentSize = size();

    dispatchSetObscuredContentInsets();

    m_isWaitingForDidUpdateGeometry = true;
    sendWithAsyncReply(Messages::DrawingArea::UpdateGeometry(size(), false /* flushSynchronously */, MachSendRight()), [weakThis = WeakPtr { this }] {
        if (RefPtr protectedThis = weakThis)
            protectedThis->didUpdateGeometry();
    });
}

ProcessState* RemoteLayerTreeDrawingAreaProxy::processStateForConnectionIfExists(IPC::Connection& connection) LIFETIME_BOUND
{
    for (auto& [key, value] : borrow(m_remotePageProcessState)) {
        RefPtr webProcess = WebProcessProxy::processForIdentifier(key);
        if (webProcess && webProcess->hasConnection(connection))
            return &value;
    }

    if (webProcessProxy().hasConnection(connection))
        return &m_webPageProxyProcessState;
    return nullptr;
}

ProcessState& RemoteLayerTreeDrawingAreaProxy::processStateForConnection(IPC::Connection& connection) LIFETIME_BOUND
{
    auto* state = processStateForConnectionIfExists(connection);
    RELEASE_ASSERT(state);
    return *state;
}

void RemoteLayerTreeDrawingAreaProxy::forEachProcessState(NOESCAPE const Function<void(ProcessState&, WebProcessProxy&)>& callback)
{
    callback(m_webPageProxyProcessState, webProcessProxy());
    for (auto& [key, value] : borrow(m_remotePageProcessState)) {
        RefPtr webProcess = WebProcessProxy::processForIdentifier(key);
        if (webProcess)
            callback(value, *webProcess);
    }
}

const ProcessState& RemoteLayerTreeDrawingAreaProxy::processStateForIdentifier(WebCore::ProcessIdentifier identifier) const LIFETIME_BOUND
{
    if (webProcessProxy().coreProcessIdentifier() == identifier)
        return m_webPageProxyProcessState;

    auto iter = m_remotePageProcessState.find(identifier);
    RELEASE_ASSERT(iter.get());
    return *iter.values();
}

IPC::Connection* RemoteLayerTreeDrawingAreaProxy::connectionForIdentifier(WebCore::ProcessIdentifier processIdentifier)
{
    RefPtr webProcess = WebProcessProxy::processForIdentifier(processIdentifier);
    if (webProcess && webProcess->hasConnection())
        return &webProcess->connection();
    return nullptr;
}

bool RemoteLayerTreeDrawingAreaProxy::isFromPreviousWebPage(const ProcessState& state, WebCore::PageIdentifier webPageID, ASCIILiteral messageName) const
{
    if (!state.webPageID || *state.webPageID == webPageID)
        return false;

    RELEASE_LOG(RemoteLayerTree, "RemoteLayerTreeDrawingAreaProxy(%" PRIu64 ")::%" PUBLIC_LOG_STRING ": ignoring message from previous WebPage %" PRIu64 " (current WebPage %" PRIu64 ")",
        identifier().toUInt64(), messageName, webPageID.toUInt64(), state.webPageID->toUInt64());
    return true;
}

void RemoteLayerTreeDrawingAreaProxy::notifyPendingCommitLayerTree(IPC::Connection& connection, std::optional<TransactionID> transactionID, WebCore::PageIdentifier webPageID)
{
    ProcessState& state = processStateForConnection(connection);
    LOG_WITH_STREAM(RemoteLayerTree, stream << "RemoteLayerTreeDrawingAreaProxy::notifyPendingCommitLayerTree " << transactionID << " old state: " << state.pendingCommits);
    if (isFromPreviousWebPage(state, webPageID, "notifyPendingCommitLayerTree"_s))
        return;

    if (transactionID) {
        if (state.pendingCommits.isEmpty()) {
            // The very first commit is initiated by WebContent, all others get
            // started in response to displayDidRefresh.
            MESSAGE_CHECK_BASE(state.nextLayerTreeTransactionID.object() == TransactionIdentifier().next(), connection);
            MESSAGE_CHECK_BASE(state.nextLayerTreeTransactionID == *transactionID, connection);
            state.pendingCommits.insert(0, { *transactionID, PendingCommitMessage::NotifyFlushingLayerTree, CommitDelayState::Pending });
            state.nextLayerTreeTransactionID = transactionID->next();
        } else {
            MESSAGE_CHECK_BASE(state.pendingCommits[0].pendingMessage == PendingCommitMessage::NotifyPendingCommitLayerTree && state.pendingCommits[0].transactionID == *transactionID, connection);
            state.pendingCommits[0].pendingMessage = PendingCommitMessage::NotifyFlushingLayerTree;
        }
    } else {
        // This frame is still pending, it'll be sent when the WebProcess decides it's ready.
        // Use the IntentionallyDeferred state so that we don't think that it's late
        // when displayDidRefresh arrives.
        MESSAGE_CHECK_BASE(state.pendingCommits.size() && state.pendingCommits[0].pendingMessage == PendingCommitMessage::NotifyPendingCommitLayerTree, connection);
        state.pendingCommits[0].delayState = CommitDelayState::IntentionallyDeferred;

        maybePauseDisplayRefreshCallbacks();

#if ENABLE(ASYNC_SCROLLING)
        if (RefPtr page = this->page()) {
            if (RefPtr scrollingCoordinatorProxy = page->scrollingCoordinatorProxy()) {
                scrollingCoordinatorProxy->applyScrollingTreeLayerPositionsAfterCommit();
                layerTreeDidChangeOutsideCommit();
                scrollingCoordinatorProxy->flushMainThreadTransactionIfNeeded();
            }
        }
#endif
    }
}

void RemoteLayerTreeDrawingAreaProxy::notifyFlushingLayerTree(IPC::Connection& connection, TransactionID transactionID, WebCore::PageIdentifier webPageID)
{
    ProcessState& state = processStateForConnection(connection);
    LOG_WITH_STREAM(RemoteLayerTree, stream << "RemoteLayerTreeDrawingAreaProxy::notifyFlushingLayerTree " << transactionID << " old state: " << state.pendingCommits);
    if (isFromPreviousWebPage(state, webPageID, "notifyFlushingLayerTree"_s))
        return;

    MESSAGE_CHECK_BASE(state.pendingCommits[0].pendingMessage == PendingCommitMessage::NotifyFlushingLayerTree && state.pendingCommits[0].transactionID == transactionID, connection);
    state.pendingCommits[0].pendingMessage = PendingCommitMessage::CommitLayerTree;

    if (state.canSendDisplayDidRefresh(*this) && state.pendingCommits[0].delayState == CommitDelayState::Delayed) {
        LOG_WITH_STREAM(RemoteLayerTree, stream << "RemoteLayerTreeDrawingAreaProxy::notifyFlushingLayerTree - sending missed didRefreshDisplay");
        didRefreshDisplay(&connection);
    }
}

void RemoteLayerTreeDrawingAreaProxy::commitLayerTree(IPC::Connection& connection, const RemoteLayerTreeCommitBundle& bundle, RemoteLayerTreeFullState&& fullState, HashMap<ImageBufferSetIdentifier, std::unique_ptr<BufferSetBackendHandle>>&& handlesMap)
{
    {
        ProcessState& state = processStateForConnection(connection);
        LOG_WITH_STREAM(RemoteLayerTree, stream << "RemoteLayerTreeDrawingAreaProxy::commitLayerTree old state: " << state.pendingCommits);
        LOG_WITH_STREAM(RemoteLayerTree, stream << "RemoteLayerTreeDrawingAreaProxy::commitLayerTree page data: " << bundle.pageData.description());
        if (bundle.mainFrameData)
            LOG_WITH_STREAM(RemoteLayerTree, stream << "RemoteLayerTreeDrawingAreaProxy::commitLayerTree main frame data: " << bundle.mainFrameData->description());
        LOG_WITH_STREAM(RemoteLayerTree, stream << "RemoteLayerTreeDrawingAreaProxy::commitLayerTree bundle data: " << bundle.description());
        if (isFromPreviousWebPage(state, bundle.webPageID, "commitLayerTree"_s))
            return;
        MESSAGE_CHECK_BASE(state.pendingCommits.size(), connection);
        MESSAGE_CHECK_BASE(state.pendingCommits.last().pendingMessage == PendingCommitMessage::CommitLayerTree, connection);
        MESSAGE_CHECK_BASE(state.pendingCommits.last().transactionID == bundle.transactionID, connection);
        MESSAGE_CHECK_BASE(!state.committedLayerTreeTransactionID || bundle.transactionID == state.committedLayerTreeTransactionID->next(), connection);
    }

    if (bundle.mainFrameData) {
        MESSAGE_CHECK_BASE(webProcessProxy().hasConnection(connection), connection);
        auto processIdentifier { webProcessProxy().coreProcessIdentifier() };
        if (auto& layerID = bundle.mainFrameData->findOverlayRootContentsLayerID)
            MESSAGE_CHECK_BASE(layerID->processIdentifier() == processIdentifier, connection);
        if (auto& layerID = bundle.mainFrameData->documentOverlayRootLayerID)
            MESSAGE_CHECK_BASE(layerID->processIdentifier() == processIdentifier, connection);
    }

    for (auto& transaction : borrow(bundle.transactions)) {
        if (auto& findOverlayData = transaction.first->findOverlayData())
            MESSAGE_CHECK_BASE(findOverlayData->rootContentsLayerID.processIdentifier() == WebProcessProxy::fromConnection(connection)->coreProcessIdentifier(), connection);
#if PLATFORM(IOS_FAMILY)
        if (auto& textIndicator = transaction.first->findSessionTextIndicator(); textIndicator && textIndicator->rootContentsLayerID)
            MESSAGE_CHECK_BASE(textIndicator->rootContentsLayerID->processIdentifier() == WebProcessProxy::fromConnection(connection)->coreProcessIdentifier(), connection);
        if (auto& textIndicator = transaction.first->findControllerTextIndicator(); textIndicator && textIndicator->rootContentsLayerID)
            MESSAGE_CHECK_BASE(textIndicator->rootContentsLayerID->processIdentifier() == WebProcessProxy::fromConnection(connection)->coreProcessIdentifier(), connection);
#endif
#if ENABLE(CONTROL_TRACKING_REGIONS)
        auto processIdentifier = WebProcessProxy::fromConnection(connection)->coreProcessIdentifier();
        for (auto& [layerID, properties] : transaction.first->changedLayerProperties()) {
            if (!properties->changedProperties.contains(LayerChange::EventRegionChanged))
                continue;
            for (auto& controlTrackingRegion : properties->eventRegion.controlTrackingRegions())
                MESSAGE_CHECK_BASE(layerID.processIdentifier() == processIdentifier && controlTrackingRegion.target.processIdentifier == processIdentifier, connection);
        }
#endif
    }

    // The `sendRights` vector must have __block scope to be captured by
    // the commit handler block below without the need to copy it.
    __block Vector<MachSendRight, 16> sendRights;
    Borrow borrowedTransactions = bundle.transactions;
    for (auto& transaction : borrowedTransactions) {
        // commitLayerTreeTransaction consumes the incoming buffers, so we need to grab them first.
        CheckedRef removeLayerTreeTransaction = transaction.first.get();
        for (auto& [layerID, properties] : removeLayerTreeTransaction->changedLayerProperties()) {
            auto* backingStoreProperties = properties->backingStoreOrProperties.properties.get();
            if (!backingStoreProperties)
                continue;
            if (backingStoreProperties->bufferSetIdentifier()) {
                Borrow borrowedHandlesMap { handlesMap };
                auto iter = borrowedHandlesMap->find(*backingStoreProperties->bufferSetIdentifier());
                if (iter != borrowedHandlesMap->end())
                    backingStoreProperties->setBackendHandle(*iter->value);
            }
            if (const auto& backendHandle = backingStoreProperties->bufferHandle()) {
                if (const auto* sendRight = std::get_if<MachSendRight>(&backendHandle.value()))
                    sendRights.append(*sendRight);
            }
        }
    }

    PendingCommit completedCommit = [&]() {
        ProcessState& state = processStateForConnection(connection);
        state.committedLayerTreeTransactionID = bundle.transactionID;
        return state.pendingCommits.takeLast();
    }();

    RefPtr page = this->page();
    if (!page)
        return;

    if (bundle.editorState) {
        if (page->updateEditorState(connection, EditorState { *bundle.editorState }, WebPageProxy::ShouldMergeVisualEditorState::Yes)) {
            page->dispatchDidUpdateEditorState();
#if ENABLE(WRITING_TOOLS)
            page->updateWritingToolsAvailability();
#endif // ENABLE(WRITING_TOOLS)
        }
    }

    Borrow borrowedCallbackIDs = bundle.pageData.callbackIDs;

    if (bundle.mainFrameData) {
        m_activityStateChangeID = bundle.mainFrameData->activityStateChangeID;

        // Process any callbacks for unhiding content early, so that we
        // set the root node during the same CA transaction.
        for (auto& callbackID : borrowedCallbackIDs) {
            if (callbackID == m_replyForUnhidingContent) {
                RELEASE_LOG(RemoteLayerTree, "RemoteLayerTreeDrawingAreaProxy(%" PRIu64 ")::hideContentUntilPendingUpdate completed", identifier().toUInt64());
                m_replyForUnhidingContent = std::nullopt;
                break;
            }
        }

        page->didCommitMainFrameData(*bundle.mainFrameData, bundle.transactionID);

        if (auto milestones = bundle.mainFrameData->newlyReachedPaintingMilestones)
            page->didReachLayoutMilestone(milestones, WallTime::now());
    }

    for (auto& [frameID, edges] : borrow(bundle.fixedContainerEdges))
        page->didReceiveFixedContainerEdges(connection, frameID, edges);

    for (auto& transaction : borrowedTransactions) {
        commitLayerTreeTransaction(connection, CheckedRef { transaction.first.get() }.get(), transaction.second,  transaction.first->remoteContextHostedIdentifier() ? std::nullopt : bundle.mainFrameData, bundle.pageData, bundle.transactionID);
        // Committing can re-enter code that disconnects this connection's process from the drawing area.
        if (!processStateForConnectionIfExists(connection))
            return;
    }

    if (!fullState.isEmpty())
        didReceiveMirrorFullState(connection, *page, fullState, !!bundle.mainFrameData);

    if (RefPtr scrollingCoordinatorProxy = page->scrollingCoordinatorProxy())
        scrollingCoordinatorProxy->establishLayerTreeScrollingRelations(connection);

    for (auto& callbackID : borrowedCallbackIDs) {
        removeOutstandingPresentationUpdateCallback(connection, callbackID);
        if (auto callback = connection.takeAsyncReplyHandler(callbackID))
            callback(nullptr, nullptr);
    }

    // Keep IOSurface send rights alive until the transaction is commited, otherwise we will
    // prematurely drop the only reference to them, and `inUse` will be wrong for a brief window.
    if (!sendRights.isEmpty())
        [CATransaction addCommitHandler:^{ sendRights.clear(); } forPhase:kCATransactionPhasePostCommit];

    if (RefPtr page = this->page(); page && page->isViewVisible()) {
        auto duration = MonotonicTime::now() - bundle.startTime;
        if (duration.value() > (1.0 / displayNominalFramesPerSecond().value_or(FullSpeedFramesPerSecond)))
            WTFEmitSignpost(this, WebKitPerformance, "slowFrame");
        m_frameDurations.append(duration);

        if (m_frameDurations.size() > kSlowFrameIndicatorWidth)
            m_frameDurations.removeFirst();
    }

    bool shouldSendMissedDidRefreshDisplay = [&] {
        auto* state = processStateForConnectionIfExists(connection);
        if (!state)
            return false;
        if (completedCommit.delayState == CommitDelayState::Delayed)
            return state->canSendDisplayDidRefresh(*this);
        if (state->delayedCommits)
            state->delayedCommits--;
        if (!state->pendingCommits.size())
            LOG_WITH_STREAM(RemoteLayerTree, stream << "RemoteLayerTreeDrawingAreaProxy::commitLayerTree all pending commits received, waiting for display did refresh");
        return false;
    }();

    if (shouldSendMissedDidRefreshDisplay) {
        LOG_WITH_STREAM(RemoteLayerTree, stream << "RemoteLayerTreeDrawingAreaProxy::commitLayerTree - sending missed didRefreshDisplay");
        didRefreshDisplay(&connection);
    }

    updateSlowFrameIndicator();
    scheduleDisplayRefreshCallbacks();

    if (RefPtr scrollingCoordinatorProxy = page->scrollingCoordinatorProxy())
        scrollingCoordinatorProxy->flushMainThreadTransactionIfNeeded();
}

#if ENABLE(TOUCH_EVENT_REGIONS)
WebCore::TrackingType RemoteLayerTreeDrawingAreaProxy::eventTrackingTypeForPoint(WebCore::EventTrackingRegions::EventType eventType, IntPoint location)
{
    RefPtr page = this->page();
    if (!page)
        return WebCore::TrackingType::NotTracking;
    Ref preferences = page->preferences();
    if (!preferences->alwaysUseTouchEventRegions() && !preferences->siteIsolationEnabled())
        return WebCore::TrackingType::NotTracking;

    FloatPoint localLocation = location;
    RetainPtr rootLayer = remoteLayerTreeHost().rootLayer();
    return eventRegionForPoint(rootLayer.get(), localLocation).transform([eventType, &localLocation](const WebCore::EventRegion& eventRegion) {
        return eventRegion.eventTrackingTypeForPoint(eventType, roundedIntPoint(localLocation));
    }).value_or(WebCore::TrackingType::NotTracking);
}
#endif

static bool shouldUseUIProcessFindOverlay(const WebPreferences& preferences)
{
    return preferences.findOverlayInUIProcessEnabled() && (preferences.siteIsolationEnabled() || preferences.alwaysUseFindOverlayInUIProcess());
}

static bool hasFiniteCoordinates(const FloatRect& rect)
{
    return std::isfinite(rect.x()) && std::isfinite(rect.y()) && std::isfinite(rect.width()) && std::isfinite(rect.height());
}

static RefPtr<WebFrameProxy> rootFrameForFindOverlay(IPC::Connection& connection, WebPageProxy& page, std::optional<FrameIdentifier> rootFrameID)
{
    RefPtr rootFrame { WebFrameProxy::webFrame(rootFrameID) };
    if (!rootFrame || rootFrame->page() != &page || !rootFrame->process().hasConnection(connection))
        return nullptr;
    return rootFrame;
}

static RefPtr<WebFrameProxy> storeFindOverlayData(IPC::Connection& connection, WebPageProxy& page, const RemoteLayerTreeTransaction::FindOverlayData& data, std::optional<FrameIdentifier> rootFrameID)
{
    RefPtr rootFrame { rootFrameForFindOverlay(connection, page, rootFrameID) };
    if (!rootFrame)
        return nullptr;

    Vector<FloatRect> matchRects { data.matchRects };
    matchRects.removeAllMatching([](auto& rect) {
        return !hasFiniteCoordinates(rect);
    });
    rootFrame->setFindOverlayData(data.rootContentsLayerID, WTF::move(matchRects));
    return rootFrame;
}

#if PLATFORM(IOS_FAMILY)
static void storeFindOverlayTextIndicator(IPC::Connection& connection, WebPageProxy& page, RemoteLayerTreeFindOverlay& findOverlay, const RemoteLayerTreeTransaction::FindOverlayTextIndicator& textIndicator, std::optional<FrameIdentifier> rootFrameID)
{
    // A web process can commit before it receives a preference change, so also check the preference here.
    if (!shouldUseUIProcessFindOverlay(page.preferences()))
        return;

    RefPtr rootFrame { rootFrameForFindOverlay(connection, page, rootFrameID) };
    if (!rootFrame)
        return;

    auto& textRects { textIndicator.textRectsInBoundingRectCoordinates };
    auto& textBoundingRect { textIndicator.textBoundingRect };
    float scaleFactor { textIndicator.contentImageScaleFactor };
    if (!hasFiniteCoordinates(textBoundingRect) || !std::isfinite(textBoundingRect.maxX()) || !std::isfinite(textBoundingRect.maxY()) || !std::isfinite(scaleFactor) || scaleFactor <= 0)
        return;

    FloatRect textRectBounds { { }, textBoundingRect.size() };
    textRectBounds.inflate(1);
    if (!std::ranges::all_of(textRects, [&](auto& rect) { return hasFiniteCoordinates(rect) && textRectBounds.contains(rect); }))
        return;

    if (!textRects.isEmpty()) {
        RefPtr contentImage { textIndicator.contentImage };
        if (!contentImage || !textIndicator.rootContentsLayerID)
            return;
        auto maximumImageSize { expandedIntSize(textIndicator.textBoundingRect.size() * scaleFactor) + IntSize { 1, 1 } };
        if (contentImage->size().width() > maximumImageSize.width() || contentImage->size().height() > maximumImageSize.height())
            return;
    }

    findOverlay.textIndicatorDidChange(rootFrame->frameID(), rootFrame->process().coreProcessIdentifier(), RemoteLayerTreeTransaction::FindOverlayTextIndicator { textIndicator });
}
#endif

void RemoteLayerTreeDrawingAreaProxy::didCommitLayerTreeForFindOverlay(IPC::Connection& connection, const RemoteLayerTreeTransaction& transaction, const RemoteScrollingCoordinatorTransaction& scrollingTransaction)
{
    RefPtr page { this->page() };
    if (page && transaction.findOverlayData()) {
        if (RefPtr rootFrame { storeFindOverlayData(connection, *page, *transaction.findOverlayData(), scrollingTransaction.rootFrameIdentifier()) }) {
            forEachFindOverlay([rootFrameID = rootFrame->frameID()](auto& findOverlay) {
                findOverlay.matchRectsDidChange(rootFrameID);
            });
        }
    }
#if PLATFORM(IOS_FAMILY)
    if (page && transaction.findSessionTextIndicator())
        storeFindOverlayTextIndicator(connection, *page, m_findOverlay, *transaction.findSessionTextIndicator(), scrollingTransaction.rootFrameIdentifier());
    if (page && transaction.findControllerTextIndicator()) {
        forEachFindOverlay([&connection, &page, &transaction, &scrollingTransaction](auto& findOverlay) {
            if (findOverlay.ownerType() == FindOverlayOwnerType::FindController)
                storeFindOverlayTextIndicator(connection, *page, findOverlay, *transaction.findControllerTextIndicator(), scrollingTransaction.rootFrameIdentifier());
        });
    }
#endif
    forEachFindOverlay([](auto& findOverlay) {
        findOverlay.setNeedsUpdate();
    });
}

void RemoteLayerTreeDrawingAreaProxy::forEachFindOverlay(NOESCAPE const Function<void(RemoteLayerTreeFindOverlay&)>& function)
{
    function(m_findOverlay.get());
}

void RemoteLayerTreeDrawingAreaProxy::viewIsBecomingVisible()
{
    forEachFindOverlay([](auto& findOverlay) {
        findOverlay.visibilityDidChange();
    });
}

void RemoteLayerTreeDrawingAreaProxy::viewIsBecomingInvisible()
{
    forEachFindOverlay([](auto& findOverlay) {
        findOverlay.visibilityDidChange();
    });
}

bool RemoteLayerTreeDrawingAreaProxy::mainFrameUsesUIProcessFindOverlay(const MainFrameData& mainFrameData) const
{
    RefPtr page { this->page() };
    // A web process can commit before it receives a preference change, so also check the preference here.
    return mainFrameData.usesUIProcessFindOverlay && page && shouldUseUIProcessFindOverlay(page->preferences());
}

void RemoteLayerTreeDrawingAreaProxy::detachFindOverlayContainerLayer(FindOverlayOwnerType, CALayer *containerLayer)
{
    [containerLayer removeFromSuperlayer];
}

void RemoteLayerTreeDrawingAreaProxy::findOverlayStatisticsForTesting(CompletionHandler<void(RemoteLayerTreeFindOverlay::Statistics&&)>&& completionHandler)
{
    m_findOverlay->statisticsForTesting(WTF::move(completionHandler));
}

Vector<WebCore::FloatRect> RemoteLayerTreeDrawingAreaProxy::findOverlayHoleRectsForTesting() const
{
    return m_findOverlay->holeRectsForTesting();
}

std::optional<WebCore::FloatRect> RemoteLayerTreeDrawingAreaProxy::findOverlayTextIndicatorRectForTesting() const
{
    return m_findOverlay->textIndicatorRectForTesting();
}

void RemoteLayerTreeDrawingAreaProxy::setFindOverlayHoldsTilePaintsForTesting(bool holdsTilePaints)
{
    m_findOverlay->setHoldsTilePaintsForTesting(holdsTilePaints);
}

void RemoteLayerTreeDrawingAreaProxy::layerTreeDidChangeOutsideCommit()
{
    forEachFindOverlay([](auto& findOverlay) {
        findOverlay.setNeedsUpdate();
    });
}

void RemoteLayerTreeDrawingAreaProxy::commitLayerTreeTransaction(IPC::Connection& connection, const RemoteLayerTreeTransaction& layerTreeTransaction, const RemoteScrollingCoordinatorTransaction& scrollingTreeTransaction, const std::optional<MainFrameData>& mainFrameData, const PageData& pageData, const TransactionID& transactionID)
{
    TraceScope tracingScope(CommitLayerTreeStart, CommitLayerTreeEnd);

    LOG_WITH_STREAM(RemoteLayerTree, stream << "RemoteLayerTreeDrawingAreaProxy::commitLayerTree transaction:" << layerTreeTransaction.description());
    LOG_WITH_STREAM(RemoteLayerTree, stream << "RemoteLayerTreeDrawingAreaProxy::commitLayerTree scrolling tree:" << scrollingTreeTransaction.description());

    RefPtr page = this->page();
    if (!page)
        return;

    if (RefPtr scrollingCoordinatorProxy = page->scrollingCoordinatorProxy()) {
        ScrollRequestData requestedScroll;

        auto commitLayerAndScrollingTrees = [&] {
            if (layerTreeTransaction.hasAnyLayerChanges())
                ++m_countOfTransactionsWithNonEmptyLayerChanges;

            if (m_remoteLayerTreeHost->updateLayerTree(connection, layerTreeTransaction, mainFrameData)) {
                if (!m_replyForUnhidingContent) {
                    if (m_hasDetachedRootLayer)
                        RELEASE_LOG(RemoteLayerTree, "RemoteLayerTreeDrawingAreaProxy(%" PRIu64 ") Unhiding layer tree", identifier().toUInt64());
                    page->setRemoteLayerTreeRootNode(m_remoteLayerTreeHost->rootNode().get());
                    m_hasDetachedRootLayer = false;
                } else
                    m_remoteLayerTreeHost->detachRootLayer();
            }

            if (m_mirror)
                m_mirror->didCommitTransactionToPrimaryTree(connection, layerTreeTransaction, mainFrameData, transactionID, *m_remoteLayerTreeHost);

            requestedScroll = scrollingCoordinatorProxy->commitScrollingTreeState(connection, scrollingTreeTransaction, layerTreeTransaction.remoteContextHostedIdentifier());
        };

        scrollingCoordinatorProxy->willCommitLayerAndScrollingTrees();
        commitLayerAndScrollingTrees();
        scrollingCoordinatorProxy->didCommitLayerAndScrollingTrees();

#if ENABLE(VIDEO_PRESENTATION_MODE)
        if (RefPtr videoPresentationManager = page->videoPresentationManager())
            videoPresentationManager->syncProjectionContents(*m_remoteLayerTreeHost);
#endif

        page->didCommitLayerTree(layerTreeTransaction, mainFrameData, pageData, transactionID);
        didCommitLayerTreeForFindOverlay(connection, layerTreeTransaction, scrollingTreeTransaction);
        didCommitLayerTree(connection, layerTreeTransaction, scrollingTreeTransaction, mainFrameData, transactionID);

        scrollingCoordinatorProxy->applyScrollingTreeLayerPositionsAfterCommit();

#if HAVE(NSREFRESHCONTROLLER)
        if (mainFrameData && !layerTreeTransaction.remoteContextHostedIdentifier()) {
            if (RefPtr pageClient = page->pageClient()) {
                auto scrollPosition = scrollingCoordinatorProxy->currentMainFrameScrollPosition();
                auto scrollOrigin = scrollingCoordinatorProxy->scrollOrigin();
                auto topScrollStretch = std::max(0.0f, -scrollOrigin.y() - scrollPosition.y());
                pageClient->topScrollStretchDidChange(topScrollStretch);
            }
        }
#endif

#if PLATFORM(IOS_FAMILY)
        page->adjustLayersForLayoutViewport(page->unobscuredContentRect().location(), page->unconstrainedLayoutViewportRect(), page->displayedContentScale());
#endif
        // Handle requested scroll position updates from the scrolling tree transaction after didCommitLayerTree()
        // has updated the view size based on the content size.
        if (requestedScroll.size())
            scrollingCoordinatorProxy->adjustMainFrameDelegatedScrollPosition(WTF::move(requestedScroll));

#if ENABLE(OVERLAY_REGIONS_IN_EVENT_REGION)
        if (layerTreeTransaction.changedLayerProperties().size() || layerTreeTransaction.destroyedLayers().size())
            scrollingCoordinatorProxy->updateOverlayRegions(layerTreeTransaction.destroyedLayers());
#endif

        if (m_debugIndicatorLayerTreeHost && mainFrameData) {
            float scale = indicatorScale(layerTreeTransaction.contentsSize());
            scrollingCoordinatorProxy->willCommitLayerAndScrollingTrees();
            bool rootLayerChanged = m_debugIndicatorLayerTreeHost->updateLayerTree(connection, layerTreeTransaction, mainFrameData, scale);
            scrollingCoordinatorProxy->didCommitLayerAndScrollingTrees();
            IntPoint scrollPosition;
#if PLATFORM(MAC)
            scrollPosition = layerTreeTransaction.scrollPosition();
#endif
            updateDebugIndicator(layerTreeTransaction.contentsSize(), rootLayerChanged, scale, scrollPosition);
            [m_debugIndicatorLayerTreeHost->rootLayer() setName:@"Indicator host root"];
        }
    }

    updateMirrorGeometry();

    page->layerTreeCommitComplete();
}

void RemoteLayerTreeDrawingAreaProxy::asyncSetLayerContents(IPC::Connection& connection, WebCore::PlatformLayerIdentifier layerID, RemoteLayerBackingStoreProperties&& properties)
{
    MESSAGE_CHECK_BASE(layerID.processIdentifier() == WebProcessProxy::fromConnection(connection)->coreProcessIdentifier(), connection);
    m_remoteLayerTreeHost->asyncSetLayerContents(layerID, WTF::move(properties));
}

void RemoteLayerTreeDrawingAreaProxy::setLayerContentsFromAnotherProcess(WebCore::PlatformLayerIdentifier layerID, RemoteLayerBackingStoreProperties&& properties)
{
    m_remoteLayerTreeHost->asyncSetLayerContents(layerID, WTF::move(properties));

    if (m_mirror)
        m_mirror->didSetLayerContentsInPrimaryTree(layerID, *m_remoteLayerTreeHost);
}

bool RemoteLayerTreeDrawingAreaProxy::startDisplayOnlyImage(RemoteSnapshotIdentifier image)
{
    return m_remoteLayerTreeHost && m_remoteLayerTreeHost->startDisplayOnlyImage(image);
}

bool RemoteLayerTreeDrawingAreaProxy::completeDisplayOnlyImage(RemoteSnapshotIdentifier image, ImageBufferBackendHandle&& handle)
{
    return m_remoteLayerTreeHost && m_remoteLayerTreeHost->completeDisplayOnlyImage(image, WTF::move(handle));
}

void RemoteLayerTreeDrawingAreaProxy::releaseDisplayOnlyImage(RemoteSnapshotIdentifier image)
{
    if (m_remoteLayerTreeHost)
        m_remoteLayerTreeHost->releaseDisplayOnlyImage(image);
}

#if ENABLE(GAZE_GLOW_FOR_INTERACTION_REGIONS)
void RemoteLayerTreeDrawingAreaProxy::updateDeferredInteractionRegions()
{
    if (m_remoteLayerTreeHost)
        m_remoteLayerTreeHost->updateDeferredInteractionRegions();
}
#endif

void RemoteLayerTreeDrawingAreaProxy::acceleratedAnimationDidStart(WebCore::PlatformLayerIdentifier layerID, const String& key, MonotonicTime startTime)
{
    if (RefPtr connection = connectionForIdentifier(layerID.processIdentifier()))
        connection->send(Messages::DrawingArea::AcceleratedAnimationDidStart(layerID, key, startTime), identifier());
}

void RemoteLayerTreeDrawingAreaProxy::acceleratedAnimationDidEnd(WebCore::PlatformLayerIdentifier layerID, const String& key)
{
    if (RefPtr connection = connectionForIdentifier(layerID.processIdentifier()))
        connection->send(Messages::DrawingArea::AcceleratedAnimationDidEnd(layerID, key), identifier());
}

static const float indicatorInset = 10;

FloatPoint RemoteLayerTreeDrawingAreaProxy::indicatorLocation() const
{
    FloatPoint tiledMapLocation;
    RefPtr page = this->page();
    if (!page)
        return { };

#if PLATFORM(IOS_FAMILY)
    tiledMapLocation = page->unobscuredContentRect().location().expandedTo(FloatPoint());
    tiledMapLocation = tiledMapLocation.expandedTo(page->exposedContentRect().location());

    float absoluteInset = indicatorInset / page->displayedContentScale();
    tiledMapLocation += FloatSize(absoluteInset, absoluteInset);
#else
    tiledMapLocation = FloatPoint(page->obscuredContentInsets().left(), page->obscuredContentInsets().top());

    tiledMapLocation += FloatSize(indicatorInset, indicatorInset);
    float scale = 1 / page->pageScaleFactor();
    tiledMapLocation.scale(scale);
#endif
    return tiledMapLocation;
}

void RemoteLayerTreeDrawingAreaProxy::updateDebugIndicatorPosition()
{
    if (m_slowFrameIndicatorLayer)
        [m_slowFrameIndicatorLayer setPosition:indicatorLocation()];

    if (!m_tileMapHostLayer)
        return;

    [m_tileMapHostLayer setPosition:indicatorLocation()];
}

float RemoteLayerTreeDrawingAreaProxy::indicatorScale(IntSize contentsSize) const
{
    // Pick a good scale.
    RefPtr page = this->page();
    if (!page)
        return 1;

    IntSize viewSize = page->viewSize();

    float scale = 1;
    if (!contentsSize.isEmpty()) {
        float widthScale = std::min<float>((viewSize.width() - 2 * indicatorInset) / contentsSize.width(), 0.05);
        scale = std::min(widthScale, static_cast<float>(viewSize.height() - 2 * indicatorInset) / contentsSize.height());
    }
    
    return scale;
}

void RemoteLayerTreeDrawingAreaProxy::updateDebugIndicator()
{
    // FIXME: we should also update live information during scale.
    updateDebugIndicatorPosition();
}

void RemoteLayerTreeDrawingAreaProxy::updateDebugIndicator(IntSize contentsSize, bool rootLayerChanged, float scale, const IntPoint& scrollPosition)
{
    // Make sure we're the last sublayer.
    RetainPtr rootLayer = m_remoteLayerTreeHost->rootLayer();
    [m_tileMapHostLayer removeFromSuperlayer];
    [rootLayer addSublayer:m_tileMapHostLayer.get()];

    [m_tileMapHostLayer setBounds:FloatRect(FloatPoint(), contentsSize)];
    [m_tileMapHostLayer setPosition:indicatorLocation()];
    [m_tileMapHostLayer setTransform:CATransform3DMakeScale(scale, scale, 1)];

    if (rootLayerChanged) {
        [m_tileMapHostLayer setSublayers:@[]];
        [m_tileMapHostLayer addSublayer:m_debugIndicatorLayerTreeHost->rootLayer()];
        [m_tileMapHostLayer addSublayer:m_exposedRectIndicatorLayer.get()];
    }
    
    const float indicatorBorderWidth = 1;
    float counterScaledBorder = indicatorBorderWidth / scale;

    [m_exposedRectIndicatorLayer setBorderWidth:counterScaledBorder];

    FloatRect scaledExposedRect;
    RefPtr page = this->page();
    if (!page)
        return;

#if PLATFORM(IOS_FAMILY)
    scaledExposedRect = page->exposedContentRect();
#else
    if (auto viewExposedRect = page->viewExposedRect())
        scaledExposedRect = *viewExposedRect;
    float counterScale = 1 / page->pageScaleFactor();
    scaledExposedRect.scale(counterScale);
#endif
    [m_exposedRectIndicatorLayer setPosition:scaledExposedRect.location()];
    [m_exposedRectIndicatorLayer setBounds:FloatRect(FloatPoint(), scaledExposedRect.size())];
}

void RemoteLayerTreeDrawingAreaProxy::initializeDebugIndicator()
{
    lazyInitialize(m_debugIndicatorLayerTreeHost, makeUnique<RemoteLayerTreeHost>(*this, RemoteLayerTreeHost::Role::DebugIndicator));

    lazyInitialize(m_tileMapHostLayer, adoptNS([[CALayer alloc] init]));
    [m_tileMapHostLayer setName:@"Tile map host"];
    [m_tileMapHostLayer setDelegate:[WebActionDisablingCALayerDelegate shared]];
    [m_tileMapHostLayer setAnchorPoint:CGPointZero];
    [m_tileMapHostLayer setOpacity:0.8];
    [m_tileMapHostLayer setMasksToBounds:YES];
    [m_tileMapHostLayer setBorderWidth:2];

    RetainPtr colorSpace = sRGBColorSpaceSingleton();
    {
        const CGFloat components[] = { 1, 1, 1, 0.6 };
        RetainPtr<CGColorRef> color = adoptCF(CGColorCreate(colorSpace.get(), components));
        [m_tileMapHostLayer setBackgroundColor:color.get()];

        const CGFloat borderComponents[] = { 0, 0, 0, 1 };
        RetainPtr<CGColorRef> borderColor = adoptCF(CGColorCreate(colorSpace.get(), borderComponents));
        [m_tileMapHostLayer setBorderColor:borderColor.get()];
    }
    
    lazyInitialize(m_exposedRectIndicatorLayer, adoptNS([[CALayer alloc] init]));
    [m_exposedRectIndicatorLayer setDelegate:[WebActionDisablingCALayerDelegate shared]];
    [m_exposedRectIndicatorLayer setAnchorPoint:CGPointZero];

    {
        const CGFloat components[] = { 0, 1, 0, 1 };
        RetainPtr<CGColorRef> color = adoptCF(CGColorCreate(colorSpace.get(), components));
        [m_exposedRectIndicatorLayer setBorderColor:color.get()];
    }
}

Ref<MirrorLayerTreePromise> RemoteLayerTreeDrawingAreaProxy::enableMirrorLayerTree()
{
#if PLATFORM(MAC)
    RefPtr page = this->page();
    if (!page || !page->hasRunningProcess() || !m_remoteLayerTreeHost)
        return MirrorLayerTreePromise::createAndReject();

    if (m_mirror) {
        RELEASE_LOG_ERROR(RemoteLayerTree, "RemoteLayerTreeDrawingAreaProxy(%" PRIu64 ")::enableMirrorLayerTree - there is already a mirror", identifier().toUInt64());
        return MirrorLayerTreePromise::createAndReject();
    }

    m_mirror = makeUnique<RemoteLayerTreeMirror>(*this);
    m_mirrorAttachProducer.emplace();
    Ref promise = m_mirrorAttachProducer->promise();

    forEachProcessState([&](auto& state, auto& webProcess) {
        if (!webProcess.hasConnection())
            return;

        if (&state != &m_webPageProxyProcessState && !state.committedLayerTreeTransactionID)
            return;

        m_mirror->willRequestFullState(webProcess.coreProcessIdentifier());

        if (std::exchange(state.hasPendingFullStateRequest, true))
            return;
        protect(webProcess.connection())->send(Messages::DrawingArea::BuildFullLayerTreeState(), identifier());
    });

    RELEASE_LOG(RemoteLayerTree, "RemoteLayerTreeDrawingAreaProxy(%" PRIu64 ")::enableMirrorLayerTree", identifier().toUInt64());
    completeMirrorAttachIfReady();
    return promise;
#else
    return MirrorLayerTreePromise::createAndReject();
#endif
}

void RemoteLayerTreeDrawingAreaProxy::didReceiveMirrorFullState(IPC::Connection& connection, WebPageProxy& page, const RemoteLayerTreeFullState& fullState, bool hasMainFrame)
{
    ASSERT(processStateForConnection(connection).hasPendingFullStateRequest);
    processStateForConnection(connection).hasPendingFullStateRequest = false;

    if (!m_mirror || !m_remoteLayerTreeHost)
        return;

    m_mirror->didReceiveFullState(connection, WebProcessProxy::fromConnection(connection)->coreProcessIdentifier(), fullState, hasMainFrame, *m_remoteLayerTreeHost);

    completeMirrorAttachIfReady();
}

void RemoteLayerTreeDrawingAreaProxy::completeMirrorAttachIfReady()
{
    if (!m_mirror || m_mirror->isWaitingForFullStates() || !m_mirrorAttachProducer)
        return;

    if (!m_mirror->host().rootLayer()) {
        RELEASE_LOG_ERROR(RemoteLayerTree, "RemoteLayerTreeDrawingAreaProxy(%" PRIu64 ")::completeMirrorAttachIfReady - no root layer after applying the full states", identifier().toUInt64());
        disableMirrorLayerTree();
        return;
    }

    m_mirrorInvalidationProducer.emplace();
    std::exchange(m_mirrorAttachProducer, std::nullopt)->resolve(MirrorLayerTree { m_mirror->layer(), m_mirrorInvalidationProducer->promise() });
}

void RemoteLayerTreeDrawingAreaProxy::disableMirrorLayerTree()
{
    if (m_mirror)
        RELEASE_LOG(RemoteLayerTree, "RemoteLayerTreeDrawingAreaProxy(%" PRIu64 ")::disableMirrorLayerTree", identifier().toUInt64());

    m_mirror = nullptr;
    m_mirrorAttachProducer = std::nullopt;
    if (auto invalidationProducer = std::exchange(m_mirrorInvalidationProducer, std::nullopt))
        invalidationProducer->resolve();
}

bool RemoteLayerTreeDrawingAreaProxy::isMirrorLayer(CALayer *layer) const
{
    return layer && m_mirror && m_mirror->layer() == layer;
}

void RemoteLayerTreeDrawingAreaProxy::mirrorLayerWasParented()
{
    if (m_mirror && m_remoteLayerTreeHost)
        m_mirror->copyAnimationsFromPrimaryTree(*m_remoteLayerTreeHost);
}

void RemoteLayerTreeDrawingAreaProxy::updateMirrorGeometry()
{
    if (m_mirror && m_remoteLayerTreeHost)
        m_mirror->updateGeometry(*m_remoteLayerTreeHost);
}

void RemoteLayerTreeDrawingAreaProxy::initializeSlowFrameIndicator()
{
    lazyInitialize(m_slowFrameIndicatorLayer, adoptNS([[_WKSlowFrameHUDLayer alloc] initWithDrawingArea:this]));
    [m_slowFrameIndicatorLayer setName:@"Slow frame indicator"];
    [m_slowFrameIndicatorLayer setDelegate:[WebActionDisablingCALayerDelegate shared]];
    [m_slowFrameIndicatorLayer setAnchorPoint:CGPointZero];
    [m_slowFrameIndicatorLayer setPosition:indicatorLocation()];
    [m_slowFrameIndicatorLayer setBounds:FloatRect(FloatPoint(), FloatSize(kSlowFrameIndicatorWidth, kSlowFrameIndicatorHeight))];
    RetainPtr backgroundColor = adoptCF(CGColorCreateCopyWithAlpha(RetainPtr { CGColorGetConstantColor(kCGColorBlack) }.get(), 0.1));
    [m_slowFrameIndicatorLayer setBackgroundColor:backgroundColor.get()];
}

void RemoteLayerTreeDrawingAreaProxy::updateSlowFrameIndicator()
{
    if (!m_slowFrameIndicatorLayer)
        return;

    // Make sure we're the last sublayer.
    [m_slowFrameIndicatorLayer removeFromSuperlayer];
    RetainPtr rootLayer = m_remoteLayerTreeHost->rootLayer();
    [rootLayer addSublayer:m_slowFrameIndicatorLayer.get()];

    [m_slowFrameIndicatorLayer setNeedsDisplay];
}

void RemoteLayerTreeDrawingAreaProxy::drawSlowFrameIndicator(WebCore::GraphicsContext& context)
{
    context.clearRect(FloatRect(0, 0, kSlowFrameIndicatorWidth, kSlowFrameIndicatorHeight));

    size_t index = kSlowFrameIndicatorWidth - m_frameDurations.size();
    for (auto duration : m_frameDurations) {
        float frameintervals = duration.value() / (1.0 / displayNominalFramesPerSecond().value_or(FullSpeedFramesPerSecond));
        bool slow = frameintervals > 1.0;

        size_t height = std::round(frameintervals * 10);
        height = std::min(kSlowFrameIndicatorHeight, height);

        context.setFillColor(slow ? Color(Color::red) : Color(Color::green).colorWithAlpha(0.5));
        context.fillRect(FloatRect(index, kSlowFrameIndicatorHeight - height, 1, height));
        index++;
    }
}

bool RemoteLayerTreeDrawingAreaProxy::maybePauseDisplayRefreshCallbacks()
{
    if (!m_webPageProxyProcessState.pendingCommits.size() || m_webPageProxyProcessState.pendingCommits[0].delayState != CommitDelayState::IntentionallyDeferred)
        return false;

    for (auto& pair : m_remotePageProcessState) {
        if (!pair.value.pendingCommits.size() || pair.value.pendingCommits[0].delayState != CommitDelayState::IntentionallyDeferred)
            return false;
    }

    pauseDisplayRefreshCallbacks();
    return true;
}

void RemoteLayerTreeDrawingAreaProxy::didRefreshDisplay()
{
    didRefreshDisplay(nullptr);
}

TextStream& operator<<(TextStream& ts, const PendingCommitMessage& state)
{
    if (state == PendingCommitMessage::NotifyPendingCommitLayerTree)
        return ts << "NotifyPendingCommitLayerTree";
    if (state == PendingCommitMessage::NotifyFlushingLayerTree)
        return ts << "NotifyFlushingLayerTree";
    return ts << "CommitLayerTree";
}

TextStream& operator<<(TextStream& ts, const CommitDelayState& state)
{
    switch (state) {
    case CommitDelayState::Pending: return ts << "Pending";
    case CommitDelayState::Delayed: return ts << "Delayed";
    case CommitDelayState::IntentionallyDeferred: return ts << "IntentionallyDeferred";
    }
}

TextStream& operator<<(TextStream& ts, const PendingCommit& pendingCommit)
{
    return ts << "{ " << pendingCommit.transactionID << ", pending(" << pendingCommit.pendingMessage << "), delay(" << pendingCommit.delayState << ") } ";
}

bool RemoteLayerTreeDrawingAreaProxy::allowMultipleCommitLayerTreePending()
{
    if (RefPtr page = this->page())
        return protect(page->preferences())->allowMultipleCommitLayerTreePending();
    return false;
}

bool ProcessState::canSendDisplayDidRefresh(RemoteLayerTreeDrawingAreaProxy& drawingArea)
{
    if (pendingCommits.size() >= 2)
        return false;
    if (pendingCommits.size() == 1)
        return drawingArea.allowMultipleCommitLayerTreePending() && pendingCommits[0].pendingMessage == PendingCommitMessage::CommitLayerTree && delayedCommits >= 4;
    return true;
}

IPC::Error RemoteLayerTreeDrawingAreaProxy::didRefreshDisplay(ProcessState& state, IPC::Connection& connection)
{
    if (!state.canSendDisplayDidRefresh(*this)) {
        ASSERT(state.pendingCommits.size());
        if (state.pendingCommits.last().delayState == CommitDelayState::Pending) {
            state.pendingCommits.last().delayState = CommitDelayState::Delayed;
            LOG_WITH_STREAM(RemoteLayerTree, stream << "RemoteLayerTreeDrawingAreaProxy::didRefreshDisplay still waiting on commit, marked as delayed");
            state.delayedCommits++;
        }
        return IPC::Error::NoError;
    }

    state.pendingCommits.insert(0, { state.nextLayerTreeTransactionID, PendingCommitMessage::NotifyPendingCommitLayerTree, CommitDelayState::Pending });
    state.nextLayerTreeTransactionID.increment();

    LOG_WITH_STREAM(RemoteLayerTree, stream << "RemoteLayerTreeDrawingAreaProxy::didRefreshDisplay new state " << state.pendingCommits);

    if (&state == &m_webPageProxyProcessState) {
        if (RefPtr page = this->page()) {
            if (RefPtr scrollingCoordinatorProxy = page->scrollingCoordinatorProxy())
                scrollingCoordinatorProxy->sendScrollingTreeNodeUpdate();
        }
    }

    // Waiting for CA to commit is insufficient, because the render server can still be
    // using our backing store. We can improve this by waiting for the render server to commit
    // if we find API to do so, but for now we will make extra buffers if need be.
    return connection.send(Messages::DrawingArea::DisplayDidRefresh(MonotonicTime::now()), identifier());
}

void RemoteLayerTreeDrawingAreaProxy::didRefreshDisplay(IPC::Connection* connection)
{
    RefPtr page = this->page();
    if (!page || !page->hasRunningProcess())
        return;

    if (connection) {
        ProcessState& state = processStateForConnection(*connection);
        didRefreshDisplay(state, *connection);
    } else {
        forEachProcessState([&](ProcessState& state, WebProcessProxy& webProcess) {
            if (webProcess.hasConnection())
                didRefreshDisplay(state, protect(webProcess.connection()));
        });
    }

    if (maybePauseDisplayRefreshCallbacks())
        return;

    if (auto* page = this->page())
        page->didUpdateActivityState();
}

void RemoteLayerTreeDrawingAreaProxy::waitForDidUpdateActivityState(ActivityStateChangeID activityStateChangeID)
{
    ASSERT(activityStateChangeID != ActivityStateChangeAsynchronous);

    if (!webProcessProxy().hasConnection() || activityStateChangeID == ActivityStateChangeAsynchronous)
        return;

    Ref connection = webProcessProxy().connection();

    static Seconds activityStateUpdateTimeout = [] {
        if (RetainPtr<id> value = [[NSUserDefaults standardUserDefaults] objectForKey:@"WebKitOverrideActivityStateUpdateTimeout"])
            return Seconds([value doubleValue]);
        return 250_ms;
    }();

    WeakPtr weakThis { *this };
    auto startTime = MonotonicTime::now();

    do {
        IPC::Error error;
        if (!m_webPageProxyProcessState.pendingCommits.size())
            error = didRefreshDisplay(m_webPageProxyProcessState, connection.get());
        else {
            // Only the most recent outstanding frame can be in NotifyPendingCommitLayerTree state
            if (m_webPageProxyProcessState.pendingCommits[0].pendingMessage == PendingCommitMessage::NotifyPendingCommitLayerTree)
                error = connection->waitForAndDispatchImmediately<Messages::RemoteLayerTreeDrawingAreaProxy::NotifyPendingCommitLayerTree>(identifier(), activityStateUpdateTimeout - (MonotonicTime::now() - startTime), IPC::WaitForOption::InterruptWaitingIfSyncMessageArrives);
            else if (m_webPageProxyProcessState.pendingCommits[0].pendingMessage == PendingCommitMessage::NotifyFlushingLayerTree)
                error = connection->waitForAndDispatchImmediately<Messages::RemoteLayerTreeDrawingAreaProxy::NotifyFlushingLayerTree>(identifier(), activityStateUpdateTimeout - (MonotonicTime::now() - startTime), IPC::WaitForOption::InterruptWaitingIfSyncMessageArrives);
            else
                error = connection->waitForAndDispatchImmediately<Messages::RemoteLayerTreeDrawingAreaProxy::CommitLayerTree>(identifier(), activityStateUpdateTimeout - (MonotonicTime::now() - startTime), IPC::WaitForOption::InterruptWaitingIfSyncMessageArrives);
        }

        if (error != IPC::Error::NoError)
            return;
        if (!weakThis || activityStateChangeID <= m_activityStateChangeID)
            return;
    } while (true);
}

void RemoteLayerTreeDrawingAreaProxy::hideContentUntilPendingUpdate()
{
    if (!m_remoteLayerTreeHost)
        return;
    RELEASE_LOG(RemoteLayerTree, "RemoteLayerTreeDrawingAreaProxy(%" PRIu64 ")::hideContentUntilPendingUpdate", identifier().toUInt64());
    m_replyForUnhidingContent = webProcessProxy().sendWithAsyncReply(Messages::DrawingArea::DispatchAfterEnsuringDrawing(), [] () { }, messageSenderDestinationID(), { }, WebProcessProxy::ShouldStartProcessThrottlerActivity::No);
    m_remoteLayerTreeHost->detachRootLayer();
    m_hasDetachedRootLayer = true;
    didHideContentUntilUpdate();
}

void RemoteLayerTreeDrawingAreaProxy::hideContentUntilAnyUpdate()
{
    if (!m_remoteLayerTreeHost)
        return;
    RELEASE_LOG(RemoteLayerTree, "RemoteLayerTreeDrawingAreaProxy(%" PRIu64 ")::hideContentUntilAnyUpdate", identifier().toUInt64());
    m_remoteLayerTreeHost->detachRootLayer();
    m_hasDetachedRootLayer = true;
    didHideContentUntilUpdate();
}

void RemoteLayerTreeDrawingAreaProxy::didHideContentUntilUpdate()
{
    forEachFindOverlay([](auto& findOverlay) {
        findOverlay.visibilityDidChange();
    });
}

bool RemoteLayerTreeDrawingAreaProxy::hasVisibleContent() const
{
    return m_remoteLayerTreeHost->rootLayer();
}

RetainPtr<CALayer> RemoteLayerTreeDrawingAreaProxy::layerWithIDForTesting(WebCore::PlatformLayerIdentifier layerID) const
{
    return m_remoteLayerTreeHost->layerWithIDForTesting(layerID);
}

void RemoteLayerTreeDrawingAreaProxy::minimumSizeForAutoLayoutDidChange()
{
    RefPtr page = this->page();
    if (!page || !page->hasRunningProcess())
        return;

    if (m_isWaitingForDidUpdateGeometry)
        return;

    sendUpdateGeometry();
}

void RemoteLayerTreeDrawingAreaProxy::sizeToContentAutoSizeMaximumSizeDidChange()
{
    RefPtr page = this->page();
    if (!page || !page->hasRunningProcess())
        return;

    if (m_isWaitingForDidUpdateGeometry)
        return;

    sendUpdateGeometry();
}

#if ENABLE(THREADED_ANIMATIONS)
bool RemoteLayerTreeDrawingAreaProxy::schedulesUpdatesForMonotonicAnimationsForTesting() const
{
    if (RefPtr page = this->page()) {
        if (RefPtr scrollingCoordinatorProxy = page->scrollingCoordinatorProxy())
            return scrollingCoordinatorProxy->hasVisibleMonotonicAnimations();
    }
    return false;
}

void RemoteLayerTreeDrawingAreaProxy::animationsWereAddedToNode(RemoteLayerTreeNode& node)
{
    if (RefPtr page = this->page()) {
        if (RefPtr scrollingCoordinatorProxy = page->scrollingCoordinatorProxy())
            scrollingCoordinatorProxy->animationsWereAddedToNode(node);
    }
}

void RemoteLayerTreeDrawingAreaProxy::animationsWereRemovedFromNode(RemoteLayerTreeNode& node)
{
    if (RefPtr page = this->page()) {
        if (RefPtr scrollingCoordinatorProxy = page->scrollingCoordinatorProxy())
            scrollingCoordinatorProxy->animationsWereRemovedFromNode(node);
    }
}

void RemoteLayerTreeDrawingAreaProxy::updateTimelinesRegistration(WebCore::ProcessIdentifier processIdentifier, const WebCore::AcceleratedTimelinesUpdate& timelinesUpdate, MonotonicTime now)
{
    if (RefPtr page = this->page()) {
        if (RefPtr scrollingCoordinatorProxy = page->scrollingCoordinatorProxy())
            scrollingCoordinatorProxy->updateTimelinesRegistration(processIdentifier, timelinesUpdate, now);
    }
}

RefPtr<const RemoteAnimationTimeline> RemoteLayerTreeDrawingAreaProxy::timeline(const TimelineID& timelineID) const
{
    if (RefPtr page = this->page()) {
        if (RefPtr scrollingCoordinatorProxy = page->scrollingCoordinatorProxy())
            return scrollingCoordinatorProxy->timeline(timelineID);
    }
    return nullptr;
}

RefPtr<const RemoteAnimationStack> RemoteLayerTreeDrawingAreaProxy::animationStackForNodeWithIDForTesting(WebCore::PlatformLayerIdentifier layerID) const
{
    return m_remoteLayerTreeHost->animationStackForNodeWithIDForTesting(layerID);
}
#endif // ENABLE(THREADED_ANIMATIONS)

} // namespace WebKit
