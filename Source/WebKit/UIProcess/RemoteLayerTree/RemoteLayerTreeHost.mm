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
#import "RemoteLayerTreeHost.h"

#import "AuxiliaryProcessProxy.h"
#import "LayerProperties.h"
#import "Logging.h"
#import "RemoteLayerBackingStorePropertiesUIProcess.h"
#import "RemoteLayerTreeCommitBundle.h"
#import "RemoteLayerTreeDrawingAreaProxy.h"
#import "RemoteLayerTreePropertyApplier.h"
#import "RemoteLayerTreeTransaction.h"
#import "VideoPresentationManagerProxy.h"
#import "WKAnimationDelegate.h"
#import "WebPageProxy.h"
#import "WebProcessProxy.h"
#import "WindowKind.h"
#import <QuartzCore/QuartzCore.h>
#import <WebCore/ColorSpace.h>
#import <WebCore/GraphicsContextCG.h>
#import <WebCore/IOSurface.h>
#import <WebCore/PlatformCALayerCocoa.h>
#import <WebCore/PlatformLayer.h>
#import <WebCore/ShareableBitmap.h>
#import <WebCore/WebCoreCALayerExtras.h>
#import <pal/spi/cocoa/QuartzCoreSPI.h>
#import <wtf/Borrow.h>
#import <wtf/TZoneMallocInlines.h>
#import <wtf/cocoa/TypeCastsCocoa.h>

#if HAVE(MATERIAL_HOSTING)
#import "WKMaterialHostingSupport.h"
#endif

#if ENABLE(MODEL_CONTEXT)
#import "PortalPresentationManagerProxy.h"
#endif

#if PLATFORM(IOS_FAMILY)
#import <UIKit/UIView.h>
#if ENABLE(GAZE_GLOW_FOR_INTERACTION_REGIONS)
#import "RemoteLayerTreeInteractionRegionLayers.h"
#import "RemoteScrollingCoordinatorProxyIOS.h"
#import "UIKitUtilities.h"
#import "WKWebView.h"
#endif
#endif

#import <pal/cocoa/CoreMaterialSoftLink.h>
#import <pal/cocoa/QuartzCoreSoftLink.h>

namespace WebKit {
using namespace WebCore;

#define REMOTE_LAYER_TREE_HOST_RELEASE_LOG(...) RELEASE_LOG(ViewState, __VA_ARGS__)

WTF_MAKE_TZONE_ALLOCATED_IMPL(RemoteLayerTreeHost);

RemoteLayerTreeHost::RemoteLayerTreeHost(RemoteLayerTreeDrawingAreaProxy& drawingArea, Role role)
    : m_drawingArea(drawingArea)
    , m_role(role)
{
#if PLATFORM(IOS_FAMILY)
    ASSERT(role != Role::Mirror);
#endif
}

RemoteLayerTreeHost::~RemoteLayerTreeHost()
{
    for (auto& delegate : borrow(m_animationDelegates).values())
        [delegate.get() invalidate];

    clearLayers();
}

RemoteLayerTreeDrawingAreaProxy& RemoteLayerTreeHost::drawingArea() const
{
    return *m_drawingArea;
}

bool RemoteLayerTreeHost::replayDynamicContentScalingDisplayListsIntoBackingStore() const
{
#if ENABLE(RE_DYNAMIC_CONTENT_SCALING)
    RefPtr page = m_drawingArea->page();
    return page && protect(page->preferences())->replayCGDisplayListsIntoBackingStore();
#else
    return false;
#endif
}

bool RemoteLayerTreeHost::threadedAnimationsEnabled() const
{
    if (RefPtr page = drawingArea().page()) {
        Ref preferences = page->preferences();
        return preferences->threadedScrollDrivenAnimationsEnabled() || preferences->threadedTimeBasedAnimationsEnabled();
    }
    return false;
}

bool RemoteLayerTreeHost::cssUnprefixedBackdropFilterEnabled() const
{
    RefPtr page = drawingArea().page();
    return page && protect(page->preferences())->cssUnprefixedBackdropFilterEnabled();
}

#if ENABLE(GAZE_GLOW_FOR_INTERACTION_REGIONS)
void RemoteLayerTreeHost::updateScrollViewsHidingInteractionRegions()
{
    m_mainScrollViewHidesInteractionRegions = false;
    m_scrollViewsHidingInteractionRegions.clear();

    RefPtr page = drawingArea().page();
    if (!isPrimary() || !page)
        return;

    RetainPtr mainScrollView = [page->cocoaView() scrollView];
    if ([mainScrollView _wk_isHidingInteractionRegions]) {
        m_mainScrollViewHidesInteractionRegions = true;
        return;
    }

    if (RefPtr scrollingCoordinator = dynamicDowncast<RemoteScrollingCoordinatorProxyIOS>(page->scrollingCoordinatorProxy()))
        m_scrollViewsHidingInteractionRegions = scrollingCoordinator->scrollViewsHidingInteractionRegions();
}

bool RemoteLayerTreeHost::shouldDeferInteractionRegionUpdate(const RemoteLayerTreeNode& node) const
{
    if (m_mainScrollViewHidesInteractionRegions)
        return true;

    RetainPtr view = node.uiView();
    return std::ranges::any_of(m_scrollViewsHidingInteractionRegions, [&](auto& scrollView) {
        return view.get() == scrollView.get() || [scrollView _wk_isAncestorOf:view.get()];
    });
}

void RemoteLayerTreeHost::updateOrDeferInteractionRegions(RemoteLayerTreeNode& node)
{
    if (shouldDeferInteractionRegionUpdate(node)) {
        m_layersWithDeferredInteractionRegionUpdates.add(node.layerID());
        return;
    }

    updateLayersForInteractionRegions(node, this);
}

void RemoteLayerTreeHost::updateDeferredInteractionRegions()
{
    for (auto layerID : std::exchange(m_layersWithDeferredInteractionRegionUpdates, { })) {
        if (RefPtr node = nodeForID(layerID))
            updateLayersForInteractionRegions(*node, this);
    }
}

static constexpr size_t interactionRegionGlowLayerPoolCapacity = 128;

RetainPtr<CALayer> RemoteLayerTreeHost::takeInteractionRegionGlowLayer()
{
    if (m_interactionRegionGlowLayerPool.isEmpty())
        return nil;
    return m_interactionRegionGlowLayerPool.takeLast();
}

void RemoteLayerTreeHost::reclaimInteractionRegionGlowLayer(RetainPtr<CALayer>&& layer)
{
    if (m_interactionRegionGlowLayerPool.size() < interactionRegionGlowLayerPoolCapacity)
        m_interactionRegionGlowLayerPool.append(WTF::move(layer));
}
#endif

#if PLATFORM(MAC)
bool RemoteLayerTreeHost::updateBannerLayers(const std::optional<MainFrameData>& mainFrameData)
{
    if (!mainFrameData)
        return false;

    RetainPtr scrolledContentsLayer = layerForID(mainFrameData->scrolledContentsLayerID);
    if (!scrolledContentsLayer)
        return false;

    auto updateBannerLayer = [](CALayer *bannerLayer, CALayer *scrolledContentsLayer) -> bool {
        if (!bannerLayer)
            return false;

        if ([bannerLayer superlayer] == scrolledContentsLayer)
            return false;

        [scrolledContentsLayer addSublayer:bannerLayer];
        return true;
    };

    RefPtr page = drawingArea().page();
    if (!page)
        return false;

    bool headerBannerLayerChanged = updateBannerLayer(protect(page->headerBannerLayer()).get(), scrolledContentsLayer.get());
    bool footerBannerLayerChanged = updateBannerLayer(protect(page->footerBannerLayer()).get(), scrolledContentsLayer.get());
    return headerBannerLayerChanged || footerBannerLayerChanged;
}
#endif

bool RemoteLayerTreeHost::updateLayerTree(const IPC::Connection& connection, const RemoteLayerTreeTransaction& transaction, const std::optional<MainFrameData>& mainFrameData, float indicatorScaleFactor)
{
    if (!m_drawingArea)
        return false;

    RefPtr sender = AuxiliaryProcessProxy::fromConnection(connection);
    if (!sender) {
        ASSERT_NOT_REACHED();
        return false;
    }
    auto processIdentifier = sender->coreProcessIdentifier();

    for (const auto& createdLayer : transaction.createdLayers())
        createLayer(connection, createdLayer);

    bool rootLayerChanged = false;
    RefPtr rootNode = nodeForID(transaction.rootLayerID());
    
    if (!rootNode)
        REMOTE_LAYER_TREE_HOST_RELEASE_LOG("%p RemoteLayerTreeHost::updateLayerTree - failed to find root layer with ID %llu", this, transaction.rootLayerID() ? transaction.rootLayerID()->object().toUInt64() : 0);

    if (m_rootNode.get() != rootNode && mainFrameData) {
        m_rootNode = rootNode;
        rootLayerChanged = true;
    }

    struct LayerAndClone {
        PlatformLayerIdentifier layerID;
        PlatformLayerIdentifier cloneLayerID;
    };
    Vector<LayerAndClone> clonesToUpdate;

    struct PortalAndSource {
        PlatformLayerIdentifier portalLayerID;
        Markable<PlatformLayerIdentifier> sourceLayerID;
    };
    Vector<PortalAndSource> portalsToUpdate;

    for (auto& [layerID, properties] : transaction.changedLayerProperties()) {
        RefPtr node = nodeForID(layerID);
        ASSERT(node);

        if (!node) {
            // We have evidence that this can still happen, but don't know how (see r241899 for one already-fixed cause).
            REMOTE_LAYER_TREE_HOST_RELEASE_LOG("%p RemoteLayerTreeHost::updateLayerTree - failed to find layer with ID %llu", this, layerID.object().toUInt64());
            continue;
        }

        RemoteLayerTreePropertyApplier::applyHierarchyUpdates(*node, properties.get(), m_nodes);
    }

    if (auto contextHostedID = transaction.remoteContextHostedIdentifier(); contextHostedID && rootNode) {
        // The hosting context identifier is reused across a cross-process navigation, so the
        // outgoing process's root layer is still parented here. Detach it before hosting the
        // incoming one, or it stays visible until that process exits.
        if (auto previousLayerID = m_hostedLayers.getOptional(*contextHostedID); previousLayerID && *previousLayerID != rootNode->layerID()) {
            if (RefPtr previousNode = nodeForID(*previousLayerID))
                previousNode->removeFromHostingNode();
        }
        m_hostedLayers.set(*contextHostedID, rootNode->layerID());
        m_hostedLayersInProcess.ensure(processIdentifier, [] {
            return HashSet<WebCore::PlatformLayerIdentifier>();
        }).iterator->value.add(rootNode->layerID());
        rootNode->setRemoteContextHostedIdentifier(*contextHostedID);
        if (RefPtr remoteRootNode = nodeForID(m_hostingLayers.getOptional(*contextHostedID)))
            rootNode->addToHostingNode(*remoteRootNode);
    }

#if ENABLE(THREADED_ANIMATIONS)
    // FIXME: with site isolation, a single process can send multiple transactions.
    // https://bugs.webkit.org/show_bug.cgi?id=301261
    if (isPrimary() && threadedAnimationsEnabled() && !transaction.timelinesUpdate().isEmpty())
        protect(*m_drawingArea)->updateTimelinesRegistration(processIdentifier, transaction.timelinesUpdate(), MonotonicTime::now());
#endif

#if ENABLE(GAZE_GLOW_FOR_INTERACTION_REGIONS)
    updateScrollViewsHidingInteractionRegions();
#endif

    for (auto& changedLayer : transaction.changedLayerProperties()) {
        auto layerID = changedLayer.key;
        const auto& properties = changedLayer.value.get();

        RefPtr node = nodeForID(layerID);
        ASSERT(node);

        if (!node) {
            // We have evidence that this can still happen, but don't know how (see r241899 for one already-fixed cause).
            REMOTE_LAYER_TREE_HOST_RELEASE_LOG("%p RemoteLayerTreeHost::updateLayerTree - failed to find layer with ID %llu", this, layerID.object().toUInt64());
            continue;
        }

        if (properties.changedProperties.contains(LayerChange::ClonedContentsChanged) && properties.clonedLayerID)
            clonesToUpdate.append({ layerID, *properties.clonedLayerID });

        RemoteLayerTreePropertyApplier::applyProperties(*node, this, properties, m_nodes);

#if PLATFORM(IOS_FAMILY) && ENABLE(MODEL_PROCESS) && ENABLE(CONNECTED_VOLUMETRIC_SCENE) && ENABLE(SPATIAL_PORTAL) && ENABLE(GAZE_GLOW_FOR_INTERACTION_REGIONS)
        if (properties.changedProperties.contains(LayerChange::PortalInteractionLayersChanged) && properties.portalInteractionLayers) {
            auto& portalInteractionLayers = *properties.portalInteractionLayers;
            auto* volumetricSceneNodeID = std::get_if<WebCore::NodeIdentifier>(&portalInteractionLayers.host);
            RefPtr page = volumetricSceneNodeID ? drawingArea().page() : nullptr;
            if (page && page->legacyMainFrameProcess().coreProcessIdentifier() == processIdentifier) {
                if (RefPtr portalPresentationManager = page->portalPresentationManagerProxy())
                    portalPresentationManager->updateVolumetricSceneInteractionLayers(*volumetricSceneNodeID, portalInteractionLayers.layers);
            }
        }
#endif

        if (properties.changedProperties.contains(LayerChange::PortalLayerSourceChanged))
            portalsToUpdate.append({ layerID, properties.portalSourceLayerID });

        if (properties.changedProperties.contains(LayerChange::DisplayOnlyImageChanged))
            applyDisplayOnlyImage(*node, processIdentifier, properties.displayOnlyImage);

        if (m_role == Role::DebugIndicator) {
            RetainPtr layer = node->layer();
            if (properties.changedProperties.contains(LayerChange::BorderWidthChanged))
                layer.get().borderWidth = properties.borderWidth / indicatorScaleFactor;
            layer.get().masksToBounds = false;
        }
    }
    
    for (const auto& layerAndClone : borrow(clonesToUpdate))
        [layerForID(layerAndClone.layerID) setContents:[layerForID(layerAndClone.cloneLayerID) contents]];

    // Sources are resolved after all layers in the transaction exist.
    for (const auto& portalAndSource : borrow(portalsToUpdate))
        updatePortalLayerSource(portalAndSource.portalLayerID, portalAndSource.sourceLayerID);

    for (auto& destroyedLayer : transaction.destroyedLayers())
        layerWillBeRemoved(processIdentifier, destroyedLayer);

    // Drop the contents of any layers which were unparented; the Web process will re-send
    // the backing store in the commit that reparents them.
    for (auto& newlyUnreachableLayerID : transaction.layerIDsWithNewlyUnreachableBackingStore()) {
        RefPtr node = nodeForID(newlyUnreachableLayerID);
        ASSERT(node);
        if (node) {
            protect(node->layer()).get().contents = nullptr;
            node->setAsyncContentsIdentifier(std::nullopt);
        }
    }

#if ENABLE(GAZE_GLOW_FOR_INTERACTION_REGIONS)
    if (!m_mainScrollViewHidesInteractionRegions && m_scrollViewsHidingInteractionRegions.isEmpty())
        updateDeferredInteractionRegions();
    m_mainScrollViewHidesInteractionRegions = false;
    m_scrollViewsHidingInteractionRegions.clear();
#endif

#if PLATFORM(MAC)
    if (isPrimary() && updateBannerLayers(mainFrameData))
        rootLayerChanged = true;
#endif

    if (mainFrameData && isPrimary())
        protect(*m_drawingArea)->didUpdateLayerTreeWithMainFrameData(*mainFrameData);

    return rootLayerChanged;
}

void RemoteLayerTreeHost::updatePortalLayerSource(PlatformLayerIdentifier portalLayerID, std::optional<PlatformLayerIdentifier> sourceLayerID)
{
    RetainPtr portalLayer = dynamic_objc_cast<CAPortalLayer>(layerForID(portalLayerID).get());
    if (!portalLayer) {
        RELEASE_LOG_FAULT(RemoteLayerTree, "RemoteLayerTreeHost::updatePortalLayerSource - layer %llu is not a portal", portalLayerID.object().toUInt64());
        return;
    }

    // A portal may only draw a layer of the web process that owns it.
    if (sourceLayerID && sourceLayerID->processIdentifier() != portalLayerID.processIdentifier()) {
        RELEASE_LOG_FAULT(RemoteLayerTree, "RemoteLayerTreeHost::updatePortalLayerSource - portal %llu has a source from another process", portalLayerID.object().toUInt64());
        [portalLayer setSourceLayer:nil];
        return;
    }

    [portalLayer setSourceLayer:sourceLayerID ? layerForID(sourceLayerID).get() : nil];
}

void RemoteLayerTreeHost::asyncSetLayerContents(PlatformLayerIdentifier layerID, WebKit::RemoteLayerBackingStoreProperties&& properties)
{
    RefPtr node = nodeForID(layerID);
    if (!node)
        return;

    node->applyBackingStore(this, properties);
}

bool RemoteLayerTreeHost::startDisplayOnlyImage(RemoteSnapshotIdentifier image)
{
    return m_displayOnlyImages.add(image, nullptr).isNewEntry;
}

bool RemoteLayerTreeHost::completeDisplayOnlyImage(RemoteSnapshotIdentifier image, ImageBufferBackendHandle&& handle)
{
    Borrow displayOnlyImages { m_displayOnlyImages };
    auto iterator = displayOnlyImages->find(image);
    if (iterator == displayOnlyImages->end())
        return false;
    auto contents = layerContentsBufferFromBackendHandle(WTF::move(handle), true);
    if (!contents.buffer)
        return false;
    iterator->value = WTF::move(contents.buffer);
    return true;
}

void RemoteLayerTreeHost::releaseDisplayOnlyImage(RemoteSnapshotIdentifier image)
{
    m_displayOnlyImages.remove(image);
}

void RemoteLayerTreeHost::removeDisplayOnlyImagesForProcess(WebCore::ProcessIdentifier processIdentifier)
{
    // Only the minting process can release or display one, so nothing else would drop them.
    m_displayOnlyImages.removeIf([&](auto& entry) {
        return entry.key.processIdentifier() == processIdentifier;
    });
}

void RemoteLayerTreeHost::applyDisplayOnlyImage(RemoteLayerTreeNode& node, WebCore::ProcessIdentifier sender, Markable<RemoteSnapshotIdentifier> image)
{
    // Only the process that minted an image may display it, and only on its own layers. Both
    // identifiers are chosen by the sender, so both are checked against it.
    RetainPtr<id> contents;
    if (image && image->processIdentifier() == sender && node.layerID().processIdentifier() == sender)
        contents = m_displayOnlyImages.get(*image);

    RetainPtr layer = node.layer();
    if (contents)
        [layer setContents:contents.get()];
    else
        [layer _web_clearContents];
}

RemoteLayerTreeNode* RemoteLayerTreeHost::nodeForID(std::optional<PlatformLayerIdentifier> layerID) const
{
    if (!layerID)
        return nullptr;

    return m_nodes.get(*layerID);
}

void RemoteLayerTreeHost::layerWillBeRemoved(WebCore::ProcessIdentifier processIdentifier, WebCore::PlatformLayerIdentifier layerID)
{
    if (RetainPtr animationDelegate = m_animationDelegates.take(layerID))
        [animationDelegate invalidate];

    if (auto node = m_nodes.take(layerID)) {
#if ENABLE(THREADED_ANIMATIONS)
        animationsWereRemovedFromNode(*node);
#endif
        // A hosting context identifier outlives the layers on both of its sides, so its entry may
        // already have been reassigned to a layer that is still in use. Only clear an entry that
        // still refers to the layer going away.
        if (auto hostingIdentifier = node->remoteContextHostingIdentifier()) {
            if (m_hostingLayers.getOptional(*hostingIdentifier) == layerID)
                m_hostingLayers.remove(*hostingIdentifier);
        }
        if (auto hostedIdentifier = node->remoteContextHostedIdentifier()) {
            // The hosting node retains this layer, so dropping the node does not stop it being
            // drawn.
            node->removeFromHostingNode();

            if (m_hostedLayers.getOptional(*hostedIdentifier) == layerID)
                m_hostedLayers.remove(*hostedIdentifier);

            auto it = m_hostedLayersInProcess.find(processIdentifier);
            if (it != m_hostedLayersInProcess.end()) {
                it->value.remove(layerID);
                if (it->value.isEmpty())
                    m_hostedLayersInProcess.remove(it);
            }
        }
    }

#if HAVE(AVKIT)
    if (auto videoLayerContextID = m_videoLayers.takeOptional(layerID)) {
        RefPtr page = drawingArea().page();
        if (RefPtr videoManager = page ? page->videoPresentationManager() : nullptr)
            videoManager->willRemoveLayerForID(*videoLayerContextID);
    }
#endif

#if ENABLE(MODEL_CONTEXT)
    if (m_modelLayers.contains(layerID)) {
        RefPtr page = drawingArea().page();
        if (auto portalPresentationManager = page ? page->portalPresentationManagerProxy() : nullptr)
            portalPresentationManager->invalidateModel(layerID);
        m_modelLayers.remove(layerID);
    }
#endif

#if ENABLE(GAZE_GLOW_FOR_INTERACTION_REGIONS)
    m_layersWithDeferredInteractionRegionUpdates.remove(layerID);
#endif
}

void RemoteLayerTreeHost::animationDidStart(std::optional<WebCore::PlatformLayerIdentifier> layerID, CAAnimation *animation, MonotonicTime startTime)
{
    if (!m_drawingArea || !isPrimary())
        return;

    RetainPtr layer = layerForID(layerID);
    if (!layer)
        return;

    String animationKey;
    for (NSString *key in [layer animationKeys]) {
        if ([layer animationForKey:key] == animation) {
            animationKey = key;
            break;
        }
    }

    if (!animationKey.isEmpty())
        protect(drawingArea())->acceleratedAnimationDidStart(*layerID, animationKey, startTime);
}

void RemoteLayerTreeHost::animationDidEnd(std::optional<WebCore::PlatformLayerIdentifier> layerID, CAAnimation *animation)
{
    if (!m_drawingArea || !isPrimary())
        return;

    RetainPtr layer = layerForID(layerID);
    if (!layer)
        return;

    String animationKey;
    for (NSString *key in [layer animationKeys]) {
        if ([layer animationForKey:key] == animation) {
            animationKey = key;
            break;
        }
    }

    if (!animationKey.isEmpty())
        protect(drawingArea())->acceleratedAnimationDidEnd(*layerID, animationKey);
}

void RemoteLayerTreeHost::detachFromDrawingArea()
{
    m_drawingArea = nullptr;
}

void RemoteLayerTreeHost::clearLayers()
{
    for (auto& keyAndNode : borrow(m_nodes)) {
        m_animationDelegates.remove(keyAndNode.key);
        protect(keyAndNode.value)->detachFromParent();
    }

    m_nodes.clear();
    m_rootNode = nullptr;
#if ENABLE(GAZE_GLOW_FOR_INTERACTION_REGIONS)
    m_layersWithDeferredInteractionRegionUpdates.clear();
    m_interactionRegionGlowLayerPool.clear();
#endif
}

RetainPtr<CALayer> RemoteLayerTreeHost::layerWithIDForTesting(WebCore::PlatformLayerIdentifier layerID) const
{
    return layerForID(layerID);
}

RetainPtr<CALayer> RemoteLayerTreeHost::layerForID(std::optional<WebCore::PlatformLayerIdentifier> layerID) const
{
    RefPtr node = nodeForID(layerID);
    if (!node)
        return nil;
    return node->layer();
}

RetainPtr<CALayer> RemoteLayerTreeHost::rootLayer() const
{
    RefPtr rootNode = m_rootNode.get();
    return rootNode ? rootNode->layer() : nil;
}

void RemoteLayerTreeHost::createLayer(const IPC::Connection& connection, const RemoteLayerTreeTransaction::LayerCreationProperties& properties)
{
    ASSERT(!m_nodes.contains(*properties.layerID));

    auto node = makeNode(connection, properties);
    // FIXME: https://bugs.webkit.org/show_bug.cgi?id=326770
#if ENABLE(MODEL_CONTEXT) && !PLATFORM(VISION)
    if (RefPtr modelContext = properties.modelContext(); modelContext && properties.type == PlatformCALayer::LayerType::LayerTypeContentsProvidedLayer)
        setUpModelPresentation(*modelContext, *node);
#endif
    RetainPtr layer = node->layer();
    if ([layer respondsToSelector:@selector(setUsesWebKitBehavior:)]) {
        [layer setUsesWebKitBehavior:YES];
        if ([layer isKindOfClass:[CATransformLayer class]])
            [layer setSortsSublayers:YES];
        else
            [layer setSortsSublayers:NO];
    }

    if (auto* hostIdentifier = std::get_if<WebCore::LayerHostingContextIdentifier>(&properties.additionalData)) {
        m_hostingLayers.set(*hostIdentifier, *properties.layerID);
        if (RefPtr hostedNode = nodeForID(m_hostedLayers.getOptional(*hostIdentifier)))
            hostedNode->addToHostingNode(*node);
    }

    m_nodes.add(*properties.layerID, node.releaseNonNull());
}

#if ENABLE(MODEL_CONTEXT) && !PLATFORM(VISION)
void RemoteLayerTreeHost::setUpModelPresentation(Ref<WebCore::ModelContext> modelContext, RemoteLayerTreeNode& node)
{
    if (!isPrimary())
        return;

    RefPtr page = drawingArea().page();
    RefPtr portalPresentationManager = page ? page->portalPresentationManagerProxy() : nullptr;
    if (!portalPresentationManager)
        return;

#if PLATFORM(IOS_FAMILY)
    RetainPtr<WKPortalPlatformInterface> platformContent = node.uiView();
#else
    RetainPtr<WKPortalPlatformInterface> platformContent = node.layer();
#endif
    if (portalPresentationManager->setUpModelPresentation(modelContext, platformContent.get()))
        m_modelLayers.add(modelContext->modelLayerIdentifier());
}
#endif

#if !PLATFORM(IOS_FAMILY)
RefPtr<RemoteLayerTreeNode> RemoteLayerTreeHost::makeNode(const IPC::Connection& connection, const RemoteLayerTreeTransaction::LayerCreationProperties& properties)
{
    auto makeWithLayer = [&] (RetainPtr<CALayer>&& layer) {
        return RemoteLayerTreeNode::create(*properties.layerID, properties.hostIdentifier(), WTF::move(layer));
    };

    switch (properties.type) {
    case PlatformCALayer::LayerType::LayerTypeLayer:
    case PlatformCALayer::LayerType::LayerTypeWebLayer:
    case PlatformCALayer::LayerType::LayerTypeRootLayer:
    case PlatformCALayer::LayerType::LayerTypeSimpleLayer:
    case PlatformCALayer::LayerType::LayerTypeTiledBackingLayer:
    case PlatformCALayer::LayerType::LayerTypePageTiledBackingLayer:
    case PlatformCALayer::LayerType::LayerTypeTiledBackingTileLayer:
    case PlatformCALayer::LayerType::LayerTypeScrollContainerLayer:
#if ENABLE(MODEL_ELEMENT)
    case PlatformCALayer::LayerType::LayerTypeModelLayer:
#endif
#if HAVE(CORE_ANIMATION_SEPARATED_LAYERS)
    case PlatformCALayer::LayerType::LayerTypeSeparatedImageLayer:
#endif
    case PlatformCALayer::LayerType::LayerTypeHost:
    case PlatformCALayer::LayerType::LayerTypeContentsProvidedLayer: {
        auto layer = RemoteLayerTreeNode::createWithPlainLayer(*properties.layerID);
        // So that the scrolling thread's performance logging code can find all the tiles, mark this as being a tile.
        if (properties.type == PlatformCALayer::LayerType::LayerTypeTiledBackingTileLayer)
            [protect(layer->layer()) setValue:@YES forKey:@"isTile"];
        return layer;
    }

    case PlatformCALayer::LayerType::LayerTypeTransformLayer:
        return makeWithLayer(adoptNS([[CATransformLayer alloc] init]));

    case PlatformCALayer::LayerType::LayerTypeBackdropLayer:
        return makeWithLayer(adoptNS([[CABackdropLayer alloc] init]));

#if HAVE(CORE_MATERIAL)
    case PlatformCALayer::LayerType::LayerTypeMaterialLayer:
        return makeWithLayer(adoptNS([PAL::allocMTMaterialLayerInstance() init]));
#endif

#if HAVE(MATERIAL_HOSTING)
    case PlatformCALayer::LayerType::LayerTypeMaterialHostingLayer: {
        if (![WKMaterialHostingSupport isMaterialHostingAvailable])
            return makeWithLayer(adoptNS([[CALayer alloc] init]));

        return makeWithLayer([WKMaterialHostingSupport hostingLayer]);
    }
#endif

    case PlatformCALayer::LayerType::LayerTypeCustom:
    case PlatformCALayer::LayerType::LayerTypeAVPlayerLayer:
        if (m_role == Role::DebugIndicator)
            return RemoteLayerTreeNode::createWithPlainLayer(*properties.layerID);

#if HAVE(AVKIT)
        if (properties.videoElementData && isPrimary()) {
            RefPtr page = drawingArea().page();
            if (RefPtr videoManager = page ? page->videoPresentationManager() : nullptr) {
                auto playerIdentifier = PlaybackSessionContextIdentifier { properties.videoElementData->playerIdentifier, WebProcessProxy::fromConnection(connection)->coreProcessIdentifier() };
                m_videoLayers.add(*properties.layerID, playerIdentifier);
                return makeWithLayer(videoManager->createLayerWithID(playerIdentifier, { properties.hostingContextID() }, properties.videoElementData->initialSize, properties.videoElementData->naturalSize, properties.hostingDeviceScaleFactor()));
            }
        }
#endif

        return makeWithLayer([CALayer _web_renderLayerWithContextID:properties.hostingContextID() shouldPreserveFlip:properties.preservesFlip()]);

    case PlatformCALayer::LayerType::LayerTypeShapeLayer:
        return makeWithLayer(adoptNS([[CAShapeLayer alloc] init]));

    case PlatformCALayer::LayerType::LayerTypePortalLayer: {
        RetainPtr portalLayer = adoptNS([[CAPortalLayer alloc] init]);
        PlatformCALayerCocoa::configurePortalLayer(portalLayer.get());
        return makeWithLayer(WTF::move(portalLayer));
    }
    }
    ASSERT_NOT_REACHED();
    return nullptr;
}
#endif

void RemoteLayerTreeHost::detachRootLayer()
{
    if (RefPtr rootNode = std::exchange(m_rootNode, nullptr).get())
        rootNode->detachFromParent();
}

#if ENABLE(THREADED_ANIMATIONS)
void RemoteLayerTreeHost::animationsWereAddedToNode(RemoteLayerTreeNode& node)
{
    if (!isPrimary())
        return;
    protect(drawingArea())->animationsWereAddedToNode(node);
}

void RemoteLayerTreeHost::animationsWereRemovedFromNode(RemoteLayerTreeNode& node)
{
    if (!isPrimary())
        return;
    protect(drawingArea())->animationsWereRemovedFromNode(node);
}

RefPtr<const RemoteAnimationTimeline> RemoteLayerTreeHost::timeline(const TimelineID& timelineID) const
{
    return protect(drawingArea())->timeline(timelineID);
}

RefPtr<const RemoteAnimationStack> RemoteLayerTreeHost::animationStackForNodeWithIDForTesting(WebCore::PlatformLayerIdentifier layerID) const
{
    if (RefPtr node = nodeForID(layerID))
        return node->animationStack();
    return nullptr;
}
#endif

void RemoteLayerTreeHost::removeLayersFromProcess(WebCore::ProcessIdentifier processIdentifier)
{
    Vector<WebCore::PlatformLayerIdentifier> layerIDs;
    for (auto layerID : m_nodes.keys()) {
        if (layerID.processIdentifier() == processIdentifier)
            layerIDs.append(layerID);
    }
    for (auto layerID : layerIDs)
        layerWillBeRemoved(processIdentifier, layerID);
}

void RemoteLayerTreeHost::remotePageProcessDidTerminate(WebCore::ProcessIdentifier processIdentifier)
{
    for (auto layerID : m_hostedLayersInProcess.take(processIdentifier))
        layerWillBeRemoved(processIdentifier, layerID);

#if ENABLE(THREADED_ANIMATIONS)
    for (auto& [layerID, node] : borrow(m_nodes)) {
        if (layerID.processIdentifier() == processIdentifier)
            protect(node)->setAcceleratedEffectsAndBaseValues({ }, { }, *this);
    }
#endif
}

} // namespace WebKit

#undef REMOTE_LAYER_TREE_HOST_RELEASE_LOG
