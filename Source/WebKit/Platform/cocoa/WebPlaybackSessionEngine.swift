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

@_spi(MediaTime) import CoreMedia
import Foundation
import WebKit_Internal
import wtf
@_weakLinked @_spi(PlaybackModel) @_spi(MediaAsset) @_spi(MediaSelection) @_spi(MediaTarget) import SwiftMedia

// The global namespace also has WTF's MediaTime, which makes the name ambiguous here and in the code @PlaybackEngine generates.
typealias MediaTime = CoreMedia.MediaTime

extension PlaybackCommands {
    struct SkipAd: PlaybackCommand {
        typealias Input = Void
        let handler: (Input) -> Void
        let isDisabled: Bool

        init(handler: @escaping (Input) -> Void, isDisabled: Bool) {
            self.handler = handler
            self.isDisabled = isDisabled
        }
    }

    var skipAd: SkipAd? {
        get { self[SkipAd.self] }
        set { self[SkipAd.self] = newValue }
    }
}

extension PlaybackModel {
    // MediaView can't show a control for a client's custom command yet, so nothing calls this.
    func skipAd() {
        send(PlaybackCommands.SkipAd.self)
    }
}

// Not @MainActor: the conformance @PlaybackEngine generates would then have to be isolated to the main actor, which needs InferIsolatedConformances (SE-0470), a target-wide setting the other WebKitSwift files aren't written for.
@PlaybackEngine
final class WebPlaybackSessionEngine {
    @ObservationIgnored
    var weakInterface: WebKit.WeakPlaybackSessionInterface?

    @ModelProperty(\.isPlaying)
    var isPlaying = false
    @ModelProperty(\.isBuffering)
    var isBuffering = false
    @ModelProperty(\.playbackSpeed)
    var playbackSpeed: Double = 1
    @ModelProperty(\.isMuted)
    var isMuted = false
    @ModelProperty(\.volume)
    var volume: Double = 1
    // PlaybackSessionModel has no "has audio" signal. MediaView reads it only to decide whether to hide the system volume UI while inline, so reporting audio for a silent video is a harmless approximation.
    @ModelProperty(\.hasAudio)
    var hasAudio = true
    // Playhead equality is the timebase's identity, so re-anchoring it reports no change, and views have to sample the timebase to move.
    @ModelProperty(\.playhead)
    var playhead: PlaybackModel.Playhead
    @ModelProperty(\.timeRange)
    var timeRange = MediaTime.zero..<MediaTime.zero
    @ModelProperty(\.seekableRanges)
    var seekableRanges: [Range<MediaTime>] = []
    @ModelProperty(\.liveState)
    var liveState: PlaybackModel.LiveState? = nil
    @ModelProperty(\.normalizedPlaybackPosition)
    var normalizedPlaybackPosition: Double = 0
    @ModelProperty(\.currentItem)
    var currentItem: PlaybackModel.Item? = PlaybackModel.Item(id: .init("HTMLMediaElement"), phase: .ready)
    @ModelProperty(\.audibleGroup)
    var audibleGroup = MediaSelectionGroup<AudibleMediaSelectionOption>(options: [], allowsEmptySelection: false)
    @ModelProperty(\.audibleSelection)
    var audibleSelection = MediaSelectionState<AudibleMediaSelectionOption>(option: .doNotRender, reason: .automatic(.notYetDetermined))
    @ModelProperty(\.legibleGroup)
    var legibleGroup = MediaSelectionGroup<LegibleMediaSelectionOption>(options: [], allowsEmptySelection: false)
    @ModelProperty(\.legibleSelection)
    var legibleSelection = MediaSelectionState<LegibleMediaSelectionOption>(option: .doNotRender, reason: .automatic(.notYetDetermined))

    private(set) var canPlayFastReverse = false
    private(set) var canSkipAd = false
    private(set) var audioOptions = MappedOptions<AudibleMediaSelectionOption>()
    private(set) var legibleOptions = MappedOptions<LegibleMediaSelectionOption>()

    @ObservationIgnored
    private let timebase: CMTimebase
    @ObservationIgnored
    private var targetSource: MediaTarget.Source?
    @ObservationIgnored
    private var duration: Double = 0
    @ObservationIgnored
    private var seekableEnd: Double = 0
    @ObservationIgnored
    private var liveUpdateInterval: Double = 0
    @ObservationIgnored
    private var effectiveRate: Double = 0

    // `timebase` must run on the host time clock, whose ticks are the ones PlaybackSessionModelContext stamps anchorTime with.
    init(timebase: CMTimebase) {
        self.timebase = timebase
        playhead = PlaybackModel.Playhead(timebase: timebase)
    }

    func makeCommands(_ commands: inout PlaybackCommands) {
        // The handlers are formed on the main actor and aren't @Sendable, so they run there, as the AVPlayer engine's do.
        commands.play = .perform { [weak self] in self?.forward { $0.play() } }
        commands.pause = .perform { [weak self] in self?.forward { $0.pause() } }
        commands.setPlaybackSpeed = .perform { [weak self] rate in self?.forward { $0.setPlaybackRate(rate) } }
        commands.setVolume = .perform { [weak self] volume in self?.forward { $0.setVolume(volume) } }
        commands.setMuted = .perform { [weak self] muted in self?.forward { $0.setMuted(muted) } }

        let isSeekable = !seekableRanges.isEmpty
        commands.seek = PlaybackCommands.Seek.perform { [weak self] target in self?.seek(to: target) }
            .disabled(!isSeekable)
        commands.scrub = PlaybackCommands.Scrub.perform { [weak self] phase in self?.scrub(phase) }
            .disabled(!isSeekable)

        // SwiftMedia's scan carries a speed, which WebKit's beginScanning can't take.
        commands.scanForward = .perform { [weak self] phase in self?.scan(phase, forward: true) }
        if canPlayFastReverse {
            commands.scanBackward = .perform { [weak self] phase in self?.scan(phase, forward: false) }
        }

        if !audioOptions.group.options.isEmpty {
            commands.selectAudibleOption = .perform { [weak self] option in
                guard let self, let index = audioOptions.webKitIndex(of: option) else { return }
                forward { $0.selectAudioMediaOption(UInt64(index)) }
            }
        }
        if !legibleOptions.group.options.isEmpty {
            commands.selectLegibleOption = .perform { [weak self] option in
                guard let self, let index = legibleOptions.webKitIndex(of: option) else { return }
                forward { $0.selectLegibleMediaOption(UInt64(index)) }
            }
        }
        // WebKit expresses "automatic" as a pseudo-option in the legible list rather than as a command.
        if let autoIndex = legibleOptions.autoIndex {
            commands.selectLegibleAutomatically = .perform { [weak self] in
                self?.forward { $0.selectLegibleMediaOption(UInt64(autoIndex)) }
            }
        }

        commands.skipAd = PlaybackCommands.SkipAd.perform { [weak self] in self?.forward { $0.skipAd() } }
            .disabled(!canSkipAd)

        // Not offered: SeekToDate (no date mapping crosses the IPC boundary), SkipToNextItem / SkipToPreviousItem (a media element has one item).
    }

    func attach(_ targetSource: MediaTarget.Source) {
        self.targetSource = targetSource
    }

    func detach(_ targetSource: MediaTarget.Source) {
        if self.targetSource === targetSource {
            self.targetSource = nil
        }
    }

    // `_modelConnection` and `_reportCurrentState()` are generated by `@PlaybackEngine`.

    func setDuration(_ duration: Double) {
        self.duration = duration
        updateTimeRange()
    }

    func setCurrentTime(_ time: Double, anchorTime: Double) {
        guard let mediaTime = MediaTime(finiteSeconds: time), let anchor = MediaTime(finiteSeconds: anchorTime) else { return }
        CMTimebaseSetRateAndAnchorTime(timebase, rate: effectiveRate, anchorTime: CMTime(mediaTime), immediateSourceTime: CMTime(anchor))

        if duration.isFinite, duration > 0 {
            normalizedPlaybackPosition = min(max(time / duration, 0), 1)
        }
        if !duration.isFinite {
            // A WebKit policy, not SwiftMedia's: within two playlist refreshes of the end of the seekable window counts as live.
            let tolerance = max(liveUpdateInterval * 2, 1)
            liveState = PlaybackModel.LiveState(isAtEdge: seekableEnd - time <= tolerance, isBroadcast: true)
        }
    }

    func setPlaying(_ playing: Bool, stalled: Bool, playbackRate: Double) {
        effectiveRate = playing && !stalled ? playbackRate : 0
        CMTimebaseSetRate(timebase, rate: effectiveRate)
        isPlaying = playing
        isBuffering = stalled
        playbackSpeed = playbackRate
    }

    func invalidate() {
        weakInterface = nil
    }

    func currentState() -> WebKit.WebPlaybackSessionState {
        var state = WebKit.WebPlaybackSessionState()
        state.isPlaying = isPlaying
        state.isBuffering = isBuffering
        state.isMuted = isMuted
        state.hasAudio = hasAudio
        state.canPlayFastReverse = canPlayFastReverse
        state.canSkipAd = canSkipAd
        state.isLive = liveState != nil
        state.isLiveAtEdge = liveState?.isAtEdge ?? false
        state.playbackSpeed = playbackSpeed
        state.volume = volume
        state.normalizedPlaybackPosition = normalizedPlaybackPosition
        state.timeRangeStart = timeRange.lowerBound.seconds
        state.timeRangeEnd = timeRange.upperBound.seconds
        state.playheadTime = CMTimebaseGetTime(timebase).seconds
        state.playheadRate = CMTimebaseGetRate(timebase)
        state.seekableRangeCount = Int64(seekableRanges.count)
        state.audioOptionCount = Int64(audioOptions.group.options.count)
        state.audioSelectedIndex = Self.webKitIndex(audioOptions.webKitIndex(of: audibleSelection.option))
        state.legibleOptionCount = Int64(legibleOptions.group.options.count)
        state.legibleSelectedIndex = Self.webKitIndex(legibleOptions.webKitIndex(of: legibleSelection.option))
        state.legibleSelectionIsAutomatic = legibleSelection.reason.isAutomatic
        return state
    }

    private static func webKitIndex(_ index: Int?) -> WebKit.WebPlaybackSessionIndex {
        guard let index else { return nil }
        return WebKit.WebPlaybackSessionIndex(Int64(index))
    }

    func setSeekableRanges(_ ranges: [(start: Double, end: Double)], liveUpdateInterval: Double) {
        self.liveUpdateInterval = liveUpdateInterval
        seekableEnd = ranges.last?.end ?? 0
        seekableRanges = ranges.compactMap { range -> Range<MediaTime>? in
            guard let start = MediaTime(finiteSeconds: range.start), let end = MediaTime(finiteSeconds: range.end), start <= end else {
                return nil
            }
            return start..<end
        }
        updateTimeRange()
    }

    func setCanPlayFastReverse(_ canPlayFastReverse: Bool) {
        self.canPlayFastReverse = canPlayFastReverse
    }

    func setCanSkipAd(_ canSkipAd: Bool) {
        self.canSkipAd = canSkipAd
    }

    func setMuted(_ muted: Bool) {
        isMuted = muted
    }

    func setVolume(_ newVolume: Double) {
        volume = newVolume
    }

    func setAudioOptions(_ options: [WebKitMediaOption], selectedIndex: Int?) {
        audioOptions = MappedOptions(webKitOptions: options, allowsEmptySelection: false) { option in
            AudibleMediaSelectionOption(language: option.language)
        }
        audibleGroup = audioOptions.group
        setSelectedAudioIndex(selectedIndex)
    }

    func setLegibleOptions(_ options: [WebKitMediaOption], selectedIndex: Int?) {
        legibleOptions = MappedOptions(webKitOptions: options, allowsEmptySelection: true) { option in
            // SwiftMedia names an option from its language and characteristics only, so WebKit's displayName, and a label that tells two tracks apart, are lost.
            var characteristics: Set<MediaCharacteristic> = []
            if option.mediaType == .captions {
                characteristics = [.transcribesSpokenDialogForAccessibility, .describesMusicAndSoundForAccessibility]
            }
            return LegibleMediaSelectionOption(language: option.language, characteristics: characteristics)
        }
        legibleGroup = legibleOptions.group
        setSelectedLegibleIndex(selectedIndex)
    }

    func setSelectedAudioIndex(_ index: Int?) {
        guard let index, let option = audioOptions.option(atWebKitIndex: index) else { return }
        // WebKit doesn't say whether the user or the automatic selection chose a track.
        audibleSelection = MediaSelectionState(option: option, reason: .manual(.application))
    }

    func setSelectedLegibleIndex(_ index: Int?) {
        guard let index else { return }
        if index == legibleOptions.autoIndex {
            // "Auto" is selected, but WebKit doesn't say which track automatic selection presents, so there is nothing to show as selected.
            legibleSelection = MediaSelectionState(option: .doNotRender, reason: .automatic(.notYetDetermined))
            return
        }
        guard let option = legibleOptions.option(atWebKitIndex: index) else { return }
        legibleSelection = MediaSelectionState(option: option, reason: .manual(.application))
    }

    func setMetadata(title: String?, artist: String?, artwork: Data?) {
        currentItem = PlaybackModel.Item(
            id: .init("HTMLMediaElement"),
            metadata: PlaybackModel.Metadata(title: title, artist: artist, artwork: artwork),
            phase: .ready
        )
    }

    private func seek(to target: PlaybackCommands.SeekTarget) {
        let seconds: Double
        switch target {
        case .absolute(let time):
            seconds = time.seconds
        case .relative(let offset):
            seconds = CMTimebaseGetTime(timebase).seconds + offset.seconds
        @unknown default:
            return
        }
        forward { $0.seekToTime(seconds) }
    }

    private func scrub(_ phase: PlaybackCommands.ScrubPhase) {
        switch phase {
        case .began:
            forward { $0.beginScrubbing() }
        case .changed(let time):
            forward { $0.fastSeekToTime(time.seconds) }
        case .ended(let time):
            forward {
                $0.seekToTime(time.seconds)
                $0.endScrubbing()
            }
        }
    }

    private func scan(_ phase: PlaybackCommands.ScanPhase, forward isForward: Bool) {
        switch phase {
        case .began:
            if isForward {
                forward { $0.beginScanningForward() }
            } else {
                forward { $0.beginScanningBackward() }
            }
        case .changed:
            break
        case .ended:
            forward { $0.endScanning() }
        }
    }

    private func updateTimeRange() {
        if duration.isFinite, let end = MediaTime(finiteSeconds: duration) {
            timeRange = MediaTime.zero..<end
            liveState = nil
            return
        }
        // Live content: the timeline is the seekable window, which moves as the window slides (PlaybackModel's open item on live normalizedPlaybackPosition).
        timeRange = lastSeekableWindow() ?? MediaTime.zero..<MediaTime.zero
    }

    private func lastSeekableWindow() -> Range<MediaTime>? {
        guard let start = MediaTime(finiteSeconds: max(seekableEnd - liveUpdateInterval * 3, 0)),
            let end = MediaTime(finiteSeconds: seekableEnd), start < end
        else { return nil }
        return start..<end
    }

    private func forward(_ action: (WebKit.PlaybackSessionInterfaceSwiftMedia) -> Void) {
        guard let interface = weakInterface?.get() else { return }
        action(interface)
    }
}

// WebKit selects by index into the list it sent; SwiftMedia selects by option value, so the engine keeps the mapping both ways.
struct MappedOptions<Option: MediaSelectionOption> {
    private(set) var group = MediaSelectionGroup<Option>(options: [], allowsEmptySelection: false)
    private var webKitIndices: [Int] = []
    private(set) var offIndex: Int?
    private(set) var autoIndex: Int?

    init() {}

    init(webKitOptions: [WebKitMediaOption], allowsEmptySelection: Bool, makeOption: (WebKitMediaOption) -> Option) {
        var options: [Option] = []
        for (index, webKitOption) in webKitOptions.enumerated() {
            switch webKitOption.legibleType {
            case .off:
                offIndex = index
            case .auto:
                autoIndex = index
            case .regular, .on:
                options.append(makeOption(webKitOption))
                webKitIndices.append(index)
            @unknown default:
                break
            }
        }
        // A group that allows an empty selection appends .doNotRender as its last option, which stands for WebKit's "Off".
        group = MediaSelectionGroup(options: options, allowsEmptySelection: allowsEmptySelection && offIndex != nil)
    }

    func webKitIndex(of option: Option) -> Int? {
        if option == .doNotRender {
            return offIndex
        }
        // Equal options are indistinguishable, so this finds the first.
        guard let position = group.options.firstIndex(of: option), position < webKitIndices.count else { return nil }
        return webKitIndices[position]
    }

    func option(atWebKitIndex index: Int) -> Option? {
        if index == offIndex {
            return .doNotRender
        }
        guard let position = webKitIndices.firstIndex(of: index) else { return nil }
        return group.options[position]
    }
}

struct WebKitMediaOption {
    // The raw values are those of WebCore::MediaSelectionOption::MediaType and LegibleType.
    enum MediaType: UInt8 { case unknown, audio, subtitles, captions, metadata }
    enum LegibleType: UInt8 { case regular, off, on, auto }

    let mediaType: MediaType
    let legibleType: LegibleType
    let languageTag: String

    init(_ option: WebKit.WebPlaybackSessionMediaOption) {
        mediaType = MediaType(rawValue: option.mediaType) ?? .unknown
        legibleType = LegibleType(rawValue: option.legibleType) ?? .regular
        languageTag = Swift.String(option.languageTag) ?? ""
    }

    var language: Locale.Language? {
        languageTag.isEmpty ? nil : Locale.Language(identifier: languageTag)
    }
}

extension MediaSelectionReason {
    fileprivate var isAutomatic: Bool {
        if case .automatic = self {
            return true
        }
        return false
    }
}

extension MediaTime {
    /// MediaTime(seconds:) traps on NaN and infinity, both of which HTMLMediaElement uses (an unknown or live duration).
    init?(finiteSeconds seconds: Double) {
        guard seconds.isFinite else { return nil }
        self.init(seconds: seconds)
    }
}

extension CMTime {
    // FIXME: <rdar://192926059> Drop once CoreMedia offers the MediaTime conversion as SPI.
    fileprivate init(_ mediaTime: MediaTime) {
        self.init(
            value: mediaTime.value,
            timescale: mediaTime.timescale,
            flags: mediaTime.hasBeenRounded ? [.valid, .hasBeenRounded] : [.valid],
            epoch: 0
        )
    }
}

#endif // HAVE_SWIFT_MEDIA_FRAMEWORK
