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

#include "WebFindOptions.h"
#include <WebCore/FloatRect.h>
#include <WebCore/FrameIdentifier.h>
#include <WebCore/IntRect.h>
#include <WebCore/PlatformLayerIdentifier.h>
#include <WebCore/ScriptExecutionContextIdentifier.h>
#include <wtf/HashMap.h>
#include <wtf/Markable.h>
#include <wtf/Noncopyable.h>
#include <wtf/OptionSet.h>
#include <wtf/TZoneMalloc.h>
#include <wtf/Vector.h>
#include <wtf/WeakPtr.h>

namespace WebCore {
class LocalFrame;
}

namespace WebKit {

class RemoteLayerTreeTransaction;
class WebPage;

class FindMatchRectsCollector final {
    WTF_MAKE_TZONE_ALLOCATED(FindMatchRectsCollector);
    WTF_MAKE_NONCOPYABLE(FindMatchRectsCollector);

public:
    explicit FindMatchRectsCollector(WebPage&);

    void setMatchRectsAreRequested(FindOverlayOwnerType, bool);
    void setMatchRectsNeedUpdate() { m_matchRectsNeedUpdate = true; }
    void clearMatchRects();
    void updateMatchRectsIfNeeded();
    void willCommitLayerTree(RemoteLayerTreeTransaction&, WebCore::LocalFrame& rootFrame);

private:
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
        Vector<MatchRectsFrameState> frameStatesUsedForRects;
        std::optional<WebCore::IntRect> visibleContentRectUsedForTruncation;
        Markable<WebCore::PlatformLayerIdentifier> rootContentsLayerIDWithSentRects;
        bool needsSend { false };
    };

    bool shouldSendMatchRects() const;
    void scheduleRenderingUpdateIfMatchRectsWereSent();
    static Vector<MatchRectsFrameState> matchRectsFrameStates(WebCore::LocalFrame& rootFrame);

    const WeakPtr<WebPage> m_webPage;
    OptionSet<FindOverlayOwnerType> m_ownersRequestingMatchRects;
    bool m_matchRectsNeedUpdate { false };
    HashMap<WebCore::FrameIdentifier, RootMatchRects> m_matchRectsByRoot;
};

} // namespace WebKit

