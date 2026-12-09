/*
 * Copyright (C) 2017-2021 Apple Inc. All rights reserved.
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

#include "config.h"
#include "MarkedText.h"

#include "Document.h"
#include "DocumentMarkerController.h"
#include "Editor.h"
#include "ElementRuleCollector.h"
#include "HighlightRegistry.h"
#include "RenderBoxModelObject.h"
#include "RenderHighlight.h"
#include "RenderObjectInlines.h"
#include "RenderText.h"
#include "RenderedDocumentMarker.h"
#include "Settings.h"
#include "StyleComputedStyle+GettersInlines.h"
#include "TextBoxSelectableRange.h"
#include <algorithm>
#include <ranges>

namespace WebCore {

Vector<MarkedText> MarkedText::subdivide(const Vector<MarkedText>& markedTexts, OverlapStrategy overlapStrategy)
{
    if (markedTexts.isEmpty())
        return { };

    struct Offset {
        enum Kind { Begin, End };
        Kind kind;
        unsigned value; // Copy of markedText.startOffset/endOffset to avoid the need to branch based on kind.
        unsigned markedTextIndex;
    };

    // 1. Build table of all offsets.
    ASSERT(markedTexts.size() < std::numeric_limits<unsigned>::max() / 2);
    unsigned numberOfMarkedTexts = markedTexts.size();
    unsigned numberOfOffsets = 2 * numberOfMarkedTexts;
    Vector<Offset> offsets(ReserveCapacityTag { }, numberOfOffsets);
    for (unsigned i = 0; i < numberOfMarkedTexts; ++i) {
        offsets.append({ Offset::Begin, markedTexts[i].startOffset, i });
        offsets.append({ Offset::End, markedTexts[i].endOffset, i });
    }

    // 2. Sort offsets such that begin offsets are in paint order and end offsets are in reverse paint order.
    std::ranges::sort(offsets, [&](const Offset& a, const Offset& b) {
        auto aType = markedTexts[a.markedTextIndex].type;
        auto bType = markedTexts[b.markedTextIndex].type;
        return a.value < b.value || (a.value == b.value && a.kind == b.kind && a.kind == Offset::Begin && aType < bType)
        || (a.value == b.value && a.kind == b.kind && a.kind == Offset::End && aType > bType);
    });

    // 3. Compute intersection.
    Vector<MarkedText> result(ReserveCapacityTag { }, numberOfMarkedTexts);
    Vector<bool> processedMarkedTexts(FillWith { }, numberOfMarkedTexts, false);
    unsigned offsetSoFar = offsets[0].value;
    for (unsigned i = 1; i < numberOfOffsets; ++i) {
        if (offsets[i].value > offsets[i - 1].value) {
            if (overlapStrategy == OverlapStrategy::Frontmost) {
                std::optional<unsigned> frontmost;
                for (unsigned j = 0; j < i; ++j) {
                    auto index = offsets[j].markedTextIndex;
                    if (!processedMarkedTexts[index] && (!frontmost || markedTexts[index].type > markedTexts[offsets[*frontmost].markedTextIndex].type))
                        frontmost = j;
                }
                if (frontmost) {
                    auto& frontmostMarkedText = markedTexts[offsets[*frontmost].markedTextIndex];
                    result.append({ offsetSoFar, offsets[i].value, frontmostMarkedText.type, frontmostMarkedText.marker.get(), frontmostMarkedText.highlightName });
                }
            } else {
                // The appended marked texts may not be in paint order. We will fix this up at the end of this function.
                for (unsigned j = 0; j < i; ++j) {
                    auto index = offsets[j].markedTextIndex;
                    if (!processedMarkedTexts[index]) {
                        auto& markedText = markedTexts[index];
                        result.append({ offsetSoFar, offsets[i].value, markedText.type, markedText.marker.get(), markedText.highlightName, markedText.priority });
                    }
                }
            }
            offsetSoFar = offsets[i].value;
        }
        if (offsets[i].kind == Offset::End)
            processedMarkedTexts[offsets[i].markedTextIndex] = true;
    }
    // Fix up; sort the marked texts so that they are in paint order.
    if (overlapStrategy == OverlapStrategy::None)
        std::ranges::sort(result, [] (const MarkedText& a, const MarkedText& b) { return a.startOffset < b.startOffset || (a.startOffset == b.startOffset && a.type < b.type); });
    return result;
}

Vector<MarkedText> MarkedText::collectForHighlights(const RenderText& renderer, const TextBoxSelectableRange& selectableRange, PaintPhase phase)
{
    Vector<MarkedText> markedTexts;
    RenderHighlight renderHighlight;
    if (auto highlightRegistry = renderer.document().highlightRegistryIfExists()) {
        for (auto& [highlightName, highlight] : highlightRegistry->map()) {
            CheckedPtr renderStyle = renderer.lazyPseudoElementStyle({ PseudoElementType::Highlight, highlightName });
            if (!renderStyle)
                continue;
            if (renderStyle->textDecorationLineInEffect().isNone() && phase == PaintPhase::Decoration)
                continue;
            auto& protectedHighlight = highlightFromMapValue(highlight);
            for (Ref highlightRange : protectedHighlight.highlightRangesFor(renderer)) {
                if (!renderHighlight.setRenderRange(highlightRange))
                    continue;
                auto* range = highlightRange->range();
                if (!range)
                    continue;
                if (auto* staticRange = dynamicDowncast<StaticRange>(*range); staticRange
                    && (!staticRange->computeValidity() || staticRange->collapsed()))
                    continue;
                // FIXME: Potentially move this check elsewhere, to where we collect this range information.
                auto hasRenderer = [&] {
                    IntersectingNodeRange nodes(makeSimpleRange(*range));
                    for (auto& iterator : nodes) {
                        if (iterator.renderer())
                            return true;
                    }
                    return false;
                }();
                if (!hasRenderer)
                    continue;

                auto [highlightStart, highlightEnd] = renderHighlight.rangeForTextBox(renderer, selectableRange);

                if (highlightStart < highlightEnd) {
                    int currentPriority = highlight->priority();
                    // If we can just append it to the end, do that instead.
                    if (markedTexts.isEmpty() || markedTexts.last().priority <= currentPriority)
                        markedTexts.append({ highlightStart, highlightEnd, MarkedText::Type::Highlight, nullptr, highlightName, currentPriority });
                    else {
                        // Gets the first place such that it > currentPriority.
                        auto it = std::upper_bound(markedTexts.begin(), markedTexts.end(), currentPriority, [](const auto targetMarkedTextPriority, const auto& markedText) {
                            return targetMarkedTextPriority < markedText.priority;
                        });

                        markedTexts.insert(std::distance(markedTexts.begin(), it), { highlightStart, highlightEnd, MarkedText::Type::Highlight, nullptr, highlightName, currentPriority });
                    }
                }
            }
        }
    }

    auto appendMarkedTextHighlights = [&](const HighlightRegistry& registry, MarkedText::Type markedTextType) {
        for (auto& entry : registry.map()) {
            auto& highlight = highlightFromMapValue(entry.value);
            for (Ref highlightRange : highlight.highlightRangesFor(renderer)) {
                if (!renderHighlight.setRenderRange(highlightRange))
                    continue;

                auto [highlightStart, highlightEnd] = renderHighlight.rangeForTextBox(renderer, selectableRange);
                if (highlightStart < highlightEnd)
                    markedTexts.append({ highlightStart, highlightEnd, markedTextType });
            }
        }
    };

    if (renderer.document().settings().scrollToTextFragmentEnabled()) {
        if (RefPtr registry = renderer.document().fragmentHighlightRegistryIfExists())
            appendMarkedTextHighlights(*registry, MarkedText::Type::FragmentHighlight);
    }

    if (RefPtr registry = renderer.document().textExtractionHighlightRegistryIfExists())
        appendMarkedTextHighlights(*registry, MarkedText::Type::TextExtractionHighlight);

#if ENABLE(APP_HIGHLIGHTS)
    if (RefPtr registry = renderer.document().appHighlightRegistryIfExists(); registry && registry->highlightsVisibility() == HighlightVisibility::Visible)
        appendMarkedTextHighlights(*registry, MarkedText::Type::AppHighlight);
#endif
    return markedTexts;
}

Vector<MarkedText> MarkedText::collectForDocumentMarkers(const RenderText& renderer, const TextBoxSelectableRange& selectableRange, PaintPhase phase, OptionSet<PaintBehavior> paintBehavior)
{
    if (!renderer.textNode())
        return { };

    CheckedPtr markerController = renderer.document().markersIfExists();
    if (!markerController)
        return { };

    auto markers = markerController->markersFor(*renderer.textNode());

    auto markedTextTypeForMarkerType = [] (DocumentMarkerType type) {
        switch (type) {
        case DocumentMarkerType::Spelling:
            return MarkedText::Type::SpellingError;
        case DocumentMarkerType::Grammar:
            return MarkedText::Type::GrammarError;
        case DocumentMarkerType::CorrectionIndicator:
            return MarkedText::Type::Correction;
#if ENABLE(WRITING_TOOLS)
        case DocumentMarkerType::WritingToolsTextSuggestion:
            return MarkedText::Type::WritingToolsTextSuggestion;
#endif
        case DocumentMarkerType::TextMatch:
            return MarkedText::Type::TextMatch;
        case DocumentMarkerType::DictationAlternatives:
            return MarkedText::Type::DictationAlternatives;
#if PLATFORM(IOS_FAMILY)
        case DocumentMarkerType::DictationPhraseWithAlternatives:
            return MarkedText::Type::DictationPhraseWithAlternatives;
#endif
        case DocumentMarkerType::ActiveTextMatch:
            return MarkedText::Type::ActiveTextMatch;
        default:
            return MarkedText::Type::Unmarked;
        }
    };

    Vector<MarkedText> markedTexts(ReserveCapacityTag { }, markers.size());

    // Give any document markers that touch this run a chance to draw before the text has been drawn.
    // Note end() points at the last char, not one past it like endOffset and ranges do.
    for (auto& marker : markers) {
        // Collect either the background markers or the foreground markers, but not both
        switch (marker->type()) {
        case DocumentMarkerType::Grammar:
        case DocumentMarkerType::Spelling:
            if (paintBehavior.contains(PaintBehavior::RecordCanvasDrawable))
                continue;
            break;
        case DocumentMarkerType::CorrectionIndicator:
#if ENABLE(WRITING_TOOLS)
        case DocumentMarkerType::WritingToolsTextSuggestion:
#endif
        case DocumentMarkerType::Replacement:
        case DocumentMarkerType::DictationAlternatives:
#if PLATFORM(IOS_FAMILY)
        // FIXME: Remove the PLATFORM(IOS_FAMILY)-guard.
        case DocumentMarkerType::DictationPhraseWithAlternatives:
#endif
            if (phase != MarkedText::PaintPhase::Decoration || paintBehavior.contains(PaintBehavior::RecordCanvasDrawable))
                continue;
            break;
        case DocumentMarkerType::TextMatch:
            if (!protect(renderer.frame())->editor().markedTextMatchesAreHighlighted())
                continue;
            if (phase == MarkedText::PaintPhase::Decoration)
                continue;
            break;
        case DocumentMarkerType::ActiveTextMatch:
            if (phase == MarkedText::PaintPhase::Decoration)
                continue;
            break;
#if ENABLE(TELEPHONE_NUMBER_DETECTION)
        case DocumentMarkerType::TelephoneNumber:
            if (!protect(renderer.frame())->editor().markedTextMatchesAreHighlighted())
                continue;
            if (phase != MarkedText::PaintPhase::Background)
                continue;
            break;
#endif
        default:
            continue;
        }

        if (marker->endOffset() <= selectableRange.start) {
            // Marker is completely before this run. This might be a marker that sits before the
            // first run we draw, or markers that were within runs we skipped due to truncation.
            continue;
        }

        if (marker->startOffset() >= selectableRange.start + selectableRange.length) {
            // Marker is completely after this run, bail. A later run will paint it.
            break;
        }

        // Marker intersects this run. Collect it.
        switch (marker->type()) {
        case DocumentMarkerType::Spelling:
        case DocumentMarkerType::CorrectionIndicator:
#if ENABLE(WRITING_TOOLS)
        case DocumentMarkerType::WritingToolsTextSuggestion: {
            auto shouldPaintMarker = [&] {
                if (marker->type() != DocumentMarkerType::WritingToolsTextSuggestion)
                    return true;

                auto data = std::get<DocumentMarker::WritingToolsTextSuggestionData>(marker->data());

                if (data.state != DocumentMarker::WritingToolsTextSuggestionData::State::Accepted)
                    return false;

                if (data.decoration == DocumentMarker::WritingToolsTextSuggestionData::Decoration::None)
                    return false;

                return true;
            }();

            if (!shouldPaintMarker)
                break;

            [[fallthrough]];
        }
#endif
        case DocumentMarkerType::DictationAlternatives:
        case DocumentMarkerType::Grammar:
#if PLATFORM(IOS_FAMILY)
        // FIXME: See <rdar://problem/8933352>. Also, remove the PLATFORM(IOS_FAMILY)-guard.
        case DocumentMarkerType::DictationPhraseWithAlternatives:
#endif
        case DocumentMarkerType::ActiveTextMatch:
        case DocumentMarkerType::TextMatch: {
            auto [clampedStart, clampedEnd] = selectableRange.clamp(marker->startOffset(), marker->endOffset());

            auto markedTextType = markedTextTypeForMarkerType(marker->type());
            markedTexts.append({ clampedStart, clampedEnd, markedTextType, marker.get() });
            break;
        }
        case DocumentMarkerType::Replacement:
            break;
#if ENABLE(TELEPHONE_NUMBER_DETECTION)
        case DocumentMarkerType::TelephoneNumber:
            break;
#endif
        default:
            ASSERT_NOT_REACHED();
        }
    }
    return markedTexts;
}

Vector<MarkedText> MarkedText::collectForDraggedAndTransparentContent(const DocumentMarkerType type, const RenderText& renderer, const TextBoxSelectableRange& selectableRange)
{
    auto markerTypeForDocumentMarker = [] (DocumentMarkerType type) {
        switch (type) {
        case DocumentMarkerType::DraggedContent:
            return MarkedText::Type::DraggedContent;
        case DocumentMarkerType::TransparentContent:
            return MarkedText::Type::TransparentContent;
        default:
            return MarkedText::Type::Unmarked;
        }
    };
    Type markerType = markerTypeForDocumentMarker(type);
    if (markerType == MarkedText::Type::Unmarked) {
        ASSERT_NOT_REACHED();
        return { };
    }
    auto contentRanges = renderer.contentRangesBetweenOffsetsForType(type, selectableRange.start, selectableRange.start + selectableRange.length);

    return contentRanges.map([&](const auto& range) -> MarkedText {
        return { selectableRange.clamp(range.first), selectableRange.clamp(range.second), markerType };
    });
}

Vector<MarkedText> MarkedText::collectForDictationStreamingOpacity(const RenderText& renderer, const TextBoxSelectableRange& selectableRange)
{
    if (!renderer.textNode())
        return { };

    CheckedPtr markerController = renderer.document().markersIfExists();
    if (!markerController)
        return { };

    auto markers = markerController->markersFor(*renderer.textNode(), DocumentMarkerType::DictationStreamingOpacity);
    if (markers.isEmpty())
        return { };

    Vector<MarkedText> result(ReserveCapacityTag { }, markers.size());
    for (auto& marker : markers) {
        auto [clampedStart, clampedEnd] = selectableRange.clamp(marker->startOffset(), marker->endOffset());
        if (clampedStart < clampedEnd)
            result.append({ clampedStart, clampedEnd, MarkedText::Type::DictationStreamingOpacity, marker.get() });
    }
    return result;
}

}
