/*
 * Copyright (C) 2016-2024 Apple Inc. All rights reserved.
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
#if PLATFORM(COCOA) && HAVE(AVKIT)

#include <WebCore/EventListener.h>
#include <WebCore/HTMLMediaElementEnums.h>
#include <WebCore/MediaPlayerIdentifier.h>
#include <WebCore/PlaybackSessionModel.h>
#include <WebCore/Timer.h>
#include <functional>
#include <objc/objc.h>
#include <wtf/CheckedRef.h>
#include <wtf/Forward.h>
#include <wtf/Ref.h>
#include <wtf/RefCounted.h>
#include <wtf/RetainPtr.h>
#include <wtf/TZoneMalloc.h>
#include <wtf/WeakPtr.h>

OBJC_CLASS WKAVContentSource;
OBJC_CLASS WKSLinearMediaPlayer;
OBJC_CLASS WebAVPlayerController;

namespace WebCore {

class IntRect;
class PlaybackSessionModel;
class VideoPresentationInterfaceCocoa;
class WebPlaybackSessionChangeObserver;

// Besides iOS-family platforms, macOS uses this for WebKitLegacy video fullscreen.
class WEBCORE_EXPORT PlaybackSessionInterfaceCocoa
    : public PlaybackSessionModelClient
    , public RefCounted<PlaybackSessionInterfaceCocoa>
    , public CanMakeCheckedPtr<PlaybackSessionInterfaceCocoa> {
    WTF_MAKE_TZONE_ALLOCATED_EXPORT(PlaybackSessionInterfaceCocoa, WEBCORE_EXPORT);
    WTF_OVERRIDE_DELETE_FOR_CHECKED_PTR(PlaybackSessionInterfaceCocoa);
public:
    void initialize();
    virtual void invalidate();
    virtual ~PlaybackSessionInterfaceCocoa();

    virtual WebAVPlayerController *playerController() const = 0;
    virtual WKSLinearMediaPlayer *linearMediaPlayer() const = 0;
#if HAVE(AVEXPERIENCECONTROLLER)
    virtual WKAVContentSource *contentSource() const;
#endif
    NODELETE PlaybackSessionModel* playbackSessionModel() const;
    void durationChanged(double) override = 0;
    void currentTimeChanged(double currentTime, double anchorTime) override = 0;
    void bufferedTimeChanged(double) override = 0;
    void rateChanged(OptionSet<PlaybackSessionModel::PlaybackState>, double playbackRate, double defaultPlaybackRate) override = 0;
    void seekableRangesChanged(const PlatformTimeRanges&, double lastModifiedTime, double liveUpdateInterval) override = 0;
    void canPlayFastReverseChanged(bool) override = 0;
    void audioMediaSelectionOptionsChanged(const Vector<MediaSelectionOption>& options, uint64_t selectedIndex) override = 0;
    void legibleMediaSelectionOptionsChanged(const Vector<MediaSelectionOption>& options, uint64_t selectedIndex) override = 0;
    void externalPlaybackChanged(bool enabled, PlaybackSessionModel::ExternalPlaybackTargetType, const String& localizedDeviceName, const String& localizedRouteName) override = 0;
    void wirelessVideoPlaybackDisabledChanged(bool) override = 0;
    void mutedChanged(bool) override = 0;
    void volumeChanged(double) override = 0;
    void modelDestroyed() override;

    NODELETE std::optional<MediaPlayerIdentifier> playerIdentifier() const;
    virtual void setPlayerIdentifier(std::optional<MediaPlayerIdentifier>);
    NODELETE void setVideoPresentationInterface(WeakPtr<VideoPresentationInterfaceCocoa>);

    bool isInWindowFullscreenActive() const;
    void enterInWindowFullscreen();
    void exitInWindowFullscreen();

    virtual void startObservingNowPlayingMetadata();
    virtual void stopObservingNowPlayingMetadata();

    virtual void swapFullscreenModesWith(PlaybackSessionInterfaceCocoa&) { }

    enum class Type : uint8_t {
        AVKit,
        AVKitLegacy,
        LinearMediaKit,
        Mac,
        TVOS,
#if HAVE(SWIFT_MEDIA_FRAMEWORK)
        SwiftMedia,
#endif
    };
    virtual Type type() const = 0;

#if !RELEASE_LOG_DISABLED
    uint64_t logIdentifier() const;
    const Logger* loggerPtr() const;
    virtual ASCIILiteral logClassName() const = 0;
    NODELETE WTFLogChannel& logChannel() const;
#endif

protected:
#if HAVE(SPATIAL_TRACKING_LABEL)
    void updateSpatialTrackingLabel();
#endif

    PlaybackSessionInterfaceCocoa(PlaybackSessionModel&);
    WeakPtr<PlaybackSessionModel> m_playbackSessionModel;

    // CheckedPtr interface
    uint32_t checkedPtrCount() const final { return CanMakeCheckedPtr::checkedPtrCount(); }
    uint32_t checkedPtrCountWithoutThreadCheck() const final { return CanMakeCheckedPtr::checkedPtrCountWithoutThreadCheck(); }
    void incrementCheckedPtrCount() const final { CanMakeCheckedPtr::incrementCheckedPtrCount(); }
    void decrementCheckedPtrCount() const final { CanMakeCheckedPtr::decrementCheckedPtrCount(); }
    void setDidBeginCheckedPtrDeletion() final { CanMakeCheckedPtr::setDidBeginCheckedPtrDeletion(); }

    WeakPtr<VideoPresentationInterfaceCocoa> m_videoPresentationInterface;

private:
    std::optional<MediaPlayerIdentifier> m_playerIdentifier;
#if HAVE(SPATIAL_TRACKING_LABEL)
    String m_spatialTrackingLabel;
    String m_defaultSpatialTrackingLabel;
#endif
};

} // namespace WebCore

#endif // PLATFORM(COCOA) && HAVE(AVKIT)
