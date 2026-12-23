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

// The Smart Replies flow is:
//
// 1. WT calls the delegate methods `willBegin...` and `didBegin...`
// 2. WT sends a `.compositionRestart` action to the delegate
// 3. WT creates a text placeholder, and creates a pondering effect themselves to add to the placeholder.
// 4. WT generates the response (which takes some time)
// 5. WT removes the text placeholder
// 6. WT calls the delegate method `didReceiveText...`
//
// Then, for each subsequent questionnaire revision update:
//
// 7. WT sends a `.compositionRestart` action to the delegate
// 8. WT generates the response (which takes some time)
// 9. WT calls the delegate method `didReceiveText...`

@objc
@implementation
extension WKIntelligenceSmartReplyTextEffectCoordinator {
    private struct ReplacementOperationRequest {
        let processedRange: Range<Int>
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
        let request = Self.ReplacementOperationRequest(processedRange: range, characterDelta: characterDelta, operation: asyncBlock)

        if self.replacementState == .idle {
            let effect = self.makeReplacementEffect(using: request)
            let generation = self.sessionGeneration
            // The "context range" for a Smart Replies composition session changes each time the text is replaced,
            // since there is new "original" text with each subsequent revision.
            self.contextRange = request.processedRange
            self.replacementState = .animating(effect.id)
            self.viewManager.prepareReplacementEffect(effect)

            Task { @MainActor in
                await self.presentReplacementAnimation(effect, processedRange: request.processedRange, generation: generation)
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
        using request: ReplacementOperationRequest
    ) -> PlatformIntelligenceReplacementTextEffect<IntelligenceTextEffectChunk> {
        let chunk = IntelligenceTextEffectChunk.Replacement(
            range: request.processedRange,
            finished: true, // This is always true for Smart Replies.
            characterDelta: request.characterDelta,
            replacement: request.operation
        )

        return PlatformIntelligenceReplacementTextEffect(chunk: chunk as IntelligenceTextEffectChunk)
    }

    @nonobjc
    final private func startPonderingAnimation(for range: Range<Int>, generation: UInt64) async {
        await self.viewManager.setActivePonderingEffect(nil)
        guard self.sessionGeneration == generation else {
            return
        }

        let chunk = IntelligenceTextEffectChunk.Pondering(range: range)
        let effect = PlatformIntelligencePonderingTextEffect(chunk: chunk as IntelligenceTextEffectChunk)
        await self.viewManager.setActivePonderingEffect(effect)
    }

    @nonobjc
    final private func presentReplacementAnimation(
        _ effect: PlatformIntelligenceReplacementTextEffect<IntelligenceTextEffectChunk>,
        processedRange: Range<Int>,
        generation: UInt64
    ) async {
        guard self.sessionGeneration == generation, case .animating(effect.id) = self.replacementState else {
            return
        }

        if !processedRange.isEmpty {
            // An artificial pondering effect needs to first be created each time a new response is received.
            // This is because in the platform effect view, when a replacement effect gets created, the underlying text becomes hidden
            // for a non-instantaneous amount of time while the replacement is performed. So, a pondering effect has to be ongoing when
            // this happens to avoid the user from seeing the text become briefly hidden.
            await self.startPonderingAnimation(for: processedRange, generation: generation)
            guard self.sessionGeneration == generation, case .animating(effect.id) = self.replacementState else {
                return
            }
        }

        // Start the replacement effect while the pondering effect is still ongoing, so that it can perform
        // the async replacement without it being visible to the user and without any flickering.
        let didAdd = await self.viewManager.presentReplacementEffect(effect)

        guard self.sessionGeneration == generation else {
            return
        }

        if let chunk = effect.chunk as? IntelligenceTextEffectChunk.Replacement, chunk.didPerformReplacement {
            // Smart Replies always replaces the entire context range, so `processedRangeOffset` is not additive, unlike proofreading/composition.
            self.processedRangeOffset = chunk.characterDelta
        }

        if !didAdd && !effect.isCancelled {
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
        self.contextRange = next.processedRange
        self.replacementState = .animating(effect.id)
        self.viewManager.prepareReplacementEffect(effect)

        await self.presentReplacementAnimation(effect, processedRange: next.processedRange, generation: generation)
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

extension WKIntelligenceSmartReplyTextEffectCoordinator: IntelligenceTextEffectViewManagerDelegate {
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

extension WKIntelligenceSmartReplyTextEffectCoordinator: PlatformIntelligenceTextEffectViewSource {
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
        // FIXME: Implement the remainder text effect for Smart Replies.

        guard let chunk = chunk as? IntelligenceTextEffectChunk.Replacement else {
            fatalError()
        }

        guard !effect.isCancelled else {
            return (nil, nil)
        }

        let characterDelta = chunk.characterDelta

        await chunk.replacement()
        chunk.didPerformReplacement = true
        chunk.range = chunk.range.lowerBound..<max(chunk.range.lowerBound, chunk.range.upperBound + characterDelta)

        guard !effect.isCancelled else {
            return (nil, nil)
        }

        let previews = await self.delegate.intelligenceTextEffectCoordinator(self, textPreviewsFor: NSRange(chunk.range))
        guard !effect.isCancelled else {
            return (nil, nil)
        }

        let platformPreview = platformTextPreview(from: previews, suggestionRects: [])
        return (platformPreview, remainder: nil)
    }

    func replacementEffectWillBegin(_ effect: PlatformIntelligenceReplacementTextEffect<IntelligenceTextEffectChunk>) async {
        guard !effect.isCancelled else {
            return
        }

        await self.viewManager.setActivePonderingEffect(nil)
    }

    private func flushPendingReplacements(generation: UInt64) async {
        self.replacementState = .flushing

        while !self.pendingReplacements.isEmpty {
            let request = self.pendingReplacements.removeFirst()
            self.contextRange = request.processedRange
            await request.operation()
            guard self.sessionGeneration == generation else {
                return
            }
            self.processedRangeOffset = request.characterDelta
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

        guard effect.chunk is Chunk.Replacement else {
            assertionFailure("Intelligence text effect coordinator: Replacement effect chunk is not Chunk.Replacement")
            self.replacementState = .idle
            return
        }

        await self.viewManager.setActiveReplacementEffect(nil)
        guard self.sessionGeneration == generation else {
            return
        }

        // Perform similar logic as the replacement coordinator with regards to flushing the replacements.
        if !self.pendingFlushCompletions.isEmpty {
            await self.flushPendingReplacements(generation: generation)
            return
        }

        if !self.pendingReplacements.isEmpty {
            await self.startNextPendingReplacement(generation: generation)
        } else {
            self.replacementState = .idle
            await self.restoreSelection(acceptedReplacements: true)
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

#endif // ENABLE_WRITING_TOOLS
