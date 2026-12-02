/*
 * Copyright (C) 2020 Apple Inc. All rights reserved.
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
 * PROFITS; OR BUSINESS INTERRUPTION) HOWEVER CAUSED AND ON ANY THEORY
 * OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY, OR TORT
 * (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE
 * OF THIS SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.
 */

#include "config.h"
#include "TextEncoderStreamEncoder.h"

#include <JavaScriptCore/GenericTypedArrayViewInlines.h>
#include <JavaScriptCore/JSCInlines.h>
#include <JavaScriptCore/JSGenericTypedArrayViewInlines.h>
#include <wtf/unicode/CharacterNames.h>

namespace WebCore {

RefPtr<Uint8Array> TextEncoderStreamEncoder::encode(const String& input)
{
    if (input.isEmpty())
        return nullptr;

    // https://encoding.spec.whatwg.org/#convert-code-unit-to-scalar-value
    StringView view { input };
    std::optional<char32_t> firstCodePoint;
    if (auto leadSurrogate = std::exchange(m_pendingLeadSurrogate, std::nullopt)) {
        if (U16_IS_TRAIL(view[0])) {
            firstCodePoint = U16_GET_SUPPLEMENTARY(*leadSurrogate, view[0]);
            view = view.substring(1);
        } else
            firstCodePoint = replacementCharacter;
    }
    if (!view.isEmpty() && U16_IS_LEAD(view[view.length() - 1])) {
        m_pendingLeadSurrogate = view[view.length() - 1];
        view = view.left(view.length() - 1);
    }

    size_t firstCodePointLength = firstCodePoint ? U8_LENGTH(*firstCodePoint) : 0;
    size_t length = firstCodePointLength + utf8Length(view);
    if (!length)
        return nullptr;

    RefPtr result = Uint8Array::tryCreateUninitialized(length);
    if (!result)
        return nullptr;

    auto bytes = result->mutableSpan();
    if (firstCodePoint) {
        size_t offset = 0;
        U8_APPEND_UNSAFE(bytes, offset, *firstCodePoint);
    }
    convertToUTF8(view, byteCast<char8_t>(bytes.subspan(firstCodePointLength)));
    return result;
}

RefPtr<Uint8Array> TextEncoderStreamEncoder::flush()
{
    if (!m_pendingLeadSurrogate)
        return nullptr;

    constexpr std::array<uint8_t, 3> byteSequence { 0xEF, 0xBF, 0xBD };
    return Uint8Array::tryCreate(byteSequence);
}

}
