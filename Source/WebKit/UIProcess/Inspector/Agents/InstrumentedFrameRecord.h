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

#include <WebCore/FrameIdentifier.h>
#include <WebCore/PageIdentifier.h>
#include <WebCore/ProcessIdentifier.h>
#include <optional>
#include <utility>
#include <wtf/HashMap.h>
#include <wtf/Vector.h>

namespace Inspector {

enum class IsProvisionalFrame : bool { No, Yes };

// The (process, page) key under which each frame registered a proxying agent's instrumentation. A frame's committed
// document and its provisional frame can each hold a registration, possibly in different processes.
//
// Releasing a registration must use the recorded key. Computing it again from the frame can give a different page ID:
// the page ID of a frame's process comes from the page's current browsing context group, which is not the frame's
// group once the frame's document has gone into the back/forward cache.
class InstrumentedFrameRecord {
public:
    using Key = std::pair<WebCore::ProcessIdentifier, WebCore::PageIdentifier>;

    // Returns false if the frame already holds a registration of this kind; the existing key is kept.
    bool add(WebCore::FrameIdentifier frameID, Key key, IsProvisionalFrame isProvisional)
    {
        return frames(isProvisional).add(frameID, key).isNewEntry;
    }

    std::optional<Key> get(WebCore::FrameIdentifier frameID, IsProvisionalFrame isProvisional) const
    {
        return frames(isProvisional).getOptional(frameID);
    }

    std::optional<Key> take(WebCore::FrameIdentifier frameID, IsProvisionalFrame isProvisional)
    {
        auto& frames = this->frames(isProvisional);
        auto it = frames.find(frameID);
        if (it == frames.end())
            return std::nullopt;
        auto key = it->value;
        frames.remove(it);
        return key;
    }

    // Like take(), but only if the registration is for pageID.
    std::optional<Key> takeIfForPage(WebCore::FrameIdentifier frameID, WebCore::PageIdentifier pageID, IsProvisionalFrame isProvisional)
    {
        auto& frames = this->frames(isProvisional);
        auto it = frames.find(frameID);
        if (it == frames.end() || it->value.second != pageID)
            return std::nullopt;
        auto key = it->value;
        frames.remove(it);
        return key;
    }

    Vector<WebCore::FrameIdentifier> frameIDs() const
    {
        Vector<WebCore::FrameIdentifier> frameIDs;
        frameIDs.reserveInitialCapacity(m_committedFrames.size() + m_provisionalFrames.size());
        for (auto frameID : m_committedFrames.keys())
            frameIDs.append(frameID);
        for (auto frameID : m_provisionalFrames.keys()) {
            if (!m_committedFrames.contains(frameID))
                frameIDs.append(frameID);
        }
        return frameIDs;
    }

    void clear()
    {
        m_committedFrames.clear();
        m_provisionalFrames.clear();
    }

private:
    HashMap<WebCore::FrameIdentifier, Key>& frames(IsProvisionalFrame isProvisional)
    {
        return isProvisional == IsProvisionalFrame::Yes ? m_provisionalFrames : m_committedFrames;
    }

    const HashMap<WebCore::FrameIdentifier, Key>& frames(IsProvisionalFrame isProvisional) const
    {
        return isProvisional == IsProvisionalFrame::Yes ? m_provisionalFrames : m_committedFrames;
    }

    HashMap<WebCore::FrameIdentifier, Key> m_committedFrames;
    HashMap<WebCore::FrameIdentifier, Key> m_provisionalFrames;
};

} // namespace Inspector
