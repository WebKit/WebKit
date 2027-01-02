/*
 * Copyright (C) 2011 Apple Inc. All rights reserved.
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

#include "config.h"
#include "ArgumentCoders.h"

#include "DaemonDecoder.h"
#include "DaemonEncoder.h"
#include "StreamConnectionEncoder.h"
#include <wtf/text/AtomString.h>
#include <wtf/text/CString.h>
#include <wtf/text/WTFString.h>

namespace IPC {

template<typename Encoder>
static void encodeWTFString(Encoder& encoder, const String& string)
{
    ArgumentCoder<RefPtr<StringImpl>>::encode(encoder, string.impl());
}

template<>
void ArgumentCoder<String>::encode<Encoder>(Encoder& encoder, const String& string)
{
    encodeWTFString(encoder, string);
}

template<>
void ArgumentCoder<String>::encode<StreamConnectionEncoder>(StreamConnectionEncoder& encoder, const String& string)
{
    encodeWTFString(encoder, string);
}

template<typename Encoder>
void ArgumentCoder<RefPtr<StringImpl>>::encode(Encoder& encoder, StringImpl* string)
{
    // Special case the null string.
    if (!string) {
        encoder << std::numeric_limits<unsigned>::max();
        return;
    }

    bool is8Bit = string->is8Bit();
    encoder << string->length() << is8Bit;

    if (is8Bit)
        encoder.encodeSpan(string->span8());
    else
        encoder.encodeSpan(string->span16());
}
template
void ArgumentCoder<RefPtr<StringImpl>>::encode<Encoder>(Encoder&, StringImpl*);
template
void ArgumentCoder<RefPtr<StringImpl>>::encode<StreamConnectionEncoder>(StreamConnectionEncoder&, StringImpl*);

template<typename CharacterType, typename Decoder>
static inline std::optional<String> decodeStringText(Decoder& decoder, unsigned length)
{
    Borrow borrowedDecoder { decoder };
    auto data = borrowedDecoder->template decodeSpan<CharacterType>(length);
    if (!data.data())
        return std::nullopt;
    return std::make_optional<String>(data);
}

template<typename Decoder>
[[nodiscard]] static std::optional<String> decodeWTFString(Decoder& decoder)
{
    auto length = decoder.template decode<unsigned>();
    if (!length)
        return std::nullopt;
    
    if (*length == std::numeric_limits<unsigned>::max()) {
        // This is the null string.
        return String();
    }

    auto is8Bit = decoder.template decode<bool>();
    if (!is8Bit)
        return std::nullopt;
    
    if (*is8Bit)
        return decodeStringText<Latin1Character>(decoder, *length);
    return decodeStringText<char16_t>(decoder, *length);
}

template<>
std::optional<String> ArgumentCoder<String>::decode<Decoder>(Decoder& decoder)
{
    return decodeWTFString(decoder);
}

template<typename Encoder>
void ArgumentCoder<StringView>::encode(Encoder& encoder, StringView string)
{
    // Special case the null string.
    if (string.isNull()) {
        encoder << std::numeric_limits<uint32_t>::max();
        return;
    }

    unsigned length = string.length();
    bool is8Bit = string.is8Bit();

    encoder << length << is8Bit;

    if (is8Bit)
        encoder.encodeSpan(string.span8());
    else
        encoder.encodeSpan(string.span16());
}
template
void ArgumentCoder<StringView>::encode<Encoder>(Encoder&, StringView);
template
void ArgumentCoder<StringView>::encode<StreamConnectionEncoder>(StreamConnectionEncoder&, StringView);

} // namespace IPC
