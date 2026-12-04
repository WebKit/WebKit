/*
 * Copyright (C) 2010-2026 Apple Inc. All rights reserved.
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

#include "FindIndicator.h"
#include "WebFindOptions.h"
#include <WebCore/CueMatch.h>
#include <WebCore/FindOptions.h>
#include <WebCore/FloatRect.h>
#include <WebCore/FrameIdentifier.h>
#include <WebCore/IntRect.h>
#include <WebCore/Page.h>
#include <WebCore/PageOverlay.h>
#include <WebCore/PlatformLayerIdentifier.h>
#include <WebCore/ScriptExecutionContextIdentifier.h>
#include <WebCore/ShareableBitmap.h>
#include <WebCore/SimpleRange.h>
#include <WebCore/VisibleSelection.h>
#include <wtf/CompletionHandler.h>
#include <wtf/Forward.h>
#include <wtf/HashMap.h>
#include <wtf/Noncopyable.h>
#include <wtf/TZoneMalloc.h>
#include <wtf/Variant.h>
#include <wtf/Vector.h>

namespace WebCore {
class LocalFrame;
class Range;
enum class DidWrap : bool;
}

namespace WebKit {

class CallbackID;
class PluginView;
class RemoteLayerTreeTransaction;
class WebPage;

#if ENABLE(VIDEO)
using FindMatch = Variant<WebCore::SimpleRange, WebCore::CueMatch>;
#else
using FindMatch = Variant<WebCore::SimpleRange>;
#endif

class FindController final : private WebCore::PageOverlayClient {
    WTF_MAKE_TZONE_ALLOCATED(FindController);
    WTF_MAKE_NONCOPYABLE(FindController);

public:
    enum class TriggerImageAnalysis : bool { No, Yes };
    enum class HideFindUIReason : uint8_t { FindDismissed, FindFailed, FrameLoad };

    explicit FindController(WebPage*);
    virtual ~FindController();

    void findString(const String&, OptionSet<FindOptions>, unsigned maxMatchCount, CompletionHandler<void(std::optional<WebCore::FrameIdentifier>, Vector<WebCore::IntRect>&&, uint32_t, int32_t, bool)>&&);
    void countStringMatchesByFrame(const String&, OptionSet<FindOptions>, unsigned maxMatchCount, CompletionHandler<void(Vector<std::pair<WebCore::FrameIdentifier, uint32_t>>&&)>&&);
    void selectLastFoundRange(const String&, OptionSet<FindOptions>, unsigned maxMatchCount, CompletionHandler<void(std::optional<WebCore::FrameIdentifier>, Vector<WebCore::IntRect>&&, int32_t, bool)>&&);
#if ENABLE(IMAGE_ANALYSIS)
    void findStringIncludingImages(const String&, OptionSet<FindOptions>, unsigned maxMatchCount, CompletionHandler<void(std::optional<WebCore::FrameIdentifier>, Vector<WebCore::IntRect>&&, uint32_t, int32_t, bool)>&&);
#endif
    void scheduleFindUIUpdateAfterFindingAllMatches(bool found, const String&, OptionSet<FindOptions>, unsigned maxMatchCount, bool shouldUpdateFindIndicator = true);
    void findStringMatches(const String&, OptionSet<FindOptions>, unsigned maxMatchCount, CompletionHandler<void(Vector<std::pair<WebCore::FrameIdentifier, Vector<Vector<WebCore::IntRect>>>>&&, std::optional<WebCore::FindSelectionInFrame>)>&&);
    void getImageForFindMatch(uint32_t matchIndex, CompletionHandler<void(std::optional<WebCore::ImageBufferParameters>&&, std::optional<WebCore::ShareableBitmapHandle>&&)>&&);
    void selectFindMatch(uint32_t matchIndex);
    void indicateFindMatch(uint32_t matchIndex);
    void hideFindUI(HideFindUIReason = HideFindUIReason::FindDismissed);
    void countStringMatches(const String&, OptionSet<FindOptions>, unsigned maxMatchCount, CompletionHandler<void(uint32_t)>&&);
    uint32_t replaceMatches(const Vector<uint32_t>& matchIndices, const String& replacementText, bool selectionOnly);

    void hideFindIndicator();
    NODELETE void resetMatchIndex();
    void showFindIndicatorInSelection();

    bool isShowingOverlay() const { return m_findIndicator && m_findIndicator->isShowing() && findOverlayIsActive(); }

    void deviceScaleFactorDidChange();
    void didInvalidateFindRects();

    void redraw();

#if PLATFORM(MAC)
    void updateMatchRectsIfNeeded();
    void frameGeometryChangedInAnotherProcess();
    void hideFindIndicatorIfStale();
    void mousePressWasNotHandledByPageOverlays(WebCore::LocalFrame&, const WebCore::PlatformMouseEvent&);
    void willCommitLayerTree(RemoteLayerTreeTransaction&, WebCore::LocalFrame& rootFrame);
#endif

private:
    // PageOverlayClient.
    void willMoveToPage(WebCore::PageOverlay&, WebCore::Page*) override;
    void didMoveToPage(WebCore::PageOverlay&, WebCore::Page*) override;
    bool mouseEvent(WebCore::PageOverlay&, const WebCore::PlatformMouseEvent&) override;
    void drawRect(WebCore::PageOverlay&, WebCore::GraphicsContext&, const WebCore::IntRect& dirtyRect) override;

    Vector<WebCore::FloatRect> rectsForTextMatchesInRect(WebCore::IntRect clipRect);

    void updateFindUIAfterFindingAllMatches(bool found, const String&, OptionSet<FindOptions>, unsigned maxMatchCount, bool shouldUpdateFindIndicator);
    void updateFindUIAfterIncrementalFind(bool found, const String&, OptionSet<FindOptions>, unsigned maxMatchCount, unsigned cueMatchCount, WebCore::DidWrap, std::optional<WebCore::FrameIdentifier>, CompletionHandler<void(std::optional<WebCore::FrameIdentifier>, Vector<WebCore::IntRect>&&, uint32_t, int32_t, bool)>&&);

    enum class ShouldReuseLastFoundRange : bool { No, Yes };
    void findString(const String&, OptionSet<FindOptions>, unsigned maxMatchCount, ShouldReuseLastFoundRange, CompletionHandler<void(std::optional<WebCore::FrameIdentifier>, Vector<WebCore::IntRect>&&, uint32_t, int32_t, bool)>&&);

    bool usesUIProcessFindOverlay() const;
    bool findOverlayIsActive() const;
    void setLastFindDidRequestOverlay(bool);
    void updateFindPageOverlay(bool shouldShowOverlay);
    void updateFindIndicatorIfNeeded(bool found, OptionSet<FindOptions>, bool shouldShowOverlay);
    unsigned markMatches(const String&, OptionSet<FindOptions>, unsigned maxMatchCount, unsigned cueMatchCount);
    unsigned getMatchCount(const String&, OptionSet<FindOptions>, unsigned maxMatchCount, unsigned cueMatchCount);
    NODELETE void updateMatchIndex(unsigned matchCount, OptionSet<FindOptions>);
    bool findIndicatorIsStale(WebCore::LocalFrame& selectedFrame);
    void didScrollAffectingFindIndicatorPosition();

    RefPtr<WebCore::LocalFrame> frameWithSelection(WebCore::Page*);
    std::optional<int32_t> indexOfSelectedMatchInFrame(const String&, OptionSet<FindOptions>);

    std::optional<WebCore::FrameIdentifier> applyFindMatch(const FindMatch&, OptionSet<FindOptions>);

#if ENABLE(PDF_PLUGIN)
    PluginView* mainFramePlugIn();
#endif

#if PLATFORM(MAC)
    struct MatchRectsFrameState {
        WebCore::FrameIdentifier frameID;
        std::optional<WebCore::ScriptExecutionContextIdentifier> documentID;
        WebCore::IntPoint scrollPosition;
        WebCore::IntPoint viewOrigin;
        WebCore::IntRect clipRect;

        bool operator==(const MatchRectsFrameState&) const = default;
    };

    struct RootMatchRects {
        Vector<WebCore::FloatRect> rects;
        Vector<std::pair<WebCore::FrameIdentifier, WebCore::IntPoint>> remoteChildOrigins;
        Vector<MatchRectsFrameState> frameStatesUsedForRects;
        std::optional<WebCore::IntRect> visibleContentRectUsedForTruncation;
        Markable<WebCore::PlatformLayerIdentifier> rootContentsLayerIDWithSentRects;
        bool needsSend { false };
    };

    bool shouldSendMatchRects() const;
    bool findOverlayIsActiveInUIProcess() const;
    void clearMatchRects();
    void scheduleMatchRectsUpdateForRemoteChildFrames();
    static Vector<MatchRectsFrameState> matchRectsFrameStates(WebCore::LocalFrame& rootFrame);
#endif

    const WeakPtr<WebPage> m_webPage;
    WeakPtr<WebCore::PageOverlay> m_findPageOverlay;
    std::optional<uint32_t> m_foundStringMatchIndex;
    Vector<WebCore::SimpleRange> m_findMatches;
    std::optional<FindMatch> m_lastFoundRange;
    bool m_lastFoundRangeDidWrap { false };
    const std::unique_ptr<FindIndicator> m_findIndicator;
    String m_previousFindString;
    bool m_lastFindDidRequestOverlay { false };
#if PLATFORM(MAC)
    bool m_matchRectsNeedUpdate { false };
    HashMap<WebCore::FrameIdentifier, RootMatchRects> m_matchRectsByRoot;
#endif
};

} // namespace WebKit
