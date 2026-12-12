/*
 * Copyright (C) 2025-2026 Apple Inc. All rights reserved.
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

#include "BrowsingContextGroup.h"
#include "Logging.h"
#include "WebBackForwardListFrameItem.h"
#include "WebBackForwardListItem.h"
#include "WebBackForwardListMessages.h"
#include "WebFrameProxy.h"
#include "WebProcessProxy.h"
#include <cstdint>
#include <wtf/Function.h>
#include <wtf/Markable.h>
#include <wtf/RefCountable.h>
#include <wtf/RefCounted.h>
#include <wtf/SwiftBridging.h>
#include <wtf/Vector.h>
#include <wtf/WeakPtr.h>

// Workaround for rdar://162358154. StdlibExtras.swift uses this even without BACK_FORWARD_LIST_SWIFT.
using SpanConstChar = std::span<const char>;

#if ENABLE(BACK_FORWARD_LIST_SWIFT)

// Workaround for rdar://162357139
template<typename T>
inline bool contentsMatch(const T& lhs, const T& rhs)
{
    return lhs == rhs;
}

// Workaround for rdar://162193891
WebCore::BackForwardFrameItemIdentifier generateBackForwardFrameItemIdentifier();

// Workaround for rdar://129159672
inline void setOptionalUInt32Value(std::optional<uint32_t>& optional, uint32_t value)
{
    optional = value;
}

// WebFrameProxy::webFrame() takes a std::optional, which Swift cannot construct.
inline WebKit::WebFrameProxy* webFrameForFrameID(WebCore::FrameIdentifier frameID)
{
    return WebKit::WebFrameProxy::webFrame(frameID);
}

using WebBackForwardListItemFilter = WTF::RefCountable<WTF::Function<bool (WebKit::WebBackForwardListItem&)>>;

// Workaround for rdar://168057355
inline WebKit::FrameState* getFrameState(WebKit::WebBackForwardListFrameItem& item)
{
    return &item.frameState();
}

// Swift cannot call WebFrameProxy::process() because it returns a reference to a foreign reference type (rdar://168057355).
inline WebKit::EnhancedSecurity frameProcessEnhancedSecurity(const WebKit::WebFrameProxy& frame)
{
    return frame.process().enhancedSecurity();
}

void setFrameStateBackForwardItemIdentifier(WebKit::FrameState&, const WebCore::BackForwardItemIdentifier&);
void mergeFrameStateForSameDocumentNavigation(WebKit::FrameState& targetTree, WebKit::FrameState& updatedState, WebKit::WebProcessProxy&, WebKit::WebPageProxy&);

// Workarounds for rdar://171011011
void appendToBackForwardStateItems(Vector<WebKit::BackForwardListItemState>& items, const WebKit::WebBackForwardListItem& entry);
Ref<WebKit::WebBackForwardListItem> createItemFromState(const WebKit::BackForwardListItemState&, WebKit::WebPageProxyIdentifier pageIdentifier);
Vector<Ref<WebKit::WebBackForwardListItem>> createItemsFromState(const WebKit::BackForwardListState&, WebKit::WebPageProxyIdentifier pageIdentifier);
WebKit::WebBackForwardListItem* itemAtIndexInBackForwardListItemVector(const Vector<Ref<WebKit::WebBackForwardListItem>>& items, size_t index);
size_t frameStateChildCount(const WebKit::FrameState&);
WebKit::FrameState* frameStateChildAtIndex(const WebKit::FrameState&, size_t index);

// WebCore::Page is not visible to Swift.
unsigned maxFrameStateDepthForMessageCheck();

// Message types are not visible to Swift.
void sendDidAddHistoryItemToBackForwardItem(WebKit::WebProcessProxy&, WebCore::FrameIdentifier, const WebKit::FrameState&, const WebCore::BackForwardItemIdentifier&);

#endif // ENABLE(BACK_FORWARD_LIST_SWIFT)
