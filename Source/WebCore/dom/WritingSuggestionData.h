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

#include <WebCore/Text.h>
#include <wtf/WeakPtr.h>
#include <wtf/text/WTFString.h>

namespace WebCore {

class WritingSuggestionData {
    WTF_MAKE_TZONE_ALLOCATED(WritingSuggestionData);
public:
    WritingSuggestionData(Text& text, String&& content, uint64_t offset, String&& originalPrefix, String&& originalSuffix, bool supportsSuffix)
        : m_text(text)
        , m_content(WTF::move(content))
        , m_originalPrefix(WTF::move(originalPrefix))
        , m_originalSuffix(WTF::move(originalSuffix))
        , m_offset(offset)
        , m_supportsSuffix(supportsSuffix)
    {
        ASSERT(!m_content.isEmpty());
    }

    void didTypeThroughContent(unsigned typedLength, String&& remainingContent)
    {
        ASSERT(!remainingContent.isEmpty());
        m_content = WTF::move(remainingContent);
        m_offset += typedLength;
    }

    Text* text() const { return m_text.get(); }

    String content() const { return m_content; }

    uint64_t offset() const { return m_offset; }

    String originalPrefix() const { return m_originalPrefix; }

    String originalSuffix() const { return m_originalSuffix; }

    bool supportsSuffix() const { return m_supportsSuffix; }

private:
    WeakPtr<Text, WeakPtrImplWithEventTargetData> m_text;
    String m_content;

    String m_originalPrefix;
    String m_originalSuffix;

    uint64_t m_offset { 0 };
    bool m_supportsSuffix { false };
};

} // namespace WebCore
