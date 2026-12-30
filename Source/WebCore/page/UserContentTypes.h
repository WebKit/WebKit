/*
 * Copyright (C) 2009-2025 Apple Inc. All rights reserved.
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
 * THIS SOFTWARE IS PROVIDED BY APPLE INC. ``AS IS'' AND ANY
 * EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE
 * IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR
 * PURPOSE ARE DISCLAIMED.  IN NO EVENT SHALL APPLE INC. OR
 * CONTRIBUTORS BE LIABLE FOR ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL,
 * EXEMPLARY, OR CONSEQUENTIAL DAMAGES (INCLUDING, BUT NOT LIMITED TO,
 * PROCUREMENT OF SUBSTITUTE GOODS OR SERVICES; LOSS OF USE, DATA, OR
 * PROFITS; OR BUSINESS INTERRUPTION) HOWEVER CAUSED AND ON ANY THEORY
 * OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY, OR TORT
 * (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE
 * OF THIS SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE. 
 */
 
#pragma once

#include <utility>
#include <wtf/text/WTFString.h>

namespace WebCore {

enum class UserContentInjectedFrames : bool { InjectInAllFrames, InjectInTopFrameOnly };
enum class UserContentMatchParentFrame : uint8_t { Never, ForAboutBlank, ForOpaqueOrigins };

// The source of a user script or style sheet, which holds one use of the string that Pool shares between
// equal sources. Copies add a use, moves transfer it and destruction releases it.
template<typename Pool> class InternedUserContentSource {
public:
    InternedUserContentSource() = default;
    explicit InternedUserContentSource(const String& string)
        : m_string(Pool::add(string))
    {
    }

    InternedUserContentSource(const InternedUserContentSource& other)
        : InternedUserContentSource(other.m_string)
    {
    }

    InternedUserContentSource(InternedUserContentSource&&) = default;

    InternedUserContentSource& operator=(const InternedUserContentSource& other)
    {
        return *this = InternedUserContentSource { other };
    }

    InternedUserContentSource& operator=(InternedUserContentSource&& other)
    {
        // Taking the other string first makes self-assignment safe.
        auto string = std::exchange(other.m_string, { });
        Pool::remove(std::exchange(m_string, WTF::move(string)));
        return *this;
    }

    ~InternedUserContentSource()
    {
        Pool::remove(m_string);
    }

    const String& string() const LIFETIME_BOUND { return m_string; }

private:
    String m_string;
};

} // namespace WebCore
