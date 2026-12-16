/*
 * Copyright (C) 2020-2026 Apple Inc. All rights reserved.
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

#include <WebCore/MediaPlayerEnums.h>
#include <WebCore/MediaSessionIdentifier.h>
#include <WebCore/MediaUniqueIdentifier.h>
#include <WebCore/NativeImage.h>
#include <WebCore/PageIdentifier.h>
#include <WebCore/PlatformMediaSessionTypes.h>
#include <wtf/MonotonicTime.h>
#include <wtf/URL.h>
#include <wtf/Vector.h>
#include <wtf/WallTime.h>
#include <wtf/text/WTFString.h>

namespace WebCore {

class ShareableBitmap;

struct NowPlayingInfoArtwork {
    String src;
    String mimeType;
    RefPtr<NativeImage> image;

    WEBCORE_EXPORT RefPtr<ShareableBitmap> shareableBitmap() const;
    WEBCORE_EXPORT static NowPlayingInfoArtwork fromIPCData(String&& src, String&& mimeType, RefPtr<ShareableBitmap>&&);

    bool operator==(const NowPlayingInfoArtwork& other) const
    {
        return src == other.src && mimeType == other.mimeType;
    }
};

struct NowPlayingMetadata {
    String title;
    String artist;
    String album;
    String sourceApplicationIdentifier;
    std::optional<NowPlayingInfoArtwork> artwork;

    friend bool operator==(const NowPlayingMetadata&, const NowPlayingMetadata&) = default;
};

struct NowPlayingInfo {
    NowPlayingMetadata metadata;
    uint64_t updateTime { 0 };
    double duration { 0 };
    double currentTime { 0 };
    double rate { 1.0 };
    bool supportsSeeking { false };
    Markable<MediaUniqueIdentifier> uniqueIdentifier;
    bool isPlaying { false };
    bool allowsNowPlayingControlsVisibility { false };
    bool isVideo { false };
    MediaPlayerEnums::VideoFullscreenMode fullscreenMode { MediaPlayerEnums::VideoFullscreenModeNone };

    friend bool operator==(const NowPlayingInfo&, const NowPlayingInfo&) = default;
};

struct NowPlayingCandidateState {
    std::optional<PageIdentifier> pageIdentifier;
    std::optional<WallTime> mostRecentUserInteractionTime;
    MediaSessionIdentifier sessionIdentifier;
    PlatformMediaSessionMediaType presentationType { PlatformMediaSessionMediaType::None };
    bool isLargeEnoughForMainContent { false };
    bool isPlaying { false };

    friend bool operator==(const NowPlayingCandidateState&, const NowPlayingCandidateState&) = default;
};

struct NowPlayingAudioVideoCandidate {
    std::optional<MonotonicTime> mostRecentUserInteractionTime;
    bool isLargeEnoughForMainContent { false };
    bool isVisibleInViewportOrFullscreen { false };
    bool isPlayingAudio { false };
};

// With site isolation each process sees only its own frames' media. This is what the UI process needs from each one
// to make the same Now Playing choice a single process would make for the whole page.
struct NowPlayingSelectionState {
    std::optional<NowPlayingAudioVideoCandidate> bestAudioVideoCandidate;
    bool hasEligibleAudioVideoSession { false };
    bool hasNonCandidateThatMayBeConfusedWithMainContent { false };
    bool hasPlayingWebAudioSession { false };
};

} // namespace WebCore
