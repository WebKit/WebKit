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

#if ENABLE(WRITING_TOOLS)

#import "config.h"
#import "WritingToolsController.h"

#import "BoundaryPointInlines.h"
#import "Chrome.h"
#import "ChromeClient.h"
#import "ColorCocoa.h"
#import "ContainerNodeInlines.h"
#import "CompositeEditCommand.h"
#import "DocumentMarkerController.h"
#import "DocumentMarkers.h"
#import "DocumentView.h"
#import "EditingHTMLConverter.h"
#import "Editor.h"
#import "FocusController.h"
#import "FrameDestructionObserverInlines.h"
#import "FrameSelection.h"
#import "GeometryUtilities.h"
#import "HTMLBodyElement.h"
#import "IntelligenceTextEffectsSupport.h"
#import "LocalFrameInlines.h"
#import "Logging.h"
#import "NodeRenderStyle.h"
#import "Page.h"
#import "RenderedDocumentMarker.h"
#import "StyleComputedStyle.h"
#import "TextAnimationTypes.h"
#import "TextIterator.h"
#import "VisibleUnits.h"
#import "WebContentReader.h"
#import "markup.h"
#import <pal/spi/cocoa/NSAttributedStringSPI.h>
#import <ranges>
#import <wtf/Borrow.h>
#import <wtf/Scope.h>
#import <wtf/TZoneMallocInlines.h>
#import <wtf/text/StringBuilder.h>

namespace WebCore {

WTF_MAKE_TZONE_ALLOCATED_IMPL(WritingToolsController);
WTF_MAKE_TZONE_ALLOCATED_IMPL(WritingToolsController::EditingScope);

#pragma mark - EditingScope

WritingToolsController::EditingScope::EditingScope(Document& document)
    : m_document(&document)
    , m_editingWasSuppressed(document.editor().suppressEditingForWritingTools())
{
    document.editor().setSuppressEditingForWritingTools(false);
}

WritingToolsController::EditingScope::~EditingScope()
{
    m_document->editor().setSuppressEditingForWritingTools(m_editingWasSuppressed);
}

#pragma mark - Overloaded TextIterator-based static functions.

// To maintain consistency between the traversals of `TextIterator` and `HTMLConverter` within the controller,
// all the WebCore functions which rely on `TextIterator` must use the matching behaviors.
//
// For ease of use, these wrapper functions exist as static class methods on `WritingToolsController` so that
// invoking them without any namespace prefix will default to using these preferred versions.

static constexpr auto defaultTextIteratorBehaviors = TextIteratorBehaviors {
    TextIteratorBehavior::EmitsObjectReplacementCharactersForImages,
#if ENABLE(ATTACHMENT_ELEMENT)
    TextIteratorBehavior::EmitsObjectReplacementCharactersForAttachments
#endif
};

CharacterRange WritingToolsController::characterRange(const SimpleRange& scope, const SimpleRange& range)
{
    return WebCore::characterRange(scope, range, defaultTextIteratorBehaviors);
}

uint64_t WritingToolsController::characterCount(const SimpleRange& range)
{
    return WebCore::characterCount(range, defaultTextIteratorBehaviors);
}

SimpleRange WritingToolsController::resolveCharacterRange(const SimpleRange& scope, CharacterRange range)
{
    return WebCore::resolveCharacterRange(scope, range, defaultTextIteratorBehaviors);
}

String WritingToolsController::plainText(const SimpleRange& range)
{
    return WebCore::plainText(range, defaultTextIteratorBehaviors);
}

#pragma mark - Static utility helper methods.

NODELETE static bool isZeroToOneCompositionType(WritingTools::Session::CompositionType type)
{
    switch (type) {
    case WritingTools::Session::CompositionType::Compose:
    case WritingTools::Session::CompositionType::SmartReply:
        return true;

    default:
        return false;
    }
}

NODELETE static CharacterRange rangeClampedToLength(CharacterRange range, unsigned length)
{
    range.location = std::min<uint64_t>(range.location, length);
    range.length = std::min<uint64_t>(range.length, length - range.location);
    return range;
}

static String preservedRangesDescription(const AttributedString& attributedString)
{
    StringBuilder builder;
    for (auto& range : writingToolsPreservedRanges(attributedString)) {
        if (!builder.isEmpty())
            builder.append(", "_s);
        builder.append('(', range.location, ", "_s, range.length, ')');
    }
    return builder.toString();
}

static std::optional<SimpleRange> contextRangeForSession(Document& document, const std::optional<WritingTools::Session>& session, WritingTools::ContextScope scope)
{
    // If the selection is a range, the range of the context should be the range of the paragraph
    // surrounding the selection range, unless such a range is empty.
    //
    // Otherwise, the range of the context should be the entire editable range, if not empty.

    auto selection = document.selection().selection();

    if (session && session->compositionType == WritingTools::Session::CompositionType::SmartReply) {
        // The session context range for Smart Replies should only be the selected text range (it should not be expanded).
        return selection.firstRange();
    }

    if (scope == WritingTools::ContextScope::SelectionParagraphs && (!session || (session->compositionType != WritingTools::Session::CompositionType::Compose && session->isForProofreadingReview != WritingTools::IsForProofreadingReview::Yes))) {
        // If the session is a Compose session or a proofreading review session, the range should be the range of the entire editable content.

        if (selection.isRange()) {
            auto startOfFirstParagraph = startOfParagraph(selection.start());
            auto endOfLastParagraph = endOfParagraph(selection.end());

            auto paragraphRange = makeSimpleRange(startOfFirstParagraph, endOfLastParagraph);

            if (paragraphRange && hasAnyPlainText(*paragraphRange, defaultTextIteratorBehaviors))
                return paragraphRange;
        }
    }

    // With no selection both scopes (and compose sessions) read the whole body, including non-editable text; clients should check for a focused editable first.
    if (selection.isNone())
        return makeRangeSelectingNodeContents(document);

    auto startOfFirstEditableContent = startOfEditableContent(selection.start());
    auto endOfLastEditableContent = endOfEditableContent(selection.end());

    auto editableContentRange = makeSimpleRange(startOfFirstEditableContent, endOfLastEditableContent);
    if (editableContentRange && hasAnyPlainText(*editableContentRange, defaultTextIteratorBehaviors))
        return editableContentRange;

    return selection.firstRange();
}

static RetainPtr<NSAttributedString> attributedStringApplyingBodyTextColorIfNecessary(const Document& document, NSAttributedString *originalAttributedString)
{
    RetainPtr attributedString = adoptNS([[NSMutableAttributedString alloc] initWithAttributedString:originalAttributedString]);

    __block BOOL attributedStringHasSpecifiedTextColor = NO;
    [originalAttributedString enumerateAttributesInRange:NSMakeRange(0, originalAttributedString.length) options:0 usingBlock:^(NSDictionary<NSAttributedStringKey, id> *attributes, NSRange, BOOL *stop) {
        if (attributes[NSForegroundColorAttributeName]) {
            attributedStringHasSpecifiedTextColor = YES;
            *stop = YES;
        }
    }];

    if (attributedStringHasSpecifiedTextColor)
        return attributedString;

    RefPtr body = document.body();
    if (!body)
        return attributedString;

    CheckedPtr renderer = body->renderer();
    if (!renderer)
        return attributedString;

    CheckedRef style = renderer->style();

    auto textColor = style->visitedDependentColorApplyingColorFilter();
    if (!textColor.isVisible())
        return attributedString;

    RetainPtr attributes = @{
        NSForegroundColorAttributeName: cocoaColor(textColor).get(),
    };

    [attributedString addAttributes:attributes.get() range:NSMakeRange(0, [attributedString length])];

    return attributedString;
}

#pragma mark - WritingToolsController implementation.

WritingToolsController::WritingToolsController(Page& page)
    : m_page(page)
{
}

#pragma mark - Delegate methods.

void WritingToolsController::willBeginWritingToolsSession(const std::optional<WritingTools::Session>& session, WeakHashSet<Node, WeakPtrImplWithEventTargetData>&& preservedNodes, WritingTools::ContextScope scope, CompletionHandler<void(const Vector<WritingTools::Context>&)>&& completionHandler)
{
    RELEASE_LOG(WritingTools, "WritingToolsController::willBeginWritingToolsSession (%s)", session ? session->identifier.toString() : ""_si);

    // A request without a session is a read: it must not replace the nodes an in-flight session preserves.
    if (session)
        m_clientPreservedNodes = WTF::move(preservedNodes);
    const auto& nodesToPreserve = session ? m_clientPreservedNodes : preservedNodes;

    RefPtr document = focusedDocument();
    if (!document) {
        ASSERT_NOT_REACHED();
        completionHandler({ });
        return;
    }

    auto contextRange = contextRangeForSession(*document, session, scope);
    if (!contextRange) {
        RELEASE_LOG(WritingTools, "WritingToolsController::willBeginWritingToolsSession (%s) => no context range", session ? session->identifier.toString() : ""_si);
        completionHandler({ });
        return;
    }

    if (session && session->compositionType == WritingTools::Session::CompositionType::SmartReply) {
        // Smart replies are a unique use case of the Writing Tools delegate methods;
        // - they do not require any context range or attributed string returned back to them from the context
        // - the session context range should only be the selected text range (it should not be expanded)

        ASSERT(session->type == WritingTools::Session::Type::Composition);

        m_state = CompositionState::create({ }, { WritingToolsCompositionCommand::create(Ref { *document }, *contextRange) }, *session).moveToUniquePtr();

        completionHandler({ { std::nullopt, AttributedString::fromNSAttributedString(adoptNS([[NSAttributedString alloc] initWithString:@""])), CharacterRange { 0, 0 } } });
        return;
    }

    // The attributed string produced uses all `IncludedElement`s so that no information is lost; each element
    // will be encoded as an NSTextAttachment.

    static constexpr OptionSet allIncludedElements {
        IncludedElement::Images,
        IncludedElement::Attachments,
        IncludedElement::PreservedContent,
        IncludedElement::NonRenderedContent,
        IncludedElement::TextLists,
    };

    auto selectedTextRange = document->selection().selection().firstRange();

    auto attributedStringFromRange = editingAttributedString(*contextRange, allIncludedElements, nodesToPreserve);
    auto selectedTextCharacterRange = selectedTextRange ? characterRange(*contextRange, *selectedTextRange) : CharacterRange { };

    if (attributedStringFromRange.string.isEmpty())
        RELEASE_LOG(WritingTools, "WritingToolsController::willBeginWritingToolsSession (%s) => attributed string is empty", session ? session->identifier.toString() : ""_si);

    auto attributedStringLength = attributedStringFromRange.string.length();
    if (auto clampedRange = rangeClampedToLength(selectedTextCharacterRange, attributedStringLength); clampedRange != selectedTextCharacterRange) [[unlikely]] {
        RELEASE_LOG_ERROR(WritingTools, "WritingToolsController::willBeginWritingToolsSession (%s) => selected range (%llu, %llu) does not fit within attributed string (length %u)", session ? session->identifier.toString() : ""_si, selectedTextCharacterRange.location, selectedTextCharacterRange.length, attributedStringLength);
        selectedTextCharacterRange = clampedRange;
    }

    if (!session) {
        // If there is no session, this implies that the Writing Tools delegate is used for the "non-inline editing" case;
        // as such, no mutating delegate methods will be invoked, and so there need not be any state tracked.

        // A full-document read hands the client offsets into this string, so refuse a string that does not match the DOM range, as a session does below.
        if (scope == WritingTools::ContextScope::EntireEditableContent && attributedStringLength != characterCount(*contextRange)) [[unlikely]] {
            RELEASE_LOG_ERROR(WritingTools, "WritingToolsController::willBeginWritingToolsSession (no session) => attributed string length (%u) != context range length (%llu)", attributedStringLength, characterCount(*contextRange));
            completionHandler({ });
            return;
        }

        completionHandler({ { std::nullopt, attributedStringFromRange, selectedTextCharacterRange } });
        return;
    }

    RELEASE_LOG(WritingTools, "WritingToolsController::willBeginWritingToolsSession (%s) => context length: %u, selected range: (%llu, %llu), preserved ranges: [%s]", session->identifier.toString(), attributedStringLength, selectedTextCharacterRange.location, selectedTextCharacterRange.length, preservedRangesDescription(attributedStringFromRange));

    switch (session->type) {
    case WritingTools::Session::Type::Proofreading:
        if (session->isForProofreadingReview != WritingTools::IsForProofreadingReview::Yes) {
            protect(document->markers())->removeMarkers(*contextRange, { DocumentMarkerType::Grammar, DocumentMarkerType::WritingToolsTextSuggestion });
            m_page->chrome().client().clearAnimationsForActiveWritingToolsSession();
        }
        m_state = ProofreadingState::create(createLiveRange(*contextRange), *session, 0).moveToUniquePtr();
        break;

    case WritingTools::Session::Type::Composition:
        // A sentinel command is always initially created to represent the initial state;
        // the command itself is never applied or unapplied.
        //
        // The range associated with each command is the resulting context range after the command is applied.
        m_state = CompositionState::create({ }, { WritingToolsCompositionCommand::create(Ref { *document }, *contextRange) }, *session).moveToUniquePtr();
        break;
    }

    auto contextRangeCharacterCount = characterCount(*contextRange);

    // Postcondition: the selected text character range must be a valid range within the
    // attributed string formed by the context range; the length of the entire context range
    // being equal to the length of the attributed string implies the range is valid.
    if (attributedStringLength != contextRangeCharacterCount) [[unlikely]] {
        RELEASE_LOG_ERROR(WritingTools, "WritingToolsController::willBeginWritingToolsSession (%s) => attributed string length (%u) != context range length (%llu)", session->identifier.toString(), attributedStringLength, contextRangeCharacterCount);
        ASSERT_NOT_REACHED();
        completionHandler({ });
        return;
    }

    document->editor().setSuppressEditingForWritingTools(true);

    completionHandler({ { std::nullopt, attributedStringFromRange, selectedTextCharacterRange } });
}

void WritingToolsController::didBeginWritingToolsSession(const WritingTools::Session& session, const Vector<WritingTools::Context>& contexts)
{
    RELEASE_LOG(WritingTools, "WritingToolsController::didBeginWritingToolsSession [received contexts: %zu]", contexts.size());

    for (auto& context : borrow(contexts))
        RELEASE_LOG(WritingTools, "WritingToolsController::didBeginWritingToolsSession => context length: %u, range: (%llu, %llu)", context.attributedText.string.length(), context.range.location, context.range.length);

    if (session.type != WritingTools::Session::Type::Proofreading) {
        // FIXME: Refactor this function into specialized functions per session type.
        return;
    }

    RefPtr document = this->document();
    if (!document) {
        ASSERT_NOT_REACHED();
        return;
    }

    document->selection().clear();
}

void WritingToolsController::proofreadingSessionDidReceiveSuggestions(const WritingTools::Session&, const Vector<WritingTools::TextSuggestion>& suggestions, const CharacterRange& processedRange, const WritingTools::Context& context, bool finished)
{
    RELEASE_LOG(WritingTools, "WritingToolsController::proofreadingSessionDidReceiveSuggestion [received suggestions: %zu, finished: %d]", suggestions.size(), finished);

    CheckedPtr state = currentState<WritingTools::Session::Type::Proofreading>();
    if (!state) {
        ASSERT_NOT_REACHED();
        return;
    }

    RefPtr document = this->document();
    if (!document) {
        ASSERT_NOT_REACHED();
        return;
    }

    RefPtr frame = document->frame();
    if (!frame)
        return;

    IgnoreSelectionChangeForScope ignoreSelectionChanges { *frame };

    auto sessionRange = makeSimpleRange(state->contextRange);

    // Determine if the range for this batch of suggestions, relative to the current text, is covered by transparent content markers or not.
    // If so, the markers should be removed, and then re-added to the range after the replacement, accounting for any offset that the
    // replacement operation results in.
    //
    // Because this happens in the same run-loop cycle, this change will not be seen by the user.

    auto replacementLocationOffsetBeforeBatch = state->replacementLocationOffset;
    auto adjustedProcessedRangeLocation = processedRange.location + replacementLocationOffsetBeforeBatch;

    auto adjustedProcessedRangeBeforeReplacement = resolveCharacterRange(sessionRange, { adjustedProcessedRangeLocation, processedRange.length });

    HashSet<WTF::UUID> transparentContentMarkerIdentifiers;

    protect(document->markers())->forEach(adjustedProcessedRangeBeforeReplacement, { DocumentMarkerType::TransparentContent }, [&](auto&, auto& marker) {
        auto& data = std::get<DocumentMarker::TransparentContentData>(marker.data());
        if (data.uuid)
            transparentContentMarkerIdentifiers.add(*data.uuid);

        return false;
    });

    for (auto& transparentContentMarkerIdentifier : transparentContentMarkerIdentifiers)
        IntelligenceTextEffectsSupport::updateTextVisibility(*document, sessionRange, { adjustedProcessedRangeLocation, processedRange.length }, true, transparentContentMarkerIdentifier);

    auto attributedTextString = context.attributedText.string;

    // The tracking of the additional replacement location offset needs to be scoped to a particular instance
    // of this class, instead of just this function, because the function may need to be called multiple times.
    // This ensures that subsequent calls of this function should effectively be treated as just more iterations
    // of the following for-loop.

    RefPtr<WritingToolsCompositionCommand> groupedReplacements;

    for (const auto& suggestion : borrow(suggestions)) {
        // When receiving the suggestions from a proofreading session, immediately replace all the corresponding
        // original text with the replacement text, and add a document marker to each to track them and to be able
        // to add an underline beneath them.

        auto locationWithOffset = suggestion.originalRange.location + state->replacementLocationOffset;

        auto resolvedRange = resolveCharacterRange(sessionRange, { locationWithOffset, suggestion.originalRange.length });

        auto originalString = attributedTextString.substring(suggestion.originalRange.location, suggestion.originalRange.length);

        if (state->session.isForProofreadingReview == WritingTools::IsForProofreadingReview::Yes) {
            // In the proofreading review case, do not immediately replace, but do add a document marker.
            auto markerData = DocumentMarker::WritingToolsTextSuggestionData { originalString, suggestion.identifier, DocumentMarker::WritingToolsTextSuggestionData::State::Rejected, DocumentMarker::WritingToolsTextSuggestionData::Decoration::None };
            addMarker(resolvedRange, DocumentMarkerType::WritingToolsTextSuggestion, markerData);
        } else {
            if (!groupedReplacements)
                groupedReplacements = WritingToolsCompositionCommand::create(Ref { *document }, sessionRange);

            auto sessionRangeCountBeforeReplacement = characterCount(sessionRange);

            replaceContentsOfRangeInSession(*state, resolvedRange, suggestion.replacement, *groupedReplacements);

            // After replacement, the session range is "stale", so it needs to be re-computed before being used again.

            sessionRange = makeSimpleRange(state->contextRange);

            auto newRangeWithOffset = CharacterRange { locationWithOffset, suggestion.replacement.length() };
            auto newResolvedRange = resolveCharacterRange(sessionRange, newRangeWithOffset);

            auto markerData = DocumentMarker::WritingToolsTextSuggestionData { originalString, suggestion.identifier, DocumentMarker::WritingToolsTextSuggestionData::State::Accepted, DocumentMarker::WritingToolsTextSuggestionData::Decoration::None };
            addMarker(newResolvedRange, DocumentMarkerType::WritingToolsTextSuggestion, markerData);

            state->replacementLocationOffset += static_cast<int>(characterCount(sessionRange)) - static_cast<int>(sessionRangeCountBeforeReplacement);
        }
    }

    if (groupedReplacements) {
        EditingScope editingScope { *document };
        groupedReplacements->commit();
    }

    for (auto& transparentContentMarkerIdentifier : transparentContentMarkerIdentifiers) {
        // Re-add the transparent content document markers if applicable, adjusted for the character difference after replacement,
        // and still relative to the current text.

        auto replacementLocationOffsetAfterBatch = state->replacementLocationOffset;
        auto characterDelta = replacementLocationOffsetAfterBatch - replacementLocationOffsetBeforeBatch;
        auto adjustedProcessedRangeAfterReplacement = CharacterRange { adjustedProcessedRangeLocation, processedRange.length + characterDelta };

        IntelligenceTextEffectsSupport::updateTextVisibility(*document, sessionRange, adjustedProcessedRangeAfterReplacement, false, transparentContentMarkerIdentifier);
    }

    document->selection().clear();

    if (finished)
        document->editor().setSuppressEditingForWritingTools(false);
}

void WritingToolsController::proofreadingSessionDidUpdateStateForSuggestion(const WritingTools::Session&, WritingTools::TextSuggestion::State newTextSuggestionState, const WritingTools::TextSuggestion& textSuggestion, const WritingTools::Context&)
{
    CheckedPtr state = currentState<WritingTools::Session::Type::Proofreading>();
    if (!state) {
        ASSERT_NOT_REACHED();
        return;
    }

    RELEASE_LOG(WritingTools, "WritingToolsController::proofreadingSessionDidUpdateStateForSuggestion (%s) [new state: %hhu, suggestion: %s]", state->session.identifier.toString(), std::to_underlying(newTextSuggestionState), textSuggestion.identifier.toString());

    RefPtr document = this->document();
    if (!document) {
        ASSERT_NOT_REACHED();
        return;
    }

    auto forProofreadingReview = state->session.isForProofreadingReview;

    auto sessionRange = makeSimpleRange(state->contextRange);

    auto nodeAndMarker = findTextSuggestionMarkerByID(sessionRange, textSuggestion.identifier);
    if (!nodeAndMarker)
        return;

    auto& [node, marker] = *nodeAndMarker;

    auto data = std::get<DocumentMarker::WritingToolsTextSuggestionData>(marker.data());

    auto rangeToReplace = makeSimpleRange(node, marker);

    auto expectedCurrentText = data.state == DocumentMarker::WritingToolsTextSuggestionData::State::Accepted
        ? textSuggestion.replacement
        : data.originalText;

    auto validatedRange = validatedRangeForSuggestionMarker(sessionRange, node, marker, expectedCurrentText);

    auto removeSuggestionMarker = [&] {
        protect(document->markers())->filterMarkers(sessionRange, [&](const DocumentMarker& candidate) {
            auto candidateData = std::get<DocumentMarker::WritingToolsTextSuggestionData>(candidate.data());
            return candidateData.suggestionID == textSuggestion.identifier ? FilterMarkerResult::Remove : FilterMarkerResult::Keep;
        }, { DocumentMarkerType::WritingToolsTextSuggestion });
    };

    auto replaceMarkerWithType = [&](const String& replacementText, DocumentMarker::WritingToolsTextSuggestionData::State newState) {
        removeSuggestionMarker();

        auto resolvedCharacterRange = characterRange(sessionRange, rangeToReplace);

        replaceContentsOfRangeInSession(*state, rangeToReplace, replacementText);

        sessionRange = makeSimpleRange(state->contextRange);

        auto newRangeWithOffset = CharacterRange { resolvedCharacterRange.location, replacementText.length() };
        auto newResolvedRange = resolveCharacterRange(sessionRange, newRangeWithOffset);

        auto markerData = DocumentMarker::WritingToolsTextSuggestionData { data.originalText, textSuggestion.identifier, newState, DocumentMarker::WritingToolsTextSuggestionData::Decoration::None };
        addMarker(newResolvedRange, DocumentMarkerType::WritingToolsTextSuggestion, markerData);
    };

    switch (newTextSuggestionState) {
    case WritingTools::TextSuggestion::State::Reviewing: {
        // When a given suggestion is "active" / being reviewed, it should be selected, revealed,
        // and then the details popover should be shown for it.

        document->selection().setSelection({ rangeToReplace });
        document->selection().revealSelection();

        // Ensure that the details popover is moved down a tiny bit so that it does not overlap the suggestion underline.

        auto rect = protect(protect(document)->view())->contentsToMainFrameView(unionRect(RenderObject::absoluteTextRects(rangeToReplace)));

        if (CheckedPtr renderStyle = node.renderStyle()) {
            auto& font = renderStyle->fontCascadeOutOfLine();
            auto [_, height] = DocumentMarkerController::markerYPositionAndHeightForFont(font);

            rect.setY(rect.y() + std::round(height / 2.0));
        }

        m_page->chrome().client().proofreadingSessionShowDetailsForSuggestionWithIDRelativeToRect(textSuggestion.identifier, rect);

        return;
    }

    case WritingTools::TextSuggestion::State::Rejected: {
        // When a given suggestion is "reverted" / rejected, remove the marker and replace the suggested text
        // with the original text.

        if (!validatedRange)
            return;
        rangeToReplace = *validatedRange;

        removeSuggestionMarker();

        replaceContentsOfRangeInSession(*state, rangeToReplace, data.originalText);

        return;
    }

    case WritingTools::TextSuggestion::State::Pending: {
        if (forProofreadingReview == WritingTools::IsForProofreadingReview::Yes) {
            // In the proofreading review case, return to the default state which has the original text.
            // Need to replace the marker as well, so that further updates can continue to be applied.

            if (!validatedRange)
                return;
            rangeToReplace = *validatedRange;

            replaceMarkerWithType(data.originalText, DocumentMarker::WritingToolsTextSuggestionData::State::Rejected);
        }
        return;
    }

    case WritingTools::TextSuggestion::State::Accepted: {
        if (forProofreadingReview == WritingTools::IsForProofreadingReview::Yes) {
            // In the proofreading review case, when a given suggestion is accepted, remove the marker
            // and replace the original text with the replacement text. Need to replace the marker
            // as well, so that further updates can continue to be applied.

            if (!validatedRange)
                return;
            rangeToReplace = *validatedRange;

            replaceMarkerWithType(textSuggestion.replacement, DocumentMarker::WritingToolsTextSuggestionData::State::Accepted);
        }
        return;
    }

    default:
        return;
    }
}

template<WritingToolsController::CompositionState::ClearStateDeferralReason Reason>
void WritingToolsController::removeCompositionClearStateDeferralReason()
{
    // Don't clear the state until all animations have completed *and* the session has been ended.
    // (Since animations are done async, they may end up still being in progress after the session
    // has ended, and since they depend on the current state this would lead to issues in the animation).

    CheckedPtr state = dynamicDowncast<CompositionState>(m_state.get());
    if (!state) {
        ASSERT_NOT_REACHED();
        return;
    }

    state->clearStateDeferralReasons.remove(Reason);

    if (!state->clearStateDeferralReasons.isEmpty())
        return;

    state = nullptr;
    m_state = nullptr;
    m_clientPreservedNodes = { };
}

void WritingToolsController::intelligenceTextAnimationsDidComplete()
{
    auto clearState = WTF::makeScopeExit([&] mutable {
        this->removeCompositionClearStateDeferralReason<CompositionState::ClearStateDeferralReason::AnimationInProgress>();
    });

    RefPtr document = this->document();
    if (!document) {
        ASSERT_NOT_REACHED();
        return;
    }

    CheckedPtr state = dynamicDowncast<CompositionState>(m_state.get());
    if (!state) {
        ASSERT_NOT_REACHED();
        return;
    }

    m_page->chrome().client().clearAnimationsForActiveWritingToolsSession();

    if (state->reappliedCommands.isEmpty()) {
        ASSERT_NOT_REACHED();
        return;
    }

    auto selectionRange = borrow(state->reappliedCommands)->last()->endingSelection().firstRange();
    if (!selectionRange)
        return;

    auto visibleSelection = VisibleSelection { *selectionRange };
    if (visibleSelection.isNoneOrOrphaned())
        return;

    document->selection().setSelection(visibleSelection);
}

void WritingToolsController::compositionSessionDidFinishReplacement()
{
    // No animation UUIDs and an empty optional range imply that an animation should be considered to have already been finished.
    m_page->chrome().client().addDestinationTextAnimationForActiveWritingToolsSession({ }, { }, std::nullopt, ""_s);
}

void WritingToolsController::compositionSessionDidFinishReplacement(Markable<WTF::UUID> sourceAnimationUUID, Markable<WTF::UUID> destinationAnimationUUID, const CharacterRange& updatedRange, const String& replacementText)
{
    m_page->chrome().client().addDestinationTextAnimationForActiveWritingToolsSession(sourceAnimationUUID, destinationAnimationUUID, updatedRange, replacementText);
}

// FIXME: Merge this method with `compositionSessionDidReceiveTextWithReplacementRange` once the other composition types
// use the new intelligence effects system.
void WritingToolsController::smartReplySessionDidReceiveTextWithReplacementRange(const WritingTools::Session&, const AttributedString& attributedText, const CharacterRange& range, const WritingTools::Context&, bool finished)
{
    ASSERT_UNUSED(finished, finished); // Each smart reply is always generated all at once; subsequent questionnaire revisions are separate.
    ASSERT_UNUSED(range, !range.location && !range.length); // Smart replies always begin from the beginning of the session range.

    RefPtr document = this->document();
    if (!document) {
        ASSERT_NOT_REACHED();
        return;
    }

    CheckedPtr state = currentState<WritingTools::Session::Type::Composition>();
    if (!state) {
        ASSERT_NOT_REACHED();
        return;
    }

    auto previousEndingContextRange = state->reappliedCommands.last()->endingContextRange();
    state->reappliedCommands.append(WritingToolsCompositionCommand::create(Ref { *document }, previousEndingContextRange));

    Ref currentCommand = state->reappliedCommands.takeLast();

    // The prior replacement command must be undone in such a way as to not have it be added to the undo stack.
    currentCommand->ensureComposition()->unapply(EditCommandComposition::AddToUndoStack::No);

    // Now that the prior replacement command is undone, remove and replace it with a fresh command, with the same range.
    // The same range is used since it represents the end of the previous command, and is only updated again when `finished` is `true`,
    // at which point this will not be invoked again.

    auto currentContextRange = currentCommand->endingContextRange();
    state->reappliedCommands.append(WritingToolsCompositionCommand::create(Ref { *document }, currentContextRange));

    // The current session context range is always the range associated with the most recently applied command.
    auto sessionRange = state->reappliedCommands.last()->endingContextRange();
    auto sessionRangeCharacterCount = characterCount(sessionRange);

    auto adjustedCharacterRange = CharacterRange { 0, sessionRangeCharacterCount };
    auto resolvedRange = resolveCharacterRange(sessionRange, adjustedCharacterRange);

    HashSet<WTF::UUID> transparentContentMarkerIdentifiers;

    protect(document->markers())->forEach(resolvedRange, { DocumentMarkerType::TransparentContent }, [&](auto&, auto& marker) {
        auto& data = std::get<DocumentMarker::TransparentContentData>(marker.data());
        if (data.uuid)
            transparentContentMarkerIdentifiers.add(*data.uuid);

        return false;
    });

    for (auto& transparentContentMarkerIdentifier : transparentContentMarkerIdentifiers)
        IntelligenceTextEffectsSupport::updateTextVisibility(*document, sessionRange, adjustedCharacterRange, true, transparentContentMarkerIdentifier);

    replaceContentsOfRangeInSession(*state, resolvedRange, attributedText, WritingToolsCompositionCommand::State::Complete);

    auto selectionRange = borrow(state->reappliedCommands)->last()->endingSelection().firstRange();
    if (!selectionRange) {
        ASSERT_NOT_REACHED();
        return;
    }

    for (auto& transparentContentMarkerIdentifier : transparentContentMarkerIdentifiers)
        IntelligenceTextEffectsSupport::updateTextVisibility(*document, *selectionRange, { 0, WebCore::characterCount(*selectionRange) }, false, transparentContentMarkerIdentifier);

    document->selection().clear();
}

void WritingToolsController::compositionSessionDidReceiveTextWithReplacementRangeAsync(Markable<WTF::UUID> sourceAnimationUUID, Markable<WTF::UUID> destinationAnimationUUID, const AttributedString& attributedText, const CharacterRange& range, const WritingTools::Context& context, bool finished, TextAnimationRunMode runMode)
{
    RefPtr document = this->document();
    if (!document) {
        compositionSessionDidFinishReplacement();
        ASSERT_NOT_REACHED();
        return;
    }

    CheckedPtr state = currentState<WritingTools::Session::Type::Composition>();
    if (!state) {
        compositionSessionDidFinishReplacement();
        ASSERT_NOT_REACHED();
        return;
    }

    if (runMode == WebCore::TextAnimationRunMode::DoNotRun) {
        compositionSessionDidFinishReplacement();
        return;
    }

    auto contextTextCharacterCount = context.attributedText.string.length();

    // Precondition: the range is always relative to the context's attributed text, so by definition it must
    // be strictly less than the length of the attributed string.
    if (contextTextCharacterCount < range.location + range.length) [[unlikely]] {
        RELEASE_LOG_ERROR(WritingTools, "WritingToolsController::compositionSessionDidReceiveTextWithReplacementRange (%s) => trying to replace a range larger than the context range (context range length: %u, range.location %llu, range.length %llu)", state->session.identifier.toString(), contextTextCharacterCount, range.location, range.length);
        compositionSessionDidFinishReplacement();
        ASSERT_NOT_REACHED();
        return;
    }

    // When `didReceiveText` is invoked multiple times, subsequent invocations will always have their replacement text as a superset
    // of the prior invocations' text. Therefore, this can effectively be modeled as the prior replacement being undone, and then the
    // current replacement being applied.
    //
    // This is specifically needed in the case where tables and/or lists are the replacement text, since it is impossible to construct
    // a selection that is just "outside" one of these elements.

    Ref currentCommand = state->reappliedCommands.takeLast();

    // The prior replacement command must be undone in such a way as to not have it be added to the undo stack
    currentCommand->ensureComposition()->unapply(EditCommandComposition::AddToUndoStack::No);

    // Now that the prior replacement command is undone, remove and replace it with a fresh command, with the same range.
    // The same range is used since it represents the end of the previous command, and is only updated again when `finished` is `true`,
    // at which point this will not be invoked again.

    auto currentContextRange = currentCommand->endingContextRange();
    state->reappliedCommands.append(WritingToolsCompositionCommand::create(Ref { *document }, currentContextRange));

    // The current session context range is always the range associated with the most recently applied command.
    auto sessionRange = state->reappliedCommands.last()->endingContextRange();
    auto sessionRangeCharacterCount = characterCount(sessionRange);

    if (range.length + sessionRangeCharacterCount < contextTextCharacterCount) [[unlikely]] {
        RELEASE_LOG_ERROR(WritingTools, "WritingToolsController::compositionSessionDidReceiveTextWithReplacementRange (%s) => the range offset by the character count delta must have a non-negative size (context range length: %u, range.length %llu, session length: %llu)", state->session.identifier.toString(), contextTextCharacterCount, range.length, sessionRangeCharacterCount);
        compositionSessionDidFinishReplacement();
        ASSERT_NOT_REACHED();
        return;
    }

    // The character count delta is `sessionRangeCharacterCount - contextTextCharacterCount`;
    // the above check ensures that the full range length expression will never underflow.
    auto characterCountDelta = sessionRangeCharacterCount - contextTextCharacterCount;
    auto adjustedCharacterRange = CharacterRange { range.location, range.length + characterCountDelta };
    auto resolvedRange = resolveCharacterRange(sessionRange, adjustedCharacterRange);

    // Prefer using any attributes that `attributedText` may have; however, if it has none,
    // just conduct the replacement so that it matches the style of its surrounding text.
    //
    // This will always be the case for Smart Replies, which creates it's own attributed text
    // without WebKit providing the attributes.

    auto commandState = finished ? WritingToolsCompositionCommand::State::Complete : WritingToolsCompositionCommand::State::InProgress;
    replaceContentsOfRangeInSession(*state, resolvedRange, attributedText, commandState);

    bool shouldCommitAfterReplacement = false;

    state->replacedRange = range;
    if (state->pendingReplacedRange == state->replacedRange) {
        shouldCommitAfterReplacement = std::exchange(state->shouldCommitAfterReplacement, false);
        state->pendingReplacedRange = std::nullopt;
    }

    if (runMode == TextAnimationRunMode::OnlyReplaceText) {
        compositionSessionDidFinishReplacement();
        return;
    }

    auto selectionRange = borrow(state->reappliedCommands)->last()->endingSelection().firstRange();
    if (!selectionRange) {
        compositionSessionDidFinishReplacement();
        ASSERT_NOT_REACHED();
        return;
    }

    auto rangeAfterReplace = characterRange(sessionRange, *selectionRange);

    compositionSessionDidFinishReplacement(sourceAnimationUUID, destinationAnimationUUID, rangeAfterReplace, attributedText.string);

    if (shouldCommitAfterReplacement)
        commitComposition(*state, *document);

    document->selection().clear();
}

void WritingToolsController::compositionSessionDidReceiveTextWithReplacementRange(const WritingTools::Session& session, const AttributedString& attributedText, const CharacterRange& range, const WritingTools::Context& context, bool finished)
{
    RELEASE_LOG(WritingTools, "WritingToolsController::compositionSessionDidReceiveTextWithReplacementRange [range: (%llu, %llu); text length: %u; context range: (%llu, %llu); finished: %d]", range.location, range.length, attributedText.string.length(), context.range.location, context.range.length, finished);

    if (session.compositionType == WritingTools::Session::CompositionType::SmartReply) {
        smartReplySessionDidReceiveTextWithReplacementRange(session, attributedText, range, context, finished);
        return;
    }

    RefPtr document = this->document();
    if (!document) {
        ASSERT_NOT_REACHED();
        return;
    }

    CheckedPtr state = currentState<WritingTools::Session::Type::Composition>();
    if (!state) {
        ASSERT_NOT_REACHED();
        return;
    }

    m_page->chrome().client().removeInitialTextAnimationForActiveWritingToolsSession();

    if (finished) {
        if (state->replacedRange == range) {
            commitComposition(*state, *document);
            return;
        }

        if (state->pendingReplacedRange == range) {
            state->shouldCommitAfterReplacement = true;
            return;
        }
    }

    state->pendingReplacedRange = range;

    if (session.compositionType == WritingTools::Session::CompositionType::Other) {
        compositionSessionDidReceiveTextWithReplacementRangeAsync({ }, { }, attributedText, range, context, finished, WebCore::TextAnimationRunMode::OnlyReplaceText);
        return;
    }

    // Must generate these UUID now to pass into the source animation for iOS to work.
    auto sourceAnimationUUID = WTF::UUID::createVersion4();
    auto destinationAnimationUUID = WTF::UUID::createVersion4();

    auto addDestinationTextAnimation = [weakThis = WeakPtr { *this }, attributedText, range, context, finished, sourceAnimationUUID, destinationAnimationUUID](TextAnimationRunMode runMode) mutable {
        if (CheckedPtr checkedThis = weakThis)
            checkedThis->compositionSessionDidReceiveTextWithReplacementRangeAsync(sourceAnimationUUID, destinationAnimationUUID, attributedText, range, context, finished, runMode);
    };

    // Unlike regular rewrites, we only get a single replace call for zero-to-one compositions with finished = true.
    // We use this flag to not run the final replace for a composition session, so for zero-to-one compositions, we need
    // to make sure to not send with this flag, thereby ensuring an animation is run.
    if (isZeroToOneCompositionType(session.compositionType))
        finished = false;

    m_page->chrome().client().addSourceTextAnimationForActiveWritingToolsSession(sourceAnimationUUID, destinationAnimationUUID, finished, range, attributedText.string, WTF::move(addDestinationTextAnimation));
}

template<>
void WritingToolsController::writingToolsSessionDidReceiveAction<WritingTools::Session::Type::Proofreading>(WritingTools::Action action)
{
    CheckedPtr state = currentState<WritingTools::Session::Type::Proofreading>();
    if (!state) {
        ASSERT_NOT_REACHED();
        return;
    }

    RELEASE_LOG(WritingTools, "WritingToolsController::writingToolsSessionDidReceiveAction<Proofreading> (%s) [action: %hhu]", state->session.identifier.toString(), std::to_underlying(action));

    RefPtr document = this->document();
    if (!document) {
        ASSERT_NOT_REACHED();
        return;
    }

    auto sessionRange = makeSimpleRange(state->contextRange);

    CheckedRef markers = document->markers();

    auto newState = [&] {
        switch (action) {
        case WritingTools::Action::ShowOriginal:
            return DocumentMarker::WritingToolsTextSuggestionData::State::Rejected;

        case WritingTools::Action::ShowRewritten:
            return DocumentMarker::WritingToolsTextSuggestionData::State::Accepted;

        default:
            ASSERT_NOT_REACHED();
            return DocumentMarker::WritingToolsTextSuggestionData::State::Accepted;
        }
    }();

    Vector<std::tuple<Ref<Node>, DocumentMarker::WritingToolsTextSuggestionData, unsigned, unsigned>> markerData;

    markers->forEach(sessionRange, { DocumentMarkerType::WritingToolsTextSuggestion }, [&](auto& node, auto& marker) {
        auto data = std::get<DocumentMarker::WritingToolsTextSuggestionData>(marker.data());
        markerData.append({ node, data, marker.startOffset(), marker.endOffset() });
        return false;
    });

    markers->removeMarkers(sessionRange, { DocumentMarkerType::WritingToolsTextSuggestion });

    for (auto& [node, oldData, startOffset, endOffset] : borrow(markerData).get() | std::views::reverse) {
        auto rangeToReplace = SimpleRange { { node.get(), startOffset }, { node.get(), endOffset } };

        auto currentText = plainText(rangeToReplace);
        auto previousText = oldData.originalText;

        replaceContentsOfRangeInSession(*state, rangeToReplace, previousText);

        auto newData = DocumentMarker::WritingToolsTextSuggestionData { currentText, oldData.suggestionID, newState, oldData.decoration };
        auto newOffsetRange = OffsetRange { startOffset, endOffset + previousText.length() - currentText.length() };

        markers->addMarker(node, DocumentMarker { DocumentMarkerType::WritingToolsTextSuggestion, newOffsetRange, WTF::move(newData) });
    }
}

template<>
void WritingToolsController::writingToolsSessionDidReceiveAction<WritingTools::Session::Type::Composition>(WritingTools::Action action)
{
    CheckedPtr state = currentState<WritingTools::Session::Type::Composition>();
    if (!state) {
        ASSERT_NOT_REACHED();
        return;
    }

    RELEASE_LOG(WritingTools, "WritingToolsController::writingToolsSessionDidReceiveAction<Composition> [action: %hhu]", std::to_underlying(action));

    switch (action) {
    case WritingTools::Action::ShowOriginal: {
        showOriginalCompositionForSession();
        return;
    }

    case WritingTools::Action::ShowRewritten: {
        showRewrittenCompositionForSession();
        return;
    }

    case WritingTools::Action::Restart: {
        restartCompositionForSession();
        return;
    }
    }
}

void WritingToolsController::writingToolsSessionDidReceiveAction(const WritingTools::Session& session, WritingTools::Action action)
{
    RELEASE_LOG(WritingTools, "WritingToolsController::writingToolsSessionDidReceiveAction [action: %hhu]", std::to_underlying(action));

    switch (session.type) {
    case WritingTools::Session::Type::Proofreading: {
        writingToolsSessionDidReceiveAction<WritingTools::Session::Type::Proofreading>(action);
        break;
    }

    case WritingTools::Session::Type::Composition: {
        writingToolsSessionDidReceiveAction<WritingTools::Session::Type::Composition>(action);
        break;
    }
    }
}

template<>
void WritingToolsController::willEndWritingToolsSession<WritingTools::Session::Type::Proofreading>(bool accepted)
{
    RefPtr document = this->document();

    CheckedPtr state = currentState<WritingTools::Session::Type::Proofreading>();
    if (!state) {
        ASSERT_NOT_REACHED();
        return;
    }

    auto sessionRange = makeSimpleRange(state->contextRange);

    CheckedRef markers = document->markers();

    // If the session as a whole is not accepted, revert all the suggestions to their original text.

    // Collect the markers first since removing a marker from within the forEach() callback would destroy it
    // while DocumentMarkerController still holds a CheckedPtr to it.
    const auto suggestionMarkers = [&] {
        Vector<std::pair<Ref<Node>, WeakPtr<RenderedDocumentMarker>>> result;
        markers->forEach<DocumentMarkerController::IterationDirection::Backwards>(sessionRange, { DocumentMarkerType::WritingToolsTextSuggestion }, [&](auto& node, auto& marker) {
            result.append({ node, marker });
            return false;
        });
        return result;
    }();

    for (const auto& [node, weakMarker] : suggestionMarkers) {
        // Removing or replacing earlier suggestions may have removed this marker.
        CheckedPtr marker = weakMarker.get();
        if (!marker)
            continue;

        auto data = std::get<DocumentMarker::WritingToolsTextSuggestionData>(marker->data());
        auto offsetRange = OffsetRange { marker->startOffset(), marker->endOffset() };
        auto rangeToReplace = makeSimpleRange(node.get(), *marker);

        // The marker is about to be destroyed.
        marker = nullptr;
        markers->removeMarkers(node, offsetRange, { DocumentMarkerType::WritingToolsTextSuggestion });

        if (!accepted && data.state != DocumentMarker::WritingToolsTextSuggestionData::State::Rejected)
            replaceContentsOfRangeInSession(*state, rangeToReplace, data.originalText);
    }
}

template<>
NODELETE void WritingToolsController::willEndWritingToolsSession<WritingTools::Session::Type::Composition>(bool)
{
}

void WritingToolsController::willEndWritingToolsSession(const WritingTools::Session& session, bool accepted)
{
    // FIXME: Remove this branch once all composition types use the new effects system.
    if (session.type == WritingTools::Session::Type::Composition && session.compositionType == WritingTools::Session::CompositionType::SmartReply) {
        if (!accepted)
            writingToolsSessionDidReceiveAction<WritingTools::Session::Type::Composition>(WritingTools::Action::ShowOriginal);

        return;
    }

    switch (session.type) {
    case WritingTools::Session::Type::Proofreading:
        willEndWritingToolsSession<WritingTools::Session::Type::Proofreading>(accepted);
        break;
    case WritingTools::Session::Type::Composition:
        willEndWritingToolsSession<WritingTools::Session::Type::Composition>(accepted);
        break;
    }
}

template<>
void WritingToolsController::didEndWritingToolsSession<WritingTools::Session::Type::Proofreading>(bool)
{
    m_state = nullptr;
    m_clientPreservedNodes = { };
}

template<>
void WritingToolsController::didEndWritingToolsSession<WritingTools::Session::Type::Composition>(bool accepted)
{
    bool shouldConsiderAnimationsCompleted = [&] {
        auto* state = currentState<WritingTools::Session::Type::Composition>();
        if (!state) {
            ASSERT_NOT_REACHED();
            return false;
        }

        return !state->replacedRange && !state->pendingReplacedRange;
    }();

    if (shouldConsiderAnimationsCompleted) {
        // If `didEndWritingToolsSession` is called prior to any `didReceiveText` invocation, that implies that `finished`
        // will never be `true`. Consequently, the intelligence text animations will never be considered to be "complete"
        // since they depend on `finish` being `true`.
        //
        // In this case, there will be no source nor final animation, but there will be an initial animation, so consider
        // the intelligence text animations to be complete so that the state can be reset and the animation successfully removed.
        intelligenceTextAnimationsDidComplete();
    }

    auto clearState = WTF::makeScopeExit([&] mutable {
        this->removeCompositionClearStateDeferralReason<CompositionState::ClearStateDeferralReason::SessionInProgress>();
    });

    if (accepted)
        return;

    // If the session was not accepted, undo all the changes. This is essentially just the same as invoking the "show original" action.

    writingToolsSessionDidReceiveAction<WritingTools::Session::Type::Composition>(WritingTools::Action::ShowOriginal);
}

void WritingToolsController::didEndWritingToolsSession(const WritingTools::Session& session, bool accepted)
{
    RELEASE_LOG(WritingTools, "WritingToolsController::didEndWritingToolsSession [accepted: %d]", accepted);

    RefPtr document = this->document();
    if (!document) {
        ASSERT_NOT_REACHED();
        return;
    }

    document->editor().setSuppressEditingForWritingTools(false);

    // FIXME: Remove this branch once all composition types use the new effects system.
    if (session.type == WritingTools::Session::Type::Composition && session.compositionType == WritingTools::Session::CompositionType::SmartReply) {
        m_state = nullptr;
        m_clientPreservedNodes = { };
        return;
    }

    switch (session.type) {
    case WritingTools::Session::Type::Proofreading:
        didEndWritingToolsSession<WritingTools::Session::Type::Proofreading>(accepted);
        break;
    case WritingTools::Session::Type::Composition:
        didEndWritingToolsSession<WritingTools::Session::Type::Composition>(accepted);
        break;
    }
}

#pragma mark - Methods invoked via editing.

void WritingToolsController::updateStateForSelectedSuggestionIfNeeded()
{
    // Optimization: If there are no ongoing sessions, there is no need for any of this logic to
    // be executed, since there will be no relevant document markers anyways.
    CheckedPtr state = currentState<WritingTools::Session::Type::Proofreading>();
    if (!state)
        return;

    RefPtr document = this->document();
    if (!document) {
        ASSERT_NOT_REACHED();
        return;
    }

    // When clicking/tapping on a word that corresponds with a suggestion, mark it as being "reviewed",
    // which will also invoke the details popover.

    auto selectionRange = document->selection().selection().firstRange();
    if (!selectionRange)
        return;

    if (!document->selection().isCaret())
        return;

    auto nodeAndMarker = findTextSuggestionMarkerContainingRange(*selectionRange);
    if (!nodeAndMarker)
        return;

    auto& [node, marker] = *nodeAndMarker;
    auto data = std::get<DocumentMarker::WritingToolsTextSuggestionData>(marker.data());

    m_page->chrome().client().proofreadingSessionUpdateStateForSuggestionWithID(WritingTools::TextSuggestion::State::Reviewing, data.suggestionID);
}

static bool appliedCommandIsWritingToolsCommand(const Vector<Ref<WritingToolsCompositionCommand>>& commands, EditCommandComposition* composition)
{
    return std::ranges::any_of(commands, [composition = RefPtr { composition }](const auto& command) {
        return command->ensureComposition().ptr() == composition;
    });
}

void WritingToolsController::respondToUnappliedEditing(EditCommandComposition* composition)
{
    CheckedPtr state = currentState<WritingTools::Session::Type::Composition>();
    if (!state)
        return;

    if (!appliedCommandIsWritingToolsCommand(state->reappliedCommands, composition))
        return;

    state->unappliedCommands.append(state->reappliedCommands.takeLast());
}

void WritingToolsController::respondToReappliedEditing(EditCommandComposition* composition)
{
    CheckedPtr state = currentState<WritingTools::Session::Type::Composition>();
    if (!state)
        return;

    if (!appliedCommandIsWritingToolsCommand(state->unappliedCommands, composition))
        return;

    state->reappliedCommands.append(state->unappliedCommands.takeLast());
}

#pragma mark - Range-based methods.

// FIXME: These methods should be refactored to not rely on WritingToolsController.
// Maybe use an abstract class that yields a SimpleRange context range?

#pragma mark - Private instance helper methods.

std::optional<SimpleRange> WritingToolsController::activeSessionRange() const
{
    if (CheckedPtr state = dynamicDowncast<CompositionState>(m_state.get()))
        return state->reappliedCommands.last()->currentContextRange();
    if (CheckedPtr state = dynamicDowncast<ProofreadingState>(m_state.get()))
        return makeSimpleRange(state->contextRange);
    return std::nullopt;
}

template<WritingTools::Session::Type Type>
WritingToolsController::StateFromSessionType<Type>::Value* WritingToolsController::currentState()
{
    return dynamicDowncast<typename WritingToolsController::StateFromSessionType<Type>::Value>(m_state.get());
}

template<WritingTools::Session::Type Type>
const WritingToolsController::StateFromSessionType<Type>::Value* WritingToolsController::currentState() const
{
    return dynamicDowncast<typename WritingToolsController::StateFromSessionType<Type>::Value>(m_state.get());
}

RefPtr<Document> WritingToolsController::focusedDocument() const
{
    if (!m_page) {
        ASSERT_NOT_REACHED();
        return nullptr;
    }

    auto* frame = m_page->focusController().focusedOrMainFrame();
    if (!frame) {
        ASSERT_NOT_REACHED();
        return nullptr;
    }

    return frame->document();
}

RefPtr<Document> WritingToolsController::document() const
{
    if (CheckedPtr state = dynamicDowncast<CompositionState>(m_state); state && !state->reappliedCommands.isEmpty())
        return &state->reappliedCommands.last()->document();
    if (CheckedPtr state = dynamicDowncast<ProofreadingState>(m_state))
        return &state->contextRange->startContainer().document();

    return nullptr;
}

void WritingToolsController::showOriginalCompositionForSession()
{
    CheckedPtr state = currentState<WritingTools::Session::Type::Composition>();
    if (!state) {
        ASSERT_NOT_REACHED();
        return;
    }

    auto& stack = state->reappliedCommands;

    // Ensure that the sentinel command is never undone or removed from the stack.
    while (stack.size() > 1) {
        auto oldSize = stack.size();

        // Each call to `unapply` indirectly results in a call to `respondToUnappliedEditing`, which decrements the size of the stack.
        Ref lastCommand = borrow(stack)->last();
        lastCommand->ensureComposition()->unapply();

        RELEASE_ASSERT(oldSize > stack.size());
    }
}

void WritingToolsController::showRewrittenCompositionForSession()
{
    CheckedPtr state = currentState<WritingTools::Session::Type::Composition>();
    if (!state) {
        ASSERT_NOT_REACHED();
        return;
    }

    auto& stack = state->unappliedCommands;

    m_page->chrome().client().setIsInRedo(true);

    while (!stack.isEmpty()) {
        auto oldSize = stack.size();

        // Each call to `reapply` indirectly results in a call to `respondToReappliedEditing`, which decrements the size of the stack.
        Ref lastCommand = borrow(stack)->last();
        lastCommand->ensureComposition()->reapply();

        RELEASE_ASSERT(oldSize > stack.size());
    }

    m_page->chrome().client().setIsInRedo(false);
}

void WritingToolsController::restartCompositionForSession()
{
    RefPtr document = this->document();
    if (!document) {
        ASSERT_NOT_REACHED();
        return;
    }

    CheckedPtr state = currentState<WritingTools::Session::Type::Composition>();
    if (!state) {
        ASSERT_NOT_REACHED();
        return;
    }

    if (state->session.compositionType == WritingTools::SessionCompositionType::SmartReply) {
        // The restart side effects happen in the beginning of `didReceiveText` instead.
        // This is so that the replacement queue can operate correctly since it is async.
        return;
    }

    state->shouldCommitAfterReplacement = false;
    state->pendingReplacedRange = std::nullopt;
    state->replacedRange = std::nullopt;

    state->clearStateDeferralReasons.add({ CompositionState::ClearStateDeferralReason::AnimationInProgress, CompositionState::ClearStateDeferralReason::SessionInProgress });

    m_page->chrome().client().clearAnimationsForActiveWritingToolsSession();

    // Zero-to-one compositions are animated by UIKit/AppKit.
    if (!isZeroToOneCompositionType(state->session.compositionType)) {
        document->selection().clear();
        m_page->chrome().client().addInitialTextAnimationForActiveWritingToolsSession();
    }

    // The stack will never be empty as the sentinel command always exists.
    auto currentContextRange = state->reappliedCommands.last()->endingContextRange();
    state->reappliedCommands.append(WritingToolsCompositionCommand::create(Ref { *document }, currentContextRange));
}

std::optional<std::tuple<Node&, DocumentMarker&>> WritingToolsController::findTextSuggestionMarkerByID(const SimpleRange& outerRange, const WritingTools::TextSuggestion::ID& textSuggestionID) const
{
    RefPtr document = this->document();
    if (!document) {
        ASSERT_NOT_REACHED();
        return std::nullopt;
    }

    RefPtr<Node> targetNode;
    WeakPtr<RenderedDocumentMarker> targetMarker;

    protect(document->markers())->forEach(outerRange, { DocumentMarkerType::WritingToolsTextSuggestion }, [&textSuggestionID, &targetNode, &targetMarker](auto& node, auto& marker) mutable {
        auto data = std::get<DocumentMarker::WritingToolsTextSuggestionData>(marker.data());
        if (data.suggestionID != textSuggestionID)
            return false;

        targetNode = node;
        targetMarker = marker;

        return true;
    });

    if (targetNode && targetMarker)
        return { { *targetNode, *targetMarker } };

    return std::nullopt;
}

std::optional<SimpleRange> WritingToolsController::validatedRangeForSuggestionMarker(const SimpleRange& sessionRange, Node& node, const DocumentMarker& marker, const String& expectedCurrentText) const
{
    auto rangeToReplace = makeSimpleRange(node, marker);
    auto currentText = plainText(rangeToReplace);
    if (currentText == expectedCurrentText)
        return rangeToReplace;

    if (expectedCurrentText.isEmpty())
        return std::nullopt;

    auto sessionPlainText = plainText(sessionRange);
    auto staleOffset = characterRange(sessionRange, rangeToReplace).location;

    // Re-anchoring is a heuristic, so reject it when ambiguous (a tie) or when it collides with another suggestion's marker.
    size_t bestMatch = notFound;
    uint64_t bestDistance = std::numeric_limits<uint64_t>::max();
    uint64_t secondBestDistance = std::numeric_limits<uint64_t>::max();
    unsigned searchStart = 0;
    while (true) {
        auto matchIndex = sessionPlainText.find(expectedCurrentText, searchStart);
        if (matchIndex == notFound)
            break;
        uint64_t distance = matchIndex > staleOffset ? matchIndex - staleOffset : staleOffset - matchIndex;
        if (distance < bestDistance) {
            secondBestDistance = bestDistance;
            bestDistance = distance;
            bestMatch = matchIndex;
        } else if (distance < secondBestDistance)
            secondBestDistance = distance;
        searchStart = static_cast<unsigned>(matchIndex + 1);
    }

    if (bestMatch == notFound) {
        RELEASE_LOG(WritingTools, "WritingToolsController::validatedRangeForSuggestionMarker bailing - expected text of length %u not found in session range", expectedCurrentText.length());
        return std::nullopt;
    }

    if (secondBestDistance == bestDistance) {
        RELEASE_LOG(WritingTools, "WritingToolsController::validatedRangeForSuggestionMarker bailing - ambiguous match for expected text of length %u", expectedCurrentText.length());
        return std::nullopt;
    }

    CharacterRange resolvedCharacterRange { bestMatch, expectedCurrentText.length() };

    auto suggestionID = std::get<DocumentMarker::WritingToolsTextSuggestionData>(marker.data()).suggestionID;
    bool overlapsOtherSuggestion = false;
    if (RefPtr document = this->document()) {
        protect(document->markers())->forEach(sessionRange, { DocumentMarkerType::WritingToolsTextSuggestion }, [&](auto& otherNode, auto& otherMarker) {
            if (std::get<DocumentMarker::WritingToolsTextSuggestionData>(otherMarker.data()).suggestionID == suggestionID)
                return false;
            auto otherRange = characterRange(sessionRange, makeSimpleRange(otherNode, otherMarker));
            if (resolvedCharacterRange.location < otherRange.location + otherRange.length && otherRange.location < resolvedCharacterRange.location + resolvedCharacterRange.length) {
                overlapsOtherSuggestion = true;
                return true;
            }
            return false;
        });
    }

    if (overlapsOtherSuggestion) {
        RELEASE_LOG(WritingTools, "WritingToolsController::validatedRangeForSuggestionMarker bailing - re-anchored range overlaps another suggestion marker");
        return std::nullopt;
    }

    return resolveCharacterRange(sessionRange, resolvedCharacterRange);
}

std::optional<std::tuple<Node&, DocumentMarker&>> WritingToolsController::findTextSuggestionMarkerContainingRange(const SimpleRange& range) const
{
    RefPtr document = this->document();
    if (!document) {
        ASSERT_NOT_REACHED();
        return std::nullopt;
    }

    RefPtr<Node> targetNode;
    WeakPtr<RenderedDocumentMarker> targetMarker;

    protect(document->markers())->forEach(range, { DocumentMarkerType::WritingToolsTextSuggestion }, [&range, &targetNode, &targetMarker](auto& node, auto& marker) mutable {
        auto data = std::get<DocumentMarker::WritingToolsTextSuggestionData>(marker.data());

        auto markerRange = makeSimpleRange(node, marker);
        if (!contains(TreeType::ComposedTree, markerRange, range))
            return false;

        targetNode = node;
        targetMarker = marker;

        return true;
    });

    if (targetNode && targetMarker)
        return { { *targetNode, *targetMarker } };

    return std::nullopt;
}

static RefPtr<Node> highestNonEditableAncestorInEditableRoot(Node& node)
{
    if (node.hasEditableStyle())
        return nullptr;

    RefPtr<Node> highest = node;
    for (RefPtr parent = node.parentNode(); parent; parent = parent->parentNode()) {
        if (parent->hasEditableStyle())
            return highest;
        highest = parent;
    }
    return nullptr;
}

static SimpleRange rangeExpandedToIncludeNonEditableContent(const SimpleRange& range)
{
    RefPtr startNode = highestNonEditableAncestorInEditableRoot(protect(range.start.container));
    RefPtr endNode = highestNonEditableAncestorInEditableRoot(protect(range.end.container));
    if (startNode && startNode == endNode)
        return range;

    auto expandedRange = range;

    if (startNode) {
        if (auto start = makeBoundaryPointBeforeNode(*startNode))
            expandedRange.start = WTF::move(*start);
    }

    if (endNode) {
        if (auto end = makeBoundaryPointAfterNode(*endNode))
            expandedRange.end = WTF::move(*end);
    }

    return expandedRange;
}

void WritingToolsController::replaceContentsOfRangeInSession(ProofreadingState& state, const SimpleRange& range, const String& replacementText, WritingToolsCompositionCommand& groupedReplacements)
{
    RefPtr document = this->document();

    EditingScope editingScope { *document };
    groupedReplacements.replaceContentsOfRangeWithFragment(createFragmentFromText(range, replacementText), range, WritingToolsCompositionCommand::MatchStyle::Yes, WritingToolsCompositionCommand::State::InProgress);
    state.contextRange = createLiveRange(groupedReplacements.currentContextRange());
}

void WritingToolsController::replaceContentsOfRangeInSession(ProofreadingState& state, const SimpleRange& range, const String& replacementText)
{
    RefPtr document = this->document();

    auto sessionRange = makeSimpleRange(state.contextRange);

    auto sessionRangeCount = characterCount(sessionRange);
    auto resolvedCharacterRange = characterRange(sessionRange, range);

    document->selection().setSelection({ range });

    {
        EditingScope editingScope { *document };
        protect(protect(document)->editor())->replaceSelectionWithText(replacementText, Editor::SelectReplacement::Yes, Editor::SmartReplace::No, EditAction::InsertReplacement);
    }

    auto selection = document->selection().selection();

    auto newSessionRange = rangeExpandedAroundRangeByCharacters(selection, resolvedCharacterRange.location, sessionRangeCount - (resolvedCharacterRange.location + resolvedCharacterRange.length), defaultTextIteratorBehaviors);
    if (!newSessionRange) {
        ASSERT_NOT_REACHED();
        return;
    }

    state.contextRange = createLiveRange(*newSessionRange);
}

void WritingToolsController::replaceContentsOfRangeInSession(CompositionState& state, const SimpleRange& range, const AttributedString& replacementText, WritingToolsCompositionCommand::State commandState)
{
    RetainPtr platformReplacementText = replacementText.nsAttributedString();
    if (state.session.compositionType == WritingTools::Session::CompositionType::SmartReply)
        platformReplacementText = attributedStringApplyingBodyTextColorIfNecessary(*document(), platformReplacementText.get());

    RefPtr fragment = createFragment(protect(*document()->frame()), platformReplacementText.get(), { FragmentCreationOptions::NoInterchangeNewlines, FragmentCreationOptions::SanitizeMarkup });
    if (!fragment) {
        ASSERT_NOT_REACHED();
        return;
    }

    auto hasAttributes = std::ranges::any_of(replacementText.attributes, [](auto& rangeAndAttributeValues) {
        return !rangeAndAttributeValues.second.isEmpty();
    });
    auto matchStyle = hasAttributes ? WritingToolsCompositionCommand::MatchStyle::No : WritingToolsCompositionCommand::MatchStyle::Yes;

    EditingScope editingScope { *document() };
    Ref lastCommand = borrow(state.reappliedCommands)->last();
    lastCommand->replaceContentsOfRangeWithFragment(WTF::move(fragment), rangeExpandedToIncludeNonEditableContent(range), matchStyle, commandState);
}

void WritingToolsController::commitComposition(CompositionState& state, Document& document)
{
    {
        EditingScope editingScope { document };
        Ref lastCommand = borrow(state.reappliedCommands)->last();
        lastCommand->commit();
    }
    compositionSessionDidFinishReplacement();
}

} // namespace WebKit

#endif
