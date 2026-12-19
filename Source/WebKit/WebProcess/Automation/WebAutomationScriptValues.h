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

#include <JavaScriptCore/JSCJSValue.h>
#include <wtf/Forward.h>
#include <wtf/JSONValues.h>
#include <wtf/text/WTFString.h>

namespace Inspector::Protocol::Automation {
enum class ErrorMessage;
}

namespace JSC {
class JSGlobalObject;
class JSObject;
class PropertyName;
}

namespace WebKit {

class WebAutomationScriptState;

// An error that a script command reports instead of a result.
struct WebAutomationScriptError {
    Inspector::Protocol::Automation::ErrorMessage type;
    String message;
};

// Get(), as page script would, which can run its getters. Returns a null string for a value that isn't a string.
String stringPropertyIgnoringExceptions(JSC::JSGlobalObject&, JSC::JSValue, JSC::PropertyName);

#if ENABLE(WEBDRIVER_BIDI)

enum class IncludeShadowTree : uint8_t { None, Open, All };

// https://w3c.github.io/webdriver-bidi/#type-script-SerializationOptions, with std::nullopt for no limit.
struct BidiSerializationOptions {
    std::optional<double> maxObjectDepth;
    std::optional<double> maxDomDepth { 0 };
    IncludeShadowTree includeShadowTree { IncludeShadowTree::None };
};

IncludeShadowTree parseIncludeShadowTree(StringView);

// The type that https://w3c.github.io/webdriver-bidi/#serialize-as-a-remote-value gives an object, or null for an
// ordinary object.
ASCIILiteral bidiRemoteValueTypeForObject(JSC::JSObject&);

// https://w3c.github.io/webdriver-bidi/#handle-for-an-object
bool bidiValueCanHaveHandle(JSC::JSValue);

// https://w3c.github.io/webdriver-bidi/#serialize-as-a-remote-value, with a new serialization internal map. It can run page
// script, as the spec's Get() does, and returns null with an exception in the VM if that throws.
RefPtr<JSON::Object> serializeBidiRemoteValue(WebAutomationScriptState&, JSC::JSValue, const BidiSerializationOptions&);

// The script.EvaluateResult for an exception. A value that can't be serialized is reported without its contents.
Ref<JSON::Object> bidiExceptionResult(WebAutomationScriptState&, JSC::JSValue exception);

// https://w3c.github.io/webdriver-bidi/#deserialize-local-value, creating values in the state's realm.
using BidiChannelCreator = Function<JSC::JSValue(const String& channel, bool rootOwnership, BidiSerializationOptions&&)>;
std::expected<JSC::JSValue, WebAutomationScriptError> deserializeBidiLocalValue(WebAutomationScriptState&, JSON::Value&, const BidiChannelCreator&);

// The JSON of the log.entryAdded event's args and text for a call of a console method.
String serializeBidiConsoleArguments(WebAutomationScriptState&, std::span<const JSC::JSValue>);

#endif // ENABLE(WEBDRIVER_BIDI)

// An argument of Execute Script or Execute Async Script: JSON in which an object with the session's node property stands for
// the node with that handle.
std::expected<JSC::JSValue, WebAutomationScriptError> parseClassicScriptArgument(WebAutomationScriptState&, const String& sessionNodePropertyName, const String& json);

// https://w3c.github.io/webdriver/#dfn-json-clone, as JSON. It runs page script, such as getters and toJSON() methods.
std::expected<String, WebAutomationScriptError> serializeClassicScriptResult(WebAutomationScriptState&, const String& sessionNodePropertyName, JSC::JSValue);

WebAutomationScriptError classicScriptErrorForException(JSC::JSGlobalObject&, JSC::JSValue exception);

} // namespace WebKit
