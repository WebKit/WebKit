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
#import "PlatformWritingToolsUtilities.h"

#import <WebCore/WritingToolsTypes.h>

namespace WebKit {

#pragma mark - Conversions from web types to platform types.

CocoaWritingToolsBehavior convertToCocoaWritingToolsBehavior(WebCore::WritingTools::Behavior behavior)
{
    switch (behavior) {
    case WebCore::WritingTools::Behavior::None:
        return CocoaWritingToolsBehaviorNone;

    case WebCore::WritingTools::Behavior::Default:
        return CocoaWritingToolsBehaviorDefault;

    case WebCore::WritingTools::Behavior::Limited:
        return CocoaWritingToolsBehaviorLimited;

    case WebCore::WritingTools::Behavior::Complete:
        return CocoaWritingToolsBehaviorComplete;
    }
}

WTRequestedTool convertToPlatformRequestedTool(WebCore::WritingTools::RequestedTool tool)
{
    return static_cast<WTRequestedTool>(tool);
}

WTTextSuggestionState convertToPlatformTextSuggestionState(WebCore::WritingTools::TextSuggestion::State state)
{
    switch (state) {
    case WebCore::WritingTools::TextSuggestion::State::Pending:
        return WTTextSuggestionStatePending;
    case WebCore::WritingTools::TextSuggestion::State::Reviewing:
        return WTTextSuggestionStateReviewing;
    case WebCore::WritingTools::TextSuggestion::State::Accepted:
        ALLOW_DEPRECATED_DECLARATIONS_BEGIN
        return WTTextSuggestionStateAccepted;
        ALLOW_DEPRECATED_DECLARATIONS_END
    case WebCore::WritingTools::TextSuggestion::State::Rejected:
        return WTTextSuggestionStateRejected;
    case WebCore::WritingTools::TextSuggestion::State::Invalid:
        return WTTextSuggestionStateInvalid;
    }
}

RetainPtr<WTContext> convertToPlatformContext(const WebCore::WritingTools::Context& contextData)
{
    RetainPtr attributedText = contextData.attributedText.nsAttributedString();

    auto length = [attributedText length];
    auto location = std::min<NSUInteger>(contextData.range.location, length);
    auto rangeLength = std::min<NSUInteger>(contextData.range.length, length - location);

    return adoptNS([[WTContext alloc] initWithAttributedText:attributedText.get() range:NSMakeRange(location, rangeLength)]);
}

#pragma mark - Conversions from platform types to web types.

WebCore::WritingTools::Behavior convertToWebWritingToolsBehavior(CocoaWritingToolsBehavior behavior)
{
    switch (behavior) {
    case CocoaWritingToolsBehaviorNone:
        return WebCore::WritingTools::Behavior::None;

    case CocoaWritingToolsBehaviorDefault:
        return WebCore::WritingTools::Behavior::Default;

    case CocoaWritingToolsBehaviorLimited:
        return WebCore::WritingTools::Behavior::Limited;

    case CocoaWritingToolsBehaviorComplete:
        return WebCore::WritingTools::Behavior::Complete;
    }
}

WebCore::WritingTools::RequestedTool convertToWebRequestedTool(WTRequestedTool tool)
{
    return static_cast<WebCore::WritingTools::RequestedTool>(tool);
}

WebCore::WritingTools::TextSuggestion::State convertToWebTextSuggestionState(WTTextSuggestionState state)
{
    switch (state) {
    case WTTextSuggestionStatePending:
        return WebCore::WritingTools::TextSuggestion::State::Pending;
    case WTTextSuggestionStateReviewing:
        return WebCore::WritingTools::TextSuggestion::State::Reviewing;
        ALLOW_DEPRECATED_DECLARATIONS_BEGIN
    case WTTextSuggestionStateAccepted:
        ALLOW_DEPRECATED_DECLARATIONS_END
        return WebCore::WritingTools::TextSuggestion::State::Accepted;
    case WTTextSuggestionStateRejected:
        return WebCore::WritingTools::TextSuggestion::State::Rejected;
    case WTTextSuggestionStateInvalid:
        return WebCore::WritingTools::TextSuggestion::State::Invalid;
    default:
        ASSERT_NOT_REACHED();
        return WebCore::WritingTools::TextSuggestion::State::Invalid;
    }
}

WebCore::WritingTools::Action convertToWebAction(WTAction action)
{
    switch (action) {
    case WTActionShowOriginal:
        return WebCore::WritingTools::Action::ShowOriginal;
    case WTActionShowRewritten:
        return WebCore::WritingTools::Action::ShowRewritten;
    case WTActionCompositionRestart:
        return WebCore::WritingTools::Action::Restart;

    // FIXME (rdar://141822568): Handle all Writing Tools actions.
    default:
        return WebCore::WritingTools::Action::Restart;
    }
}

WebCore::WritingTools::Session::Type convertToWebSessionType(WTSessionType type)
{
    switch (type) {
    case WTSessionTypeProofreading:
        return WebCore::WritingTools::Session::Type::Proofreading;
    case WTSessionTypeComposition:
        return WebCore::WritingTools::Session::Type::Composition;
    }
}

WebCore::WritingTools::Session::CompositionType convertToWebCompositionSessionType(WTCompositionSessionType type)
{
    switch (type) {
    case WTCompositionSessionTypeNone:
        return WebCore::WritingTools::Session::CompositionType::None;

    case WTCompositionSessionTypeCompose:
        return WebCore::WritingTools::Session::CompositionType::Compose;

    case WTCompositionSessionTypeSmartReply:
        return WebCore::WritingTools::Session::CompositionType::SmartReply;

    default:
        return WebCore::WritingTools::Session::CompositionType::Other;
    }
}

std::optional<WebCore::WritingTools::Context> convertToWebContext(WTContext *context)
{
    auto contextUUID = WTF::UUID::fromNSUUID(retainPtr(context.uuid).get());
    if (!contextUUID)
        return std::nullopt;

    return { { *contextUUID, WebCore::AttributedString::fromNSAttributedString(context.attributedText), { context.range } } };
}

std::optional<WebCore::WritingTools::Session> convertToWebSession(WTSession *session)
{
    auto sessionUUID = WTF::UUID::fromNSUUID(retainPtr(session.uuid).get());
    if (!sessionUUID)
        return std::nullopt;

    auto isFromExternalResult = [session respondsToSelector:@selector(isFromExternalResult)] && session.isFromExternalResult ? WebCore::WritingTools::IsFromExternalResult::Yes : WebCore::WritingTools::IsFromExternalResult::No;

    return { { *sessionUUID, convertToWebSessionType(session.type), convertToWebCompositionSessionType(session.compositionSessionType), WebCore::WritingTools::IsForProofreadingReview::No, isFromExternalResult } };
}

std::optional<WebCore::WritingTools::TextSuggestion> convertToWebTextSuggestion(WTTextSuggestion *suggestion)
{
    auto suggestionUUID = WTF::UUID::fromNSUUID(retainPtr(suggestion.uuid).get());
    if (!suggestionUUID)
        return std::nullopt;

    return { { *suggestionUUID, { suggestion.originalRange }, { suggestion.replacement }, convertToWebTextSuggestionState(suggestion.state) } };
}

} // namespace WebKit

#endif
