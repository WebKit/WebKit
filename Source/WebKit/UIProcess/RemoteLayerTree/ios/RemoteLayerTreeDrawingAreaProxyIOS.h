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

#pragma once

#include "RemoteLayerTreeDrawingAreaProxy.h"

#if PLATFORM(IOS_FAMILY)

OBJC_CLASS WKDisplayLinkHandler;

namespace WebKit {

class RemoteLayerTreeDrawingAreaProxyIOS final : public RemoteLayerTreeDrawingAreaProxy {
    WTF_MAKE_TZONE_ALLOCATED(RemoteLayerTreeDrawingAreaProxyIOS);
    WTF_MAKE_NONCOPYABLE(RemoteLayerTreeDrawingAreaProxyIOS);
    WTF_OVERRIDE_DELETE_FOR_CHECKED_PTR(RemoteLayerTreeDrawingAreaProxyIOS);
public:
    static Ref<RemoteLayerTreeDrawingAreaProxyIOS> create(WebPageProxy&, WebProcessProxy&);
    virtual ~RemoteLayerTreeDrawingAreaProxyIOS();

    bool isRemoteLayerTreeDrawingAreaProxyIOS() const final { return true; }

    void updateDisplayRefreshCallbacksForMonotonicAnimations();

    void startForcedDisplayRefreshWindow(Seconds interval, Seconds duration);

    UIView *viewWithLayerIDForTesting(WebCore::PlatformLayerIdentifier) const;

    void didAddLayerForFindOverlay(WebCore::PlatformLayerIdentifier, CompletionHandler<void()>&& fadeInHandler);
    void layerForFindOverlayWillShow();
    void layerForFindOverlayWillHide();
    void didRemoveLayerForFindOverlay();
    void visibleRectDidChange();

private:
    RemoteLayerTreeDrawingAreaProxyIOS(WebPageProxy&, WebProcessProxy&);

    WebCore::DelegatedScrollingMode delegatedScrollingMode() const override;

    Ref<RemoteScrollingCoordinatorProxy> createScrollingCoordinatorProxy() const override;

    void setPreferredFramesPerSecond(IPC::Connection&, WebCore::FramesPerSecond) override;
    void scheduleDisplayRefreshCallbacks() override;
    void pauseDisplayRefreshCallbacks() override;
    void scheduleDisplayLinkAndSetFrameRate();
    bool wantsHighFrameRate() const;
    void pauseDisplayLinkIfNeeded();

    void didRefreshDisplay() override;

    void didCommitLayerTree(IPC::Connection&, const RemoteLayerTreeTransaction&, const RemoteScrollingCoordinatorTransaction&, const std::optional<MainFrameData>&, const TransactionID&) override;

    void windowScreenDidChange(WebCore::PlatformDisplayID) override;

    std::optional<WebCore::FramesPerSecond> displayNominalFramesPerSecond() override;
    bool displayLinkWantsHighFrameRateForTesting() const override;

    WKDisplayLinkHandler *displayLinkHandler();

    bool usesUIProcessFindOverlay() const final;
    void showFindOverlay() final;
    void hideFindOverlay() final;
    void clearFindOverlayMatchRectsInProcess(WebCore::ProcessIdentifier) final;
    void clearFindControllerTextIndicator() final;
    void forEachFindOverlay(NOESCAPE const Function<void(RemoteLayerTreeFindOverlay&)>&) final;
    void didUpdateLayerTreeWithMainFrameData(const MainFrameData&) final;
    bool attachFindOverlayContainerLayer(FindOverlayOwnerType, CALayer *containerLayer, CALayer *rootContentsLayer, CALayer *documentOverlayRootLayer) final;
    bool attachFindOverlayContainerViewToLayerForFindOverlay(UIView *containerView);
    bool attachFindOverlayContainerViewToRootContentsView(UIView *containerView, CALayer *rootContentsLayer, CALayer *documentOverlayRootLayer);
    void detachFindOverlayContainerLayer(FindOverlayOwnerType, CALayer *containerLayer) final;
    RetainPtr<CALayer> findOverlayTextIndicatorSuperlayer(FindOverlayOwnerType, CALayer *containerLayer) final;
    RetainPtr<UIView> ensureFindOverlayContainerView(FindOverlayOwnerType);
    std::optional<WebCore::FloatRect> findOverlayVisibleRect(CALayer *containerLayer) const final;
    std::optional<double> findOverlayPageScale(CALayer *) const final { return m_pageScaleFactorFromLastCommit; }
    bool isChangingPageScale() const final;

    const RetainPtr<WKDisplayLinkHandler> m_displayLinkHandler;

    bool m_needsDisplayRefreshCallbacksForMonotonicAnimations { false };
    bool m_monotonicAnimationsWantHighFrameRate { false };
    bool m_layerForFindOverlayIsShown { false };
    const UniqueRef<RemoteLayerTreeFindOverlay> m_findControllerFindOverlay;
    Markable<WebCore::PlatformLayerIdentifier> m_layerForFindOverlayID;
    RetainPtr<UIView> m_findOverlayContainerView;
    RetainPtr<UIView> m_findControllerFindOverlayContainerView;
    RetainPtr<UIView> m_findControllerFindIndicatorView;
    double m_pageScaleFactorFromLastCommit { 1 };
};

} // namespace WebKit

SPECIALIZE_TYPE_TRAITS_BEGIN(WebKit::RemoteLayerTreeDrawingAreaProxyIOS)
    static bool isType(const WebKit::DrawingAreaProxy& proxy) { return proxy.isRemoteLayerTreeDrawingAreaProxyIOS(); }
SPECIALIZE_TYPE_TRAITS_END()

#endif // PLATFORM(IOS_FAMILY)
