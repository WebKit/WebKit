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

#include "config.h"
#include "WebAutomationScriptState.h"

#include "AutomationProtocolObjects.h"
#include "WebAutomationSessionProxy.h"
#include <JavaScriptCore/JSCJSValueInlines.h>
#include <JavaScriptCore/JSGlobalObject.h>
#include <JavaScriptCore/JSMap.h>
#include <JavaScriptCore/JSMapInlines.h>
#include <JavaScriptCore/JSMapIterator.h>
#include <JavaScriptCore/JSObjectInlines.h>
#include <JavaScriptCore/ObjectConstructor.h>
#include <JavaScriptCore/TopExceptionScope.h>
#include <WebCore/Document.h>
#include <WebCore/JSDOMGlobalObject.h>
#include <WebCore/JSNode.h>
#include <WebCore/Node.h>
#include <wtf/Borrow.h>
#include <wtf/UUID.h>
#include <wtf/text/MakeString.h>

namespace WebKit {

using Inspector::Protocol::Automation::ErrorMessage;

// FIXME: <https://webkit.org/b/328548> Keep node handles in C++ maps that hold the nodes weakly, as the spec's node id map
// does. The JS maps allocate JS objects and take the JS lock for each lookup. Maps that the document owns and that hold the
// nodes strongly would keep the document alive, so they would have to be cleared when it goes away, including from the
// back-forward cache.
static constexpr ASCIILiteral nodeToNodeHandleMapName = "nodeToNodeHandle"_s;
static constexpr ASCIILiteral nodeHandleToNodeMapName = "nodeHandleToNode"_s;
static constexpr ASCIILiteral staleNodeHandlesMapName = "staleNodeHandles"_s;
static constexpr ASCIILiteral bidiHandleTableName = "bidiHandles"_s;
static constexpr ASCIILiteral bidiHandleTableGenerationName = "bidiHandleTableGeneration"_s;

static String createHandle(ASCIILiteral prefix)
{
    return makeString(prefix, convertToASCIIUppercase(createVersion4UUIDString()));
}

// Clears an exception other than a termination, and returns whether there was one. JSC's exception check validation needs
// a check after every call that can throw, including map operations, which only throw when out of memory.
static bool clearExceptionIfNeeded(JSC::TopExceptionScope& scope)
{
    if (!scope.exception()) [[likely]]
        return false;
    scope.clearExceptionExceptTermination();
    return true;
}

static JSC::JSMap& stateMap(JSC::JSObject& object, ASCIILiteral name)
{
    SUPPRESS_UNCOUNTED_LOCAL JSC::VM& vm = object.vm();
    auto value = object.getDirect(vm, JSC::Identifier::fromString(vm, name));
    ASSERT(value);
    return uncheckedDowncast<JSC::JSMap>(*value.getObject());
}

WebAutomationScriptState::WebAutomationScriptState(WebAutomationSessionProxy& proxy, WebCore::FrameIdentifier frameID, JSC::JSGlobalObject& globalObject, JSC::JSObject& object)
    : m_proxy(proxy)
    , m_frameID(frameID)
    , m_globalObject(globalObject)
    , m_object(object)
    , m_nodeToNodeHandle(stateMap(object, nodeToNodeHandleMapName))
    , m_nodeHandleToNode(stateMap(object, nodeHandleToNodeMapName))
    , m_staleNodeHandles(stateMap(object, staleNodeHandlesMapName))
{
}

std::optional<WebAutomationScriptState> WebAutomationScriptState::existing(WebAutomationSessionProxy& proxy, WebCore::FrameIdentifier frameID, JSC::JSGlobalObject& globalObject)
{
    SUPPRESS_UNCOUNTED_LOCAL JSC::VM& vm = globalObject.vm();
    ASSERT(vm.currentThreadIsHoldingAPILock());
    auto value = globalObject.getDirect(vm, JSC::Identifier::fromUid(proxy.scriptStateName()));
    auto* object = value ? value.getObject() : nullptr;
    if (!object)
        return std::nullopt;
    return WebAutomationScriptState { proxy, frameID, globalObject, *object };
}

std::optional<WebAutomationScriptState> WebAutomationScriptState::ensure(WebAutomationSessionProxy& proxy, WebCore::FrameIdentifier frameID, JSC::JSGlobalObject& globalObject)
{
    if (auto state = existing(proxy, frameID, globalObject))
        return state;

    SUPPRESS_UNCOUNTED_LOCAL JSC::VM& vm = globalObject.vm();
    ASSERT(vm.currentThreadIsHoldingAPILock());
    auto scope = DECLARE_TOP_EXCEPTION_SCOPE(vm);

    // Without a prototype, no property lookup on this object can reach something that page script defined.
    auto* object = JSC::constructEmptyObject(vm, globalObject.nullPrototypeObjectStructure());
    for (auto mapName : { nodeToNodeHandleMapName, nodeHandleToNodeMapName, staleNodeHandlesMapName })
        object->putDirect(vm, JSC::Identifier::fromString(vm, mapName), JSC::JSMap::create(vm, globalObject.mapStructure()));
    // The name is a private symbol, which page script can't enumerate or name.
    globalObject.putDirect(vm, JSC::Identifier::fromUid(proxy.scriptStateName()), object, JSC::PropertyAttribute::DontEnum | JSC::PropertyAttribute::DontDelete | JSC::PropertyAttribute::ReadOnly);

    if (scope.exception()) [[unlikely]] {
        scope.clearExceptionExceptTermination();
        return std::nullopt;
    }

    return WebAutomationScriptState { proxy, frameID, globalObject, *object };
}

WebCore::Document* WebAutomationScriptState::document() const
{
    auto* domGlobalObject = dynamicDowncast<WebCore::JSDOMGlobalObject>(&m_globalObject);
    return domGlobalObject ? dynamicDowncast<WebCore::Document>(domGlobalObject->scriptExecutionContext()) : nullptr;
}

bool WebAutomationScriptState::isValidNodeHandle(const String& nodeHandle)
{
    // node-XXXXXXXX-XXXX-XXXX-XXXX-XXXXXXXXXXXX, with uppercase hexadecimal digits.
    static constexpr unsigned length = 41;
    if (nodeHandle.length() != length || !nodeHandle.startsWith("node"_s))
        return false;

    for (unsigned i = 4; i < length; ++i) {
        bool isSeparator = i == 4 || i == 13 || i == 18 || i == 23 || i == 28;
        auto character = nodeHandle[i];
        bool isValid = isSeparator ? character == '-' : (isASCIIDigit(character) || (character >= 'A' && character <= 'F'));
        if (!isValid)
            return false;
    }

    return true;
}

String WebAutomationScriptState::messageForNodeHandleError(ErrorMessage error, const String& nodeHandle)
{
    switch (error) {
    case ErrorMessage::InvalidNodeIdentifier:
        return makeString("Node identifier '"_s, nodeHandle, "' is invalid"_s);
    case ErrorMessage::StaleNode:
        return makeString("Node with identifier '"_s, nodeHandle, "' is stale"_s);
    case ErrorMessage::NodeNotFound:
        return makeString("Node with identifier '"_s, nodeHandle, "' was not found"_s);
    default:
        ASSERT_NOT_REACHED();
        return { };
    }
}

String WebAutomationScriptState::nodeHandleForNode(WebCore::JSNode& node)
{
    SUPPRESS_UNCOUNTED_LOCAL JSC::VM& vm = m_globalObject.vm();
    ASSERT(vm.currentThreadIsHoldingAPILock());
    auto scope = DECLARE_TOP_EXCEPTION_SCOPE(vm);

    auto existingNodeHandle = m_nodeToNodeHandle.get(&m_globalObject, &node);
    if (clearExceptionIfNeeded(scope))
        return { };
    if (existingNodeHandle.isString())
        return asString(existingNodeHandle)->tryGetValue()->get();

    auto nodeHandle = createHandle("node-"_s);
    ASSERT(isValidNodeHandle(nodeHandle));
    auto* nodeHandleValue = JSC::jsString(vm, nodeHandle.impl());
    m_nodeToNodeHandle.set(&m_globalObject, &node, nodeHandleValue);
    if (clearExceptionIfNeeded(scope))
        return { };
    m_nodeHandleToNode.set(&m_globalObject, nodeHandleValue, &node);
    if (clearExceptionIfNeeded(scope)) {
        // Each map has an entry for the node, or neither has.
        m_nodeToNodeHandle.remove(&m_globalObject, &node);
        clearExceptionIfNeeded(scope);
        return { };
    }

    m_proxy->addKnownReference(m_frameID, nodeHandle);
    return nodeHandle;
}

WebCore::JSNode* WebAutomationScriptState::existingNodeForNodeHandle(const String& nodeHandle)
{
    SUPPRESS_UNCOUNTED_LOCAL JSC::VM& vm = m_globalObject.vm();
    ASSERT(vm.currentThreadIsHoldingAPILock());
    auto scope = DECLARE_TOP_EXCEPTION_SCOPE(vm);
    auto node = m_nodeHandleToNode.get(&m_globalObject, JSC::jsString(vm, nodeHandle.impl()));
    if (clearExceptionIfNeeded(scope))
        return nullptr;
    return dynamicDowncast<WebCore::JSNode>(node);
}

std::expected<WebCore::JSNode*, ErrorMessage> WebAutomationScriptState::nodeForNodeHandle(const String& nodeHandle)
{
    if (!isValidNodeHandle(nodeHandle))
        return makeUnexpected(ErrorMessage::InvalidNodeIdentifier);

    if (auto* node = existingNodeForNodeHandle(nodeHandle))
        return node;

    // A node this frame knew about and then evicted is stale. One it never knew about belongs to a different
    // browsing context, which callers must distinguish.
    bool wasEvicted;
    {
        SUPPRESS_UNCOUNTED_LOCAL JSC::VM& vm = m_globalObject.vm();
        ASSERT(vm.currentThreadIsHoldingAPILock());
        auto scope = DECLARE_TOP_EXCEPTION_SCOPE(vm);
        wasEvicted = m_staleNodeHandles.has(&m_globalObject, JSC::jsString(vm, nodeHandle.impl()));
        if (clearExceptionIfNeeded(scope))
            wasEvicted = false;
    }

    if (wasEvicted || m_proxy->isKnownReference(m_frameID, nodeHandle))
        return makeUnexpected(ErrorMessage::StaleNode);
    return makeUnexpected(ErrorMessage::NodeNotFound);
}

// FIXME: <https://webkit.org/b/328548> Use weak node-reference storage for Classic and BiDi.
void WebAutomationScriptState::clearStaleNodes()
{
    RefPtr document = this->document();
    if (!document)
        return;

    SUPPRESS_UNCOUNTED_LOCAL JSC::VM& vm = m_globalObject.vm();
    ASSERT(vm.currentThreadIsHoldingAPILock());
    auto scope = DECLARE_TOP_EXCEPTION_SCOPE(vm);

    if (!m_nodeToNodeHandle.size())
        return;

    // At most every node is stale, so the buffers don't grow in the loop.
    JSC::MarkedArgumentBuffer staleNodes;
    JSC::MarkedArgumentBuffer staleNodeHandles;
    staleNodes.ensureCapacity(m_nodeToNodeHandle.size());
    staleNodeHandles.ensureCapacity(m_nodeToNodeHandle.size());
    bool staleNodesOverflowed = staleNodes.hasOverflowed();
    bool staleNodeHandlesOverflowed = staleNodeHandles.hasOverflowed();
    if (staleNodesOverflowed || staleNodeHandlesOverflowed) [[unlikely]]
        return;

    auto* iterator = JSC::JSMapIterator::create(vm, m_globalObject.mapIteratorStructure(), &m_nodeToNodeHandle, JSC::IterationKind::Entries);
    JSC::JSValue node;
    JSC::JSValue nodeHandle;
    while (true) {
        bool hasEntry = iterator->nextKeyValue(&m_globalObject, node, nodeHandle);
        if (clearExceptionIfNeeded(scope))
            return;
        if (!hasEntry)
            break;
        if (&uncheckedDowncast<WebCore::JSNode>(*node.getObject()).wrapped().shadowIncludingRoot() != document.get()) {
            staleNodes.append(node);
            staleNodeHandles.append(nodeHandle);
        }
    }

    for (unsigned i = 0; i < staleNodes.size(); ++i) {
        m_nodeToNodeHandle.remove(&m_globalObject, staleNodes.at(i));
        if (clearExceptionIfNeeded(scope))
            return;
        m_nodeHandleToNode.remove(&m_globalObject, staleNodeHandles.at(i));
        if (clearExceptionIfNeeded(scope))
            return;
        m_staleNodeHandles.set(&m_globalObject, staleNodeHandles.at(i), JSC::jsBoolean(true));
        if (clearExceptionIfNeeded(scope))
            return;
    }
}

JSC::JSMap* WebAutomationScriptState::bidiHandleTable() const
{
    SUPPRESS_UNCOUNTED_LOCAL JSC::VM& vm = m_globalObject.vm();
    auto value = m_object.getDirect(vm, JSC::Identifier::fromString(vm, bidiHandleTableName));
    return value ? dynamicDowncast<JSC::JSMap>(value) : nullptr;
}

uint64_t WebAutomationScriptState::bidiHandleTableGeneration() const
{
    SUPPRESS_UNCOUNTED_LOCAL JSC::VM& vm = m_globalObject.vm();
    ASSERT(vm.currentThreadIsHoldingAPILock());
    if (!bidiHandleTable())
        return 0;
    auto generation = m_object.getDirect(vm, JSC::Identifier::fromString(vm, bidiHandleTableGenerationName));
    ASSERT(generation.isNumber());
    return static_cast<uint64_t>(generation.asNumber());
}

uint64_t WebAutomationScriptState::ensureBidiHandleTable()
{
    if (auto generation = bidiHandleTableGeneration())
        return generation;

    static uint64_t lastGeneration;
    auto generation = ++lastGeneration;
    SUPPRESS_UNCOUNTED_LOCAL JSC::VM& vm = m_globalObject.vm();
    ASSERT(vm.currentThreadIsHoldingAPILock());
    m_object.putDirect(vm, JSC::Identifier::fromString(vm, bidiHandleTableName), JSC::JSMap::create(vm, m_globalObject.mapStructure()));
    m_object.putDirect(vm, JSC::Identifier::fromString(vm, bidiHandleTableGenerationName), JSC::jsNumber(static_cast<double>(generation)));
    return generation;
}

String WebAutomationScriptState::retainBidiHandle(JSC::JSValue value)
{
    SUPPRESS_UNCOUNTED_LOCAL JSC::VM& vm = m_globalObject.vm();
    ASSERT(vm.currentThreadIsHoldingAPILock());
    auto scope = DECLARE_TOP_EXCEPTION_SCOPE(vm);
    auto* table = bidiHandleTable();
    ASSERT(table);
    if (!table)
        return { };

    auto handle = createHandle("handle-"_s);
    table->set(&m_globalObject, JSC::jsString(vm, handle.impl()), value);
    if (clearExceptionIfNeeded(scope))
        return { };
    return handle;
}

JSC::JSValue WebAutomationScriptState::valueForBidiHandle(const String& handle) const
{
    SUPPRESS_UNCOUNTED_LOCAL JSC::VM& vm = m_globalObject.vm();
    ASSERT(vm.currentThreadIsHoldingAPILock());
    auto* table = bidiHandleTable();
    if (!table)
        return { };
    // Only objects have handles, so a missing handle is the only way to get undefined.
    auto scope = DECLARE_TOP_EXCEPTION_SCOPE(vm);
    auto value = table->get(&m_globalObject, JSC::jsString(vm, handle.impl()));
    if (clearExceptionIfNeeded(scope) || value.isUndefined())
        return { };
    return value;
}

void WebAutomationScriptState::releaseBidiHandles(const Vector<String>& handles)
{
    SUPPRESS_UNCOUNTED_LOCAL JSC::VM& vm = m_globalObject.vm();
    ASSERT(vm.currentThreadIsHoldingAPILock());
    auto* table = bidiHandleTable();
    if (!table)
        return;
    auto scope = DECLARE_TOP_EXCEPTION_SCOPE(vm);
    for (auto& handle : borrow(handles)) {
        table->remove(&m_globalObject, JSC::jsString(vm, handle.impl()));
        if (clearExceptionIfNeeded(scope))
            return;
    }
}

void WebAutomationScriptState::discardBidiHandleTable(JSC::JSObject* stateObject)
{
    if (!stateObject)
        return;

    SUPPRESS_UNCOUNTED_LOCAL JSC::VM& vm = stateObject->vm();
    JSC::JSLockHolder locker(vm);
    stateObject->putDirect(vm, JSC::Identifier::fromString(vm, bidiHandleTableName), JSC::jsUndefined());
}

} // namespace WebKit
