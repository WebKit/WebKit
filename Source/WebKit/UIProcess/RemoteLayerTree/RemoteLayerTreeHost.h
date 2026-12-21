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

#include "ImageBufferBackendHandle.h"
#include "PlaybackSessionContextIdentifier.h"
#include "RemoteLayerTreeNode.h"
#include "RemoteLayerTreeTransaction.h"
#include "RemoteSnapshotIdentifier.h"
#include <WebCore/PlatformCALayer.h>
#include <WebCore/ProcessIdentifier.h>
#include <wtf/HashMap.h>
#include <wtf/RetainPtr.h>
#include <wtf/TZoneMalloc.h>

#if PLATFORM(IOS_FAMILY) && ENABLE(MODEL_CONTEXT)
#include <WebCore/NodeIdentifier.h>
#endif

OBJC_CLASS CAAnimation;
OBJC_CLASS WKAnimationDelegate;
#if ENABLE(GAZE_GLOW_FOR_INTERACTION_REGIONS)
OBJC_CLASS UIScrollView;
#endif

namespace IPC {
class Connection;
}

namespace WebKit {

class RemoteLayerTreeDrawingAreaProxy;
class WebPageProxy;
struct MainFrameData;

#if ENABLE(THREADED_ANIMATIONS)
class RemoteAnimationStack;
class RemoteAnimationTimeline;
#endif

class RemoteLayerTreeHost {
    WTF_MAKE_TZONE_ALLOCATED(RemoteLayerTreeHost);
public:
    // Secondary hosts build another tree from the same transactions, without page-wide side effects.
    enum class Role : uint8_t { Primary, DebugIndicator, Mirror };

    RemoteLayerTreeHost(RemoteLayerTreeDrawingAreaProxy&, Role);
    ~RemoteLayerTreeHost();

    Role role() const { return m_role; }
    bool isPrimary() const { return m_role == Role::Primary; }

    RemoteLayerTreeNode* nodeForID(std::optional<WebCore::PlatformLayerIdentifier>) const;
    RefPtr<RemoteLayerTreeNode> rootNode() const { return m_rootNode.get(); }
    const HashMap<WebCore::PlatformLayerIdentifier, Ref<RemoteLayerTreeNode>>& nodes() const LIFETIME_BOUND { return m_nodes; }

    RetainPtr<CALayer> layerForID(std::optional<WebCore::PlatformLayerIdentifier>) const;
    RetainPtr<CALayer> rootLayer() const;

    NODELETE RemoteLayerTreeDrawingAreaProxy& drawingArea() const;

    // Returns true if the root layer changed.
    bool updateLayerTree(const IPC::Connection&, const RemoteLayerTreeTransaction&, const std::optional<MainFrameData>&, float indicatorScaleFactor  = 1);
    void asyncSetLayerContents(WebCore::PlatformLayerIdentifier, RemoteLayerBackingStoreProperties&&);

    // Held here rather than handed back to the process that asked for it, which must not see the
    // pixels. That process names it when it wants one of its layers to display it.
    bool startDisplayOnlyImage(RemoteSnapshotIdentifier);
    // Only completes an image still started, so that one released, or dropped along with its process,
    // stays dropped.
    bool completeDisplayOnlyImage(RemoteSnapshotIdentifier, ImageBufferBackendHandle&&);
    void releaseDisplayOnlyImage(RemoteSnapshotIdentifier);
    void removeDisplayOnlyImagesForProcess(WebCore::ProcessIdentifier);

    typedef HashMap<WebCore::PlatformLayerIdentifier, RetainPtr<WKAnimationDelegate>> LayerAnimationDelegateMap;
    LayerAnimationDelegateMap& animationDelegates() LIFETIME_BOUND { return m_animationDelegates; }

    void animationDidStart(std::optional<WebCore::PlatformLayerIdentifier>, CAAnimation *, MonotonicTime startTime);
    void animationDidEnd(std::optional<WebCore::PlatformLayerIdentifier>, CAAnimation *);

#if ENABLE(THREADED_ANIMATIONS)
    void animationsWereAddedToNode(RemoteLayerTreeNode&);
    void animationsWereRemovedFromNode(RemoteLayerTreeNode&);
    RefPtr<const RemoteAnimationTimeline> timeline(const TimelineID&) const;
    RefPtr<const RemoteAnimationStack> animationStackForNodeWithIDForTesting(WebCore::PlatformLayerIdentifier) const;
#endif

    NODELETE void detachFromDrawingArea();
    void clearLayers();

    // Detach the root layer; it will be reattached upon the next incoming commit.
    void detachRootLayer();

    RetainPtr<CALayer> layerWithIDForTesting(WebCore::PlatformLayerIdentifier) const;

    NODELETE bool replayDynamicContentScalingDisplayListsIntoBackingStore() const;
    bool threadedAnimationsEnabled() const;

    bool cssUnprefixedBackdropFilterEnabled() const;

    void remotePageProcessDidTerminate(WebCore::ProcessIdentifier);
    void removeLayersFromProcess(WebCore::ProcessIdentifier);

#if ENABLE(GAZE_GLOW_FOR_INTERACTION_REGIONS)
    void updateOrDeferInteractionRegions(RemoteLayerTreeNode&);
    void updateDeferredInteractionRegions();

    RetainPtr<CALayer> takeInteractionRegionGlowLayer();
    void reclaimInteractionRegionGlowLayer(RetainPtr<CALayer>&&);
#endif

private:

    void createLayer(const IPC::Connection&, const RemoteLayerTreeTransaction::LayerCreationProperties&);
    RefPtr<RemoteLayerTreeNode> makeNode(const IPC::Connection&, const RemoteLayerTreeTransaction::LayerCreationProperties&);
#if ENABLE(MODEL_CONTEXT) && !PLATFORM(VISION)
    void setUpModelPresentation(Ref<WebCore::ModelContext>, RemoteLayerTreeNode&);
#endif

    bool updateBannerLayers(const std::optional<MainFrameData>&);

    void applyDisplayOnlyImage(RemoteLayerTreeNode&, WebCore::ProcessIdentifier sender, Markable<RemoteSnapshotIdentifier>);
    void layerWillBeRemoved(WebCore::ProcessIdentifier, WebCore::PlatformLayerIdentifier);
    void updatePortalLayerSource(WebCore::PlatformLayerIdentifier portalLayerID, std::optional<WebCore::PlatformLayerIdentifier> sourceLayerID);

#if ENABLE(GAZE_GLOW_FOR_INTERACTION_REGIONS)
    void updateScrollViewsHidingInteractionRegions();
    bool shouldDeferInteractionRegionUpdate(const RemoteLayerTreeNode&) const;
#endif

    WeakPtr<RemoteLayerTreeDrawingAreaProxy> m_drawingArea;
    ThreadSafeWeakPtr<RemoteLayerTreeNode> m_rootNode;
    HashMap<WebCore::PlatformLayerIdentifier, Ref<RemoteLayerTreeNode>> m_nodes;
    HashMap<WebCore::LayerHostingContextIdentifier, WebCore::PlatformLayerIdentifier> m_hostingLayers;
    HashMap<WebCore::LayerHostingContextIdentifier, WebCore::PlatformLayerIdentifier> m_hostedLayers;
    HashMap<WebCore::ProcessIdentifier, HashSet<WebCore::PlatformLayerIdentifier>> m_hostedLayersInProcess;
    HashMap<WebCore::PlatformLayerIdentifier, RetainPtr<WKAnimationDelegate>> m_animationDelegates;
    HashMap<RemoteSnapshotIdentifier, RetainPtr<id>> m_displayOnlyImages;
#if HAVE(AVKIT)
    HashMap<WebCore::PlatformLayerIdentifier, PlaybackSessionContextIdentifier> m_videoLayers;
#endif
#if ENABLE(MODEL_CONTEXT)
    HashSet<WebCore::PlatformLayerIdentifier> m_modelLayers;
#endif
#if ENABLE(GAZE_GLOW_FOR_INTERACTION_REGIONS)
    HashSet<WebCore::PlatformLayerIdentifier> m_layersWithDeferredInteractionRegionUpdates;
    Vector<RetainPtr<UIScrollView>> m_scrollViewsHidingInteractionRegions;
    Vector<RetainPtr<CALayer>> m_interactionRegionGlowLayerPool;
    bool m_mainScrollViewHidesInteractionRegions { false };
#endif
    const Role m_role;
};

} // namespace WebKit
