// Copyright (C) 2026 Apple Inc. All rights reserved.
//
// Redistribution and use in source and binary forms, with or without
// modification, are permitted provided that the following conditions
// are met:
// 1. Redistributions of source code must retain the above copyright
//    notice, this list of conditions and the following disclaimer.
// 2. Redistributions in binary form must reproduce the above copyright
//    notice, this list of conditions and the following disclaimer in the
//    documentation and/or other materials provided with the distribution.
//
// THIS SOFTWARE IS PROVIDED BY APPLE INC. AND ITS CONTRIBUTORS ``AS IS''
// AND ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO,
// THE IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR
// PURPOSE ARE DISCLAIMED. IN NO EVENT SHALL APPLE INC. OR ITS CONTRIBUTORS
// BE LIABLE FOR ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL, EXEMPLARY, OR
// CONSEQUENTIAL DAMAGES (INCLUDING, BUT NOT LIMITED TO, PROCUREMENT OF
// SUBSTITUTE GOODS OR SERVICES; LOSS OF USE, DATA, OR PROFITS; OR BUSINESS
// INTERRUPTION) HOWEVER CAUSED AND ON ANY THEORY OF LIABILITY, WHETHER IN
// CONTRACT, STRICT LIABILITY, OR TORT (INCLUDING NEGLIGENCE OR OTHERWISE)
// ARISING IN ANY WAY OUT OF THE USE OF THIS SOFTWARE, EVEN IF ADVISED OF
// THE POSSIBILITY OF SUCH DAMAGE.

#if HAVE_SWIFT_MEDIA_FRAMEWORK

import CoreMedia
import Foundation
import WebKit_Internal
import wtf

// C++ calls this on the main thread, through PlaybackSessionInterfaceSwiftMedia::playbackSession(), which requires the main thread capability.
// FIXME: <rdar://193738752> Make this class @MainActor once doing so is allowed on @_expose(Cxx) classes.
@_expose(Cxx)
final class WebPlaybackSession {
    private let engine: WebPlaybackSessionEngine

    // Borrowing, because the C++ caller keeps its own reference to the timebase; the engine keeps a copy.
    init(weakInterface: WebKit.WeakPlaybackSessionInterface, timebase: borrowing CMTimebase) {
        engine = WebPlaybackSessionEngine(timebase: copy timebase)
        engine.weakInterface = weakInterface
    }

    // WebKit sends UInt64.max when nothing is selected, which no Int can hold.
    private static func index(_ value: UInt64) -> Int? {
        Int(exactly: value)
    }

    func invalidate() {
        engine.invalidate()
    }

    func stateForTesting() -> WebKit.WebPlaybackSessionState {
        engine.currentState()
    }

    // MARK: Playback state

    func durationChanged(_ duration: Double) {
        engine.setDuration(duration)
    }

    func currentTimeChanged(_ currentTime: Double, _ anchorTime: Double) {
        engine.setCurrentTime(currentTime, anchorTime: anchorTime)
    }

    func rateChanged(_ playing: Bool, _ stalled: Bool, _ playbackRate: Double) {
        engine.setPlaying(playing, stalled: stalled, playbackRate: playbackRate)
    }

    func seekableRangesChanged(_ ranges: WebKit.WebPlaybackSessionTimeRanges, _ liveUpdateInterval: Double) {
        // WTF::Vector arguments go through Array first, because Vector's own C++ map() hides Sequence.map.
        engine.setSeekableRanges(Array(ranges).map { (start: $0.start, end: $0.end) }, liveUpdateInterval: liveUpdateInterval)
    }

    func canPlayFastReverseChanged(_ canPlayFastReverse: Bool) {
        engine.setCanPlayFastReverse(canPlayFastReverse)
    }

    func audioOptionsChanged(_ options: WebKit.WebPlaybackSessionMediaOptions, _ selectedIndex: UInt64) {
        engine.setAudioOptions(Array(options).map(WebKitMediaOption.init), selectedIndex: Self.index(selectedIndex))
    }

    func legibleOptionsChanged(_ options: WebKit.WebPlaybackSessionMediaOptions, _ selectedIndex: UInt64) {
        engine.setLegibleOptions(Array(options).map(WebKitMediaOption.init), selectedIndex: Self.index(selectedIndex))
    }

    func audioSelectionChanged(_ selectedIndex: UInt64) {
        engine.setSelectedAudioIndex(Self.index(selectedIndex))
    }

    func legibleSelectionChanged(_ selectedIndex: UInt64) {
        engine.setSelectedLegibleIndex(Self.index(selectedIndex))
    }

    func mutedChanged(_ muted: Bool) {
        engine.setMuted(muted)
    }

    func volumeChanged(_ volume: Double) {
        engine.setVolume(volume)
    }

    func canSkipAdChanged(_ canSkipAd: Bool) {
        engine.setCanSkipAd(canSkipAd)
    }

    func metadataChanged(_ title: WTF.String, _ artist: WTF.String, _ artwork: CFData?) {
        engine.setMetadata(title: Swift.String(title), artist: Swift.String(artist), artwork: artwork as Data?)
    }
}

#endif // HAVE_SWIFT_MEDIA_FRAMEWORK
