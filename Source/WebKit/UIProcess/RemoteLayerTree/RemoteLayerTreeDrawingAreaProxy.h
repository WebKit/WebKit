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

#pragma once

#include "DrawingAreaProxy.h"
#include "ImageBufferSetIdentifier.h"
#include "RemoteLayerTreeFindOverlay.h"
#include "RemoteLayerTreeHost.h"
#include "TransactionID.h"
#include <WebCore/AnimationFrameRate.h>
#include <WebCore/FloatPoint.h>
#include <WebCore/IntPoint.h>
#include <WebCore/IntSize.h>
#include <WebCore/PageIdentifier.h>
#include <wtf/Deque.h>
#include <wtf/NativePromise.h>
#include <wtf/RefCounted.h>
#include <wtf/WeakHashMap.h>

namespace WebKit {

class RemoteLayerTreeTransaction;
class RemotePageDrawingAreaProxy;
class RemoteScrollingCoordinatorProxy;
class RemoteScrollingCoordinatorTransaction;
struct MainFrameData;
struct PageData;
struct RemoteLayerTreeCommitBundle;
class RemoteLayerTreeMirror;
enum class FindOverlayOwnerType : uint8_t;

#if ENABLE(THREADED_ANIMATIONS)
class RemoteAnimationStack;
class RemoteAnimationTimeline;
#endif

enum class PendingCommitMessage {
    NotifyPendingCommitLayerTree,
    NotifyFlushingLayerTree,
    CommitLayerTree,
};

enum class CommitDelayState {
    Pending,
    Delayed,
    IntentionallyDeferred,
};

struct PendingCommit {
    TransactionID transactionID;
    PendingCommitMessage pendingMessage;
    CommitDelayState delayState;
};

struct ProcessState {
    WTF_MAKE_NONCOPYABLE(ProcessState);
    ProcessState(WebProcessProxy&, std::optional<WebCore::PageIdentifier> = std::nullopt);
    ProcessState(WTF::HashTableDeletedValueType)
        : nextLayerTreeTransactionID(WTF::HashTableDeletedValue)
    {
    }
    ProcessState(TransactionID transactionID)
        : nextLayerTreeTransactionID(transactionID)
    {
    }
    ProcessState(ProcessState&&) = default;
    ProcessState& operator=(ProcessState&&) = default;

    bool canSendDisplayDidRefresh(RemoteLayerTreeDrawingAreaProxy&);

    std::optional<WebCore::PageIdentifier> webPageID;
    Vector<PendingCommit, 2> pendingCommits;
    TransactionID nextLayerTreeTransactionID;
    std::optional<TransactionID> committedLayerTreeTransactionID;
    uint32_t delayedCommits { 0 };
    bool hasPendingFullStateRequest { false };
};

struct MirrorLayerTree {
    const RetainPtr<CALayer> layer;
    const Ref<GenericPromise> invalidationPromise;
};
using MirrorLayerTreePromise = NativePromise<MirrorLayerTree, void, PromiseOption::Default | PromiseOption::WithoutCrossThreadCopy>;

} // namespace WebKit

namespace WTF {

template<> struct HashTraits<WebKit::ProcessState> : SimpleClassHashTraits<WebKit::ProcessState> {
    static constexpr bool emptyValueIsZero = HashTraits<WebKit::TransactionID>::emptyValueIsZero;
    static WebKit::ProcessState emptyValue() { return { HashTraits<WebKit::TransactionID>::emptyValue() }; }
    static bool isEmptyValue(const WebKit::ProcessState& value) { return HashTraits<WebKit::TransactionID>::isEmptyValue(value.nextLayerTreeTransactionID); }
};

} // namespace WTF

namespace WebKit {

class RemoteLayerTreeDrawingAreaProxy : public DrawingAreaProxy, public RefCounted<RemoteLayerTreeDrawingAreaProxy> {
    WTF_MAKE_TZONE_ALLOCATED(RemoteLayerTreeDrawingAreaProxy);
    WTF_MAKE_NONCOPYABLE(RemoteLayerTreeDrawingAreaProxy);
    WTF_OVERRIDE_DELETE_FOR_CHECKED_PTR(RemoteLayerTreeDrawingAreaProxy);
public:
    // For contents committed by a process other than the layer's owner, which the caller must have
    // checked may set them.
    void setLayerContentsFromAnotherProcess(WebCore::PlatformLayerIdentifier, RemoteLayerBackingStoreProperties&&);

    bool startDisplayOnlyImage(RemoteSnapshotIdentifier);
    bool completeDisplayOnlyImage(RemoteSnapshotIdentifier, ImageBufferBackendHandle&&);
    void releaseDisplayOnlyImage(RemoteSnapshotIdentifier);

    virtual ~RemoteLayerTreeDrawingAreaProxy();

    void ref() const final { RefCounted::ref(); }
    void deref() const final { RefCounted::deref(); }

    const RemoteLayerTreeHost& remoteLayerTreeHost() const LIFETIME_BOUND { return *m_remoteLayerTreeHost; }
    bool hasRemoteLayerTreeHost() const { return !!m_remoteLayerTreeHost; }
    std::unique_ptr<RemoteLayerTreeHost> detachRemoteLayerTreeHost();

#if ENABLE(GAZE_GLOW_FOR_INTERACTION_REGIONS)
    void updateDeferredInteractionRegions();
#endif

    virtual Ref<RemoteScrollingCoordinatorProxy> createScrollingCoordinatorProxy() const = 0;

    void acceleratedAnimationDidStart(WebCore::PlatformLayerIdentifier, const String& key, MonotonicTime startTime);
    void acceleratedAnimationDidEnd(WebCore::PlatformLayerIdentifier, const String& key);

    NODELETE TransactionID nextMainFrameLayerTreeTransactionID() const;
    NODELETE TransactionID lastCommittedMainFrameLayerTreeTransactionID() const;
    // The first main frame transaction whose DisplayDidRefresh hasn't been sent yet. The web process can only
    // start that rendering update after it has received every message sent before now.
    TransactionID nextUnrequestedMainFrameLayerTreeTransactionID() const { return m_webPageProxyProcessState.nextLayerTreeTransactionID; }

    virtual void didRefreshDisplay();
    virtual bool displayLinkWantsHighFrameRateForTesting() const { return false; };
#if ENABLE(THREADED_ANIMATIONS)
    bool schedulesUpdatesForMonotonicAnimationsForTesting() const;
#endif

    // True while this layer's transform is the page scale owned by the UI process (unified macOS zoom).
    // RemoteLayerTreePropertyApplier has to leave the committed transform alone in that case.
    virtual bool ownsTransformOfLayer(WebCore::PlatformLayerIdentifier) const { return false; }

    // Likewise for the position, which the scrolling thread writes scaled by the page scale while the web
    // process commits it unscaled. See RenderLayerCompositor::updateScrollLayerPosition().
    virtual bool ownsPositionOfLayer(WebCore::PlatformLayerIdentifier) const { return false; }

    bool hasDebugIndicator() const { return !!m_debugIndicatorLayerTreeHost; }

    Ref<MirrorLayerTreePromise> enableMirrorLayerTree();
    void disableMirrorLayerTree();
    bool hasMirrorLayerTree() const { return !!m_mirror; }
    bool isMirrorLayer(CALayer *) const;
    void mirrorLayerWasParented();

    virtual void didUpdateLayerTreeWithMainFrameData(const MainFrameData&) { }
    void layerTreeDidChangeOutsideCommit();

    void viewIsBecomingVisible() override;
    void viewIsBecomingInvisible() override;
    virtual void forEachFindOverlay(NOESCAPE const Function<void(RemoteLayerTreeFindOverlay&)>&);
    virtual bool attachFindOverlayContainerLayer(FindOverlayOwnerType, CALayer * /* containerLayer */, CALayer * /* rootContentsLayer */, CALayer * /* documentOverlayRootLayer */) { return false; }
    virtual void detachFindOverlayContainerLayer(FindOverlayOwnerType, CALayer *containerLayer);
    virtual RetainPtr<CALayer> findOverlayTextIndicatorSuperlayer(FindOverlayOwnerType, CALayer *containerLayer) { return containerLayer; }
    virtual std::optional<WebCore::FloatRect> findOverlayVisibleRect(CALayer * /* containerLayer */) const { return std::nullopt; }
    virtual std::optional<double> findOverlayPageScale(CALayer * /* containerLayer */) const { return std::nullopt; }
    virtual bool isChangingPageScale() const { return false; }

    void findOverlayStatisticsForTesting(CompletionHandler<void(RemoteLayerTreeFindOverlay::Statistics&&)>&&);
    Vector<WebCore::FloatRect> findOverlayHoleRectsForTesting() const;
    std::optional<WebCore::FloatRect> findOverlayTextIndicatorRectForTesting() const;
    void setFindOverlayHoldsTilePaintsForTesting(bool);

    RetainPtr<CALayer> layerWithIDForTesting(WebCore::PlatformLayerIdentifier) const;

    void viewWillStartLiveResize() final;
    void viewWillEndLiveResize() final;

#if ENABLE(THREADED_ANIMATIONS)
    void animationsWereAddedToNode(RemoteLayerTreeNode&);
    void animationsWereRemovedFromNode(RemoteLayerTreeNode&);
    void updateTimelinesRegistration(WebCore::ProcessIdentifier, const WebCore::AcceleratedTimelinesUpdate&, MonotonicTime);
    RefPtr<const RemoteAnimationTimeline> timeline(const TimelineID&) const;
    RefPtr<const RemoteAnimationStack> animationStackForNodeWithIDForTesting(WebCore::PlatformLayerIdentifier) const;
#endif

    // For testing.
    unsigned countOfTransactionsWithNonEmptyLayerChanges() const { return m_countOfTransactionsWithNonEmptyLayerChanges; }

#if ENABLE(TOUCH_EVENT_REGIONS)
    WebCore::TrackingType eventTrackingTypeForPoint(WebCore::EventTrackingRegions::EventType, WebCore::IntPoint);
#endif

    void drawSlowFrameIndicator(WebCore::GraphicsContext&);

    bool allowMultipleCommitLayerTreePending();

protected:
    RemoteLayerTreeDrawingAreaProxy(WebPageProxy&, WebProcessProxy&, FindOverlayOwnerType);

    void updateDebugIndicatorPosition();

    bool shouldCoalesceVisualEditorStateUpdates() const override { return true; }

    ProcessState& processStateForConnection(IPC::Connection&) LIFETIME_BOUND;
    ProcessState* processStateForConnectionIfExists(IPC::Connection&) LIFETIME_BOUND;
    NODELETE const ProcessState& processStateForIdentifier(WebCore::ProcessIdentifier) const LIFETIME_BOUND;
    IPC::Connection* connectionForIdentifier(WebCore::ProcessIdentifier);
    void forEachProcessState(NOESCAPE const Function<void(ProcessState&, WebProcessProxy&)>&);

    bool isWaitingForDidUpdateGeometry() const { return m_isWaitingForDidUpdateGeometry; }
    WebCore::IntSize lastSentSize() const { return m_lastSentSize; }
    bool mainFrameUsesUIProcessFindOverlay(const MainFrameData&) const;

    std::unique_ptr<RemoteLayerTreeHost> m_remoteLayerTreeHost;
    bool m_needsDisplayRefreshCallbacksForDrawing { false };
    const UniqueRef<RemoteLayerTreeFindOverlay> m_findOverlay;
private:

    void remotePageProcessDidTerminate(WebCore::ProcessIdentifier) final;
    void sizeDidChange() final;
    bool isWaitingForSizeUpdate() const final { return m_isWaitingForDidUpdateGeometry; }
    void deviceScaleFactorDidChange(CompletionHandler<void()>&&) final;
    void minimumSizeForAutoLayoutDidChange() final;
    void sizeToContentAutoSizeMaximumSizeDidChange() final;
    void didUpdateGeometry();
    std::span<IPC::ReceiverName> messageReceiverNames() const final;

    virtual void scheduleDisplayRefreshCallbacks() { }
    virtual void pauseDisplayRefreshCallbacks() { }

    virtual void dispatchSetObscuredContentInsets() { }

    virtual void viewSizeDidChange() { }

    float indicatorScale(WebCore::IntSize contentsSize) const;
    void updateDebugIndicator() final;
    void updateDebugIndicator(WebCore::IntSize contentsSize, bool rootLayerChanged, float scale, const WebCore::IntPoint& scrollPosition);

    void didReceiveMirrorFullState(IPC::Connection&, WebPageProxy&, const RemoteLayerTreeFullState&, bool hasMainFrame);
    void completeMirrorAttachIfReady();
    void updateMirrorGeometry();

    void initializeDebugIndicator();

    void initializeSlowFrameIndicator();
    void updateSlowFrameIndicator();

    void waitForDidUpdateActivityState(ActivityStateChangeID) final;
    void hideContentUntilPendingUpdate() final;
    void hideContentUntilAnyUpdate() final;
    void didHideContentUntilUpdate();
    bool hasVisibleContent() const final;

    WebCore::FloatPoint indicatorLocation() const;

    void addRemotePageDrawingAreaProxy(RemotePageDrawingAreaProxy&) final;
    void removeRemotePageDrawingAreaProxy(RemotePageDrawingAreaProxy&) final;

    // IPC::MessageReceiver
    void didReceiveMessage(IPC::Connection&, IPC::Decoder&) final;

    // Message handlers
    // FIXME(site-isolation): We really want a Connection parameter to all of these (including
    // on the DrawingAreaProxy base class), and make sure we filter them
    // appropriately. Can we enforce that?

    // FIXME(site-isolation): We currently allow this from any subframe process and it overwrites
    // the main frame's request. We should either ignore subframe requests, or
    // properly track all the requested and filter displayDidRefresh callback rates
    // per-frame.
    virtual void setPreferredFramesPerSecond(IPC::Connection&, WebCore::FramesPerSecond) { }

    void notifyPendingCommitLayerTree(IPC::Connection&, std::optional<TransactionID>, WebCore::PageIdentifier);
    void notifyFlushingLayerTree(IPC::Connection&, TransactionID, WebCore::PageIdentifier);
    bool isFromPreviousWebPage(const ProcessState&, WebCore::PageIdentifier, ASCIILiteral messageName) const;
    void commitLayerTree(IPC::Connection&, const RemoteLayerTreeCommitBundle&, RemoteLayerTreeFullState&&, HashMap<ImageBufferSetIdentifier, std::unique_ptr<BufferSetBackendHandle>>&&);
    void commitLayerTreeTransaction(IPC::Connection&, const RemoteLayerTreeTransaction&, const RemoteScrollingCoordinatorTransaction&, const std::optional<MainFrameData>&, const PageData&, const TransactionID&);
    void didCommitLayerTreeForFindOverlay(IPC::Connection&, const RemoteLayerTreeTransaction&, const RemoteScrollingCoordinatorTransaction&);
    virtual void didCommitLayerTree(IPC::Connection&, const RemoteLayerTreeTransaction&, const RemoteScrollingCoordinatorTransaction&, const std::optional<MainFrameData>&, const TransactionID&) { }

    void asyncSetLayerContents(IPC::Connection&, WebCore::PlatformLayerIdentifier, RemoteLayerBackingStoreProperties&&);

    void sendUpdateGeometry();

    bool m_isWaitingForDidUpdateGeometry { false };

    void didRefreshDisplay(IPC::Connection*);
    IPC::Error didRefreshDisplay(ProcessState&, IPC::Connection&);
    bool maybePauseDisplayRefreshCallbacks();

    ProcessState m_webPageProxyProcessState;
    HashMap<WebCore::ProcessIdentifier, ProcessState> m_remotePageProcessState;

    WebCore::IntSize m_lastSentSize;
    WebCore::IntSize m_lastSentMinimumSizeForAutoLayout;
    WebCore::IntSize m_lastSentSizeToContentAutoSizeMaximumSize;

    const std::unique_ptr<RemoteLayerTreeHost> m_debugIndicatorLayerTreeHost;
    std::unique_ptr<RemoteLayerTreeMirror> m_mirror;
    std::optional<MirrorLayerTreePromise::AutoRejectProducer> m_mirrorAttachProducer;
    std::optional<GenericPromise::Producer> m_mirrorInvalidationProducer;
    const RetainPtr<CALayer> m_tileMapHostLayer;
    const RetainPtr<CALayer> m_exposedRectIndicatorLayer;

    const RetainPtr<CALayer> m_slowFrameIndicatorLayer;
    Deque<Seconds> m_frameDurations;

    Markable<IPC::AsyncReplyID> m_replyForUnhidingContent;
    bool m_hasDetachedRootLayer { false };

    ActivityStateChangeID m_activityStateChangeID { ActivityStateChangeAsynchronous };

    unsigned m_countOfTransactionsWithNonEmptyLayerChanges { 0 };
};

TextStream& operator<<(TextStream&, const CommitDelayState&);
TextStream& operator<<(TextStream&, const PendingCommitMessage&);
TextStream& operator<<(TextStream&, const PendingCommit&);

} // namespace WebKit

SPECIALIZE_TYPE_TRAITS_DRAWING_AREA_PROXY(RemoteLayerTreeDrawingAreaProxy, DrawingAreaType::RemoteLayerTree)
