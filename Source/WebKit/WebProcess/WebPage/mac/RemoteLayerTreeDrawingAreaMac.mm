/*
 * Copyright (C) 2022 Apple Inc. All rights reserved.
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
#import "RemoteLayerTreeDrawingAreaMac.h"

#if PLATFORM(MAC)

#import "Logging.h"
#import "RemoteLayerTreeCommitBundle.h"
#import "WebPage.h"
#import "WebPageCreationParameters.h"
#import <WebCore/GraphicsLayer.h>
#import <WebCore/LocalFrameView.h>
#import <WebCore/Page.h>
#import <WebCore/PageOverlayController.h>
#import <WebCore/RenderLayerBacking.h>
#import <WebCore/RenderLayerCompositor.h>
#import <WebCore/RenderView.h>
#import <WebCore/Settings.h>
#import <wtf/TZoneMallocInlines.h>

namespace WebKit {
using namespace WebCore;

WTF_MAKE_TZONE_ALLOCATED_IMPL(RemoteLayerTreeDrawingAreaMac);

RemoteLayerTreeDrawingAreaMac::RemoteLayerTreeDrawingAreaMac(WebPage& webPage, const WebPageCreationParameters& parameters)
    : RemoteLayerTreeDrawingArea(webPage, parameters)
{
    setColorSpace(parameters.colorSpace);
}

RemoteLayerTreeDrawingAreaMac::~RemoteLayerTreeDrawingAreaMac() = default;

DelegatedScrollingMode RemoteLayerTreeDrawingAreaMac::delegatedScrollingMode() const
{
    return DelegatedScrollingMode::DelegatedToWebKit;
}

bool RemoteLayerTreeDrawingAreaMac::usesDelegatedPageScaling() const
{
    RefPtr page = protect(m_webPage)->corePage();
    return page && page->settings().unifiedMacZoomEnabled();
}

bool RemoteLayerTreeDrawingAreaMac::usesUIProcessFindOverlay() const
{
    Ref webPage { m_webPage };
    RefPtr page { webPage->corePage() };
    if (!page)
        return false;
    if (!page->settings().findOverlayInUIProcessEnabled() && !(page->settings().siteIsolationEnabled() && page->settings().findOverlayInUIProcessWithSiteIsolationEnabled()))
        return false;
#if ENABLE(PDF_PLUGIN)
    if (webPage->mainFramePlugIn())
        return false;
#endif
    return true;
}

void RemoteLayerTreeDrawingAreaMac::setColorSpace(std::optional<WebCore::ColorSpace> colorSpace)
{
    m_displayColorSpace = colorSpace;

    // We rely on the fact that the full style recalc that happens when moving a window between displays triggers repaints,
    // which causes PlatformCALayerRemote::updateBackingStore() to re-create backing stores with the new colorspace.
}

std::optional<WebCore::ColorSpace> RemoteLayerTreeDrawingAreaMac::displayColorSpace() const
{
    return m_displayColorSpace;
}

void RemoteLayerTreeDrawingAreaMac::mainFrameContentSizeChanged(WebCore::FrameIdentifier, const WebCore::IntSize&)
{
    // Do nothing. This is only relevant to DelegatedToNativeScrollView implementations.
}

void RemoteLayerTreeDrawingAreaMac::adjustTransientZoom(double scale, WebCore::FloatPoint origin)
{
    LOG_WITH_STREAM(ViewGestures, stream << "RemoteLayerTreeDrawingAreaMac::adjustTransientZoom - scale " << scale << " origin " << origin);

    auto totalScale = scale * m_webPage->viewScaleFactor();

    // FIXME: Need to trigger some re-rendering here to render at the new scale, so tiles update while zooming.

    prepopulateRectForZoom(totalScale, origin);
}

void RemoteLayerTreeDrawingAreaMac::willCommitMainFrameData(MainFrameData& data)
{
    data.usesUIProcessFindOverlay = usesUIProcessFindOverlay();

    // FIXME: Probably need something here for PDF.
    RefPtr frameView = protect(m_webPage)->localMainFrameView();
    if (!frameView)
        return;

    // The RenderView backing layer carries the page scale transform, and rootContentsLayer carries the tile
    // resolution. They can't be the same layer, since rootContentsLayer has a non-zero position.
    if (RefPtr renderViewGraphicsLayer = frameView->graphicsLayerForRenderViewBacking())
        data.pageScalingLayerID = renderViewGraphicsLayer->primaryLayerID();

    if (RefPtr scrolledContentsLayer = frameView->graphicsLayerForScrolledContents())
        data.scrolledContentsLayerID = scrolledContentsLayer->primaryLayerID();

    if (RefPtr mainFrameClipLayerID = frameView->clipLayer())
        data.mainFrameClipLayerID = mainFrameClipLayerID->primaryLayerID();

    if (data.usesUIProcessFindOverlay) {
        if (CheckedPtr renderView = frameView->frame().contentRenderer()) {
            if (RefPtr rootContentsLayer = renderView->compositor().rootContentsLayer()) {
                data.findOverlayRootContentsLayerID = rootContentsLayer->primaryLayerID();
                RefPtr page { m_webPage->corePage() };
                RefPtr documentOverlayRootLayer { page ? page->pageOverlayController().documentOverlayRootLayer() : nullptr };
                if (documentOverlayRootLayer && documentOverlayRootLayer->parent() == rootContentsLayer.get())
                    data.documentOverlayRootLayerID = documentOverlayRootLayer->primaryLayerID();
            }
        }
    }
}

} // namespace WebKit

#endif // PLATFORM(MAC)
