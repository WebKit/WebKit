/*
 * Copyright (C) 2025 Apple Inc. All rights reserved.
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
#include "JavaScriptEvaluationResultWebProcess.h"

#include "InjectedBundleScriptWorld.h"
#include "JSHandleInfo.h"
#include "WebFrame.h"
#include <JavaScriptCore/JSCJSValuePropertyInlines.h>
#include <JavaScriptCore/JSCellInlines.h>
#include <JavaScriptCore/JSStringRefCPP.h>
#include <WebCore/DOMWrapperWorld.h>
#include <WebCore/Document.h>
#include <WebCore/JSWebKitJSHandle.h>
#include <WebCore/JSWebKitNodeSnapshot.h>
#include <WebCore/SerializedNode.h>
#include <WebCore/SerializedScriptValue.h>
#include <wtf/Scope.h>

#if PLATFORM(COCOA)
#include <wtf/cocoa/RuntimeApplicationChecksCocoa.h>
#endif

namespace WebKit {

class JSExtractor {
public:
    using Map = JavaScriptEvaluationResult::Map;
    using ObjectMap = JavaScriptEvaluationResult::ObjectMap;
    using Value = JavaScriptEvaluationResult::Value;
    using EmptyType = JavaScriptEvaluationResult::EmptyType;

    NODELETE Map takeMap() { return WTF::move(m_map); }
    std::optional<JSObjectID> addObjectToMap(JSGlobalContextRef, JSValueRef, size_t nestingLevel);
    bool processContainersWithoutRecursion(JSGlobalContextRef);

private:
    std::optional<Value> jsValueToExtractedValue(JSGlobalContextRef, JSValueRef);

    Map m_map;
    HashMap<Protected<JSValueRef>, JSObjectID> m_valuesInMap;

    static constexpr size_t maximumNestingLevel { 40000 };

    struct PendingContainer {
        JSObjectID objectIdentifier;
        Protected<JSValueRef> containerValue;
        size_t nestingLevel { 0 };
        enum class ContainerType : bool { Array, Dictionary } containerType;
    };
    Vector<PendingContainer> m_unprocessedContainers;
};

std::optional<JSObjectID> JSExtractor::addObjectToMap(JSGlobalContextRef context, JSValueRef rootValue, size_t nestingLevel)
{
    ASSERT(context);
    ASSERT(rootValue);

    if (auto existingIdentifier = m_valuesInMap.getOptional({ context, rootValue }))
        return *existingIdentifier;

    auto identifier = JSObjectID::generate();

    auto extractedValue = jsValueToExtractedValue(context, rootValue);
    if (!extractedValue)
        return std::nullopt;

    if (std::holds_alternative<Vector<JSObjectID>>(*extractedValue))
        m_unprocessedContainers.append(PendingContainer { identifier, { context, rootValue }, nestingLevel, PendingContainer::ContainerType::Array });
    else if (std::holds_alternative<ObjectMap>(*extractedValue))
        m_unprocessedContainers.append(PendingContainer { identifier, { context, rootValue }, nestingLevel, PendingContainer::ContainerType::Dictionary });

    m_valuesInMap.set({ context, rootValue }, identifier);
    bool isNewEntry = m_map.set(identifier, WTF::move(*extractedValue)).isNewEntry;
    ASSERT_UNUSED(isNewEntry, isNewEntry);

    return identifier;
}

bool JSExtractor::processContainersWithoutRecursion(JSGlobalContextRef context)
{
    while (!m_unprocessedContainers.isEmpty()) {
        auto pendingContainer = m_unprocessedContainers.takeLast();
        JSObjectRef object = JSValueToObject(context, pendingContainer.containerValue.get(), nullptr);
        size_t nextNestingLevel = pendingContainer.nestingLevel + 1;

        if (nextNestingLevel > maximumNestingLevel)
            return false;

        switch (pendingContainer.containerType) {
        case PendingContainer::ContainerType::Dictionary: {
            JSPropertyNameArrayRef names = JSObjectCopyPropertyNames(context, object);
            auto releaseNames = makeScopeExit([&] {
                JSPropertyNameArrayRelease(names);
            });
            size_t length = JSPropertyNameArrayGetCount(names);
            ObjectMap map;
            map.reserveInitialCapacity(length);

            for (size_t i = 0; i < length; i++) {
                RefPtr key = JSPropertyNameArrayGetNameAtIndex(names, i);
                JSValueRef keyJSValue = JSValueMakeString(context, key.get());
                JSValueRef exception { nullptr };
                SUPPRESS_UNCOUNTED_ARG JSValueRef valueJSValue = JSObjectGetPropertyForKey(context, object, keyJSValue, &exception);
                if (exception)
                    continue;
                auto keyIdentifier = addObjectToMap(context, keyJSValue, nextNestingLevel);
                if (!keyIdentifier)
                    continue;
                auto valueIdentifier = addObjectToMap(context, valueJSValue, nextNestingLevel);
                if (!valueIdentifier)
                    continue;
                map.add(*keyIdentifier, *valueIdentifier);
            }
            m_map.set(pendingContainer.objectIdentifier, WTF::move(map));
        }
            break;
        case PendingContainer::ContainerType::Array: {
            JSValueRef exception { nullptr };
            JSValueRef lengthPropertyName = JSValueMakeString(context, createJSString("length"_s).get());
            JSValueRef lengthValue = JSObjectGetPropertyForKey(context, object, lengthPropertyName, &exception);
            if (exception)
                return false;
            double lengthDouble = JSValueToNumber(context, lengthValue, &exception);
            if (exception)
                return false;
            if (lengthDouble < 0 || lengthDouble > static_cast<double>(std::numeric_limits<size_t>::max()))
                return false;
            size_t length = lengthDouble;
            Vector<JSObjectID> vector;
            if (!vector.tryReserveInitialCapacity(length))
                return false;

            for (size_t i = 0; i < length; ++i) {
                JSValueRef exception { nullptr };
                JSValueRef element = JSObjectGetPropertyAtIndex(context, object, i, &exception);
                if (!element || exception)
                    return false;
                auto elementID = addObjectToMap(context, element, nextNestingLevel);
                if (!elementID)
                    return false;
                vector.append(*elementID);
            }
            m_map.set(pendingContainer.objectIdentifier, WTF::move(vector));
        }
            break;
        }
    }
    return true;
}

std::optional<JavaScriptEvaluationResult> extractJavaScriptEvaluationResult(JSGlobalContextRef context, JSValueRef value)
{
    if (!context || !value) {
        ASSERT_NOT_REACHED();
        return std::nullopt;
    }

    JSExtractor extractor;
    constexpr size_t nestingLevel { 0 };
    if (auto root = extractor.addObjectToMap(context, value, nestingLevel)) {
#if PLATFORM(COCOA)
        if (!linkedOnOrAfterSDKWithBehavior(SDKAlignedBehavior::JavaScriptEvaluationResultWithoutSerializedScriptValue)
            && !WebCore::SerializedScriptValue::create(context, value, nullptr))
            return std::nullopt;
#endif
        if (!extractor.processContainersWithoutRecursion(context))
            return std::nullopt;
        return JavaScriptEvaluationResult { *root, extractor.takeMap() };
    }
    return std::nullopt;
}

auto JSExtractor::jsValueToExtractedValue(JSGlobalContextRef context, JSValueRef value) -> std::optional<Value>
{
    using namespace WebCore;

    if (!JSValueIsObject(context, value)) {
        if (JSValueIsBoolean(context, value))
            return JSValueToBoolean(context, value);
        if (JSValueIsNumber(context, value)) {
            value = JSValueMakeNumber(context, JSValueToNumber(context, value, 0));
            return JSValueToNumber(context, value, 0);
        }
        if (JSValueIsString(context, value)) {
            auto* globalObject = ::toJS(context);
            JSC::JSValue jsValue = ::toJS(globalObject, value);
            return jsValue.toWTFString(globalObject);
        }
        if (JSValueIsNull(context, value))
            return EmptyType::Null;
        return EmptyType::Undefined;
    }

    JSObjectRef object = JSValueToObject(context, value, 0);
    JSC::JSGlobalObject* globalObject = ::toJS(context);
    JSC::JSObject* jsObject = ::toJS(globalObject, object).toObject(globalObject);

    if (auto* info = dynamicDowncast<JSWebKitJSHandle>(jsObject)) {
        RELEASE_ASSERT(globalObject->template inherits<WebCore::JSDOMGlobalObject>());
        auto* domGlobalObject = uncheckedDowncast<WebCore::JSDOMGlobalObject>(globalObject);
        RefPtr document = dynamicDowncast<Document>(domGlobalObject->scriptExecutionContext());
        RefPtr frame = WebFrame::webFrame(document->frameID());
        RefPtr world = InjectedBundleScriptWorld::get(domGlobalObject->world());
        Ref ref { info->wrapped() };
        WebCore::WebKitJSHandle::jsHandleSentToAnotherProcess(ref->identifier());
        return makeUniqueRef<JSHandleInfo>(ref->identifier(), world->identifier(), frame->info(), ref->windowFrameIdentifier());
    }

    if (auto* node = dynamicDowncast<JSWebKitNodeSnapshot>(jsObject)) {
        Ref serializedNode { node->wrapped() };
        return makeUniqueRef<SerializedNode>(serializedNode->serializedNode());
    }

    if (JSValueIsDate(context, object))
        return Seconds(JSValueToNumber(context, object, 0) / 1000.0);

    if (JSValueIsArray(context, object)) {
        // Members will be filled in by processContainersWithoutRecursion.
        return Vector<JSObjectID> { };
    }

    switch (SerializedScriptValue::deserializationBehavior(*jsObject)) {
    case SerializedScriptValue::DeserializationBehavior::Fail:
        return std::nullopt;
    case SerializedScriptValue::DeserializationBehavior::Succeed:
        break;
    case SerializedScriptValue::DeserializationBehavior::LegacyMapToNull:
        return EmptyType::Null;
    case SerializedScriptValue::DeserializationBehavior::LegacyMapToUndefined:
        return EmptyType::Undefined;
    case SerializedScriptValue::DeserializationBehavior::LegacyMapToEmptyObject:
        return ObjectMap { };
    }

    // Members will be filled in by processContainersWithoutRecursion.
    return ObjectMap { };
}

} // namespace WebKit
