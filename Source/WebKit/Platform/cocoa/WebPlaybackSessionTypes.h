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

#if HAVE(SWIFT_MEDIA_FRAMEWORK)

#include <optional>
#include <wtf/Vector.h>
#include <wtf/WeakPtr.h>
#include <wtf/text/WTFString.h>

namespace WebKit {

class PlaybackSessionInterfaceSwiftMedia;

// The fields of a WebCore::MediaSelectionOption that the Swift session uses. The types are raw values, because Swift defines its own enums for them.
struct WebPlaybackSessionMediaOption {
    uint8_t mediaType;
    uint8_t legibleType;
    String languageTag;
};

// A seekable range in seconds, which is how the Swift session's model measures time.
struct WebPlaybackSessionTimeRange {
    double start;
    double end;
};

// Swift can name a template specialization only through a typedef.
using WebPlaybackSessionMediaOptions = Vector<WebPlaybackSessionMediaOption>;
using WebPlaybackSessionTimeRanges = Vector<WebPlaybackSessionTimeRange>;

// A WebKit media selection index, or none.
using WebPlaybackSessionIndex = std::optional<int64_t>;

// What the session's engine reports to MediaView, for tests. The engine fills it in; indexes are WebKit's.
struct WebPlaybackSessionState {
    bool isPlaying { false };
    bool isBuffering { false };
    bool isMuted { false };
    bool hasAudio { false };
    bool canPlayFastReverse { false };
    bool canSkipAd { false };
    bool isLive { false };
    bool isLiveAtEdge { false };
    double playbackSpeed { 0 };
    double volume { 0 };
    double normalizedPlaybackPosition { 0 };
    double timeRangeStart { 0 };
    double timeRangeEnd { 0 };
    double playheadTime { 0 };
    double playheadRate { 0 };
    int64_t seekableRangeCount { 0 };
    int64_t audioOptionCount { 0 };
    WebPlaybackSessionIndex audioSelectedIndex;
    int64_t legibleOptionCount { 0 };
    WebPlaybackSessionIndex legibleSelectedIndex;
    bool legibleSelectionIsAutomatic { false };
};

// A Swift-supported representation of a WeakPtr, to allow the WebPlaybackSession to hold a non-owning reference to a PlaybackSessionInterfaceSwiftMedia.
class WeakPlaybackSessionInterface {
public:
    explicit WeakPlaybackSessionInterface(PlaybackSessionInterfaceSwiftMedia&);

    PlaybackSessionInterfaceSwiftMedia* get() const;

private:
    WeakPtr<PlaybackSessionInterfaceSwiftMedia> m_interface;
};

} // namespace WebKit

#endif // HAVE(SWIFT_MEDIA_FRAMEWORK)
