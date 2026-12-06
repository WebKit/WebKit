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

#if ENABLE(WK_WEB_EXTENSIONS)

#include <JavaScriptCore/JSBase.h>
#include <WebCore/SerializedScriptValue.h>
#include <wtf/Ref.h>
#include <wtf/Variant.h>
#include <wtf/text/WTFString.h>

namespace WebKit {

inline constexpr auto messageSerializationJSON = "json"_s;
inline constexpr auto manifestMessageSerializationStructuredClone = "structured_clone"_s;
inline constexpr auto apiMessageSerializationStructuredClone = "structured-clone"_s;

// A message is either a JSON string or a structured clone.
struct WebExtensionMessage {
    WebExtensionMessage() = default;
    WebExtensionMessage(RefPtr<StringImpl>&& json)
        : value(WTF::move(json))
    {
    }

    WebExtensionMessage(Ref<WebCore::SerializedScriptValue>&& structuredClone)
        : value(WTF::move(structuredClone))
    {
    }

    WebExtensionMessage(Variant<RefPtr<StringImpl>, Ref<WebCore::SerializedScriptValue>>&& value)
        : value(WTF::move(value))
    {
    }

    std::optional<RefPtr<StringImpl>> json() const
    {
        if (auto* string = std::get_if<RefPtr<StringImpl>>(&value))
            return *string;
        return std::nullopt;
    }

    RefPtr<WebCore::SerializedScriptValue> structuredClone() const
    {
        if (auto* structuredClone = std::get_if<Ref<WebCore::SerializedScriptValue>>(&value))
            return structuredClone->ptr();
        return nullptr;
    }

    // Creates a new JavaScript value for each call, so listeners never share a copy of the message.
    JSValueRef toJSValue(JSContextRef) const;

    // Structured clones count their wire bytes.
    size_t length() const
    {
        if (auto json = this->json())
            return WTF::length(*json);
        if (RefPtr structuredClone = this->structuredClone())
            return structuredClone->wireBytes().size();
        return 0;
    }

    Variant<RefPtr<StringImpl>, Ref<WebCore::SerializedScriptValue>> value;
};

} // namespace WebKit

#endif // ENABLE(WK_WEB_EXTENSIONS)
