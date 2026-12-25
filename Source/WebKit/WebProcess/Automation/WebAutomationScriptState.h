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
#include <JavaScriptCore/JSMap.h>
#include <WebCore/FrameIdentifier.h>
#include <wtf/Forward.h>
#include <wtf/Ref.h>

namespace Inspector::Protocol::Automation {
enum class ErrorMessage;
}

namespace JSC {
class JSGlobalObject;
class JSObject;
}

namespace WebCore {
class Document;
class JSNode;
}

namespace WebKit {

class WebAutomationSessionProxy;

// What an automation session keeps for one global object: the node handles it issued, and the values that BiDi handles
// refer to. It's an object on the global object under a private name, so it lives as long as the global object, including
// in the back-forward cache, and page script can't reach it. Nothing here runs page script. Callers hold the JS lock for the
// whole command, except for discardBidiHandleTable().
class WebAutomationScriptState {
    WTF_FORBID_HEAP_ALLOCATION;
public:
    static std::optional<WebAutomationScriptState> existing(WebAutomationSessionProxy&, WebCore::FrameIdentifier, JSC::JSGlobalObject&);
    // Fails only if JavaScript is out of memory.
    static std::optional<WebAutomationScriptState> ensure(WebAutomationSessionProxy&, WebCore::FrameIdentifier, JSC::JSGlobalObject&);

    WebAutomationSessionProxy& proxy() const { return m_proxy.get(); }
    WebCore::FrameIdentifier frameID() const { return m_frameID; }
    JSC::JSGlobalObject& globalObject() const { return m_globalObject; }
    WebCore::Document* document() const;
    JSC::JSObject& object() const { return m_object; }

    static bool isValidNodeHandle(const String&);
    String nodeHandleForNode(WebCore::JSNode&);
    std::expected<WebCore::JSNode*, Inspector::Protocol::Automation::ErrorMessage> nodeForNodeHandle(const String&);
    // Unlike nodeForNodeHandle(), this doesn't tell a stale handle from an unknown one.
    WebCore::JSNode* existingNodeForNodeHandle(const String&);
    void clearStaleNodes();
    static String messageForNodeHandleError(Inspector::Protocol::Automation::ErrorMessage, const String& nodeHandle);

    // Each BiDi handle table has a generation number, which tells an evaluation that the table it started with was
    // discarded. It's 0 when there's no table.
    uint64_t bidiHandleTableGeneration() const;
    uint64_t ensureBidiHandleTable();
    String retainBidiHandle(JSC::JSValue);
    JSC::JSValue valueForBidiHandle(const String&) const;
    void releaseBidiHandles(const Vector<String>&);
    // Doesn't run script, so it's safe where WebCore disallows script.
    static void discardBidiHandleTable(JSC::JSObject* stateObject);

private:
    WebAutomationScriptState(WebAutomationSessionProxy&, WebCore::FrameIdentifier, JSC::JSGlobalObject&, JSC::JSObject&);

    JSC::JSMap* bidiHandleTable() const;

    const Ref<WebAutomationSessionProxy> m_proxy;
    WebCore::FrameIdentifier m_frameID;
    JSC::JSGlobalObject& m_globalObject;
    JSC::JSObject& m_object;
    JSC::JSMap& m_nodeToNodeHandle;
    JSC::JSMap& m_nodeHandleToNode;
    JSC::JSMap& m_staleNodeHandles;
};

} // namespace WebKit
