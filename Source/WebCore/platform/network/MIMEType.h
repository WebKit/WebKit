/*
 * Copyright (C) 2011 Google Inc. All rights reserved.
 * Copyright (C) 2012 Intel Corporation. All rights reserved.
 * Copyright (C) 2021-2026 Apple Inc. All rights reserved.
 *
 * Redistribution and use in source and binary forms, with or without
 * modification, are permitted provided that the following conditions are
 * met:
 *
 *     * Redistributions of source code must retain the above copyright
 * notice, this list of conditions and the following disclaimer.
 *     * Redistributions in binary form must reproduce the above
 * copyright notice, this list of conditions and the following disclaimer
 * in the documentation and/or other materials provided with the
 * distribution.
 *     * Neither the name of Google Inc. nor the names of its
 * contributors may be used to endorse or promote products derived from
 * this software without specific prior written permission.
 *
 * THIS SOFTWARE IS PROVIDED BY THE COPYRIGHT HOLDERS AND CONTRIBUTORS
 * "AS IS" AND ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT
 * LIMITED TO, THE IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR
 * A PARTICULAR PURPOSE ARE DISCLAIMED. IN NO EVENT SHALL THE COPYRIGHT
 * OWNER OR CONTRIBUTORS BE LIABLE FOR ANY DIRECT, INDIRECT, INCIDENTAL,
 * SPECIAL, EXEMPLARY, OR CONSEQUENTIAL DAMAGES (INCLUDING, BUT NOT
 * LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS OR SERVICES; LOSS OF USE,
 * DATA, OR PROFITS; OR BUSINESS INTERRUPTION) HOWEVER CAUSED AND ON ANY
 * THEORY OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY, OR TORT
 * (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE
 * OF THIS SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.
 */

#pragma once

#include <wtf/KeyValuePair.h>
#include <wtf/Vector.h>
#include <wtf/text/WTFString.h>

namespace WebCore {

class MIMEType {
public:
    using Parameters = Vector<KeyValuePair<RefPtr<StringImpl>, RefPtr<StringImpl>>>;

    WEBCORE_EXPORT static std::optional<MIMEType> parse(StringView);

    const RefPtr<StringImpl>& essence() const LIFETIME_BOUND { return m_essence; }
    WEBCORE_EXPORT RefPtr<StringImpl> charset() const;
    WEBCORE_EXPORT void setCharset(RefPtr<StringImpl>&&);
    WEBCORE_EXPORT Vector<RefPtr<StringImpl>> codecs() const;

    WEBCORE_EXPORT RefPtr<StringImpl> parameter(StringView) const;
    size_t parameterCount() const { return m_parameters.size(); }
    std::span<const KeyValuePair<RefPtr<StringImpl>, RefPtr<StringImpl>>> parameters() const LIFETIME_BOUND { return m_parameters.span(); }

    WEBCORE_EXPORT RefPtr<StringImpl> serialize() const;

    WEBCORE_EXPORT MIMEType isolatedCopy() const &;
    WEBCORE_EXPORT MIMEType isolatedCopy() &&;

    bool operator==(const MIMEType& other) const
    {
        return contentEquals(m_essence, other.m_essence)
            && contentEquals(m_parameters, other.m_parameters);
    }

private:
    MIMEType() = default;
    MIMEType(RefPtr<StringImpl>&& essence, Parameters&&);
    bool parseInput(StringView);
    void setEssence(StringView);
    void setParameter(StringView name, RefPtr<StringImpl>&& value, size_t parameterCapacity, HashSet<RefPtr<StringImpl>>& parameterNames);

    RefPtr<StringImpl> m_essence;
    Parameters m_parameters;
};

} // namespace WebCore

namespace WTF {

template<typename> struct LogArgument;

template<> struct LogArgument<WebCore::MIMEType> {
    static RefPtr<StringImpl> toString(const WebCore::MIMEType& mimeType) { return mimeType.serialize(); }
};

} // namespace WTF
