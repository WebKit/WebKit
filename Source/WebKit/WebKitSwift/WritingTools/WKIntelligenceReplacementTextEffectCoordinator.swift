// Copyright (C) 2024-2025 Apple Inc. All rights reserved.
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

#if ENABLE_WRITING_TOOLS

import Foundation
import WebKit
@_spi(Private) import WebKit

#if USE_APPLE_INTERNAL_SDK
@_spiOnly import WritingTools
#else
@_spiOnly import WritingTools_SPI
#endif

#if WTF_PLATFORM_MAC
#if USE_APPLE_INTERNAL_SDK
@_weakLinked import WritingToolsUI_Private._WTTextEffectView
#else
@_weakLinked import WritingToolsUI_Private_SPI
#endif // USE_APPLE_INTERNAL_SDK
#endif // WTF_PLATFORM_MAC

// MARK: Implementation

@objc
@implementation
extension WKIntelligenceReplacementTextEffectCoordinator {
    private struct ReplacementOperationRequest {
        let processedRange: Range<Int>
        let finished: Bool
        let characterDelta: Int
        let operation: (@concurrent () async -> Void)
    }

    private enum ReplacementState: Equatable {
        case idle
        case animating(PlatformIntelligenceTextEffectID)
        case completing(PlatformIntelligenceTextEffectID)
        case flushing
    }

    @MainActor
    private final class ReplacementStateBox {
        var value: ReplacementState = .idle
    }

    @nonobjc
    final private let delegate: (any WKIntelligenceTextEffectCoordinatorDelegate)
    @nonobjc
    final private lazy var viewManager = IntelligenceTextEffectViewManager(
        source: self,
        contentView: self.delegate.view(forIntelligenceTextEffectCoordinator: self)
    )

    @nonobjc
    final private var sessionGeneration: UInt64 = 0
    @nonobjc
    final private var processedRangeOffset = 0
    @nonobjc
    final private var contextRange: Range<Int>? = nil

    @nonobjc
    final private let replacementStateBox = ReplacementStateBox()

    @nonobjc
    final private var replacementState: ReplacementState {
        get { self.replacementStateBox.value }
        set { self.replacementStateBox.value = newValue }
    }

    // Maintain a pending replacement queue to ensure that no matter how many batches of replacements are received,
    // there is only ever one ongoing effect at a time.
    @nonobjc
    final private var pendingReplacements: [ReplacementOperationRequest] = []

    // If there are still pending replacements/animations when the user has accepted or rejected the Writing Tools
    // suggestions, they first need to all be flushed out and invoked so that the state is not incomplete, and then
    // the acceptance/rejection can properly occur.
    @nonobjc
    final private var pendingFlushCompletions: [@MainActor () -> Void] = []

    var hasActiveEffects: Bool {
        viewManager.hasActiveEffects
    }

    class func characterDelta(forReceivedSuggestions suggestions: [WTTextSuggestion]) -> Int {
        suggestions.reduce(0) { partialResult, suggestion in
            partialResult + (suggestion.replacement.count - suggestion.originalRange.length)
        }
    }

    // The initializer is required to be `public`, but the class itself is `internal` so this is not API.
    // swift-format-ignore: AllPublicDeclarationsHaveDocumentation
    public required init(delegate: any WKIntelligenceTextEffectCoordinatorDelegate) {
        self.delegate = delegate
    }

    @objc(startAnimationForRange:completion:)
    func startAnimation(for range: NSRange, completion: @MainActor @Sendable @escaping () -> Void) {
        let staleFlushCompletions = self.reset()

        self.viewManager.assertPonderingEffectIsInactive()
        self.viewManager.assertReplacementEffectIsInactive()

        guard let contextRange = Range(range) else {
            assertionFailure("Intelligence text effect coordinator: Unable to create Swift.Range from NSRange \(range)")
            for staleCompletion in staleFlushCompletions {
                staleCompletion()
            }
            completion()
            return
        }

        self.contextRange = contextRange

        let chunk = IntelligenceTextEffectChunk.Pondering(range: contextRange)
        let effect = PlatformIntelligencePonderingTextEffect(chunk: chunk as IntelligenceTextEffectChunk)
        self.viewManager.preparePonderingEffect(effect)

        Task { @MainActor in
            for staleCompletion in staleFlushCompletions {
                staleCompletion()
            }
            await self.viewManager.presentPonderingEffect(effect)
            completion()
        }
    }

    @objc(requestReplacementWithProcessedRange:finished:characterDelta:operation:completion:)
    func requestReplacement(
        withProcessedRange processedRange: NSRange,
        finished: Bool,
        characterDelta: Int,
        operation: @MainActor @Sendable @escaping (@MainActor @Sendable @escaping () -> Void) -> Void,
        completion: @MainActor @Sendable @escaping () -> Void
    ) {
        guard let range = Range(processedRange) else {
            assertionFailure("Intelligence text effect coordinator: Unable to create Swift.Range from NSRange \(processedRange)")
            completion()
            return
        }

        let asyncBlock = async(operation)
        let request = Self.ReplacementOperationRequest(
            processedRange: range,
            finished: finished,
            characterDelta: characterDelta,
            operation: asyncBlock
        )

        if self.replacementState == .idle {
            let effect = self.makeReplacementEffect(using: request)
            let generation = self.sessionGeneration
            self.replacementState = .animating(effect.id)
            self.viewManager.prepareReplacementEffect(effect)

            Task { @MainActor in
                await self.presentReplacementAnimation(effect, generation: generation)
                completion()
            }
        } else {
            self.pendingReplacements.append(request)
            completion()
        }
    }

    @objc(flushReplacementsWithCompletionHandler:)
    func flushReplacements(completionHandler: @MainActor @Sendable @escaping () -> Void) {
        // If no replacement is active or pending, there's nothing to flush, so just remove active effects immediately.
        if self.replacementState == .idle {
            let generation = self.sessionGeneration
            Task { @MainActor in
                if self.sessionGeneration == generation {
                    await self.removeActiveEffects()
                }
                completionHandler()
            }
            return
        }

        // This can't be performed immediately since a replacement animation may be ongoing, and they are not interruptible.
        // So instead, store the completion handler so that once the current replacement completes, the actual flush can occur.
        self.pendingFlushCompletions.append(completionHandler)
    }

    @objc(restoreSelectionAcceptedReplacements:completionHandler:)
    func restoreSelectionAcceptedReplacements(_ acceptedReplacements: Bool, completionHandler: @MainActor @Sendable @escaping () -> Void) {
        Task { @MainActor in
            await self.restoreSelection(acceptedReplacements: acceptedReplacements)
            completionHandler()
        }
    }

    @objc(hideEffectsWithCompletionHandler:)
    func hideEffects(completionHandler: @MainActor @Sendable @escaping () -> Void) {
        Task { @MainActor in
            await self.viewManager.hideEffects()
            completionHandler()
        }
    }

    @objc(showEffectsWithCompletionHandler:)
    func showEffects(completionHandler: @MainActor @Sendable @escaping () -> Void) {
        Task { @MainActor in
            await self.viewManager.showEffects()
            completionHandler()
        }
    }

    @nonobjc
    final private func restoreSelection(acceptedReplacements: Bool) async {
        guard let contextRange = self.contextRange else {
            assertionFailure()
            return
        }

        let upperBound = max(contextRange.lowerBound, contextRange.upperBound + self.processedRangeOffset)
        let range = acceptedReplacements ? contextRange.lowerBound..<upperBound : contextRange
        await self.delegate.intelligenceTextEffectCoordinator(self, setSelectionFor: NSRange(range))
    }

    @nonobjc
    final private func removeActiveEffects() async {
        await self.viewManager.removeActiveEffects()
    }

    @nonobjc
    final private func makeReplacementEffect(
        using request: WKIntelligenceReplacementTextEffectCoordinator.ReplacementOperationRequest
    ) -> PlatformIntelligenceReplacementTextEffect<IntelligenceTextEffectChunk> {
        let processedRange = request.processedRange
        let processedRangeRelativeToCurrentText =
            (processedRange.lowerBound + self.processedRangeOffset)..<(processedRange.upperBound + self.processedRangeOffset)

        let chunk = IntelligenceTextEffectChunk.Replacement(
            range: processedRangeRelativeToCurrentText,
            finished: request.finished,
            characterDelta: request.characterDelta,
            replacement: request.operation
        )

        return PlatformIntelligenceReplacementTextEffect(chunk: chunk as IntelligenceTextEffectChunk)
    }

    @nonobjc
    final private func presentReplacementAnimation(
        _ effect: PlatformIntelligenceReplacementTextEffect<IntelligenceTextEffectChunk>,
        generation: UInt64
    ) async {
        guard self.sessionGeneration == generation, case .animating(effect.id) = self.replacementState else {
            return
        }

        // Start the replacement effect while the pondering effect is still ongoing, so that it can perform
        // the async replacement without it being visible to the user and without any flickering.
        let didAdd = await self.viewManager.presentReplacementEffect(effect)

        guard self.sessionGeneration == generation else {
            return
        }

        if let chunk = effect.chunk as? IntelligenceTextEffectChunk.Replacement, chunk.didPerformReplacement {
            self.processedRangeOffset += chunk.characterDelta
        }

        if !didAdd && !effect.isCancelled {
            // If the platform view could not start the replacement effect (for example, when generating the
            // destination preview returned nil), clear any pondering effect, restore visibility, and run
            // completion so pending replacements and flush waiters do not wedge.
            await self.viewManager.setActivePonderingEffect(nil)
            await self.updateTextChunkVisibility(effect.chunk, visible: true, force: true)
            await self.replacementEffectDidComplete(effect)
        }
    }

    @nonobjc
    final private func startNextPendingReplacement(generation: UInt64) async {
        guard self.sessionGeneration == generation, !self.pendingReplacements.isEmpty else {
            self.replacementState = .idle
            return
        }

        let next = self.pendingReplacements.removeFirst()
        let effect = self.makeReplacementEffect(using: next)
        self.replacementState = .animating(effect.id)
        self.viewManager.prepareReplacementEffect(effect)

        await self.presentReplacementAnimation(effect, generation: generation)
    }

    @nonobjc
    final private func reset() -> [@MainActor () -> Void] {
        self.sessionGeneration &+= 1
        self.viewManager.reset()

        self.processedRangeOffset = 0
        self.contextRange = nil
        self.replacementState = .idle
        self.pendingReplacements = []

        let flushCompletions = self.pendingFlushCompletions
        self.pendingFlushCompletions = []
        return flushCompletions
    }
}

// MARK: WKIntelligenceReplacementTextEffectCoordinator + IntelligenceTextEffectViewManager.Delegate conformance

extension WKIntelligenceReplacementTextEffectCoordinator: IntelligenceTextEffectViewManagerDelegate {
    func updateTextChunkVisibility(_ chunk: IntelligenceTextEffectChunk, visible: Bool, force: Bool) async {
        if chunk is IntelligenceTextEffectChunk.Pondering && visible && !force {
            // Typically, if `chunk` is part of a pondering effect, this delegate method will get called with `visible == true`
            // once the pondering effect is removed. However, instead of performing that logic here, it is done in `setActivePonderingEffect`
            // instead.
            //
            // This effectively makes this function synchronous in this case.
            return
        }

        guard !self.viewManager.suppressEffectView else {
            // If the effect view is currently suppressed, WTUI will still request making the text not visible since it does not know
            // it is hidden. However, this needs to not happen since the effect view is hidden and the underlying text needs to remain visible.
            return
        }

        await self.delegate.intelligenceTextEffectCoordinator(
            self,
            updateTextVisibilityFor: NSRange(chunk.range),
            visible: visible,
            identifier: chunk.id
        )
    }
}

// MARK: WKIntelligenceReplacementTextEffectCoordinator + PlatformIntelligenceTextEffectViewSource conformance

extension WKIntelligenceReplacementTextEffectCoordinator: PlatformIntelligenceTextEffectViewSource {
    func textPreview(for chunk: IntelligenceTextEffectChunk) async -> PlatformTextPreview? {
        let previews = await self.delegate.intelligenceTextEffectCoordinator(self, textPreviewsFor: NSRange(chunk.range))
        return platformTextPreview(from: previews)
    }

    func updateTextChunkVisibility(_ chunk: Chunk, visible: Bool) async {
        await self.updateTextChunkVisibility(chunk, visible: visible, force: false)
    }

    func performReplacementAndGeneratePreview(
        for chunk: IntelligenceTextEffectChunk,
        effect: PlatformIntelligenceReplacementTextEffect<IntelligenceTextEffectChunk>
    ) async -> (PlatformTextPreview?, remainder: PlatformContentPreview?) {
        guard let chunk = chunk as? IntelligenceTextEffectChunk.Replacement else {
            fatalError()
        }

        guard !effect.isCancelled else {
            return (nil, nil)
        }

        guard let contextRange = self.contextRange else {
            assertionFailure(
                "Intelligence text effect coordinator: Invariant failed (replacement effect will begin without a context range)"
            )
            return (nil, nil)
        }

        // Create a preview of the original text, covering the range that starts from the end of this replacement chunk to the end
        // of the entire context range, with any prior replacement offsets taken into account.

        let remainderEnd = max(chunk.range.upperBound, contextRange.upperBound + self.processedRangeOffset)
        let remainderRangeBeforeReplacement = chunk.range.upperBound..<remainderEnd
        let contentPreview = await self.delegate.intelligenceTextEffectCoordinator(
            self,
            contentPreviewFor: NSRange(remainderRangeBeforeReplacement)
        )
        guard !effect.isCancelled else {
            return (nil, nil)
        }

        let remainderPreview = PlatformContentPreview(
            previewImage: contentPreview.previewImage,
            presentationFrame: contentPreview.presentationFrame
        )

        let characterDelta = chunk.characterDelta

        await chunk.replacement()
        chunk.didPerformReplacement = true
        chunk.range = chunk.range.lowerBound..<max(chunk.range.lowerBound, chunk.range.upperBound + characterDelta)

        guard !effect.isCancelled else {
            return (nil, nil)
        }

        // At this point, the resolved end of the entire context range is `contextRange.upperBound + self.processedRangeOffset + characterDelta`
        // until `processedRangeOffset` gets updated after the replacement effect actually starts.

        // If there is an active pondering effect ongoing that predated the replacement, adjust its range to account
        // for the replacement character delta. This ensures that when the pondering effect ends, the semantic chunk
        // remains the same so that the text visibility is restored for the updated range.
        //
        // Additionally, the range's start offset can be truncated to now start at the end of the replacement range,
        // since the range [activePonderingEffect.chunk.range.lowerBound, chunk.range.upperBound] will be covered by
        // the replacement range so there's no need for the pondering effect to also try to affect it.
        self.viewManager.updateActivePonderingEffect { oldPonderingEffectRange in
            let upperBound = max(chunk.range.upperBound, oldPonderingEffectRange.upperBound + characterDelta)
            return chunk.range.upperBound..<upperBound
        }

        let previews = await self.delegate.intelligenceTextEffectCoordinator(self, textPreviewsFor: NSRange(chunk.range))
        guard !effect.isCancelled else {
            return (nil, nil)
        }

        #if WTF_PLATFORM_IOS_FAMILY
        let suggestionRects: [NSValue] = []
        #else
        let suggestionRects = await self.delegate.intelligenceTextEffectCoordinator(
            self,
            rectsForProofreadingSuggestionsIn: NSRange(chunk.range)
        )
        guard !effect.isCancelled else {
            return (nil, nil)
        }
        #endif

        let platformPreview = platformTextPreview(from: previews, suggestionRects: suggestionRects)
        return (platformPreview, remainder: remainderPreview)
    }

    func replacementEffectWillBegin(_ effect: PlatformIntelligenceReplacementTextEffect<IntelligenceTextEffectChunk>) async {
        guard let chunk = effect.chunk as? IntelligenceTextEffectChunk.Replacement else {
            fatalError()
        }

        guard !effect.isCancelled else {
            return
        }

        guard let contextRange = self.contextRange else {
            assertionFailure(
                "Intelligence text effect coordinator: Invariant failed (replacement effect will begin without a context range)"
            )
            return
        }

        // Hide the remaining text because the remainder text animation will be happening instead.
        //
        // The `upperBound` must include the sum of `self.processedRangeOffset + chunk.offset` because by this point, the
        // backing text has now been replaced, but `self.processedRangeOffset` hasn't been updated yet by `presentReplacementAnimation`.

        let lowerBound = effect.chunk.range.upperBound
        let upperBound = max(lowerBound, contextRange.upperBound + self.processedRangeOffset + chunk.characterDelta)

        let rangeToHide = lowerBound..<upperBound

        await self.delegate.intelligenceTextEffectCoordinator(
            self,
            updateTextVisibilityFor: NSRange(rangeToHide),
            visible: false,
            identifier: effect.chunk.id
        )
        guard !effect.isCancelled else {
            return
        }

        // Stop the current pondering effect, and then create a new pondering effect once the replacement effect is complete.
        await self.viewManager.setActivePonderingEffect(nil)
    }

    private func flushPendingReplacements(generation: UInt64) async {
        self.replacementState = .flushing

        // Apply any queued replacements immediately without effects and update the offset state.
        while !self.pendingReplacements.isEmpty {
            let request = self.pendingReplacements.removeFirst()
            await request.operation()
            guard self.sessionGeneration == generation else {
                return
            }
            self.processedRangeOffset += request.characterDelta
        }

        await self.removeActiveEffects()
        guard self.sessionGeneration == generation else {
            return
        }

        if !self.pendingReplacements.isEmpty {
            await self.flushPendingReplacements(generation: generation)
            return
        }

        let completions = self.pendingFlushCompletions
        self.pendingFlushCompletions = []
        self.replacementState = .idle

        for completion in completions {
            completion()
        }
    }

    func replacementEffectDidComplete(_ effect: PlatformIntelligenceReplacementTextEffect<Chunk>) async {
        guard case .animating(effect.id) = self.replacementState else {
            return
        }

        let generation = self.sessionGeneration
        self.replacementState = .completing(effect.id)

        guard let contextRange = self.contextRange else {
            assertionFailure(
                "Intelligence text effect coordinator: Invariant failed (replacement effect completed without a context range)"
            )
            self.replacementState = .idle
            return
        }

        guard let chunk = effect.chunk as? Chunk.Replacement else {
            assertionFailure("Intelligence text effect coordinator: Replacement effect chunk is not Chunk.Replacement")
            self.replacementState = .idle
            return
        }

        // At this point, the text has been replaced, and the effect's chunk's range has been updated to account for the latest character delta.
        let rangeAfterReplacement = chunk.range

        // Inform the coordinator the active replacement effect is over, and then inform the delegate to decorate the replacements if needed.
        await self.viewManager.setActiveReplacementEffect(nil)
        guard self.sessionGeneration == generation else {
            return
        }

        await self.delegate.intelligenceTextEffectCoordinator(self, decorateReplacementsFor: NSRange(rangeAfterReplacement))
        guard self.sessionGeneration == generation else {
            return
        }

        // If a flush has been requested, flush any remaining replacements without effects and invoke the flush completions.
        if !self.pendingFlushCompletions.isEmpty {
            await self.flushPendingReplacements(generation: generation)
            return
        }

        // If this is the last chunk and no further replacements are pending, the entire animation is over
        // and the selection can be restored to the context range.
        if chunk.finished {
            if !self.pendingReplacements.isEmpty {
                await self.startNextPendingReplacement(generation: generation)
            } else {
                self.replacementState = .idle
                await self.restoreSelection(acceptedReplacements: true)
            }
            return
        }

        // Add a new pondering effect, from the end of the most recently replaced range to the end of the context range, adjusted
        // for the offset relative to the original text.
        let endOfContextRangeRelativeToCurrentText = contextRange.upperBound + self.processedRangeOffset
        if rangeAfterReplacement.upperBound < endOfContextRangeRelativeToCurrentText {
            let unprocessedRange = rangeAfterReplacement.upperBound..<endOfContextRangeRelativeToCurrentText
            let unprocessedRangeChunk = Self.Chunk.Pondering(range: unprocessedRange)
            let ponderEffectForUnprocessedRange = PlatformIntelligencePonderingTextEffect(chunk: unprocessedRangeChunk as Chunk)
            await self.viewManager.setActivePonderingEffect(ponderEffectForUnprocessedRange)
            guard self.sessionGeneration == generation else {
                return
            }
        }

        // Re-check flush requests that may have arrived while setting up the unprocessed-range pondering effect.
        if !self.pendingFlushCompletions.isEmpty {
            await self.flushPendingReplacements(generation: generation)
            return
        }

        if !self.pendingReplacements.isEmpty {
            await self.startNextPendingReplacement(generation: generation)
        } else {
            self.replacementState = .idle
        }
    }
}

// MARK: Misc. helper functions

/// Converts a block with a completion handler into an async block.
private func async(
    _ block: @MainActor @Sendable @escaping (@MainActor @Sendable @escaping () -> Void) -> Void
) -> (@concurrent () async -> Void) {
    { @MainActor in
        await withCheckedContinuation { continuation in
            block(continuation.resume)
        }
    }
}

#if WTF_PLATFORM_IOS_FAMILY
func platformTextPreview(from source: UITargetedPreview, suggestionRects: [NSValue] = []) -> PlatformTextPreview {
    source
}
#else
func platformTextPreview(from source: [_WKTextPreview], suggestionRects: [NSValue] = []) -> PlatformTextPreview {
    source.compactMap { preview -> _WTTextPreview? in
        // `_WTTextPreview`'s initializer is failable, but never actually returns `nil`.
        guard
            let platformPreview = _WTTextPreview(
                snapshotImage: preview.previewImage,
                presentationFrame: preview.presentationFrame,
                backgroundColor: nil,
                clippingPath: nil,
                scale: 1,
                candidateRects: suggestionRects
            )
        else {
            assertionFailure("Failed to create a platform text preview: initializer unexpectedly returned nil.")
            return nil
        }
        return platformPreview
    }
}
#endif

#endif // ENABLE_WRITING_TOOLS
