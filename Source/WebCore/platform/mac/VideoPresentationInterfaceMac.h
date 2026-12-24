/*
 * Copyright (C) 2016-2025 Apple Inc. All rights reserved.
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

#include <wtf/Platform.h>
#if PLATFORM(MAC) && ENABLE(VIDEO_PRESENTATION_MODE)

#include <WebCore/HTMLMediaElementEnums.h>
#include <WebCore/MediaPlayerIdentifier.h>
#include <WebCore/PlaybackSessionInterfaceMac.h>
#include <WebCore/PlaybackSessionModel.h>
#include <WebCore/VideoFullscreenCaptions.h>
#include <WebCore/VideoPresentationInterfaceCocoa.h>
#include <WebCore/VideoPresentationLayerProvider.h>
#include <WebCore/VideoPresentationModel.h>
#include <wtf/CheckedRef.h>
#include <wtf/RefCounted.h>
#include <wtf/RetainPtr.h>
#include <wtf/TZoneMalloc.h>
#include <wtf/ThreadSafeWeakPtr.h>
#include <wtf/TypeCasts.h>
#include <wtf/text/WTFString.h>

OBJC_CLASS NSWindow;
OBJC_CLASS WebVideoPresentationInterfaceMacObjC;

namespace WebCore {

class IntRect;
class FloatSize;
class PlaybackSessionInterfaceMac;

class VideoPresentationInterfaceMac final
    : public VideoPresentationInterfaceCocoa {
    WTF_MAKE_TZONE_ALLOCATED_EXPORT(VideoPresentationInterfaceMac, WEBCORE_EXPORT);
    WTF_OVERRIDE_DELETE_FOR_CHECKED_PTR(VideoPresentationInterfaceMac);
public:
    static Ref<VideoPresentationInterfaceMac> create(PlaybackSessionInterfaceMac& playbackSessionInterface)
    {
        return adoptRef(*new VideoPresentationInterfaceMac(playbackSessionInterface));
    }
    ~VideoPresentationInterfaceMac();
    PlaybackSessionInterfaceMac& playbackSessionInterfaceMac() const LIFETIME_BOUND { return downcast<PlaybackSessionInterfaceMac>(m_playbackSessionInterface); }

#if HAVE(PIP_SKIP_PREROLL)
    WEBCORE_EXPORT void setPlaybackStateEnabled(bool) final;
    bool isPlaybackStateEnabled() const { return m_playbackStateEnabled; }
#endif

    // PlaybackSessionModelClient
    WEBCORE_EXPORT void durationChanged(double) final;
    WEBCORE_EXPORT void currentTimeChanged(double /* currentTime */, double /* anchorTime */) final;
    WEBCORE_EXPORT void rateChanged(OptionSet<PlaybackSessionModel::PlaybackState>, double playbackRate, double defaultPlaybackRate) override;
    WEBCORE_EXPORT void externalPlaybackChanged(bool  enabled, PlaybackSessionModel::ExternalPlaybackTargetType, const String& localizedDeviceName, const String& localizedRouteName) override;
    WEBCORE_EXPORT void ensureControlsManager() override;

    // VideoPresentationModelClient
    WEBCORE_EXPORT void hasVideoChanged(bool) final;
    WEBCORE_EXPORT void videoDimensionsChanged(const FloatSize&) final;
    WEBCORE_EXPORT void hasObjectViewBoxChanged(bool) final;

    WEBCORE_EXPORT void setupFullscreen(const IntRect& initialRect, NSWindow *parentWindow, HTMLMediaElementEnums::VideoFullscreenMode, bool allowsPictureInPicturePlayback, bool hasObjectViewBox) final;
    bool hasObjectViewBox() const { return m_hasObjectViewBox; }
    WEBCORE_EXPORT void enterFullscreen() final;
    WEBCORE_EXPORT bool exitFullscreen(const IntRect& finalRect, NSWindow *parentWindow) final;
    WEBCORE_EXPORT void exitFullscreenWithoutAnimationToMode(HTMLMediaElementEnums::VideoFullscreenMode) final;
    WEBCORE_EXPORT void cleanupFullscreen() final;
    WEBCORE_EXPORT void invalidate() final;
    void requestHideAndExitFullscreen() final { }
    NODELETE WEBCORE_EXPORT void preparedToReturnToInline(bool visible, const IntRect& inlineRect, NSWindow *parentWindow) final;
    void preparedToExitFullscreen() final { }

    bool isMode(HTMLMediaElementEnums::VideoFullscreenMode mode) const { return m_mode == mode; }
    WEBCORE_EXPORT void setMode(HTMLMediaElementEnums::VideoFullscreenMode, VideoPresentationModel::ShouldNotifyMediaElement) final;
    WEBCORE_EXPORT void clearMode(HTMLMediaElementEnums::VideoFullscreenMode, VideoPresentationModel::ShouldNotifyMediaElement) final;

    WEBCORE_EXPORT bool isPlayingVideoInPictureInPicture() const final;
    Type type() const final { return Type::Mac; }

    bool mayAutomaticallyShowVideoPictureInPicture() const final { return false; }
    void applicationDidBecomeActive() final { }

    WEBCORE_EXPORT WebVideoPresentationInterfaceMacObjC *videoPresentationInterfaceObjC();

    WEBCORE_EXPORT void requestHideAndExitPiP() final;


    WEBCORE_EXPORT void documentVisibilityChanged(bool) final;
    void swapFullscreenModesWith(VideoPresentationInterfaceCocoa&) final { }
#if HAVE(PIP_SKIP_PREROLL)
    WEBCORE_EXPORT void canSkipAdChanged(bool) override;
    void skipAd();
#endif
#if !RELEASE_LOG_DISABLED
    ASCIILiteral logClassName() const final { return "VideoPresentationInterfaceMac"_s; };
#endif

    void setDocumentBecameVisibleCallback(Function<void()>&& callback) { m_documentBecameVisibleCallback = WTF::move(callback); }

private:
    WEBCORE_EXPORT VideoPresentationInterfaceMac(PlaybackSessionInterfaceMac&);

    const Ref<PlaybackSessionInterfaceMac> m_playbackSessionInterfaceMac;
    RetainPtr<WebVideoPresentationInterfaceMacObjC> m_webVideoPresentationInterfaceObjC;
    bool m_documentIsVisible { true };
    bool m_hasObjectViewBox { false };
    Function<void()> m_documentBecameVisibleCallback;

#if HAVE(PIP_SKIP_PREROLL)
    bool m_playbackStateEnabled { false };
#endif
};

} // namespace WebCore

SPECIALIZE_TYPE_TRAITS_BEGIN(WebCore::VideoPresentationInterfaceMac)
    static bool isType(const WebCore::VideoPresentationInterfaceCocoa& interface) { return interface.type() == WebCore::VideoPresentationInterfaceCocoa::Type::Mac; }
SPECIALIZE_TYPE_TRAITS_END()

#endif // PLATFORM(MAC) && ENABLE(VIDEO_PRESENTATION_MODE)
