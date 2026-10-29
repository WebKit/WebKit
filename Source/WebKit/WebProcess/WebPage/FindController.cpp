/*
 * Copyright (C) 2010-2025 Apple Inc. All rights reserved.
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
#include "FindController.h"

#include "DrawingArea.h"
#include "FindIndicator.h"
#include "FindOverlayPainter.h"
#include "MessageSenderInlines.h"
#include "PluginView.h"
#include "WKPage.h"
#include "WebFrame.h"
#include "WebImage.h"
#include "WebInspectorBackend.h"
#include "WebPage.h"
#include "WebPageProxyMessages.h"
#include <WebCore/BoundaryPointInlines.h>
#include <WebCore/DocumentMarkerController.h>
#include <WebCore/DocumentMarkers.h>
#include <WebCore/DocumentView.h>
#include <WebCore/FindOptions.h>
#include <WebCore/FindRevealAlgorithms.h>
#include <WebCore/FloatQuad.h>
#include <WebCore/FocusController.h>
#include <WebCore/FrameDestructionObserverInlines.h>
#include <WebCore/FrameSelection.h>
#include <WebCore/GeometryUtilities.h>
#include <WebCore/HTMLMediaElement.h>
#include <WebCore/ImageAnalysisQueue.h>
#include <WebCore/ImageBuffer.h>
#include <WebCore/ImageOverlay.h>
#include <WebCore/LocalFrameInlines.h>
#include <WebCore/LocalFrameView.h>
#include <WebCore/Page.h>
#include <WebCore/PageOverlayController.h>
#include <WebCore/PlatformMouseEvent.h>
#include <WebCore/PluginDocument.h>
#include <WebCore/Range.h>
#include <WebCore/RenderObject.h>
#include <WebCore/ShareableBitmap.h>
#include <WebCore/SimpleRange.h>
#include <wtf/Borrow.h>
#include <wtf/Forward.h>
#include <wtf/TZoneMallocInlines.h>

#if PLATFORM(MAC)
#include "RemoteLayerTreeTransaction.h"
#include <WebCore/GraphicsLayer.h>
#include <WebCore/RemoteFrame.h>
#include <WebCore/RemoteFrameView.h>
#include <WebCore/RenderLayerCompositor.h>
#include <WebCore/RenderView.h>
#endif

namespace WebKit {
using namespace WebCore;

WTF_MAKE_TZONE_ALLOCATED_IMPL(FindController);

#if ENABLE(VIDEO)
static Vector<FindMatch> mergeByDocumentOrder(Page& page, Vector<SimpleRange>&& domRanges, Vector<CueMatch>&& cueMatches)
{
    Vector<FindMatch> merged(ReserveCapacityTag { }, domRanges.size() + cueMatches.size());

    Borrow borrowedDomRanges = domRanges;
    Borrow borrowedCueMatches = cueMatches;
    size_t rangeIndex = 0;
    size_t cueIndex = 0;
    page.forEachDocument([&](Document& document) {
        auto rangeBelongsToDocument = [&] {
            return rangeIndex < domRanges.size() && &domRanges[rangeIndex].start.document() == &document;
        };
        auto nextCueElementInDocument = [&]() -> RefPtr<HTMLMediaElement> {
            while (cueIndex < cueMatches.size()) {
                RefPtr mediaElement = cueMatches[cueIndex].mediaElement.get();
                if (!mediaElement) {
                    ++cueIndex;
                    continue;
                }
                return &mediaElement->document() == &document ? mediaElement : nullptr;
            }
            return nullptr;
        };

        bool haveRange = rangeBelongsToDocument();
        RefPtr cueElement = nextCueElementInDocument();
        while (haveRange || cueElement) {
            bool takeRange = haveRange && (!cueElement || is_lt(treeOrder<ComposedTree>(domRanges[rangeIndex].start, makeBoundaryPointBeforeNodeContents(*cueElement))));
            if (takeRange)
                merged.append(WTF::move(borrowedDomRanges[rangeIndex++]));
            else
                merged.append(WTF::move(borrowedCueMatches[cueIndex++]));
            haveRange = rangeBelongsToDocument();
            cueElement = nextCueElementInDocument();
        }
    });

    return merged;
}

static std::optional<size_t> indexOfCursor(const Vector<FindMatch>& merged, const std::optional<FindMatch>& cursor)
{
    if (!cursor)
        return std::nullopt;
    for (size_t matchIndex = 0; matchIndex < merged.size(); ++matchIndex) {
        if (merged[matchIndex] == *cursor)
            return matchIndex;
    }
    return std::nullopt;
}

static size_t cueIndexNearestPlayhead(const Vector<FindMatch>& merged, size_t matchIndex, bool backwards)
{
    auto* cue = std::get_if<CueMatch>(&merged[matchIndex]);
    if (!cue)
        return matchIndex;
    RefPtr media = cue->mediaElement.get();
    if (!media)
        return matchIndex;

    auto isSameMediaCue = [&](size_t index) {
        auto* candidate = std::get_if<CueMatch>(&merged[index]);
        return candidate && candidate->mediaElement.get() == media.get();
    };

    double currentTime = media->currentTime();
    size_t nearestIndex = matchIndex;

    Borrow borrowedMerged = merged;
    if (!backwards) {
        for (size_t index = matchIndex; index < merged.size() && isSameMediaCue(index); ++index) {
            nearestIndex = index;
            if (std::get<CueMatch>(borrowedMerged[index]).seekTime.toDouble() >= currentTime)
                return index;
        }
        return nearestIndex;
    }

    for (size_t index = matchIndex + 1; index && isSameMediaCue(index - 1); --index) {
        nearestIndex = index - 1;
        if (std::get<CueMatch>(borrowedMerged[index - 1]).seekTime.toDouble() <= currentTime)
            return index - 1;
    }
    return nearestIndex;
}

static std::optional<size_t> indexClosestToSelection(const Vector<FindMatch>& merged, const std::optional<SimpleRange>& selection, bool backwards)
{
    if (merged.isEmpty() || !selection)
        return std::nullopt;

    auto positionOf = [](const FindMatch& match) -> std::optional<BoundaryPoint> {
        if (auto* range = std::get_if<SimpleRange>(&match))
            return range->start;
        if (RefPtr mediaElement = std::get<CueMatch>(match).mediaElement.get())
            return makeBoundaryPointBeforeNodeContents(*mediaElement);
        return std::nullopt;
    };

    auto anchor = selection->start;
    Borrow borrowedMerged = merged;
    if (!backwards) {
        for (size_t matchIndex = 0; matchIndex < merged.size(); ++matchIndex) {
            if (auto position = positionOf(borrowedMerged[matchIndex]); position && is_gteq(treeOrder<ComposedTree>(*position, anchor)))
                return cueIndexNearestPlayhead(merged, matchIndex, backwards);
        }
        return std::nullopt;
    }
    for (size_t matchIndex = merged.size(); matchIndex > 0; --matchIndex) {
        if (auto position = positionOf(borrowedMerged[matchIndex - 1]); position && is_lteq(treeOrder<ComposedTree>(*position, anchor)))
            return cueIndexNearestPlayhead(merged, matchIndex - 1, backwards);
    }
    return std::nullopt;
}
#endif // ENABLE(VIDEO)

FindController::FindController(WebPage* webPage)
    : m_webPage(webPage)
#if PLATFORM(IOS_FAMILY)
    , m_findIndicator(WTF::makeUnique<FindIndicatorIOS>(webPage))
#else
    , m_findIndicator(WTF::makeUnique<FindIndicator>(webPage))
#endif
{
}

FindController::~FindController() = default;

#if ENABLE(PDF_PLUGIN)

PluginView* FindController::mainFramePlugIn()
{
    return protect(m_webPage.get())->mainFramePlugIn();
}

#endif

void FindController::countStringMatches(const String& string, OptionSet<FindOptions> options, unsigned maxMatchCount, CompletionHandler<void(uint32_t)>&& completionHandler)
{
    setLastFindDidRequestOverlay(options.contains(FindOptions::ShowOverlay));

    if (maxMatchCount == std::numeric_limits<unsigned>::max())
        --maxMatchCount;

    unsigned matchCount;
#if ENABLE(PDF_PLUGIN)
    if (RefPtr pluginView = mainFramePlugIn())
        matchCount = pluginView->countFindMatches(string, core(options), maxMatchCount + 1);
    else
#endif
    {
        RefPtr webPage { m_webPage.get() };
        bool shouldShowOverlay = options.contains(FindOptions::ShowOverlay);
        bool shouldShowHighlight = options.contains(FindOptions::ShowHighlight);
        if (shouldShowOverlay || shouldShowHighlight) {
            auto result = protect(webPage->corePage())->findTextMatches(string, core(options), maxMatchCount);
            matchCount = result.ranges.size();
            protect(webPage->corePage())->markAllMatchesForText(string, core(options), shouldShowHighlight, maxMatchCount + 1);
        } else {
            matchCount = protect(webPage->corePage())->countFindMatches(string, core(options), maxMatchCount + 1);
            protect(webPage->corePage())->unmarkAllTextMatches();
        }
#if ENABLE(VIDEO)
        matchCount += protect(webPage->corePage())->findCueMatches(string, core(options)).size();
#endif

        updateFindPageOverlay(shouldShowOverlay);
    }

    if (matchCount > maxMatchCount)
        matchCount = static_cast<unsigned>(kWKMoreThanMaximumMatchCount);

    completionHandler(matchCount);
}

uint32_t FindController::replaceMatches(const Vector<uint32_t>& matchIndices, const String& replacementText, bool selectionOnly)
{
    RefPtr webPage { m_webPage.get() };
    if (matchIndices.isEmpty())
        return protect(webPage->corePage())->replaceSelectionWithText(replacementText);

    // FIXME: This is an arbitrary cap on the maximum number of matches to try and replace, to prevent the web process from
    // hanging while replacing an enormous amount of matches. In the future, we should handle replacement in batches, and
    // periodically update an NSProgress in the UI process when a batch of find-in-page matches are replaced.
    constexpr uint32_t maximumNumberOfMatchesToReplace = 1000;

    Vector<SimpleRange> rangesToReplace(ReserveCapacityTag { }, std::min<uint32_t>(maximumNumberOfMatchesToReplace, matchIndices.size()));
    Borrow borrowedFindMatches = m_findMatches;
    for (auto index : borrow(matchIndices)) {
        if (index < m_findMatches.size())
            rangesToReplace.append(borrowedFindMatches[index]);
        if (rangesToReplace.size() >= maximumNumberOfMatchesToReplace)
            break;
    }
    return protect(webPage->corePage())->replaceRangesWithText(rangesToReplace, replacementText, selectionOnly);
}

RefPtr<LocalFrame> FindController::frameWithSelection(Page* page)
{
    for (RefPtr<Frame> frame = page->mainFrame(); frame; frame = frame->tree().traverseNext()) {
        auto* localFrame = dynamicDowncast<LocalFrame>(frame.get());
        if (!localFrame)
            continue;

        if (localFrame->selection().isCaretOrRange())
            return localFrame;
    }
    return nullptr;
}

std::optional<FrameIdentifier> FindController::applyFindMatch(const FindMatch& match, OptionSet<FindOptions> options)
{
    RefPtr webPage { m_webPage.get() };
    if (!webPage)
        return std::nullopt;

    if (auto* range = std::get_if<SimpleRange>(&match)) {
        RefPtr frame = range->start.document().frame();
        if (!frame || !range->start.container->isConnected())
            return std::nullopt;
        if (!options.contains(FindOptions::DoNotSetSelection)) {
            if (RefPtr previousFrame = dynamicDowncast<LocalFrame>(protect(webPage->corePage())->focusController().focusedFrame()); previousFrame && previousFrame != frame)
                protect(previousFrame->selection())->clear();
            protect(frame->selection())->setSelection(*range);
            protect(webPage->corePage())->focusController().setFocusedFrame(frame.get());
        }
        return frame->frameID();
    }

#if ENABLE(VIDEO)
    auto& cue = std::get<CueMatch>(match);
    RefPtr media = cue.mediaElement.get();
    if (!media)
        return std::nullopt;
    RefPtr frame = media->document().frame();
    if (!frame)
        return std::nullopt;
    if (!options.contains(FindOptions::DoNotSetSelection)) {
        // Clear any prior text selection so it isn't left highlighted while parked on the video.
        if (RefPtr selectedFrame = frameWithSelection(protect(webPage->corePage()).get()))
            protect(selectedFrame->selection())->clear();
        media->setCurrentTime(cue.seekTime.toDouble());
        media->scrollIntoViewIfNeeded();
    }
    return frame->frameID();
#else
    return std::nullopt;
#endif
}

void FindController::updateFindUIAfterIncrementalFind(bool found, const String& string, OptionSet<FindOptions> options, unsigned maxMatchCount, unsigned cueMatchCount, WebCore::DidWrap didWrap, std::optional<FrameIdentifier> idOfFrameContainingString, CompletionHandler<void(std::optional<WebCore::FrameIdentifier>, Vector<IntRect>&&, uint32_t, int32_t, bool)>&& completionHandler)
{
    RefPtr webPage { m_webPage.get() };
    RefPtr selectedFrame = frameWithSelection(protect(webPage->corePage()).get());

#if ENABLE(PDF_PLUGIN)
    RefPtr pluginView = mainFramePlugIn();
#endif

    bool shouldShowOverlay = found && options.contains(FindOptions::ShowOverlay);
    unsigned matchCount = 0;
    Vector<IntRect> matchRects;
    if (!found) {
        if (selectedFrame && !options.contains(FindOptions::DoNotSetSelection))
            protect(selectedFrame->selection())->clear();

        hideFindUI(HideFindUIReason::FindFailed);

        completionHandler(idOfFrameContainingString, WTF::move(matchRects), matchCount, m_foundStringMatchIndex.value_or(-1), didWrap == WebCore::DidWrap::Yes);
        return;
    }

    bool needsCount = options.contains(FindOptions::DetermineMatchIndex);
    bool needsMarking = shouldShowOverlay || options.contains(FindOptions::ShowHighlight);
    matchCount = 1;

    // marking implicitly counts, so we try not to double count here
    if (needsMarking)
        matchCount = markMatches(string, options, maxMatchCount, cueMatchCount);
    else if (needsCount)
        matchCount = getMatchCount(string, options, maxMatchCount, cueMatchCount);

    if (matchCount > maxMatchCount)
        matchCount = static_cast<unsigned>(kWKMoreThanMaximumMatchCount);

    updateMatchIndex(matchCount, options);

    if (auto range = protect(webPage->corePage())->selection().firstRange())
        matchRects = RenderObject::absoluteTextRects(*range);

    updateFindPageOverlay(shouldShowOverlay);
    updateFindIndicatorIfNeeded(found, options, shouldShowOverlay);
    completionHandler(idOfFrameContainingString, WTF::move(matchRects), matchCount, m_foundStringMatchIndex.value_or(0), didWrap == WebCore::DidWrap::Yes);
}

unsigned FindController::markMatches(const String& string, OptionSet<FindOptions> options, unsigned maxMatchCount, unsigned cueMatchCount)
{
    maxMatchCount = std::min(std::numeric_limits<unsigned>::max() - 1, maxMatchCount);

#if ENABLE(PDF_PLUGIN)
    if (RefPtr pluginView = mainFramePlugIn())
        return pluginView->countFindMatches(string, core(options), maxMatchCount + 1);
#endif

    RefPtr webPage { m_webPage.get() };
    bool shouldShowHighlight = options.contains(FindOptions::ShowHighlight);

    unsigned matchCount = protect(webPage->corePage())->markAllMatchesForText(string, core(options), shouldShowHighlight, maxMatchCount + 1);
    return matchCount + cueMatchCount;
}

unsigned FindController::getMatchCount(const String& string, OptionSet<FindOptions> options, unsigned maxMatchCount, unsigned cueMatchCount)
{
#if ENABLE(PDF_PLUGIN)
    if (RefPtr pluginView = mainFramePlugIn(); pluginView)
        return pluginView->countFindMatches(string, core(options), maxMatchCount + 1);
#endif

    RefPtr webPage { m_webPage.get() };
    unsigned matchCount = protect(webPage->corePage())->countFindMatches(string, core(options), maxMatchCount + 1);
    return matchCount + cueMatchCount;
}

void FindController::updateMatchIndex(unsigned matchCount, OptionSet<FindOptions> options)
{
    if (!options.contains(FindOptions::DetermineMatchIndex))
        return;
    if (options.contains(FindOptions::NoIndexChange))
        return;

    if (matchCount == static_cast<unsigned>(kWKMoreThanMaximumMatchCount)) {
        m_foundStringMatchIndex = std::nullopt;
        return;
    }

    if (!m_foundStringMatchIndex) {
        m_foundStringMatchIndex = 0;
        return;
    }

    if (options.contains(FindOptions::Backwards)) {
        if (!*m_foundStringMatchIndex)
            m_foundStringMatchIndex = matchCount - 1;
        else
            (*m_foundStringMatchIndex)--;
    } else {
        (*m_foundStringMatchIndex)++;
        if (*m_foundStringMatchIndex >= matchCount)
            *m_foundStringMatchIndex %= matchCount;
    }
}

void FindController::updateFindUIAfterFindingAllMatches(bool found, const String& string, OptionSet<FindOptions> options, unsigned maxMatchCount, bool shouldUpdateFindIndicator)
{
    RefPtr webPage { m_webPage.get() };
    RefPtr selectedFrame = frameWithSelection(protect(webPage->corePage()).get());

#if ENABLE(PDF_PLUGIN)
    RefPtr pluginView = mainFramePlugIn();
#endif

    if (!found) {
        if (selectedFrame && !options.contains(FindOptions::DoNotSetSelection))
            protect(selectedFrame->selection())->clear();
        hideFindUI();
        return;
    }

    bool shouldShowOverlay = found && options.contains(FindOptions::ShowOverlay);
    bool shouldShowHighlight = options.contains(FindOptions::ShowHighlight);
    if (shouldShowOverlay || shouldShowHighlight)
        protect(webPage->corePage())->markAllMatchesForText(string, core(options), shouldShowHighlight, maxMatchCount + 1);

    updateFindPageOverlay(shouldShowOverlay);
    if (shouldUpdateFindIndicator)
        updateFindIndicatorIfNeeded(found, options, shouldShowOverlay);
}

bool FindController::usesUIProcessFindOverlay() const
{
    RefPtr webPage { m_webPage };
    RefPtr drawingArea { webPage ? webPage->drawingArea() : nullptr };
    return drawingArea && drawingArea->usesUIProcessFindOverlay();
}

bool FindController::findOverlayIsActive() const
{
    return m_findPageOverlay || (m_lastFindDidRequestOverlay && usesUIProcessFindOverlay());
}

void FindController::setLastFindDidRequestOverlay(bool lastFindDidRequestOverlay)
{
    m_lastFindDidRequestOverlay = lastFindDidRequestOverlay;
#if PLATFORM(MAC)
    // Empty the match rects now so that the next find sends the rects again. The UI process may have cleared its copy.
    if (!lastFindDidRequestOverlay)
        clearMatchRects();
    else
        scheduleMatchRectsUpdateForRemoteChildFrames();
#endif
}

void FindController::updateFindPageOverlay(bool shouldShowOverlay)
{
#if PLATFORM(MAC)
    m_matchRectsNeedUpdate = true;
#endif

    if (!shouldShowOverlay || usesUIProcessFindOverlay()) {
        if (RefPtr findPageOverlay = m_findPageOverlay.get())
            m_webPage->corePage()->pageOverlayController().uninstallPageOverlay(*findPageOverlay, PageOverlay::FadeMode::Fade);
        return;
    }

    RefPtr findPageOverlay = m_findPageOverlay.get();
    if (!findPageOverlay) {
        findPageOverlay = PageOverlay::create(*this, PageOverlay::OverlayType::Document);
        m_findPageOverlay = findPageOverlay.get();
#if ENABLE(PDF_PLUGIN)
        if (RefPtr pluginView = mainFramePlugIn(); pluginView && !pluginView->drawsFindOverlay())
            findPageOverlay->setNeedsSynchronousScrolling(true);
#endif
        m_webPage->corePage()->pageOverlayController().installPageOverlay(*findPageOverlay, PageOverlay::FadeMode::Fade);
    }
    findPageOverlay->setNeedsDisplay();
}

void FindController::updateFindIndicatorIfNeeded(bool found, OptionSet<FindOptions> options, bool shouldShowOverlay)
{
    bool shouldSetSelection = !options.contains(FindOptions::DoNotSetSelection);
    bool wantsFindIndicator = found && options.contains(FindOptions::ShowFindIndicator);
    bool canShowFindIndicator = frameWithSelection(protect(protect(m_webPage.get())->corePage()).get());
#if ENABLE(PDF_PLUGIN)
    if (RefPtr pluginView = mainFramePlugIn())
        canShowFindIndicator |= !pluginView->drawsFindOverlay();
#endif
    if (shouldSetSelection && (!wantsFindIndicator || !canShowFindIndicator || !m_findIndicator->update(frameWithSelection(protect(m_webPage->corePage()).get()), shouldShowOverlay)))
        m_findIndicator->hide();
}

#if ENABLE(IMAGE_ANALYSIS)
void FindController::findStringIncludingImages(const String& string, OptionSet<FindOptions> options, unsigned maxMatchCount, CompletionHandler<void(std::optional<FrameIdentifier>, Vector<IntRect>&&, uint32_t, int32_t, bool)>&& completionHandler)
{
    protect(protect(m_webPage.get())->corePage())->analyzeImagesForFindInPage([weakPage = WeakPtr { m_webPage }, string, options, maxMatchCount, completionHandler = WTF::move(completionHandler)]() mutable {
        if (weakPage)
            weakPage->findController().findString(string, options, maxMatchCount, WTF::move(completionHandler));
        else
            completionHandler({ }, { }, { }, { }, { });
    });
}
#endif

void FindController::findString(const String& string, OptionSet<FindOptions> options, unsigned maxMatchCount, CompletionHandler<void(std::optional<FrameIdentifier>, Vector<IntRect>&&, uint32_t, int32_t, bool)>&& completionHandler)
{
    setLastFindDidRequestOverlay(options.contains(FindOptions::ShowOverlay));
    findString(string, options, maxMatchCount, ShouldReuseLastFoundRange::No, WTF::move(completionHandler));
}

void FindController::countStringMatchesByFrame(const String& string, OptionSet<FindOptions> options, unsigned maxMatchCount, CompletionHandler<void(Vector<std::pair<FrameIdentifier, uint32_t>>&&)>&& completionHandler)
{
    RefPtr webPage { m_webPage };
    auto result = protect(webPage->corePage())->findTextMatches(string, core(options), maxMatchCount, false);

    Vector<std::pair<FrameIdentifier, uint32_t>> counts;
    for (auto& range : borrow(result.ranges)) {
        auto frameID = protect(range.start.document().frame())->frameID();
        if (counts.isEmpty() || counts.last().first != frameID)
            counts.append({ frameID, 0 });
        ++counts.last().second;
    }
    completionHandler(WTF::move(counts));
}

std::optional<int32_t> FindController::indexOfSelectedMatchInFrame(const String& string, OptionSet<FindOptions> options)
{
    RefPtr webPage { m_webPage };
    RefPtr selectedFrame = frameWithSelection(protect(webPage->corePage()).get());
    if (!selectedFrame)
        return std::nullopt;
    auto selectedRange = selectedFrame->selection().selection().range();
    if (!selectedRange)
        return std::nullopt;

    auto result = protect(webPage->corePage())->findTextMatches(string, core(options), 0, false);
    int32_t indexInFrame = 0;
    for (auto& range : borrow(result.ranges)) {
        if (range.start.document().frame() != selectedFrame.get())
            continue;
        if (range.start == selectedRange->start && range.end == selectedRange->end)
            return indexInFrame;
        ++indexInFrame;
    }
    return std::nullopt;
}

void FindController::selectLastFoundRange(const String& string, OptionSet<FindOptions> options, unsigned maxMatchCount, CompletionHandler<void(std::optional<FrameIdentifier>, Vector<IntRect>&&, int32_t, bool)>&& completionHandler)
{
    // A press or HideFindUI after the find clears the find string.
    if (string != m_previousFindString) {
        completionHandler({ }, { }, { }, { });
        return;
    }

    findString(string, options, maxMatchCount, ShouldReuseLastFoundRange::Yes, [weakPage = m_webPage, string, options, completionHandler = WTF::move(completionHandler)](std::optional<FrameIdentifier> frameID, Vector<IntRect>&& matchRects, uint32_t, int32_t matchIndex, bool didWrap) mutable {
        if (frameID && options.contains(FindOptions::DetermineMatchIndex)) {
            if (RefPtr webPage = weakPage) {
                if (auto indexInFrame = webPage->findController().indexOfSelectedMatchInFrame(string, options))
                    matchIndex = *indexInFrame;
            }
        }
        completionHandler(frameID, WTF::move(matchRects), matchIndex, didWrap);
    });
}

void FindController::findString(const String& string, OptionSet<FindOptions> options, unsigned maxMatchCount, ShouldReuseLastFoundRange shouldReuseLastFoundRange, CompletionHandler<void(std::optional<FrameIdentifier>, Vector<IntRect>&&, uint32_t, int32_t, bool)>&& completionHandler)
{
    if (m_previousFindString != string) {
        m_foundStringMatchIndex = std::nullopt;
        m_lastFoundRange = std::nullopt;
        m_previousFindString = string;
    }

#if ENABLE(PDF_PLUGIN)
    RefPtr pluginView = mainFramePlugIn();
#endif

    WebCore::FindOptions coreOptions = core(options);

    // iOS will reveal the selection through a different mechanism, and
    // we need to avoid sending the non-painted selection change to the UI process
    // so that it does not clear the selection out from under us.
    //
    // To share logic between platforms, prevent Editor from revealing the selection
    // and reveal the selection in FindIndicatorStrategy::didFindString.
    coreOptions.add(FindOption::DoNotRevealSelection);

    protect(protect(m_webPage.get())->corePage())->removeAllActiveTextMatches();

    RefPtr webPage { m_webPage.get() };
#if ENABLE(VIDEO)
    Vector<CueMatch> cueMatches;
#endif
    unsigned cueMatchCount = 0;
#if ENABLE(PDF_PLUGIN)
    if (!pluginView)
#endif
    {
#if ENABLE(VIDEO)
        cueMatches = protect(webPage->corePage())->findCueMatches(string, coreOptions);
        cueMatchCount = cueMatches.size();
        if (cueMatches.isEmpty())
#endif
        {
            if (RefPtr selectedFrame = frameWithSelection(protect(webPage->corePage()).get())) {
                if (protect(selectedFrame->selection())->selectionBounds().isEmpty()) {
                    auto result = protect(webPage->corePage())->findTextMatches(string, coreOptions, maxMatchCount);
                    m_foundStringMatchIndex = result.indexForSelection;
                    options.add(FindOptions::NoIndexChange);
                }
            }
        }
    }

    bool found = false;
    std::optional<FrameIdentifier> idOfFrameContainingString;
    auto didWrap = WebCore::DidWrap::No;
#if ENABLE(PDF_PLUGIN)
    if (pluginView) {
        m_lastFoundRange = std::nullopt;
        found = pluginView->findString(string, coreOptions, maxMatchCount);
        if (auto* frame = pluginView->frame(); frame && found)
            idOfFrameContainingString = frame->frameID();
    } else
#endif
    {
        if (shouldReuseLastFoundRange == ShouldReuseLastFoundRange::Yes && m_lastFoundRange) {
            if (auto frameID = applyFindMatch(*m_lastFoundRange, options)) {
                idOfFrameContainingString = frameID;
                found = true;
                didWrap = m_lastFoundRangeDidWrap ? WebCore::DidWrap::Yes : WebCore::DidWrap::No;
                options.add(FindOptions::NoIndexChange);
            }
        }

        if (!found) {
#if ENABLE(VIDEO)
            if (!cueMatches.isEmpty()) {
                // Step through page text and captions together, in the order they appear on screen.
                auto domRanges = protect(webPage->corePage())->findTextMatches(string, coreOptions, maxMatchCount, false).ranges;
                auto merged = mergeByDocumentOrder(*protect(webPage->corePage()), WTF::move(domRanges), WTF::move(cueMatches));

                bool backwards = options.contains(FindOptions::Backwards);
                bool wrapAround = options.contains(FindOptions::WrapAround);
                auto cursorIndex = indexOfCursor(merged, m_lastFoundRange);

                std::optional<size_t> nextIndex;
                bool wrapped = false;
                if (merged.isEmpty()) {
                } else if (!cursorIndex) {
                    auto selection = protect(webPage->corePage())->selection().firstRange();
                    nextIndex = indexClosestToSelection(merged, selection, backwards);
                    if (!nextIndex && wrapAround) {
                        nextIndex = backwards ? merged.size() - 1 : 0;
                        wrapped = selection.has_value();
                    }
                } else if (backwards) {
                    if (*cursorIndex)
                        nextIndex = *cursorIndex - 1;
                    else if (wrapAround) {
                        nextIndex = merged.size() - 1;
                        wrapped = true;
                    }
                } else {
                    if (*cursorIndex + 1 < merged.size())
                        nextIndex = *cursorIndex + 1;
                    else if (wrapAround) {
                        nextIndex = 0;
                        wrapped = true;
                    }
                }

                if (nextIndex) {
                    Borrow borrowedMerged = merged;
                    if (auto frameID = applyFindMatch(borrowedMerged[*nextIndex], options)) {
                        idOfFrameContainingString = frameID;
                        found = true;
                        didWrap = wrapped ? WebCore::DidWrap::Yes : WebCore::DidWrap::No;
                        m_lastFoundRange = WTF::move(borrowedMerged[*nextIndex]);
                        m_lastFoundRangeDidWrap = wrapped;

                        m_foundStringMatchIndex = *nextIndex;
                        options.add(FindOptions::NoIndexChange);
                    }
                }

                if (!found && (merged.isEmpty() || !cursorIndex)) {
                    m_lastFoundRange = std::nullopt;
                    m_lastFoundRangeDidWrap = false;
                }
            } else
#endif // ENABLE(VIDEO)
            {
                auto [frameID, range] = protect(webPage->corePage())->findString(string, coreOptions, &didWrap);
                idOfFrameContainingString = frameID;
                found = idOfFrameContainingString.has_value();
                if (range)
                    m_lastFoundRange = FindMatch { WTF::move(*range) };
                else
                    m_lastFoundRange = std::nullopt;
                m_lastFoundRangeDidWrap = didWrap == WebCore::DidWrap::Yes;
            }
        }
    }

    if (found && !options.contains(FindOptions::DoNotSetSelection)) {
        RefPtr selectedFrame = frameWithSelection(protect(m_webPage->corePage()).get());
        m_findIndicator->didFindString(selectedFrame);

        if (selectedFrame) {
            if (std::optional<SimpleRange> range = selectedFrame->selection().selection().range())
                addMarker(*range, DocumentMarkerType::ActiveTextMatch);
        }
    }

    protect(webPage->drawingArea())->dispatchAfterEnsuringUpdatedScrollPosition([webPage, found, string, options, maxMatchCount, cueMatchCount, didWrap, idOfFrameContainingString, completionHandler = WTF::move(completionHandler)]() mutable {
        webPage->findController().updateFindUIAfterIncrementalFind(found, string, options, maxMatchCount, cueMatchCount, didWrap, idOfFrameContainingString, WTF::move(completionHandler));
    });
}

void FindController::findStringMatches(const String& string, OptionSet<FindOptions> options, unsigned maxMatchCount, CompletionHandler<void(Vector<std::pair<WebCore::FrameIdentifier, Vector<Vector<WebCore::IntRect>>>>&&, std::optional<WebCore::FindSelectionInFrame>)>&& completionHandler)
{
    RefPtr webPage { m_webPage.get() };
    auto result = protect(webPage->corePage())->findTextMatches(string, core(options), maxMatchCount);
    m_findMatches = WTF::move(result.ranges);

    Vector<std::pair<FrameIdentifier, Vector<Vector<IntRect>>>> matchRects;
    for (auto& range : borrow(m_findMatches)) {
        auto frameID = protect(range.start.document().frame())->frameID();
        if (matchRects.isEmpty() || matchRects.last().first != frameID)
            matchRects.append({ frameID, { } });
        matchRects.last().second.append(RenderObject::absoluteTextRects(range));
    }

    completionHandler(WTF::move(matchRects), result.selectionInFrame);

    if (!options.contains(FindOptions::ShowOverlay) && !options.contains(FindOptions::ShowFindIndicator))
        return;

    scheduleFindUIUpdateAfterFindingAllMatches(!m_findMatches.isEmpty(), string, options, maxMatchCount);
}

void FindController::scheduleFindUIUpdateAfterFindingAllMatches(bool found, const String& string, OptionSet<FindOptions> options, unsigned maxMatchCount, bool shouldUpdateFindIndicator)
{
    setLastFindDidRequestOverlay(options.contains(FindOptions::ShowOverlay));
    RefPtr webPage { m_webPage.get() };
    protect(webPage->drawingArea())->dispatchAfterEnsuringUpdatedScrollPosition([webPage, found, string, options, maxMatchCount, shouldUpdateFindIndicator] {
        webPage->findController().updateFindUIAfterFindingAllMatches(found, string, options, maxMatchCount, shouldUpdateFindIndicator);
    });
}

void FindController::getImageForFindMatch(uint32_t matchIndex, CompletionHandler<void(std::optional<ImageBufferParameters>&&, std::optional<ShareableBitmapHandle>&&)>&& completionHandler)
{
    if (matchIndex >= m_findMatches.size())
        return completionHandler(std::nullopt, std::nullopt);
    Borrow borrowedFindMatches = m_findMatches;
    RefPtr frame = borrowedFindMatches[matchIndex].start.document().frame();
    if (!frame)
        return completionHandler(std::nullopt, std::nullopt);

    CheckedRef frameSelection = frame->selection();
    auto oldSelection = frameSelection->selection();
    frameSelection->setSelection(borrowedFindMatches[matchIndex]);

    auto selectionSnapshot = protect(WebFrame::fromCoreFrame(*frame))->createSelectionSnapshot();

    frameSelection->setSelection(oldSelection);

    if (!selectionSnapshot)
        return completionHandler(std::nullopt, std::nullopt);

    auto handle = selectionSnapshot->createHandle();
    if (!handle || !selectionSnapshot->parameters())
        return completionHandler(std::nullopt, std::nullopt);

    completionHandler(*selectionSnapshot->parameters(), WTF::move(*handle));
}

void FindController::selectFindMatch(uint32_t matchIndex)
{
    if (matchIndex >= m_findMatches.size())
        return;
    Borrow borrowedFindMatches = m_findMatches;
    RefPtr frame = borrowedFindMatches[matchIndex].start.document().frame();
    if (!frame)
        return;
    protect(frame->selection())->setSelection(borrowedFindMatches[matchIndex]);
}

void FindController::indicateFindMatch(uint32_t matchIndex)
{
    protect(protect(m_webPage.get())->corePage())->removeAllActiveTextMatches();

    selectFindMatch(matchIndex);
    RefPtr selectedFrame = frameWithSelection(protect(protect(m_webPage.get())->corePage()).get());
    if (!selectedFrame)
        return;

    m_findIndicator->didFindString(selectedFrame);

    if (std::optional<SimpleRange> range = selectedFrame->selection().selection().range())
        addMarker(*range, DocumentMarkerType::ActiveTextMatch);

    m_findIndicator->update(selectedFrame, findOverlayIsActive());
}

void FindController::hideFindUI(HideFindUIReason reason)
{
    m_findMatches.clear();
    m_lastFoundRange = std::nullopt;
    // SelectLastFoundRange can still follow a failed find or a frame load.
    if (reason == HideFindUIReason::FindDismissed)
        m_previousFindString = { };
    // With site isolation, other processes can still have matches after a find fails in this process.
    if (reason == HideFindUIReason::FindFailed) {
#if PLATFORM(MAC)
        clearMatchRects();
#endif
    } else
        setLastFindDidRequestOverlay(false);
#if ENABLE(VIDEO)
    protect(protect(m_webPage.get())->corePage())->clearFindCaptionTracks();
#endif
    if (RefPtr findPageOverlay = m_findPageOverlay.get())
        m_webPage->corePage()->pageOverlayController().uninstallPageOverlay(*findPageOverlay, PageOverlay::FadeMode::Fade);

#if ENABLE(PDF_PLUGIN)
    if (RefPtr pluginView = mainFramePlugIn())
        pluginView->findString(emptyString(), { }, 0);
    else
#endif
        protect(protect(m_webPage.get())->corePage())->unmarkAllTextMatches();

    protect(protect(m_webPage.get())->corePage())->removeAllActiveTextMatches();
    m_findIndicator->hide();
    resetMatchIndex();

#if ENABLE(IMAGE_ANALYSIS)
    if (RefPtr imageAnalysisQueue = m_webPage->corePage()->imageAnalysisQueueIfExists())
        imageAnalysisQueue->clearDidBecomeEmptyCallback();
#endif
}

void FindController::hideFindIndicator()
{
    m_findIndicator->hide();
}

void FindController::resetMatchIndex()
{
    m_foundStringMatchIndex = std::nullopt;
}

void FindController::showFindIndicatorInSelection()
{
    m_findIndicator->update(frameWithSelection(protect(m_webPage->corePage())), false);
}

void FindController::deviceScaleFactorDidChange()
{
    ASSERT(isShowingOverlay());

    m_findIndicator->update(frameWithSelection(protect(m_webPage->corePage())), true, false);
}

void FindController::redraw()
{
    if (!m_findIndicator->isShowing())
        return;

    m_findIndicator->update(frameWithSelection(protect(m_webPage->corePage())), isShowingOverlay(), false);
}

Vector<FloatRect> FindController::rectsForTextMatchesInRect(IntRect clipRect)
{
#if ENABLE(PDF_PLUGIN)
    if (RefPtr pluginView = mainFramePlugIn())
        return pluginView->rectsForTextMatchesInRect(clipRect);
#endif

    Vector<FloatRect> rects;
    RefPtr mainFrameView = protect(protect(protect(m_webPage.get())->corePage())->mainFrame())->virtualView();
    for (RefPtr frame = m_webPage->corePage()->mainFrame(); frame; frame = frame->tree().traverseNext()) {
        auto* localFrame = dynamicDowncast<LocalFrame>(frame.get());
        if (!localFrame)
            continue;
        RefPtr document = localFrame->document();
        if (!document)
            continue;

        for (FloatRect rect : protect(document->markers())->renderedRectsForMarkers(DocumentMarkerType::TextMatch)) {
            if (!localFrame->isMainFrame())
                rect = mainFrameView->windowToContents(protect(localFrame->view())->contentsToWindow(enclosingIntRect(rect)));

            if (rect.isEmpty() || !rect.intersects(clipRect))
                continue;

            rects.append(rect);
        }
    }

    return rects;
}

void FindController::willMoveToPage(PageOverlay&, Page* page)
{
    if (page)
        return;

    ASSERT(m_findPageOverlay);
    m_findPageOverlay = nullptr;
}

void FindController::didMoveToPage(PageOverlay&, Page*)
{
}

void FindController::drawRect(PageOverlay&, GraphicsContext& graphicsContext, const IntRect& dirtyRect)
{
    paintFindOverlay(graphicsContext, dirtyRect, rectsForTextMatchesInRect(findOverlayMatchSearchRect(dirtyRect)));

    if (!m_findIndicator->isShowing())
        return;

    RefPtr selectedFrame { frameWithSelection(protect(protect(m_webPage)->corePage())) };
    if (!selectedFrame || !findIndicatorIsStale(*selectedFrame))
        return;

    // We are underneath painting, so it's not safe to mutate the layer tree synchronously.
    callOnMainRunLoop([weakWebPage = WeakPtr { m_webPage }] {
        if (!weakWebPage)
            return;
        weakWebPage->findController().didScrollAffectingFindIndicatorPosition();
    });
}

bool FindController::findIndicatorIsStale(LocalFrame& selectedFrame)
{
    IntRect findIndicatorRect { protect(selectedFrame.view())->contentsToMainFrameView(enclosingIntRect(protect(selectedFrame.selection())->selectionBounds(FrameSelection::ClipToVisibleContent::No))) };
    return findIndicatorRect != m_findIndicator->rect();
}

void FindController::didScrollAffectingFindIndicatorPosition()
{
    if (m_findIndicator->shouldHideOnScroll())
        m_findIndicator->hide();
    else
        m_findIndicator->update(frameWithSelection(protect(m_webPage->corePage())), true, false);
}

bool FindController::mouseEvent(PageOverlay&, const PlatformMouseEvent& mouseEvent)
{
    if (mouseEvent.type() == PlatformEvent::Type::MousePressed) {
        hideFindUI();
        m_webPage->send(Messages::WebPageProxy::DidDismissFindOverlayForMouseDown());
    }

    return false;
}

void FindController::didInvalidateFindRects()
{
#if PLATFORM(MAC)
    m_matchRectsNeedUpdate = true;
#endif
    if (RefPtr findPageOverlay = m_findPageOverlay.get())
        findPageOverlay->setNeedsDisplay();
}

#if PLATFORM(MAC)

bool FindController::shouldSendMatchRects() const
{
    return m_lastFindDidRequestOverlay && usesUIProcessFindOverlay();
}

// Converted like the subframe match rects in matchRectsInRootContentsLayer(), so layout rounds both the same way.
static IntPoint viewOriginInRootContents(LocalFrameView& rootView, FrameView& frameView)
{
    return rootView.rootViewToContents(frameView.convertToRootView(IntRect { { }, { 1, 1 } })).location();
}

// Scrolling, moving or clipping a subframe moves or clips its match rects without invalidating its marker rects, so updateMatchRectsIfNeeded() also recomputes a root's rects when these values change.
auto FindController::matchRectsFrameStates(LocalFrame& rootFrame) -> Vector<MatchRectsFrameState>
{
    Vector<MatchRectsFrameState> frameStates;
    RefPtr rootView { rootFrame.view() };
    for (Ref frame : inclusiveDescendantFrames<LocalFrame>(rootFrame)) {
        if (&frame->rootFrame() != &rootFrame)
            continue;
        RefPtr document { frame->document() };
        RefPtr frameView { frame->view() };
        bool isSubframeWithView { frame.ptr() != &rootFrame && frameView };
        frameStates.append({
            frame->frameID(),
            document ? std::optional { document->identifier() } : std::nullopt,
            isSubframeWithView ? frameView->scrollPosition() : IntPoint { },
            isSubframeWithView && rootView ? viewOriginInRootContents(*rootView, *frameView) : IntPoint { },
            isSubframeWithView ? frameView->windowToContents(frameView->windowClipRect()) : IntRect { },
        });
    }
    return frameStates;
}

static std::optional<PlatformLayerIdentifier> rootContentsLayerID(LocalFrame& rootFrame)
{
    CheckedPtr renderView { rootFrame.contentRenderer() };
    if (!renderView)
        return std::nullopt;
    RefPtr rootContentsLayer { renderView->compositor().rootContentsLayer() };
    if (!rootContentsLayer)
        return std::nullopt;
    return rootContentsLayer->primaryLayerID();
}

static Vector<FloatRect> matchRectsInRootContentsLayer(LocalFrame& rootFrame)
{
    Vector<FloatRect> matchRects;
    RefPtr rootView { rootFrame.view() };
    if (!rootView)
        return matchRects;

    for (Ref frame : inclusiveDescendantFrames<LocalFrame>(rootFrame)) {
        if (&frame->rootFrame() != &rootFrame)
            continue;
        RefPtr document { frame->document() };
        CheckedPtr markers { document ? document->markersIfExists() : nullptr };
        RefPtr frameView { frame->view() };
        if (!markers || !frameView)
            continue;

        bool isRootFrame { frame.ptr() == &rootFrame };
        for (FloatRect rect : markers->renderedRectsForMarkers(DocumentMarkerType::TextMatch, isRootFrame ? DocumentMarkerController::ShouldClipToFrame::No : DocumentMarkerController::ShouldClipToFrame::Yes)) {
            if (!isRootFrame)
                rect = rootView->rootViewToContents(frameView->contentsToRootView(inContentsSpace(enclosingIntRect(rect)))).raw();
            else if (!rootFrame.isMainFrame())
                rect = enclosingIntRect(rect);
            rect.moveBy(rootView->scrollOrigin());
            if (!rect.isEmpty() && std::isfinite(rect.x()) && std::isfinite(rect.y()) && std::isfinite(rect.width()) && std::isfinite(rect.height()))
                matchRects.append(rect);
        }
    }
    std::ranges::sort(matchRects, { }, [](const FloatRect& rect) {
        return std::tuple { rect.y(), rect.x(), rect.height(), rect.width() };
    });
    return matchRects;
}

static Vector<Ref<RemoteFrame>> remoteChildFrames(LocalFrame& rootFrame)
{
    Vector<Ref<RemoteFrame>> remoteChildren;
    for (Ref frame : inclusiveDescendantFrames<LocalFrame>(rootFrame)) {
        if (&frame->rootFrame() != &rootFrame)
            continue;
        for (RefPtr child = frame->tree().firstChild(); child; child = child->tree().nextSibling()) {
            if (RefPtr remoteChild { dynamicDowncast<RemoteFrame>(*child) })
                remoteChildren.append(remoteChild.releaseNonNull());
        }
    }
    return remoteChildren;
}

static RemoteLayerTreeTransaction::FindOverlayData::RemoteChildOrigins remoteChildOriginsInRootContentsLayer(LocalFrame& rootFrame)
{
    constexpr auto maximumRemoteChildOriginCount { RemoteLayerTreeTransaction::FindOverlayData::maximumRemoteChildOriginCount };
    static_assert(maximumRemoteChildOriginCount >= static_cast<size_t>(Page::maxNumberOfFrames));

    RemoteLayerTreeTransaction::FindOverlayData::RemoteChildOrigins origins;
    RefPtr rootView { rootFrame.view() };
    if (!rootView)
        return origins;

    for (Ref frame : remoteChildFrames(rootFrame)) {
        RefPtr frameView { frame->view() };
        if (!frameView || !frameView->parent())
            continue;
        ASSERT(origins.size() < maximumRemoteChildOriginCount);

        auto origin { viewOriginInRootContents(*rootView, *frameView) };
        origin.moveBy(rootView->scrollOrigin());
        origins.append({ frame->frameID(), origin });
    }
    return origins;
}

void FindController::updateMatchRectsIfNeeded()
{
    bool shouldSend { shouldSendMatchRects() };
    if (!shouldSend && m_matchRectsByRoot.isEmpty())
        return;

    RefPtr webPage { m_webPage };
    RefPtr page { webPage ? webPage->corePage() : nullptr };
    if (!page)
        return;

    auto rootFrames { copyToVectorOf<Ref<LocalFrame>>(page->rootFrames()) };
    HashSet<FrameIdentifier> rootFrameIDs;
    for (Ref rootFrame : rootFrames)
        rootFrameIDs.add(rootFrame->frameID());

    m_matchRectsByRoot.removeIf([&](auto& entry) {
        return !rootFrameIDs.contains(entry.key);
    });

    bool needsUpdate { std::exchange(m_matchRectsNeedUpdate, false) };
    if (!shouldSend) {
        m_matchRectsByRoot.removeIf([](auto& entry) {
            return !entry.value.rootContentsLayerIDWithSentRects;
        });
        clearMatchRects();
        return;
    }

    constexpr auto maximumMatchRectCount { RemoteLayerTreeTransaction::FindOverlayData::maximumMatchRectCount };
    for (Ref rootFrame : rootFrames) {
        RefPtr rootView { rootFrame->view() };
        auto frameStates { matchRectsFrameStates(rootFrame) };
        auto addResult { m_matchRectsByRoot.add(rootFrame->frameID(), RootMatchRects { }) };
        auto& rootMatchRects { addResult.iterator->value };
        // Recompute the origins every time, since a remote child frame can move without changing any marker rect or frame state.
        auto remoteChildOrigins { remoteChildOriginsInRootContentsLayer(rootFrame) };
        if (remoteChildOrigins != rootMatchRects.remoteChildOrigins) {
            rootMatchRects.remoteChildOrigins = WTF::move(remoteChildOrigins);
            rootMatchRects.needsSend = true;
        }

        auto& visibleContentRectUsedForTruncation { rootMatchRects.visibleContentRectUsedForTruncation };
        bool truncationIsCurrent { !visibleContentRectUsedForTruncation || (rootView && rootView->visibleContentRect() == *visibleContentRectUsedForTruncation) };
        if (!needsUpdate && !addResult.isNewEntry && rootMatchRects.frameStatesUsedForRects == frameStates && truncationIsCurrent)
            continue;

        auto rects { matchRectsInRootContentsLayer(rootFrame) };
        visibleContentRectUsedForTruncation = std::nullopt;
        if (rootView && rects.size() > maximumMatchRectCount) {
            visibleContentRectUsedForTruncation = rootView->visibleContentRect();
            FloatRect visibleRect { *visibleContentRectUsedForTruncation };
            visibleRect.moveBy(rootView->scrollOrigin());
            rects = RemoteLayerTreeTransaction::FindOverlayData::nearestMatchRects(visibleRect, WTF::move(rects));
        }
        if (rects != rootMatchRects.rects) {
            rootMatchRects.rects = WTF::move(rects);
            rootMatchRects.needsSend = true;
        }
        rootMatchRects.frameStatesUsedForRects = WTF::move(frameStates);
    }
}

bool FindController::findOverlayIsActiveInUIProcess() const
{
    return !m_findPageOverlay && findOverlayIsActive();
}

// The UI process overlay gets no mouse events, so dismiss find here as FindController::mouseEvent does.
void FindController::mousePressWasNotHandledByPageOverlays(LocalFrame& frame, const PlatformMouseEvent& mouseEvent)
{
    if (!findOverlayIsActiveInUIProcess() || !frame.isMainFrame())
        return;

    if (RefPtr inspector { protect(m_webPage)->inspector(WebPage::LazyCreationPolicy::UseExistingOnly) }; inspector && inspector->isElementSelectionActive())
        return;

    RefPtr frameView { frame.view() };
    if (!frameView || !IntRect { { }, frameView->contentsSize() }.contains(frameView->windowToContents(flooredIntPoint(mouseEvent.position()))))
        return;

    hideFindUI();
    m_webPage->send(Messages::WebPageProxy::DidDismissFindOverlayForMouseDown());
}

// A frame in another process can move the find indicator's match without a rendering update in this process.
void FindController::frameGeometryChangedInAnotherProcess()
{
    if (findOverlayIsActiveInUIProcess() && m_findIndicator->isShowing())
        protect(m_webPage->corePage())->scheduleRenderingUpdate(RenderingUpdateStep::LayerFlush);
}

void FindController::hideFindIndicatorIfStale()
{
    if (!findOverlayIsActiveInUIProcess() || !m_findIndicator->isShowing())
        return;

    RefPtr selectedFrame { frameWithSelection(protect(m_webPage->corePage())) };
    if (!selectedFrame)
        return;

    // FrameSelection::selectionBounds() would lay out the selected frame and its ancestors even while stylesheets load.
    for (RefPtr frame { selectedFrame }; frame; frame = dynamicDowncast<LocalFrame>(frame->tree().parent())) {
        if (RefPtr document { frame->document() }; document && !document->haveStylesheetsLoaded())
            return;
    }

    if (findIndicatorIsStale(*selectedFrame))
        didScrollAffectingFindIndicatorPosition();
}

void FindController::clearMatchRects()
{
    m_matchRectsNeedUpdate = true;
    for (auto& rootMatchRects : m_matchRectsByRoot.values()) {
        if (rootMatchRects.rects.isEmpty() && rootMatchRects.remoteChildOrigins.isEmpty())
            continue;
        rootMatchRects.rects = { };
        rootMatchRects.remoteChildOrigins = { };
        rootMatchRects.needsSend = true;
    }
}

// Schedule a rendering update so that a web process without matches still sends the remote child frame origins.
void FindController::scheduleMatchRectsUpdateForRemoteChildFrames()
{
    if (!shouldSendMatchRects())
        return;

    RefPtr webPage { m_webPage };
    RefPtr page { webPage ? webPage->corePage() : nullptr };
    if (!page)
        return;

    for (Ref rootFrame : copyToVectorOf<Ref<LocalFrame>>(page->rootFrames())) {
        if (rootFrame->tree().hasRemoteFrameDescendant()) {
            page->scheduleRenderingUpdate(RenderingUpdateStep::LayerFlush);
            return;
        }
    }
}

void FindController::willCommitLayerTree(RemoteLayerTreeTransaction& transaction, LocalFrame& rootFrame)
{
    auto iterator { m_matchRectsByRoot.find(rootFrame.frameID()) };
    if (iterator == m_matchRectsByRoot.end())
        return;

    auto& rootMatchRects { iterator->value };
    auto layerID { rootContentsLayerID(rootFrame) };
    bool hasDataToSend { !rootMatchRects.rects.isEmpty() || !rootMatchRects.remoteChildOrigins.isEmpty() };
    if (hasDataToSend && layerID) {
        if (!rootMatchRects.needsSend && rootMatchRects.rootContentsLayerIDWithSentRects == *layerID)
            return;
        transaction.setFindOverlayData({ *layerID, rootMatchRects.rects, rootMatchRects.remoteChildOrigins });
        rootMatchRects.rootContentsLayerIDWithSentRects = *layerID;
        rootMatchRects.needsSend = false;
        return;
    }

    if (!rootMatchRects.rootContentsLayerIDWithSentRects)
        return;
    transaction.setFindOverlayData({ layerID.value_or(*rootMatchRects.rootContentsLayerIDWithSentRects), { }, { } });
    rootMatchRects.rootContentsLayerIDWithSentRects = std::nullopt;
    rootMatchRects.needsSend = hasDataToSend;
}

#endif // PLATFORM(MAC)

} // namespace WebKit
