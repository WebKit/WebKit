/*
 * Copyright (C) 2014 Apple Inc. All rights reserved.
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

#include "KeyedCoding.h"
#include <wtf/RetainPtr.h>
#include <wtf/TZoneMalloc.h>
#include <wtf/Vector.h>

namespace WebCore {

class KeyedDecoderCF final : public KeyedDecoder {
    WTF_MAKE_TZONE_ALLOCATED(KeyedDecoderCF);
public:
    explicit KeyedDecoderCF(std::span<const uint8_t> data);
    ~KeyedDecoderCF() override;

private:
    [[nodiscard]] bool decodeBytes(const String& key, std::span<const uint8_t>&) override;
    [[nodiscard]] bool decodeBool(const String& key, bool&) override;
    [[nodiscard]] bool decodeUInt32(const String& key, uint32_t&) override;
    [[nodiscard]] bool decodeUInt64(const String& key, uint64_t&) override;
    [[nodiscard]] bool decodeInt32(const String& key, int32_t&) override;
    [[nodiscard]] bool decodeInt64(const String& key, int64_t&) override;
    [[nodiscard]] bool decodeFloat(const String& key, float&) override;
    [[nodiscard]] bool decodeDouble(const String& key, double&) override;
    [[nodiscard]] bool decodeString(const String& key, String&) override;

    bool beginObject(const String& key) override;
    void endObject() override;

    bool beginArray(const String& key) override;
    bool beginArrayElement() override;
    void endArrayElement() override;
    void endArray() override;

    const RetainPtr<CFDictionaryRef> m_rootDictionary;

    Vector<RetainPtr<CFDictionaryRef>, 16> m_dictionaryStack;
    Vector<RetainPtr<CFArrayRef>, 16> m_arrayStack;
    Vector<CFIndex> m_arrayIndexStack;
};

} // namespace WebCore
