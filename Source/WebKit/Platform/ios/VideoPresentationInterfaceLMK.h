/*
 * Copyright (C) 2024 Apple Inc. All rights reserved.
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
 * THIS SOFTWARE IS PROVIDED BY APPLE INC. ``AS IS'' AND ANY
 * EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE
 * IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR
 * PURPOSE ARE DISCLAIMED.  IN NO EVENT SHALL APPLE INC. OR
 * CONTRIBUTORS BE LIABLE FOR ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL,
 * EXEMPLARY, OR CONSEQUENTIAL DAMAGES (INCLUDING, BUT NOT LIMITED TO,
 * PROCUREMENT OF SUBSTITUTE GOODS OR SERVICES; LOSS OF USE, DATA, OR
 * PROFITS; OR BUSINESS INTERRUPTION) HOWEVER CAUSED AND ON ANY THEORY
 * OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY, OR TORT
 * (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE
 * OF THIS SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.
 */

#pragma once

#if ENABLE(LINEAR_MEDIA_PLAYER)

#include <WebCore/VideoPresentationInterfaceIOS.h>
#include <wtf/TZoneMalloc.h>
#include <wtf/TypeCasts.h>

OBJC_CLASS WKCaptionLayerLayoutManager;
OBJC_CLASS WKSLinearMediaPlayer;
OBJC_CLASS WKSPlayableViewControllerHost;

namespace WebCore {
class PlaybackSessionInterfaceCocoa;
}

namespace WebKit {

class VideoPresentationInterfaceLMK final : public WebCore::VideoPresentationInterfaceIOS {
    WTF_MAKE_TZONE_ALLOCATED(VideoPresentationInterfaceLMK);
    WTF_OVERRIDE_DELETE_FOR_CHECKED_PTR(VideoPresentationInterfaceLMK);
public:
    static Ref<VideoPresentationInterfaceLMK> create(WebCore::PlaybackSessionInterfaceCocoa&);
#if !RELEASE_LOG_DISABLED
    ASCIILiteral logClassName() const final { return "VideoPresentationInterfaceLMK"_s; };
#endif
    ~VideoPresentationInterfaceLMK();

    void captionsLayerBoundsChanged(const WebCore::FloatRect&);
    void setSupportsAutoDocking(bool);

private:
    VideoPresentationInterfaceLMK(WebCore::PlaybackSessionInterfaceCocoa&);

    bool pictureInPictureWasStartedWhenEnteringBackground() const final { return false; }
    bool mayAutomaticallyShowVideoPictureInPicture() const final { return false; }
    bool isPlayingVideoInPictureInPicture() const final { return false; }
    Type type() const final { return Type::LinearMediaKit; }
    void setupFullscreen(const WebCore::FloatRect&, const WebCore::FloatSize&, UIView*, WebCore::HTMLMediaElementEnums::VideoFullscreenMode, bool, bool, bool) final;
    void hasVideoChanged(bool) final { }
    void finalizeSetup() final;
    void updateRouteSharingPolicy() final { }
    void setupPlayerViewController() final;
    void invalidatePlayerViewController() final;
    UIViewController *playerViewController() const final;
    void enterExternalPlayback(CompletionHandler<void(bool, UIViewController *)> &&, CompletionHandler<void(bool)>&&) final;
    void exitExternalPlayback() final;
    bool cleanupExternalPlayback() final;
    void didSetPlayerIdentifier() final;
    void didSetVideoReceiverEndpoint() final;
    void tryToStartPictureInPicture() final { }
    void stopPictureInPicture() final { }
    void presentFullscreen(bool animated, Function<void(BOOL, NSError *)>&&) final;
    void dismissFullscreen(bool animated, Function<void(BOOL, NSError *)>&&) final;
    void setShowsPlaybackControls(bool) final;
    void setContentDimensions(const WebCore::FloatSize&) final;
    void setAllowsPictureInPicturePlayback(bool) final { }
    bool isExternalPlaybackActive() const final { return false; }
    bool willRenderToLayer() const final { return false; }
    AVPlayerViewController *avPlayerViewController() const final { return nullptr; }
    CALayer *captionsLayer() final;
    void setupCaptionsLayer(CALayer *parent, const WebCore::FloatSize&) final;
    bool captionsLayerIsLaidOutExternally() const final { return true; }
    WKSPlayableViewControllerHost *playableViewController() final;
    void setSpatialImmersive(bool) final;
    void swapFullscreenModesWith(WebCore::VideoPresentationInterfaceCocoa&) final;

    WKSLinearMediaPlayer *linearMediaPlayer() const;
    void ensurePlayableViewController();

    RetainPtr<WKSPlayableViewControllerHost> m_playerViewController;

#if HAVE(SPATIAL_TRACKING_LABEL)
    String m_spatialTrackingLabel;
    RetainPtr<CALayer> m_spatialTrackingLayer;
#endif

    CompletionHandler<void(bool)> m_exitExternalPlaybackHandler;
    bool m_supportsAutoDocking { true };
};

} // namespace WebKit

SPECIALIZE_TYPE_TRAITS_BEGIN(WebKit::VideoPresentationInterfaceLMK)
    static bool isType(const WebCore::VideoPresentationInterfaceCocoa& interface) { return interface.type() == WebCore::VideoPresentationInterfaceCocoa::Type::LinearMediaKit; }
SPECIALIZE_TYPE_TRAITS_END()

#endif // ENABLE(LINEAR_MEDIA_PLAYER)
