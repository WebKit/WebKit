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

#pragma once

#include "FindRequestIdentifier.h"
#include <WebCore/FrameIdentifier.h>
#include <wtf/CompletionHandler.h>
#include <wtf/WeakPtr.h>

namespace WebKit {

class WebFrameProxy;
class WebPageProxy;

enum class FindOptions : uint16_t;

class FindStringCallbackAggregator : public RefCounted<FindStringCallbackAggregator> {
public:
    static Ref<FindStringCallbackAggregator> create(WebPageProxy&, FindRequestIdentifier, const String&, OptionSet<FindOptions>, unsigned maxMatchCount, CompletionHandler<void(bool)>&&);
    void foundString(std::optional<WebCore::FrameIdentifier>, uint32_t matchCount, int32_t matchIndex, bool didWrap);
    void foundMatchCountsByFrame(Vector<std::pair<WebCore::FrameIdentifier, uint32_t>>&&);
    ~FindStringCallbackAggregator();

private:
    FindStringCallbackAggregator(WebPageProxy&, FindRequestIdentifier, const String&, OptionSet<FindOptions>, unsigned maxMatchCount, CompletionHandler<void(bool)>&&);

    RefPtr<WebFrameProxy> incrementFrame(WebFrameProxy&);
    bool shouldTargetFrame(WebFrameProxy&, WebFrameProxy& focusedFrame, bool didWrap);
    uint32_t globalIndexOffsetForFrame(const WebFrameProxy&);

    struct FrameMatchResult {
        uint32_t matchCount { 0 };
        int32_t matchIndex { 0 };
        bool didWrap { false };
    };

    static void notifyFindClient(WebPageProxy&, const String&, uint32_t matchCount, uint32_t indexOffset, const std::optional<FrameMatchResult>& targetFrameResult);

    WeakPtr<WebPageProxy> m_page;
    FindRequestIdentifier m_findRequestID;
    String m_string;
    OptionSet<FindOptions> m_options;
    unsigned m_maxMatchCount;
    uint32_t m_matchCount { 0 };
    CompletionHandler<void(bool)> m_completionHandler;
    HashMap<WebCore::FrameIdentifier, FrameMatchResult> m_matches;
    HashMap<WebCore::FrameIdentifier, uint32_t> m_matchCountsByFrame;
};

} // namespace WebKit
