/*
 * Copyright (C) 2010-2025 Apple Inc. All rights reserved.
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

#include "config.h"
#include "WebInspectorBackendClient.h"

#include "DrawingArea.h"
#include "EmulationManager.h"
#include "MessageSenderInlines.h"
#include "RemoteSnapshotIdentifier.h"
#include "WebInspectorBackend.h"
#include "WebPage.h"
#include "WebPageProxyMessages.h"
#include <WebCore/DocumentPage.h>
#include <WebCore/FrameDestructionObserverInlines.h>
#include <WebCore/FrameInspectorController.h>
#include <WebCore/GraphicsLayer.h>
#include <WebCore/GraphicsLayerAnimation.h>
#include <WebCore/GraphicsLayerFactory.h>
#include <WebCore/GraphicsLayerFloatAnimationValue.h>
#include <WebCore/GraphicsLayerKeyframeValueList.h>
#include <WebCore/LocalFrame.h>
#include <WebCore/Node.h>
#include <WebCore/NodeDocument.h>
#include <WebCore/Page.h>
#include <WebCore/PageInspectorController.h>
#include <WebCore/PageOverlayController.h>
#include <WebCore/Settings.h>
#include <wtf/Borrow.h>
#include <wtf/TZoneMallocInlines.h>

#if PLATFORM(IOS_FAMILY)
#include <WebCore/InspectorOverlay.h>
#endif

namespace WebKit {
using namespace WebCore;

class RepaintIndicatorLayerClient final : public GraphicsLayerClient {
    WTF_MAKE_TZONE_ALLOCATED_INLINE(RepaintIndicatorLayerClient);
public:
    RepaintIndicatorLayerClient(WebInspectorBackendClient& inspectorBackendClient, LocalFrame& frame)
        : m_inspectorBackendClient(inspectorBackendClient)
        , m_frame(frame)
    {
    }
    virtual ~RepaintIndicatorLayerClient() = default;
private:
    void notifyAnimationEnded(const GraphicsLayer* layer, const String&) override
    {
        RefPtr frame = m_frame.get();
        m_inspectorBackendClient.animationEndedForLayer(frame.get(), layer);
    }

    WebInspectorBackendClient& m_inspectorBackendClient;
    // The local root frame whose bucket owns the animating layers. Weak: the frame can be torn down
    // (cross-origin navigation) mid-fade, after which animationEndedForLayer() no-ops.
    WeakPtr<LocalFrame> m_frame;
};

WTF_MAKE_TZONE_ALLOCATED_IMPL(WebInspectorBackendClient);

WebInspectorBackendClient::WebInspectorBackendClient(WebPage* page)
    : m_page(page)
{
}

WebInspectorBackendClient::~WebInspectorBackendClient()
{
    RefPtr page = m_page.get();
    RefPtr corePage = page ? page->corePage() : nullptr;

    // uninstallPageOverlay() re-enters willMoveToPage() synchronously, which mutates these maps.
    auto paintRectOverlays = std::exchange(m_paintRectOverlays, { });
    auto frameHighlightOverlays = std::exchange(m_frameHighlightOverlays, { });

    // Paint-rect buckets own graphics layers, so detach those even if the page is already gone.
    // Highlight overlays hold no layers of their own, so they have nothing to do here.
    for (auto entry : paintRectOverlays) {
        auto& bucket = entry.value;
        for (auto& layer : bucket.layers)
            protect(layer)->removeFromParent();
        bucket.layers.clear();
    }

    // Uninstalling needs the page; if it is gone, its overlay controller went with it.
    if (!corePage)
        return;

    // Both maps were emptied above, so neither frame's container is still in use by the other.
    for (auto entry : paintRectOverlays) {
        Ref frame = entry.key;
        if (RefPtr overlay = entry.value.overlay)
            corePage->pageOverlayController().uninstallPageOverlay(*overlay, PageOverlay::FadeMode::DoNotFade);
        corePage->pageOverlayController().willDestroyRootFrameOverlayContainer(frame.get());
    }

    for (auto entry : frameHighlightOverlays) {
        RefPtr overlay { entry.value };
        if (!overlay)
            continue;
        RefPtr hostFrame { overlay->associatedFrame() };
        corePage->pageOverlayController().uninstallPageOverlay(*overlay, PageOverlay::FadeMode::DoNotFade);
        if (hostFrame)
            corePage->pageOverlayController().willDestroyRootFrameOverlayContainer(*hostFrame);
    }
}

void WebInspectorBackendClient::inspectedPageDestroyed()
{
    RefPtr page = m_page.get();
    if (!page)
        return;

    if (RefPtr inspector = page->inspector(WebPage::LazyCreationPolicy::UseExistingOnly))
        inspector->close();
}

void WebInspectorBackendClient::frontendCountChanged(unsigned count)
{
    if (RefPtr page = m_page.get())
        page->inspectorFrontendCountChanged(count);
}

Inspector::FrontendChannel* WebInspectorBackendClient::openLocalFrontend(PageInspectorController* controller)
{
    if (RefPtr page = m_page.get())
        protect(page->inspector())->openLocalInspectorFrontend();
    return nullptr;
}

void WebInspectorBackendClient::bringFrontendToFront()
{
    RefPtr page = m_page.get();
    if (!page)
        return;

    if (RefPtr inspector = page->inspector())
        inspector->bringToFront();
}

void WebInspectorBackendClient::didResizeMainFrame(LocalFrame*)
{
    RefPtr page = m_page.get();
    if (!page)
        return;

    if (RefPtr inspector = page->inspector())
        inspector->updateDockingAvailability();
}

void WebInspectorBackendClient::highlight()
{
    RefPtr page = m_page.get();
    if (!page)
        return;

    if (!page->corePage()->settings().acceleratedCompositingEnabled()) {
#if PLATFORM(GTK) || PLATFORM(WIN) || PLATFORM(PLAYSTATION) || PLATFORM(WPE)
        // FIXME: It can be optimized by marking only highlighted rect dirty.
        // setNeedsDisplay always makes whole rect dirty, and could lead to poor performance.
        // https://bugs.webkit.org/show_bug.cgi?id=195933
        page->drawingArea()->setNeedsDisplay();
#endif
        return;
    }

#if !PLATFORM(IOS_FAMILY)
    if (RefPtr highlightOverlay = m_pageHighlightOverlay.get()) {
        highlightOverlay->stopFadeOutAnimation();
        highlightOverlay->setNeedsDisplay();
    } else {
        Ref newHighlightOverlay = PageOverlay::create(*this);
        m_pageHighlightOverlay = newHighlightOverlay.ptr();
        page->corePage()->pageOverlayController().installPageOverlay(newHighlightOverlay.copyRef(), PageOverlay::FadeMode::Fade);
        newHighlightOverlay->setNeedsDisplay();
    }
#else
    InspectorOverlay::Highlight highlight;
    protect(page->corePage()->inspectorController())->getHighlight(highlight, InspectorOverlay::CoordinateSystem::Document);
    page->showInspectorHighlight(highlight);
#endif
}

void WebInspectorBackendClient::hideHighlight()
{
    RefPtr page = m_page.get();
    if (!page)
        return;

#if PLATFORM(GTK) || PLATFORM(WIN) || PLATFORM(PLAYSTATION) || PLATFORM(WPE)
    if (!page->corePage()->settings().acceleratedCompositingEnabled()) {
        // FIXME: It can be optimized by marking only highlighted rect dirty.
        // setNeedsDisplay always makes whole rect dirty, and could lead to poor performance.
        // https://bugs.webkit.org/show_bug.cgi?id=195933
        page->drawingArea()->setNeedsDisplay();
        return;
    }
#endif

#if !PLATFORM(IOS_FAMILY)
    if (RefPtr highlightOverlay = m_pageHighlightOverlay.get())
        page->corePage()->pageOverlayController().uninstallPageOverlay(*highlightOverlay, PageOverlay::FadeMode::Fade);
#else
    page->hideInspectorHighlight();
#endif
}

void WebInspectorBackendClient::setFrameHighlightsNeedDisplay()
{
#if PLATFORM(MAC)
    if (RefPtr page { m_page })
        page->frameInspectorHighlightsNeedUpdate();
#endif

    for (auto entry : m_frameHighlightOverlays) {
        if (RefPtr overlay { entry.value })
            overlay->setNeedsDisplay();
    }
}

RefPtr<PageOverlay> WebInspectorBackendClient::ensureHighlightOverlayForFrame(LocalFrame& frame)
{
    RefPtr page = m_page.get();
    RefPtr corePage = page ? page->corePage() : nullptr;
    if (!corePage)
        return nullptr;

    auto& overlay = m_frameHighlightOverlays.ensure(frame, [&] -> RefPtr<PageOverlay> {
        // FIXME: On ports other than macOS, should be OverlayType::View, which needs a
        // per-frame view-overlay root layer and attachViewOverlayGraphicsLayer() to stop hardcoding the main frame.
        // DoNotFade matches hideHighlightForFrame(): a Fade uninstall defers the real uninstall.
        Ref newOverlay = PageOverlay::create(*this, PageOverlay::OverlayType::Document);
        newOverlay->setAssociatedFrame(frame.rootFrame());
        corePage->pageOverlayController().installPageOverlay(newOverlay.copyRef(), PageOverlay::FadeMode::DoNotFade);
        return newOverlay.ptr();
    }).iterator->value;

    return overlay.get();
}

void WebInspectorBackendClient::highlightFrame(LocalFrame& frame)
{
    RefPtr page = m_page.get();
    RefPtr corePage = page ? page->corePage() : nullptr;
    if (!corePage)
        return;

#if PLATFORM(MAC)
    // The UI process draws the highlight over the page, so it is not clipped to the frame.
    page->frameInspectorHighlightNeedsUpdate(frame);
#else
    // The frame must own the state; update() guarantees it, so this is defence-in-depth.
    if (!frame.inspectorController().hasOverlayContentToDraw()) {
        highlight();
        return;
    }

    if (!corePage->settings().acceleratedCompositingEnabled()) {
        highlight();
        return;
    }

    if (RefPtr overlay = ensureHighlightOverlayForFrame(frame)) {
        overlay->stopFadeOutAnimation();
        overlay->setNeedsDisplay();
    }
#endif // PLATFORM(MAC)
}

void WebInspectorBackendClient::hideHighlightForFrame(LocalFrame& frame)
{
    RefPtr page = m_page.get();
    RefPtr corePage = page ? page->corePage() : nullptr;
    if (!corePage)
        return;

#if PLATFORM(MAC)
    page->hideFrameInspectorHighlight(frame.frameID());
#else
    // Matches highlightFrame(), which draws on the page overlay only without accelerated compositing.
    if (!corePage->settings().acceleratedCompositingEnabled()) {
        hideHighlight();
        return;
    }

    // Hide only this frame's own overlay. It can already be gone, torn down with its local root by
    // willDestroyFrameOverlays(), and the page overlay may be drawing an unrelated page highlight.
    // Erase before uninstalling; DoNotFade so the overlay is gone before its entry is.
    RefPtr overlay { m_frameHighlightOverlays.take(frame) };
    if (!overlay)
        return;

    RefPtr hostFrame { overlay->associatedFrame() };
    corePage->pageOverlayController().uninstallPageOverlay(*overlay, PageOverlay::FadeMode::DoNotFade);
    if (hostFrame)
        releaseFrameOverlayContainerIfUnused(*hostFrame);
#endif
}

void WebInspectorBackendClient::releaseFrameOverlayContainerIfUnused(LocalFrame& rootFrame)
{
    RefPtr page { m_page };
    RefPtr corePage { page ? page->corePage() : nullptr };
    if (!corePage)
        return;

    // The container is keyed by local root and shared by its paint-rect overlay and the highlight
    // overlays it hosts.
    if (m_paintRectOverlays.contains(rootFrame))
        return;

    for (auto entry : m_frameHighlightOverlays) {
        if (entry.value && entry.value->associatedFrame() == &rootFrame)
            return;
    }

    corePage->pageOverlayController().willDestroyRootFrameOverlayContainer(rootFrame);
}

LocalFrame* WebInspectorBackendClient::frameForHighlightOverlay(const PageOverlay& overlay) const
{
    // Several frame overlays can share a local root, so match the overlay, not its associated frame.
    for (auto entry : m_frameHighlightOverlays) {
        if (entry.value.get() == &overlay)
            return &entry.key;
    }
    return nullptr;
}

auto WebInspectorBackendClient::ensurePaintRectOverlayForFrame(LocalFrame& frame) LIFETIME_BOUND -> PaintRectOverlayForFrame&
{
    RefPtr page = m_page.get();
    ASSERT(page && page->corePage());

    auto& bucket = m_paintRectOverlays.ensure(frame, [&] {
        PaintRectOverlayForFrame newBucket;
        Ref overlay = PageOverlay::create(*this, PageOverlay::OverlayType::Document);
        // Scope the overlay to this local root so the controller hosts it in that frame's own
        // compositing tree; sibling local roots in one process each flash in the right place.
        overlay->setAssociatedFrame(frame);
        newBucket.overlay = overlay.copyRef();
        newBucket.layerClient = makeUnique<RepaintIndicatorLayerClient>(*this, frame);
        page->corePage()->pageOverlayController().installPageOverlay(overlay, PageOverlay::FadeMode::DoNotFade);
        return newBucket;
    }).iterator->value;

    return bucket;
}

void WebInspectorBackendClient::showPaintRect(const FloatRect& rect)
{
    // Frame-less entry point (single-process main-frame path): resolve this process's overlay-owning
    // frame and delegate to the frame-aware path.
    RefPtr page = m_page.get();
    if (!page || !page->corePage())
        return;

    RefPtr frame = page->corePage()->localMainOrRootFrame();
    if (!frame)
        return;

    showPaintRect(*frame, rect);
}

void WebInspectorBackendClient::showPaintRect(LocalFrame& frame, const FloatRect& rect)
{
    RefPtr page = m_page.get();
    if (!page)
        return;

    if (!page->corePage()->settings().acceleratedCompositingEnabled())
        return;

    auto& bucket = ensurePaintRectOverlayForFrame(frame);
    RefPtr paintRectOverlay = bucket.overlay;
    if (!paintRectOverlay)
        return;

    Ref paintLayer = GraphicsLayer::create(protect(page->drawingArea())->graphicsLayerFactory(), *bucket.layerClient);

    paintLayer->setName(MAKE_STATIC_STRING_IMPL("paint rect"));
    paintLayer->setAnchorPoint(FloatPoint3D());
    paintLayer->setPosition(rect.location());
    paintLayer->setSize(rect.size());
    paintLayer->setBackgroundColor(Color::red.colorWithAlphaByte(51));

    GraphicsLayerKeyframeValueList fadeKeyframes(AnimatedProperty::Opacity);
    fadeKeyframes.insert(makeUnique<GraphicsLayerFloatAnimationValue>(0, 1));

    fadeKeyframes.insert(makeUnique<GraphicsLayerFloatAnimationValue>(0.25, 0));

    Ref opacityAnimation = GraphicsLayerAnimation::create();
    opacityAnimation->setDuration(0.25);

    paintLayer->addAnimation(fadeKeyframes, opacityAnimation.ptr(), "opacity"_s, 0);

    Ref rawLayer = paintLayer.get();
    bucket.layers.add(WTF::move(paintLayer));

    Ref overlayRootLayer = paintRectOverlay->layer();
    overlayRootLayer->addChild(rawLayer.get());
}

unsigned WebInspectorBackendClient::paintRectCount() const
{
    unsigned count = 0;
    for (auto entry : m_paintRectOverlays)
        count += entry.value.layers.size();
    return count;
}

Vector<FloatQuad> WebInspectorBackendClient::highlightQuadsForLocalRootForTesting(LocalFrame& rootFrame) const
{
    RefPtr page { m_page };
    RefPtr corePage { page ? page->corePage() : nullptr };
    if (!corePage)
        return { };

    Vector<FloatQuad> quads;
    for (Ref overlay : corePage->pageOverlayController().pageOverlays()) {
        if (overlay->associatedFrame() != &rootFrame)
            continue;

        RefPtr frame { frameForHighlightOverlay(overlay) };
        if (!frame)
            continue;

        // Count an overlay only once its container is attached to the local root's compositing tree.
        RefPtr container { overlay->layer().parent() };
        if (!container || !container->parent())
            continue;

        InspectorOverlay::Highlight highlight;
        protect(frame->inspectorController())->getHighlight(highlight, InspectorOverlay::CoordinateSystem::Document);
        quads.appendVector(WTF::move(highlight.quads));
    }
    return quads;
}

void WebInspectorBackendClient::animationEndedForLayer(LocalFrame* frame, const GraphicsLayer* layer)
{
    // The layer client that fired identifies the bucket directly. If the frame is gone (torn down
    // mid-fade), its bucket was already uninstalled by willDestroyFrameOverlays -- nothing to do.
    if (!frame)
        return;

    auto it = m_paintRectOverlays.find(*frame);
    if (it == m_paintRectOverlays.end())
        return;

    GraphicsLayer* nonConstLayer = const_cast<GraphicsLayer*>(layer);
    nonConstLayer->removeFromParent();
    it->value.layers.remove(*nonConstLayer);
}

void WebInspectorBackendClient::frameDebuggerDidPause(WebCore::FrameIdentifier frameID)
{
    if (RefPtr page = m_page.get())
        page->send(Messages::WebPageProxy::FrameDidPauseForDebugger(frameID));
}

void WebInspectorBackendClient::debuggerDidPause()
{
    if (RefPtr page = m_page)
        page->send(Messages::WebPageProxy::DebuggerDidPause());
}

void WebInspectorBackendClient::frameDebuggerDidContinue(WebCore::FrameIdentifier frameID)
{
    if (RefPtr page = m_page.get())
        page->send(Messages::WebPageProxy::FrameDidContinueForDebugger(frameID));
}

void WebInspectorBackendClient::willDestroyFrameOverlays(LocalFrame& frame)
{
    // The overlay maps are keyed by LocalFrame, so look this frame up directly. Don't ref it: this also
    // runs from ~LocalFrame.
    RefPtr page = m_page.get();
    RefPtr corePage = page ? page->corePage() : nullptr;

#if PLATFORM(MAC)
    if (page)
        page->hideFrameInspectorHighlight(frame.frameID());
#endif

    // Tear the highlight overlays down too, or a stale one re-parents under the main frame: this frame's
    // own, and those it hosts for nested frames, which outlive it when a remote ancestor removes it.
    // Erase them first: uninstalling re-enters willMoveToPage(), which mutates this map.
    Vector<Ref<PageOverlay>> highlightOverlays;
    m_frameHighlightOverlays.removeIf([&](auto& entry) {
        RefPtr overlay { entry.value };
        if (&entry.key != &frame && (!overlay || overlay->associatedFrame() != &frame))
            return false;
        if (overlay)
            highlightOverlays.append(overlay.releaseNonNull());
        return true;
    });

    if (corePage) {
        // Uninstall them all before releasing any container, since they can share one.
        for (auto& overlay : borrow(highlightOverlays))
            corePage->pageOverlayController().uninstallPageOverlay(overlay, PageOverlay::FadeMode::DoNotFade);
        for (auto& overlay : borrow(highlightOverlays)) {
            // Not ref'd when this frame hosts it: this frame can be mid-destruction.
            RefPtr otherHostFrame { overlay->associatedFrame() != &frame ? overlay->associatedFrame() : nullptr };
            releaseFrameOverlayContainerIfUnused(otherHostFrame ? *otherHostFrame : frame);
        }
    }

    // Buckets are keyed by local root frame; a frame owns a bucket only if it is that root. Uninstall
    // its overlay, detach its layers, and drop the controller's per-frame container. Unconditional
    // release is safe only after the highlight step above; keep these two steps in this order.
    auto bucket = m_paintRectOverlays.takeOptional(frame);
    if (!bucket)
        return;

    for (auto& paintLayer : bucket->layers)
        paintLayer->removeFromParent();
    bucket->layers.clear();

    if (corePage) {
        if (RefPtr overlay = bucket->overlay) {
            Ref protectedOverlay = overlay.releaseNonNull();
            corePage->pageOverlayController().uninstallPageOverlay(protectedOverlay, PageOverlay::FadeMode::DoNotFade);
        }
        corePage->pageOverlayController().willDestroyRootFrameOverlayContainer(frame);
    }
}

void WebInspectorBackendClient::inspectedFrameDestroyed(LocalFrame& destroyedFrame)
{
    // Covers a frame destroyed without detachedFromParent2(), such as one destroyed with a remote ancestor. See webkit.org/b/327608.
    if (RefPtr page = m_page) {
        if (RefPtr backend = page->inspector(WebPage::LazyCreationPolicy::UseExistingOnly))
            backend->removeInstrumentationForDestroyedFrame(destroyedFrame);
    }

    willDestroyFrameOverlays(destroyedFrame);
}

#if PLATFORM(IOS_FAMILY)
void WebInspectorBackendClient::showInspectorIndication()
{
    if (RefPtr page = m_page.get())
        page->showInspectorIndication();
}

void WebInspectorBackendClient::hideInspectorIndication()
{
    if (RefPtr page = m_page.get())
        page->hideInspectorIndication();
}

void WebInspectorBackendClient::didSetSearchingForNode(bool enabled)
{
    RefPtr page = m_page.get();
    if (!page)
        return;

    if (enabled)
        page->enableInspectorNodeSearch();
    else
        page->disableInspectorNodeSearch();
}
#endif

void WebInspectorBackendClient::elementSelectionChanged(bool active)
{
    RefPtr page = m_page.get();
    if (!page)
        return;

    if (RefPtr inspector = page->inspector())
        inspector->elementSelectionChanged(active);
}

void WebInspectorBackendClient::timelineRecordingChanged(bool active)
{
    RefPtr page = m_page.get();
    if (!page)
        return;

    if (RefPtr inspector = page->inspector())
        inspector->timelineRecordingChanged(active);
}

void WebInspectorBackendClient::takeTimelineScreenshot(const WebCore::IntRect& rect, double timestamp, CompletionHandler<void()>&& completionHandler)
{
    RefPtr page = m_page;
    RefPtr inspector = page ? page->inspector() : nullptr;
    if (!inspector) {
        completionHandler();
        return;
    }

    inspector->takeTimelineScreenshot(rect, timestamp, WTF::move(completionHandler));
}

#if PLATFORM(COCOA)
bool WebInspectorBackendClient::canTakeConsoleScreenshot() const
{
    return !!m_page;
}

// Destroyed with the console message, which drops the image in the UI process.
static CompletionHandlerCallingScope consoleScreenshotDiscardScope(WebPage& page, const String& identifier)
{
    return CompletionHandlerCallingScope { [weakPage = WeakPtr { page }, identifier] {
        if (RefPtr page = weakPage)
            page->send(Messages::WebPageProxy::DiscardConsoleScreenshot(identifier));
    } };
}

CompletionHandlerCallingScope WebInspectorBackendClient::takeConsoleScreenshot(WebCore::FrameIdentifier frameID, const String& identifier, const std::optional<WebCore::IntRect>& rect)
{
    // Any process can host the frame, so this goes to the page, not to the inspector of the main frame's process.
    RefPtr page = m_page;
    if (!page)
        return { };

    page->send(Messages::WebPageProxy::TakeConsoleScreenshot(frameID, identifier, rect));
    return consoleScreenshotDiscardScope(*page, identifier);
}

#if ENABLE(GPU_PROCESS)
CompletionHandlerCallingScope WebInspectorBackendClient::takeConsoleScreenshotOfNode(WebCore::FrameIdentifier frameID, const String& identifier, WebCore::Node& node)
{
    RefPtr page = m_page;
    RefPtr nodeFrame = node.document().frame();
    RefPtr nodeCorePage = nodeFrame ? nodeFrame->page() : nullptr;
    // The node can be in another page of this process, such as a popup. Only its WebPage can paint it.
    RefPtr nodePage = nodeCorePage ? WebPage::fromCorePage(*nodeCorePage) : nullptr;
    if (!page || !nodePage)
        return { };

    // Recorded before returning to script, so later changes in this process are not in the image. Frames of other
    // processes record themselves afterwards. Only the UI process receives the image.
    auto snapshotIdentifier = generateRemoteSnapshotIdentifier();
    WebInspectorBackend::recordNodeToRemoteSnapshot(*nodePage, *nodeFrame, node, snapshotIdentifier, WebInspectorBackend::ShouldClampSize::Yes, [](auto&&) { });
    page->send(Messages::WebPageProxy::TakeConsoleScreenshotOfNode(frameID, identifier, nodeFrame->frameID(), snapshotIdentifier));
    return consoleScreenshotDiscardScope(*page, identifier);
}
#endif
#endif

void WebInspectorBackendClient::setShowPaintRects(bool show)
{
    RefPtr page = m_page.get();
    if (!page)
        return;

    // Without Site Isolation this is the single-process path: the whole frame tree lives here, the
    // real InspectorPageAgent already drives the flash via didPaint, and there are no other processes
    // to fan out to. Leave that path untouched.
    RefPtr corePage = page->corePage();
    if (!corePage || !corePage->settings().siteIsolationEnabled())
        return;

    // Under Site Isolation cross-origin subframes run in their own processes, which the frontend's
    // Page domain never reaches. Notify the UIProcess so its ProxyingPageAgent fans the toggle out to
    // every WebContent process (see WebInspectorBackend::setShowPaintRects).
    if (RefPtr inspector = page->inspector())
        inspector->showPaintRectsChanged(show);
}

bool WebInspectorBackendClient::ownsEmulatedMedia() const
{
    // Without Site Isolation the whole frame tree lives in this process, and the real
    // InspectorPageAgent keeps the override itself. Leave that path untouched.
    RefPtr page = m_page;
    RefPtr corePage = page ? page->corePage() : nullptr;
    return corePage && corePage->settings().siteIsolationEnabled();
}

String WebInspectorBackendClient::emulatedMedia() const
{
    // Under Site Isolation the WebInspectorBackend's EmulationManager owns the override. With no
    // backend nothing has set an override in this process.
    RefPtr page = m_page;
    if (!page)
        return { };

    RefPtr inspector = page->inspector(WebPage::LazyCreationPolicy::UseExistingOnly);
    if (!inspector)
        return { };

    return inspector->emulationManager().overrides().emulatedMedia.value_or(String { });
}

void WebInspectorBackendClient::setEmulatedMedia(const String& media, EmulatedMediaRelay relay)
{
    RefPtr page = m_page;
    if (!page)
        return;

    // Under Site Isolation cross-origin subframes run in their own processes, which a page-target
    // command never reaches. Store the override in this process's EmulationManager, which both
    // the main frame's PageAgentProxy and the InspectorPageAgent read, so the agent's style update
    // right after this call already sees the new value. Then notify the UIProcess so its
    // ProxyingPageAgent fans the override out to every other WebContent process (see
    // WebInspectorBackend::setEmulationOverrides).
    if (RefPtr inspector = page->inspector()) {
        protect(inspector->emulationManager())->setEmulatedMedia(media);
        if (relay == EmulatedMediaRelay::Yes)
            inspector->pageTargetEmulatedMediaChanged(media);
    }
}

void WebInspectorBackendClient::setDeveloperPreferenceOverride(WebCore::InspectorBackendClient::DeveloperPreference developerPreference, std::optional<bool> overrideValue)
{
    RefPtr page = m_page.get();
    if (!page)
        return;

    if (RefPtr inspector = page->inspector())
        inspector->setDeveloperPreferenceOverride(developerPreference, overrideValue);
}

#if ENABLE(INSPECTOR_NETWORK_THROTTLING)

bool WebInspectorBackendClient::setEmulatedConditions(std::optional<uint64_t> bandwidthBytesPerSecond, Seconds latency)
{
    if (RefPtr page = m_page.get()) {
        if (RefPtr inspector = page->inspector()) {
            inspector->setEmulatedConditions(bandwidthBytesPerSecond, latency);
            return true;
        }
    }

    return false;
}

#endif // ENABLE(INSPECTOR_NETWORK_THROTTLING)

void WebInspectorBackendClient::willMoveToPage(PageOverlay& overlay, Page* page)
{
    if (page)
        return;

    // Clear only the overlay this call is about; this client serves several.
    if (m_pageHighlightOverlay.get() == &overlay) {
        m_pageHighlightOverlay = nullptr;
        return;
    }

    // A no-op for our own teardown paths, which erase first; covers an uninstall from elsewhere.
    m_frameHighlightOverlays.removeIf([&overlay](auto& entry) {
        return entry.value.get() == &overlay;
    });
}

void WebInspectorBackendClient::didMoveToPage(PageOverlay&, Page*)
{
}

void WebInspectorBackendClient::drawRect(PageOverlay& overlay, WebCore::GraphicsContext& context, const WebCore::IntRect& /*dirtyRect*/)
{
    RefPtr page = m_page.get();
    RefPtr corePage = page ? page->corePage() : nullptr;
    if (!corePage)
        return;

    if (&overlay == m_pageHighlightOverlay.get()) {
        protect(corePage->inspectorController())->drawHighlight(context);
        return;
    }

    // Never paint a frame surface with page state.
    RefPtr frame { frameForHighlightOverlay(overlay) };
    if (!frame)
        return;

    Ref frameController { frame->inspectorController() };
    if (frameController->hasOverlayContentToDraw())
        frameController->drawHighlight(context);
}

bool WebInspectorBackendClient::mouseEvent(PageOverlay&, const PlatformMouseEvent&)
{
    return false;
}

} // namespace WebKit
