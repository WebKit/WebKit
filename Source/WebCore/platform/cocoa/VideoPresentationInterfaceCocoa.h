/*
 * Copyright (C) 2026 Apple Inc. All rights reserved.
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

#if PLATFORM(COCOA) && ENABLE(VIDEO_PRESENTATION_MODE)

#include <WebCore/HTMLMediaElementEnums.h>
#include <WebCore/MediaPlayerIdentifier.h>
#include <WebCore/PlaybackSessionInterfaceCocoa.h>
#include <WebCore/PlaybackSessionModel.h>
#include <WebCore/VideoFullscreenCaptions.h>
#include <WebCore/VideoPresentationLayerProvider.h>
#include <WebCore/VideoPresentationModel.h>
#include <wtf/CheckedRef.h>
#include <wtf/CompletionHandler.h>
#include <wtf/ThreadSafeWeakPtr.h>

OBJC_CLASS AVPlayerViewController;
OBJC_CLASS NSWindow;
OBJC_CLASS UIView;
OBJC_CLASS UIViewController;
OBJC_CLASS WKSPlayableViewControllerHost;

namespace WebCore {

class FloatRect;
class FloatSize;
class IntRect;

class VideoPresentationInterfaceCocoa
    : public VideoPresentationModelClient
    , public PlaybackSessionModelClient
    , public VideoFullscreenCaptions
    , public VideoPresentationLayerProvider
    , public ThreadSafeRefCountedAndCanMakeThreadSafeWeakPtr<VideoPresentationInterfaceCocoa, WTF::DestructionThread::MainRunLoop>
    , public CanMakeCheckedPtr<VideoPresentationInterfaceCocoa> {
    WTF_MAKE_TZONE_ALLOCATED_EXPORT(VideoPresentationInterfaceCocoa, WEBCORE_EXPORT);
    WTF_OVERRIDE_DELETE_FOR_CHECKED_PTR(VideoPresentationInterfaceCocoa);
public:
    USING_CAN_MAKE_WEAKPTR(VideoPresentationModelClient);
    WEBCORE_EXPORT virtual ~VideoPresentationInterfaceCocoa();

    // CheckedPtr interface
    uint32_t checkedPtrCount() const final { return CanMakeCheckedPtr::checkedPtrCount(); }
    uint32_t checkedPtrCountWithoutThreadCheck() const final { return CanMakeCheckedPtr::checkedPtrCountWithoutThreadCheck(); }
    void incrementCheckedPtrCount() const final { CanMakeCheckedPtr::incrementCheckedPtrCount(); }
    void decrementCheckedPtrCount() const final { CanMakeCheckedPtr::decrementCheckedPtrCount(); }
    void setDidBeginCheckedPtrDeletion() final { CanMakeCheckedPtr::setDidBeginCheckedPtrDeletion(); }

    PlaybackSessionInterfaceCocoa& playbackSessionInterface() const LIFETIME_BOUND { return m_playbackSessionInterface.get(); }
    PlaybackSessionModel* playbackSessionModel() const { return m_playbackSessionInterface->playbackSessionModel(); }
    RefPtr<VideoPresentationModel> videoPresentationModel() const { return m_videoPresentationModel.get(); }
    WEBCORE_EXPORT virtual void setVideoPresentationModel(VideoPresentationModel*);

    virtual HTMLMediaElementEnums::VideoFullscreenMode mode() const { return m_mode; }
    bool hasMode(HTMLMediaElementEnums::VideoFullscreenMode mode) const { return this->mode() & mode; }
    WEBCORE_EXPORT virtual void setMode(HTMLMediaElementEnums::VideoFullscreenMode, VideoPresentationModel::ShouldNotifyMediaElement);
    WEBCORE_EXPORT virtual void clearMode(HTMLMediaElementEnums::VideoFullscreenMode, VideoPresentationModel::ShouldNotifyMediaElement);

    virtual std::optional<MediaPlayerIdentifier> playerIdentifier() const { return m_playerIdentifier; }
    void setPlayerIdentifier(std::optional<MediaPlayerIdentifier> identifier) override { m_playerIdentifier = identifier; }

#if PLATFORM(IOS_FAMILY)
    virtual void setupFullscreen(const FloatRect& initialRect, const FloatSize& videoDimensions, UIView *parentView, HTMLMediaElementEnums::VideoFullscreenMode, bool allowsPictureInPicturePlayback, bool standby, bool blocksReturnToFullscreenFromPictureInPicture) = 0;
    virtual bool exitFullscreen(const FloatRect& finalRect) = 0;
    virtual void preparedToReturnToInline(bool visible, const FloatRect& inlineRect) = 0;
#else
    virtual void setupFullscreen(const IntRect& initialRectInWindow, NSWindow *parentWindow, HTMLMediaElementEnums::VideoFullscreenMode, bool allowsPictureInPicturePlayback, bool hasObjectViewBox) = 0;
    virtual bool exitFullscreen(const IntRect& finalRectInWindow, NSWindow *parentWindow) = 0;
    virtual void preparedToReturnToInline(bool visible, const IntRect& inlineRectInWindow, NSWindow *parentWindow) = 0;
#endif
    virtual void enterFullscreen() = 0;
    virtual void exitFullscreenWithoutAnimationToMode(HTMLMediaElementEnums::VideoFullscreenMode) = 0;
    virtual void cleanupFullscreen() = 0;
    virtual void invalidate() = 0;
    virtual void preparedToExitFullscreen() { }
    virtual void requestHideAndExitFullscreen() { }

    virtual bool isPlayingVideoInPictureInPicture() const = 0;
    virtual bool mayAutomaticallyShowVideoPictureInPicture() const { return false; }
    virtual void applicationDidBecomeActive() { }
    virtual void swapFullscreenModesWith(VideoPresentationInterfaceCocoa&) { }

    enum class Type : uint8_t {
        AVKit,
        AVKitLegacy,
        LinearMediaKit,
        Mac,
        TVOS,
    };
    virtual Type type() const = 0;

    // Each of these is called by only one platform's manager. The defaults let the other platform's subclasses ignore them.
    virtual void setInlineRect(const FloatRect&, bool /* visible */) { } // iOS
    virtual void setHasVideoContentLayer(bool) { } // iOS
    virtual bool returningToStandby() const { return false; } // iOS
    virtual bool changingStandbyOnly() const { return false; } // iOS
    virtual void enterExternalPlayback(CompletionHandler<void(bool, UIViewController *)>&& enterHandler, CompletionHandler<void(bool)>&& exitHandler) { enterHandler(false, nullptr); exitHandler(false); } // iOS
    virtual void exitExternalPlayback() { } // iOS
    virtual void didSetPlayerIdentifier() { } // visionOS
    virtual AVPlayerViewController *avPlayerViewController() const { return nullptr; } // iOS
#if ENABLE(LINEAR_MEDIA_PLAYER)
    virtual WKSPlayableViewControllerHost *playableViewController() { return nullptr; } // visionOS
#endif
    virtual void setPrefersSpatialAudioExperience(bool) { } // visionOS
    virtual void requestHideAndExitPiP() { } // macOS
    virtual void setPlaybackStateEnabled(bool) { } // macOS

#if !RELEASE_LOG_DISABLED
    uint64_t logIdentifier() const { return m_playbackSessionInterface->logIdentifier(); }
    const Logger* loggerPtr() const { return m_playbackSessionInterface->loggerPtr(); }
    WEBCORE_EXPORT WTFLogChannel& logChannel() const;
    virtual ASCIILiteral logClassName() const = 0;
#endif

protected:
    WEBCORE_EXPORT VideoPresentationInterfaceCocoa(PlaybackSessionInterfaceCocoa&);

    HTMLMediaElementEnums::VideoFullscreenMode m_mode { HTMLMediaElementEnums::VideoFullscreenModeNone };
    ThreadSafeWeakPtr<VideoPresentationModel> m_videoPresentationModel;
    const Ref<PlaybackSessionInterfaceCocoa> m_playbackSessionInterface;

private:
    std::optional<MediaPlayerIdentifier> m_playerIdentifier;
};

} // namespace WebCore

#endif // PLATFORM(COCOA) && ENABLE(VIDEO_PRESENTATION_MODE)
