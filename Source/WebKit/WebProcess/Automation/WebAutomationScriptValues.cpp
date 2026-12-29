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
#include "WebAutomationScriptValues.h"

#include "AutomationProtocolObjects.h"
#include "WebAutomationScriptState.h"
#include <JavaScriptCore/CallData.h>
#include <JavaScriptCore/DateInstance.h>
#include <JavaScriptCore/Exception.h>
#include <JavaScriptCore/JSArray.h>
#include <JavaScriptCore/JSBigInt.h>
#include <JavaScriptCore/JSCJSValueInlines.h>
#include <JavaScriptCore/JSGlobalObjectInlines.h>
#include <JavaScriptCore/JSMap.h>
#include <JavaScriptCore/JSMapInlines.h>
#include <JavaScriptCore/JSMapIterator.h>
#include <JavaScriptCore/JSONObject.h>
#include <JavaScriptCore/JSObjectInlines.h>
#include <JavaScriptCore/JSSet.h>
#include <JavaScriptCore/JSSetInlines.h>
#include <JavaScriptCore/JSSetIterator.h>
#include <JavaScriptCore/MathCommon.h>
#include <JavaScriptCore/ObjectConstructor.h>
#include <JavaScriptCore/PropertyNameArray.h>
#include <JavaScriptCore/ProxyObject.h>
#include <JavaScriptCore/RegExp.h>
#include <JavaScriptCore/RegExpObject.h>
#include <JavaScriptCore/RegularExpression.h>
#include <JavaScriptCore/StrongInlines.h>
#include <JavaScriptCore/Symbol.h>
#include <JavaScriptCore/TopExceptionScope.h>
#include <JavaScriptCore/YarrFlags.h>
#include <WebCore/Document.h>
#include <WebCore/ElementInlines.h>
#include <WebCore/FileList.h>
#include <WebCore/HTMLCollection.h>
#include <WebCore/JSDOMExceptionHandling.h>
#include <WebCore/JSDOMGlobalObject.h>
#include <WebCore/JSDOMWrapperCache.h>
#include <WebCore/JSFile.h>
#include <WebCore/JSFileList.h>
#include <WebCore/JSHTMLCollection.h>
#include <WebCore/JSNode.h>
#include <WebCore/JSNodeList.h>
#include <WebCore/JSWindowProxy.h>
#include <WebCore/LocalFrame.h>
#include <WebCore/NodeInlines.h>
#include <WebCore/NodeList.h>
#include <WebCore/ShadowRoot.h>
#include <WebCore/WindowProxy.h>
#include <wtf/NeverDestroyed.h>
#include <wtf/SetForScope.h>
#include <wtf/UUID.h>
#include <wtf/text/MakeString.h>

namespace WebKit {

using Inspector::Protocol::Automation::ErrorMessage;

static String toStringIgnoringExceptions(JSC::JSGlobalObject& globalObject, JSC::JSValue value)
{
    SUPPRESS_UNCOUNTED_LOCAL JSC::VM& vm = globalObject.vm();
    auto scope = DECLARE_TOP_EXCEPTION_SCOPE(vm);
    auto string = value.toWTFString(&globalObject);
    if (scope.exception()) [[unlikely]] {
        scope.clearExceptionExceptTermination();
        return { };
    }
    return string;
}

// Get(), as page script would, which can run its getters. The empty value if the value is undefined or null, or if getting
// the property throws.
static JSC::JSValue propertyIgnoringExceptions(JSC::JSGlobalObject& globalObject, JSC::JSValue value, JSC::PropertyName name)
{
    if (value.isUndefinedOrNull())
        return { };

    SUPPRESS_UNCOUNTED_LOCAL JSC::VM& vm = globalObject.vm();
    auto scope = DECLARE_TOP_EXCEPTION_SCOPE(vm);
    auto property = value.get(&globalObject, name);
    if (scope.exception()) [[unlikely]] {
        scope.clearExceptionExceptTermination();
        return { };
    }
    return property;
}

// Get() and ToString(), which can also run toString() methods.
static String propertyAsStringIgnoringExceptions(JSC::JSGlobalObject& globalObject, JSC::JSValue value, JSC::PropertyName name)
{
    auto property = propertyIgnoringExceptions(globalObject, value, name);
    return property ? toStringIgnoringExceptions(globalObject, property) : String();
}

String stringPropertyIgnoringExceptions(JSC::JSGlobalObject& globalObject, JSC::JSValue value, JSC::PropertyName name)
{
    auto property = propertyIgnoringExceptions(globalObject, value, name);
    return property && property.isString() ? toStringIgnoringExceptions(globalObject, property) : String();
}

// String(value), which unlike ToString() converts a symbol to its descriptive string.
static String stringForValue(JSC::JSGlobalObject& globalObject, JSC::JSValue value)
{
    if (value.isSymbol())
        return makeString("Symbol("_s, StringView { asSymbol(value)->uid() }, ')');
    return toStringIgnoringExceptions(globalObject, value);
}

static WebCore::JSDOMGlobalObject* realmOfWrapper(JSC::JSObject& wrapper)
{
    return dynamicDowncast<WebCore::JSDOMGlobalObject>(wrapper.realmMayBeNull());
}

// Wrappers for the items of a NodeList, an HTMLCollection or a FileList. New wrappers belong in the collection's realm, which
// may not be the caller's. Returns false with an exception in the VM if creating a wrapper throws.
template<typename Collection>
static bool appendItemWrappers(JSC::JSGlobalObject& globalObject, JSC::JSObject& wrapper, Collection& collection, JSC::MarkedArgumentBuffer& items)
{
    auto* realm = realmOfWrapper(wrapper);
    if (!realm)
        return true;

    // The caller checks items for overflow.
    unsigned length = collection.length();
    items.ensureCapacity(items.size() + length);
    if (items.hasOverflowed()) [[unlikely]]
        return true;

    SUPPRESS_UNCOUNTED_LOCAL JSC::VM& vm = globalObject.vm();
    auto scope = DECLARE_THROW_SCOPE(vm);
    for (unsigned i = 0; i < length; ++i) {
        RefPtr item = collection.item(i);
        auto itemWrapper = item ? WebCore::toJS(&globalObject, realm, *item) : JSC::jsNull();
        RETURN_IF_EXCEPTION(scope, false);
        items.append(itemWrapper);
    }
    return true;
}

#if ENABLE(WEBDRIVER_BIDI)

IncludeShadowTree parseIncludeShadowTree(StringView string)
{
    if (string == "open"_s)
        return IncludeShadowTree::Open;
    if (string == "all"_s)
        return IncludeShadowTree::All;
    return IncludeShadowTree::None;
}

// Creating the first wrapper of a DOM class in a realm caches the class's structure there, so an object
// whose class has a cached structure in its own realm is a platform object.
// FIXME: DOM iterators also have cached structures but aren't platform objects, so they're serialized
// without their properties.
static bool isPlatformObject(JSC::JSObject& object)
{
    auto* globalObject = realmOfWrapper(object);
    return globalObject && WebCore::getCachedDOMStructure(*globalObject, object.classInfo());
}

// The checks look at internal slots and wrapper classes, so the result doesn't depend on the object's realm or on
// anything page script can override.
ASCIILiteral bidiRemoteValueTypeForObject(JSC::JSObject& object)
{
    // The spec checks IsArray() first, which looks through a proxy to its target. This reports
    // a proxy of an array as a proxy instead.
    if (object.type() == JSC::ProxyObjectType)
        return "proxy"_s;
    // This includes Array.prototype and WebIDL observable arrays.
    if (object.inherits<JSC::JSArray>())
        return "array"_s;

    switch (object.type()) {
    case JSC::RegExpObjectType:
        // Unlike the spec's IsRegExp(), this ignores Symbol.match, which page script controls.
        return "regexp"_s;
    case JSC::JSDateType:
        return "date"_s;
    case JSC::JSMapType:
        return "map"_s;
    case JSC::JSSetType:
        return "set"_s;
    case JSC::JSWeakMapType:
        return "weakmap"_s;
    case JSC::JSWeakSetType:
        return "weakset"_s;
    case JSC::JSGeneratorType:
    case JSC::JSAsyncGeneratorType:
        return "generator"_s;
    case JSC::ErrorInstanceType:
        // This includes DOMException.
        return "error"_s;
    case JSC::JSPromiseType:
        return "promise"_s;
    case JSC::ArrayBufferType:
        return "arraybuffer"_s;
    default:
        break;
    }

    if (JSC::isTypedArrayType(object.type()))
        return "typedarray"_s;

    SUPPRESS_UNCOUNTED_LOCAL JSC::VM& vm = object.vm();
    if (WebCore::JSNodeList::toWrapped(vm, &object))
        return "nodelist"_s;
    if (WebCore::JSHTMLCollection::toWrapped(vm, &object))
        return "htmlcollection"_s;
    if (object.inherits<WebCore::JSNode>())
        return "node"_s;
    if (object.inherits<WebCore::JSWindowProxy>())
        return "window"_s;
    if (isPlatformObject(object))
        return "object"_s;
    if (object.isCallable())
        return "function"_s;

    return { };
}

bool bidiValueCanHaveHandle(JSC::JSValue value)
{
    return !value.isUndefinedOrNull() && !value.isBoolean() && !value.isNumber() && !value.isString() && !value.isBigInt();
}

namespace {

class BidiRemoteValueSerializer {
    WTF_FORBID_HEAP_ALLOCATION;
public:
    BidiRemoteValueSerializer(WebAutomationScriptState& state, IncludeShadowTree includeShadowTree)
        : m_state(state)
        , m_globalObject(state.globalObject())
        , m_vm(state.globalObject().vm())
        , m_includeShadowTree(includeShadowTree)
        , m_callerDocument(state.document())
    {
    }

    RefPtr<JSON::Object> serialize(JSC::JSValue, std::optional<double> maxObjectDepth, std::optional<double> maxDomDepth);

private:
    // How much deeper in JSON a value is than the remote value that contains it.
    enum class NestingLevels : uint8_t {
        ListItem = 2, // { value: [item] }, or { value: { shadowRoot } }
        Entry = 3, // { value: [[key, value]] }, or { value: { children: [child] } }
    };
    RefPtr<JSON::Object> serializeNested(NestingLevels, JSC::JSValue, std::optional<double> maxObjectDepth, std::optional<double> maxDomDepth);
    RefPtr<JSON::Object> serializeList(JSC::JSObject&, ASCIILiteral type, std::optional<double> maxObjectDepth, std::optional<double> maxDomDepth);
    RefPtr<JSON::Object> serializeMap(JSC::JSMap&, std::optional<double> maxObjectDepth, std::optional<double> maxDomDepth);
    RefPtr<JSON::Object> serializeMapping(JSC::JSObject&, std::optional<double> maxObjectDepth, std::optional<double> maxDomDepth);
    RefPtr<JSON::Object> serializeNode(WebCore::JSNode&, std::optional<double> maxObjectDepth, std::optional<double> maxDomDepth);
    RefPtr<JSON::Object> serializeRegExp(JSC::JSObject&);
    static Ref<JSON::Object> serializeWindow(WebCore::JSWindowProxy&);

    // https://w3c.github.io/webdriver-bidi/#set-internal-ids-if-needed. Returns whether the value was serialized before,
    // with an exception in the VM if a map operation threw.
    bool recordObject(JSON::Object& remoteValue, JSC::JSObject& value);

    static Ref<JSON::Object> remoteValue(ASCIILiteral type);
    static std::optional<double> childDepth(std::optional<double> depth) { return depth ? std::optional { *depth - 1 } : std::nullopt; }
    static bool isZeroDepth(std::optional<double> depth) { return depth && !*depth; }

    // The UI process can't parse JSON that is nested more than 1000 levels deep. This leaves room for
    // the message around a remote value, and for the levels inside the innermost remote value.
    static constexpr unsigned maxJSONDepth = 900;

    WebAutomationScriptState& m_state;
    JSC::JSGlobalObject& m_globalObject;
    JSC::VM& m_vm;
    IncludeShadowTree m_includeShadowTree;
    RefPtr<WebCore::Document> m_callerDocument;
    // https://w3c.github.io/webdriver-bidi/#serialization-internal-map, from objects to indices in m_remoteValues.
    // m_seenObjects keeps the objects alive, so that one that page script drops during serialization can't be confused
    // with a new one at the same address.
    HashMap<JSC::JSObject*, size_t> m_internalMap;
    JSC::MarkedArgumentBuffer m_seenObjects;
    Vector<Ref<JSON::Object>> m_remoteValues;
    unsigned m_jsonDepth { 0 };
};

Ref<JSON::Object> BidiRemoteValueSerializer::remoteValue(ASCIILiteral type)
{
    auto object = JSON::Object::create();
    object->setString("type"_s, type);
    return object;
}

bool BidiRemoteValueSerializer::recordObject(JSON::Object& remoteValue, JSC::JSObject& value)
{
    auto scope = DECLARE_THROW_SCOPE(m_vm);
    auto addResult = m_internalMap.add(&value, m_remoteValues.size());
    if (addResult.isNewEntry) {
        m_seenObjects.append(&value);
        if (m_seenObjects.hasOverflowed()) [[unlikely]] {
            JSC::throwOutOfMemoryError(&m_globalObject, scope);
            return false;
        }
        m_remoteValues.append(remoteValue);
        return false;
    }

    auto index = addResult.iterator->value;
    ASSERT(index < m_remoteValues.size());
    Ref previousRemoteValue = m_remoteValues[index];
    auto internalId = previousRemoteValue->getString("internalId"_s);
    if (!internalId) {
        internalId = convertToASCIIUppercase(createVersion4UUIDString());
        previousRemoteValue->setString("internalId"_s, internalId);
    }
    remoteValue.setString("internalId"_s, WTF::move(internalId));
    return true;
}

RefPtr<JSON::Object> BidiRemoteValueSerializer::serializeNested(NestingLevels levels, JSC::JSValue value, std::optional<double> maxObjectDepth, std::optional<double> maxDomDepth)
{
    auto scope = DECLARE_THROW_SCOPE(m_vm);
    auto depth = m_jsonDepth + std::to_underlying(levels);
    if (depth > maxJSONDepth) {
        JSC::throwException(&m_globalObject, scope, JSC::createError(&m_globalObject, "Value is nested too deeply to serialize."_s));
        return nullptr;
    }

    SetForScope jsonDepth { m_jsonDepth, depth };
    RELEASE_AND_RETURN(scope, serialize(value, maxObjectDepth, maxDomDepth));
}

RefPtr<JSON::Object> BidiRemoteValueSerializer::serialize(JSC::JSValue value, std::optional<double> maxObjectDepth, std::optional<double> maxDomDepth)
{
    auto scope = DECLARE_THROW_SCOPE(m_vm);

    if (value.isNull())
        return remoteValue("null"_s);
    if (value.isUndefined())
        return remoteValue("undefined"_s);
    if (value.isBoolean()) {
        auto result = remoteValue("boolean"_s);
        result->setBoolean("value"_s, value.asBoolean());
        return result;
    }
    if (value.isString()) {
        String string = asString(value)->value(&m_globalObject)->get();
        RETURN_IF_EXCEPTION(scope, nullptr);
        auto result = remoteValue("string"_s);
        result->setString("value"_s, string.releaseImpl());
        return result;
    }
    if (value.isNumber()) {
        auto result = remoteValue("number"_s);
        double number = value.asNumber();
        if (std::isnan(number))
            result->setString("value"_s, "NaN"_s);
        else if (std::isinf(number))
            result->setString("value"_s, number > 0 ? "Infinity"_s : "-Infinity"_s);
        else if (!number && std::signbit(number))
            result->setString("value"_s, "-0"_s);
        else
            result->setDouble("value"_s, number);
        return result;
    }
    if (value.isBigInt()) {
        auto string = value.toWTFString(&m_globalObject);
        RETURN_IF_EXCEPTION(scope, nullptr);
        auto result = remoteValue("bigint"_s);
        result->setString("value"_s, WTF::move(string));
        return result;
    }
    if (value.isSymbol())
        return remoteValue("symbol"_s);

    // Serialization recurses for nested values, and can be entered near the stack limit, for example from a channel or a
    // console method that page script calls.
    if (!m_vm.isSafeToRecurse()) [[unlikely]] {
        JSC::throwStackOverflowError(&m_globalObject, scope);
        return nullptr;
    }

    // Everything else is an object, including document.all.
    auto& object = *JSC::asObject(value);
    auto type = bidiRemoteValueTypeForObject(object);
    if (type.isNull())
        RELEASE_AND_RETURN(scope, serializeMapping(object, maxObjectDepth, maxDomDepth));
    if (type == "array"_s || type == "set"_s || type == "nodelist"_s || type == "htmlcollection"_s)
        RELEASE_AND_RETURN(scope, serializeList(object, type, maxObjectDepth, maxDomDepth));
    if (type == "map"_s)
        RELEASE_AND_RETURN(scope, serializeMap(uncheckedDowncast<JSC::JSMap>(object), maxObjectDepth, maxDomDepth));
    if (type == "node"_s)
        RELEASE_AND_RETURN(scope, serializeNode(uncheckedDowncast<WebCore::JSNode>(object), maxObjectDepth, maxDomDepth));
    if (type == "regexp"_s)
        RELEASE_AND_RETURN(scope, serializeRegExp(object));
    if (type == "window"_s)
        return serializeWindow(uncheckedDowncast<WebCore::JSWindowProxy>(object));
    if (type == "date"_s) {
        // The built-in Date.prototype.toISOString(), rather than the property's current value.
        auto isoString = uncheckedDowncast<JSC::DateInstance>(object).toISOString(m_vm.dateCache);
        if (isoString.isNull()) {
            JSC::throwException(&m_globalObject, scope, JSC::createRangeError(&m_globalObject, "Invalid Date"_s));
            return nullptr;
        }
        auto result = remoteValue(type);
        result->setString("value"_s, isoString.releaseImpl());
        return result;
    }

    // Platform objects and the types that are serialized without a value.
    return remoteValue(type);
}

RefPtr<JSON::Object> BidiRemoteValueSerializer::serializeRegExp(JSC::JSObject& object)
{
    auto scope = DECLARE_THROW_SCOPE(m_vm);
    // The spec reads these with Get() and converts them with ToString(), which can run page script.
    auto sourceValue = object.get(&m_globalObject, JSC::Identifiers::sourceAtom());
    RETURN_IF_EXCEPTION(scope, nullptr);
    auto source = sourceValue.toWTFString(&m_globalObject);
    RETURN_IF_EXCEPTION(scope, nullptr);
    auto flagsValue = object.get(&m_globalObject, JSC::Identifiers::flagsAtom());
    RETURN_IF_EXCEPTION(scope, nullptr);
    auto flags = flagsValue.toWTFString(&m_globalObject);
    RETURN_IF_EXCEPTION(scope, nullptr);

    auto regExp = JSON::Object::create();
    regExp->setString("pattern"_s, WTF::move(source));
    regExp->setString("flags"_s, WTF::move(flags));
    auto result = remoteValue("regexp"_s);
    result->setObject("value"_s, WTF::move(regExp));
    return result;
}

Ref<JSON::Object> BidiRemoteValueSerializer::serializeWindow(WebCore::JSWindowProxy& windowProxyWrapper)
{
    auto result = remoteValue("window"_s);
    RefPtr windowProxy = windowProxyWrapper.windowProxy();
    RefPtr frame = windowProxy ? windowProxy->frame() : nullptr;
    if (!frame)
        return result;

    // The UI process replaces the frame identifier with the browsing context id. A string, because a frame
    // identifier doesn't always fit in a double.
    auto context = JSON::Object::create();
    context->setString("context"_s, String::number(frame->frameID().toUInt64()).releaseImpl());
    result->setObject("value"_s, WTF::move(context));
    return result;
}

RefPtr<JSON::Object> BidiRemoteValueSerializer::serializeList(JSC::JSObject& object, ASCIILiteral type, std::optional<double> maxObjectDepth, std::optional<double> maxDomDepth)
{
    auto scope = DECLARE_THROW_SCOPE(m_vm);
    auto result = remoteValue(type);
    bool knownObject = recordObject(result, object);
    RETURN_IF_EXCEPTION(scope, nullptr);
    if (knownObject || isZeroDepth(maxObjectDepth))
        return result;

    JSC::MarkedArgumentBuffer items;
    if (auto* set = dynamicDowncast<JSC::JSSet>(object)) {
        // The set's own entries, without the iterator protocol, which page script can replace.
        auto* iterator = JSC::JSSetIterator::create(m_vm, m_globalObject.setIteratorStructure(), set, JSC::IterationKind::Keys);
        JSC::JSValue item;
        while (!items.hasOverflowed()) {
            bool hasItem = iterator->next(&m_globalObject, item);
            RETURN_IF_EXCEPTION(scope, nullptr);
            if (!hasItem)
                break;
            items.append(item);
        }
    } else if (RefPtr nodeList = WebCore::JSNodeList::toWrapped(m_vm, &object)) {
        // The length getters of NodeList and HTMLCollection are on their prototypes, where page script can replace them.
        appendItemWrappers(m_globalObject, object, *nodeList, items);
        RETURN_IF_EXCEPTION(scope, nullptr);
    } else if (RefPtr collection = WebCore::JSHTMLCollection::toWrapped(m_vm, &object)) {
        appendItemWrappers(m_globalObject, object, *collection, items);
        RETURN_IF_EXCEPTION(scope, nullptr);
    } else {
        // The spec reads an array's items with Get(), which runs page getters on holes and indices. The length is read with
        // Get() too, because a WebIDL observable array, such as document.adoptedStyleSheets, keeps its items elsewhere than
        // other arrays. An array's length is an own data property.
        auto lengthValue = object.get(&m_globalObject, JSC::Identifiers::lengthAtom());
        RETURN_IF_EXCEPTION(scope, nullptr);
        auto length = lengthValue.toUInt32(&m_globalObject);
        RETURN_IF_EXCEPTION(scope, nullptr);
        for (uint32_t i = 0; i < length && !items.hasOverflowed(); ++i) {
            auto item = object.get(&m_globalObject, i);
            RETURN_IF_EXCEPTION(scope, nullptr);
            items.append(item);
        }
    }
    if (items.hasOverflowed()) {
        JSC::throwOutOfMemoryError(&m_globalObject, scope);
        return nullptr;
    }

    auto childObjectDepth = childDepth(maxObjectDepth);
    auto serializedItems = JSON::Array::create();
    for (unsigned i = 0; i < items.size(); ++i) {
        RefPtr serializedItem = serializeNested(NestingLevels::ListItem, items.at(i), childObjectDepth, maxDomDepth);
        RETURN_IF_EXCEPTION(scope, nullptr);
        serializedItems->pushObject(serializedItem.releaseNonNull());
    }
    result->setArray("value"_s, WTF::move(serializedItems));
    return result;
}

RefPtr<JSON::Object> BidiRemoteValueSerializer::serializeMap(JSC::JSMap& map, std::optional<double> maxObjectDepth, std::optional<double> maxDomDepth)
{
    auto scope = DECLARE_THROW_SCOPE(m_vm);
    auto result = remoteValue("map"_s);
    bool knownObject = recordObject(result, map);
    RETURN_IF_EXCEPTION(scope, nullptr);
    if (knownObject || isZeroDepth(maxObjectDepth))
        return result;

    auto childObjectDepth = childDepth(maxObjectDepth);
    auto entries = JSON::Array::create();
    // The map's own entries, without the iterator protocol, which page script can replace.
    auto* iterator = JSC::JSMapIterator::create(m_vm, m_globalObject.mapIteratorStructure(), &map, JSC::IterationKind::Entries);
    JSC::JSValue key;
    JSC::JSValue value;
    while (true) {
        bool hasEntry = iterator->nextKeyValue(&m_globalObject, key, value);
        RETURN_IF_EXCEPTION(scope, nullptr);
        if (!hasEntry)
            break;
        auto entry = JSON::Array::create();
        if (key.isString()) {
            String keyString = asString(key)->value(&m_globalObject)->get();
            RETURN_IF_EXCEPTION(scope, nullptr);
            entry->pushString(keyString.releaseImpl());
        } else {
            RefPtr serializedKey = serializeNested(NestingLevels::Entry, key, childObjectDepth, maxDomDepth);
            RETURN_IF_EXCEPTION(scope, nullptr);
            entry->pushObject(serializedKey.releaseNonNull());
        }
        RefPtr serializedValue = serializeNested(NestingLevels::Entry, value, childObjectDepth, maxDomDepth);
        RETURN_IF_EXCEPTION(scope, nullptr);
        entry->pushObject(serializedValue.releaseNonNull());
        entries->pushArray(WTF::move(entry));
    }

    result->setArray("value"_s, WTF::move(entries));
    return result;
}

RefPtr<JSON::Object> BidiRemoteValueSerializer::serializeMapping(JSC::JSObject& object, std::optional<double> maxObjectDepth, std::optional<double> maxDomDepth)
{
    auto scope = DECLARE_THROW_SCOPE(m_vm);
    auto result = remoteValue("object"_s);
    bool knownObject = recordObject(result, object);
    RETURN_IF_EXCEPTION(scope, nullptr);
    if (knownObject || isZeroDepth(maxObjectDepth))
        return result;

    // Object.keys(). A proxy is serialized as "proxy", so no trap runs here.
    JSC::PropertyNameArrayBuilder keys(m_vm, JSC::PropertyNameMode::Strings, JSC::PrivateSymbolMode::Exclude);
    object.methodTable()->getOwnPropertyNames(&object, &m_globalObject, keys, JSC::DontEnumPropertiesMode::Exclude);
    RETURN_IF_EXCEPTION(scope, nullptr);

    auto childObjectDepth = childDepth(maxObjectDepth);
    auto entries = JSON::Array::create();
    for (auto& key : keys) {
        auto propertyValue = object.get(&m_globalObject, key);
        RETURN_IF_EXCEPTION(scope, nullptr);
        RefPtr serializedValue = serializeNested(NestingLevels::Entry, propertyValue, childObjectDepth, maxDomDepth);
        RETURN_IF_EXCEPTION(scope, nullptr);
        auto entry = JSON::Array::create();
        entry->pushString(key.string());
        entry->pushObject(serializedValue.releaseNonNull());
        entries->pushArray(WTF::move(entry));
    }

    result->setArray("value"_s, WTF::move(entries));
    return result;
}

// The node's properties are read natively. The DOM getters, which page script can replace, would receive the node, even a
// closed shadow root.
RefPtr<JSON::Object> BidiRemoteValueSerializer::serializeNode(WebCore::JSNode& wrapper, std::optional<double> maxObjectDepth, std::optional<double> maxDomDepth)
{
    auto scope = DECLARE_THROW_SCOPE(m_vm);
    Ref node = wrapper.wrapped();
    auto result = remoteValue("node"_s);

    // https://w3c.github.io/webdriver-bidi/#get-shared-id-for-a-node
    if (m_callerDocument && &node->document() == m_callerDocument.get()) {
        auto sharedId = m_state.nodeHandleForNode(wrapper);
        if (!sharedId.isNull())
            result->setString("sharedId"_s, sharedId.releaseImpl());
    }

    bool knownObject = recordObject(result, wrapper);
    RETURN_IF_EXCEPTION(scope, nullptr);
    if (knownObject)
        return result;

    auto serialized = JSON::Object::create();
    auto nodeType = node->nodeType();
    serialized->setInteger("nodeType"_s, std::to_underlying(nodeType));
    serialized->setInteger("childNodeCount"_s, node->countChildNodes());

    if (auto nodeValue = node->nodeValue(); !nodeValue.isNull())
        serialized->setString("nodeValue"_s, nodeValue.releaseImpl());

    if (nodeType == WebCore::NodeType::Element || nodeType == WebCore::NodeType::Attribute) {
        auto setStringOrNull = [&](ASCIILiteral name, const String& string) {
            if (string.isNull())
                serialized->setValue(name, JSON::Value::null());
            else
                serialized->setString(name, string.impl());
        };
        setStringOrNull("localName"_s, node->localName());
        setStringOrNull("namespaceURI"_s, node->namespaceURI());
    }

    RefPtr shadowRoot = dynamicDowncast<WebCore::ShadowRoot>(node);
    bool includesChildren = !isZeroDepth(maxDomDepth);
    if (shadowRoot && (m_includeShadowTree == IncludeShadowTree::None || (m_includeShadowTree == IncludeShadowTree::Open && shadowRoot->mode() != WebCore::ShadowRootMode::Open)))
        includesChildren = false;

    if (includesChildren) {
        auto childDomDepth = childDepth(maxDomDepth);
        auto children = JSON::Array::create();
        // Only the serialized children get wrappers, since a connected node's wrapper lives as long as its document. They
        // belong in the node's realm, which may not be the caller's.
        for (RefPtr child = node->firstChild(); child; child = child->nextSibling()) {
            auto childWrapper = WebCore::toJS(&m_globalObject, wrapper.realm(), *child);
            RETURN_IF_EXCEPTION(scope, nullptr);
            RefPtr serializedChild = serializeNested(NestingLevels::Entry, childWrapper, maxObjectDepth, childDomDepth);
            RETURN_IF_EXCEPTION(scope, nullptr);
            children->pushObject(serializedChild.releaseNonNull());
        }
        serialized->setArray("children"_s, WTF::move(children));
    }

    if (RefPtr element = dynamicDowncast<WebCore::Element>(node)) {
        auto attributes = JSON::Object::create();
        if (element->hasAttributes()) {
            for (auto& attribute : element->attributes())
                attributes->setString(attribute.name().toString().releaseImpl(), attribute.value().impl());
        }
        serialized->setObject("attributes"_s, WTF::move(attributes));

        // Page script can't reach a user agent shadow root.
        RefPtr elementShadowRoot = element->shadowRoot();
        if (elementShadowRoot && elementShadowRoot->mode() != WebCore::ShadowRootMode::UserAgent) {
            auto shadowRootWrapper = WebCore::toJS(&m_globalObject, wrapper.realm(), static_cast<WebCore::Node&>(*elementShadowRoot));
            RETURN_IF_EXCEPTION(scope, nullptr);
            RefPtr serializedShadowRoot = serializeNested(NestingLevels::ListItem, shadowRootWrapper, maxObjectDepth, maxDomDepth);
            RETURN_IF_EXCEPTION(scope, nullptr);
            serialized->setObject("shadowRoot"_s, serializedShadowRoot.releaseNonNull());
        } else
            serialized->setValue("shadowRoot"_s, JSON::Value::null());
    }

    if (shadowRoot)
        serialized->setString("mode"_s, shadowRoot->mode() == WebCore::ShadowRootMode::Open ? "open"_s : "closed"_s);

    result->setObject("value"_s, WTF::move(serialized));
    return result;
}

} // namespace

RefPtr<JSON::Object> serializeBidiRemoteValue(WebAutomationScriptState& state, JSC::JSValue value, const BidiSerializationOptions& options)
{
    BidiRemoteValueSerializer serializer { state, options.includeShadowTree };
    return serializer.serialize(value, options.maxObjectDepth, options.maxDomDepth);
}

// The text of an uncaught exception for an error or a DOMException, which doesn't run page script.
static String textForError(JSC::JSGlobalObject& globalObject, JSC::JSValue value)
{
    auto* object = value.getObject();
    // retrieveErrorMessage() calls toString() on other objects.
    if (!object || object->type() != JSC::ErrorInstanceType)
        return { };

    SUPPRESS_UNCOUNTED_LOCAL JSC::VM& vm = globalObject.vm();
    auto scope = DECLARE_TOP_EXCEPTION_SCOPE(vm);
    // The text is empty if converting the message threw, for example because it's a symbol.
    auto text = WebCore::retrieveErrorMessage(globalObject, vm, value, scope);
    scope.clearExceptionExceptTermination();
    return text.isEmpty() ? String() : text;
}

static Ref<JSON::Object> remoteValueWithoutContents(JSC::JSValue value)
{
    auto* object = value.getObject();
    auto type = object ? bidiRemoteValueTypeForObject(*object) : ASCIILiteral { };
    auto result = JSON::Object::create();
    result->setString("type"_s, type.isNull() ? "object"_s : type);
    return result;
}

static Ref<JSON::Object> serializeBidiRemoteValueWithoutFailing(WebAutomationScriptState& state, JSC::JSValue value, const BidiSerializationOptions& options)
{
    SUPPRESS_UNCOUNTED_LOCAL JSC::VM& vm = state.globalObject().vm();
    auto scope = DECLARE_TOP_EXCEPTION_SCOPE(vm);
    RefPtr remoteValue = serializeBidiRemoteValue(state, value, options);
    // Page script can make serialization fail, for example with a getter that throws.
    if (scope.exception()) [[unlikely]] {
        scope.clearExceptionExceptTermination();
        return remoteValueWithoutContents(value);
    }
    return remoteValue.releaseNonNull();
}

Ref<JSON::Object> bidiExceptionResult(WebAutomationScriptState& state, JSC::JSValue exception)
{
    auto& globalObject = state.globalObject();
    auto details = JSON::Object::create();
    details->setObject("exception"_s, serializeBidiRemoteValueWithoutFailing(state, exception, { }));
    // ToString(), which can run page script, like the message of an uncaught exception.
    details->setString("text"_s, stringForValue(globalObject, exception).releaseImpl());
    if (auto stack = stringPropertyIgnoringExceptions(globalObject, exception, JSC::Identifiers::stackAtom()); !stack.isNull())
        details->setString("stack"_s, stack.releaseImpl());

    auto result = JSON::Object::create();
    result->setBoolean("success"_s, false);
    result->setObject("error"_s, WTF::move(details));
    return result;
}

namespace {

class BidiLocalValueDeserializer {
    WTF_FORBID_HEAP_ALLOCATION;
public:
    BidiLocalValueDeserializer(WebAutomationScriptState& state, const BidiChannelCreator& createChannel)
        : m_state(state)
        , m_globalObject(state.globalObject())
        , m_vm(state.globalObject().vm())
        , m_createChannel(createChannel)
    {
    }

    using Result = std::expected<JSC::JSValue, WebAutomationScriptError>;
    Result deserialize(JSON::Value&);

private:
    static std::unexpected<WebAutomationScriptError> invalidArgument(ASCIILiteral message) { return makeUnexpected(WebAutomationScriptError { ErrorMessage::InvalidParameter, message }); }
    static std::unexpected<WebAutomationScriptError> internalError() { return makeUnexpected(WebAutomationScriptError { ErrorMessage::InternalError, "Deserializing the value failed."_s }); }

    Result deserializeSharedReference(const String& sharedId);
    Result deserializeHandle(const String& handle);
    Result deserializeNumber(JSON::Value&);
    Result deserializeBigInt(const String&);
    Result deserializeDate(const String&);
    Result deserializeRegExp(JSON::Value&);
    Result deserializeChannel(JSON::Value&);
    Result deserializeArray(JSON::Value&);
    Result deserializeSet(JSON::Value&);
    Result deserializeMap(JSON::Value&);
    Result deserializeObject(JSON::Value&);
    std::expected<void, WebAutomationScriptError> deserializeList(JSON::Value&, JSC::MarkedArgumentBuffer& items);
    // Keys that are strings stay strings. Other keys are local values.
    std::expected<void, WebAutomationScriptError> deserializeEntries(JSON::Value&, JSC::MarkedArgumentBuffer& keys, JSC::MarkedArgumentBuffer& values);

    WebAutomationScriptState& m_state;
    JSC::JSGlobalObject& m_globalObject;
    JSC::VM& m_vm;
    const BidiChannelCreator& m_createChannel;
};

// https://w3c.github.io/webdriver-bidi/#deserialize-shared-reference
auto BidiLocalValueDeserializer::deserializeSharedReference(const String& sharedId) -> Result
{
    // FIXME: Look up nodes serialized in other same origin-domain frames of the browsing context group too. <https://webkit.org/b/333203>
    auto node = m_state.nodeForNodeHandle(sharedId);
    if (!node)
        return makeUnexpected(WebAutomationScriptError { ErrorMessage::NodeNotFound, makeString("No node with sharedId '"_s, sharedId, "' was found in this browsing context."_s) });
    return *node;
}

// https://w3c.github.io/webdriver-bidi/#deserialize-remote-object-reference
auto BidiLocalValueDeserializer::deserializeHandle(const String& handle) -> Result
{
    auto value = m_state.valueForBidiHandle(handle);
    if (!value)
        return makeUnexpected(WebAutomationScriptError { ErrorMessage::NoSuchHandle, makeString("No such handle: "_s, handle) });
    return value;
}

auto BidiLocalValueDeserializer::deserializeNumber(JSON::Value& value) -> Result
{
    if (auto number = value.asDouble())
        return JSC::jsNumber(*number);

    String string = value.asString();
    if (string == "NaN"_s)
        return JSC::jsNaN();
    if (string == "-0"_s)
        return JSC::jsNumber(-0.0);
    if (string == "Infinity"_s)
        return JSC::jsNumber(std::numeric_limits<double>::infinity());
    if (string == "-Infinity"_s)
        return JSC::jsNumber(-std::numeric_limits<double>::infinity());
    return invalidArgument("Invalid number LocalValue."_s);
}

auto BidiLocalValueDeserializer::deserializeBigInt(const String& string) -> Result
{
    auto scope = DECLARE_TOP_EXCEPTION_SCOPE(m_vm);
    // ToBigInt() of a string is StringToBigInt(), with a SyntaxError for a string that isn't a bigint literal.
    auto bigInt = JSC::JSValue(JSC::jsString(m_vm, string.impl())).toBigInt(&m_globalObject);
    if (scope.exception()) [[unlikely]] {
        scope.clearExceptionExceptTermination();
        return invalidArgument("Invalid bigint LocalValue."_s);
    }
    return bigInt;
}

auto BidiLocalValueDeserializer::deserializeDate(const String& string) -> Result
{
    // https://tc39.es/ecma262/#sec-date-time-string-format, including expanded years and the ranges of the fields: hour 24
    // only as 24:00, and offsets up to 23:59.
    static NeverDestroyed<JSC::Yarr::RegularExpression> dateTimeStringFormat(R"(^(?!-000000)(?:[+-]\d{6}|\d{4})(?:-(?:0[1-9]|1[0-2])(?:-(?:0[1-9]|[12]\d|3[01]))?)?(?:T(?:(?:[01]\d|2[0-3]):[0-5]\d(?::[0-5]\d(?:\.\d{3})?)?|24:00(?::00(?:\.000)?)?)(?:Z|[+-](?:[01]\d|2[0-3]):[0-5]\d)?)?$)"_s);
    if (dateTimeStringFormat->match(string) < 0)
        return invalidArgument("Invalid date LocalValue."_s);

    // Construct(Date, value), as the spec says for any string in the format. It's an invalid date if the time value is out
    // of range, for which parseDate() returns NaN or a value that the date clips.
    auto scope = DECLARE_TOP_EXCEPTION_SCOPE(m_vm);
    double milliseconds = m_vm.dateCache.parseDate(&m_globalObject, m_vm, string.impl());
    if (scope.exception()) [[unlikely]] {
        scope.clearExceptionExceptTermination();
        return internalError();
    }
    return JSC::DateInstance::create(m_vm, m_globalObject.dateStructure(), milliseconds);
}

auto BidiLocalValueDeserializer::deserializeRegExp(JSON::Value& value) -> Result
{
    RefPtr properties = value.asObject();
    String pattern = properties ? properties->getString("pattern"_s) : nullptr;
    if (pattern.isNull())
        return invalidArgument("Invalid regexp LocalValue."_s);

    auto flags = JSC::Yarr::parseFlags(String { properties->getString("flags"_s) });
    if (!flags)
        return invalidArgument("Invalid regexp LocalValue."_s);

    auto* regExp = JSC::RegExp::create(m_vm, pattern.impl(), *flags);
    if (!regExp->isValid())
        return invalidArgument("Invalid regexp LocalValue."_s);
    return JSC::RegExpObject::create(m_vm, m_globalObject.regExpStructure(), regExp);
}

// https://w3c.github.io/webdriver-bidi/#type-script-ChannelValue
auto BidiLocalValueDeserializer::deserializeChannel(JSON::Value& value) -> Result
{
    RefPtr properties = value.asObject();
    String channel = properties ? properties->getString("channel"_s) : nullptr;
    if (channel.isNull())
        return invalidArgument("Invalid channel LocalValue."_s);

    BidiSerializationOptions options;
    if (RefPtr serializationOptions = properties->getObject("serializationOptions"_s)) {
        auto depth = [&](ASCIILiteral name, std::optional<double> defaultValue) -> std::optional<double> {
            RefPtr depthValue = serializationOptions->getValue(name);
            return depthValue ? depthValue->asDouble() : defaultValue;
        };
        options.maxObjectDepth = depth("maxObjectDepth"_s, std::nullopt);
        options.maxDomDepth = depth("maxDomDepth"_s, 0);
        options.includeShadowTree = parseIncludeShadowTree(serializationOptions->getString("includeShadowTree"_s).get());
    }
    bool rootOwnership = equal(properties->getString("ownership"_s).get(), "root"_s);
    return m_createChannel(channel, rootOwnership, WTF::move(options));
}

std::expected<void, WebAutomationScriptError> BidiLocalValueDeserializer::deserializeList(JSON::Value& value, JSC::MarkedArgumentBuffer& items)
{
    RefPtr list = value.asArray();
    if (!list)
        return invalidArgument("Invalid list LocalValue."_s);
    items.ensureCapacity(list->length());
    if (items.hasOverflowed()) [[unlikely]]
        return internalError();
    for (Ref item : *list) {
        auto deserializedItem = deserialize(item);
        if (!deserializedItem)
            return makeUnexpected(WTF::move(deserializedItem.error()));
        items.append(*deserializedItem);
    }
    return { };
}

std::expected<void, WebAutomationScriptError> BidiLocalValueDeserializer::deserializeEntries(JSON::Value& value, JSC::MarkedArgumentBuffer& keys, JSC::MarkedArgumentBuffer& values)
{
    RefPtr entries = value.asArray();
    if (!entries)
        return invalidArgument("Invalid mapping LocalValue."_s);
    keys.ensureCapacity(entries->length());
    values.ensureCapacity(entries->length());
    // Both checks run, since each one also marks its buffer as checked.
    bool keysOverflowed = keys.hasOverflowed();
    bool valuesOverflowed = values.hasOverflowed();
    if (keysOverflowed || valuesOverflowed) [[unlikely]]
        return internalError();
    for (Ref entryValue : *entries) {
        RefPtr entry = entryValue->asArray();
        if (!entry || entry->length() != 2)
            return invalidArgument("Invalid mapping LocalValue."_s);

        Ref keyValue = entry->get(0);
        if (RefPtr keyString = keyValue->asString())
            keys.append(JSC::jsString(m_vm, WTF::move(keyString)));
        else {
            auto key = deserialize(keyValue);
            if (!key)
                return makeUnexpected(WTF::move(key.error()));
            keys.append(*key);
        }

        auto deserializedValue = deserialize(entry->get(1));
        if (!deserializedValue)
            return makeUnexpected(WTF::move(deserializedValue.error()));
        values.append(*deserializedValue);
    }
    return { };
}

auto BidiLocalValueDeserializer::deserializeArray(JSON::Value& value) -> Result
{
    JSC::MarkedArgumentBuffer items;
    if (auto result = deserializeList(value, items); !result)
        return makeUnexpected(WTF::move(result.error()));

    auto scope = DECLARE_TOP_EXCEPTION_SCOPE(m_vm);
    auto* array = JSC::constructEmptyArray(&m_globalObject, nullptr, items.size());
    for (unsigned i = 0; array && !scope.exception() && i < items.size(); ++i)
        array->putDirectIndex(&m_globalObject, i, items.at(i));
    if (!array || scope.exception()) [[unlikely]] {
        scope.clearExceptionExceptTermination();
        return internalError();
    }
    return array;
}

auto BidiLocalValueDeserializer::deserializeSet(JSON::Value& value) -> Result
{
    JSC::MarkedArgumentBuffer items;
    if (auto result = deserializeList(value, items); !result)
        return makeUnexpected(WTF::move(result.error()));

    // The set's own add operation. Set(iterable) would look up add() on the new set.
    auto scope = DECLARE_TOP_EXCEPTION_SCOPE(m_vm);
    auto* set = JSC::JSSet::create(m_vm, m_globalObject.setStructure());
    for (unsigned i = 0; !scope.exception() && i < items.size(); ++i)
        set->add(&m_globalObject, items.at(i));
    if (scope.exception()) [[unlikely]] {
        scope.clearExceptionExceptTermination();
        return internalError();
    }
    return set;
}

auto BidiLocalValueDeserializer::deserializeMap(JSON::Value& value) -> Result
{
    JSC::MarkedArgumentBuffer keys;
    JSC::MarkedArgumentBuffer values;
    if (auto result = deserializeEntries(value, keys, values); !result)
        return makeUnexpected(WTF::move(result.error()));

    // The map's own set operation. Map(iterable) would look up set() on the new map.
    auto scope = DECLARE_TOP_EXCEPTION_SCOPE(m_vm);
    auto* map = JSC::JSMap::create(m_vm, m_globalObject.mapStructure());
    for (unsigned i = 0; !scope.exception() && i < keys.size(); ++i)
        map->set(&m_globalObject, keys.at(i), values.at(i));
    if (scope.exception()) [[unlikely]] {
        scope.clearExceptionExceptTermination();
        return internalError();
    }
    return map;
}

auto BidiLocalValueDeserializer::deserializeObject(JSON::Value& value) -> Result
{
    JSC::MarkedArgumentBuffer keys;
    JSC::MarkedArgumentBuffer values;
    if (auto result = deserializeEntries(value, keys, values); !result)
        return makeUnexpected(WTF::move(result.error()));

    // Object.fromEntries(). ToPropertyKey() can run page script for a key that's an object.
    auto scope = DECLARE_TOP_EXCEPTION_SCOPE(m_vm);
    auto* object = JSC::constructEmptyObject(&m_globalObject);
    for (unsigned i = 0; !scope.exception() && i < keys.size(); ++i) {
        auto propertyKey = keys.at(i).toPropertyKey(&m_globalObject);
        if (!scope.exception())
            object->putDirectMayBeIndex(&m_globalObject, propertyKey, values.at(i));
    }
    if (scope.exception()) [[unlikely]] {
        scope.clearExceptionExceptTermination();
        return internalError();
    }
    return object;
}

auto BidiLocalValueDeserializer::deserialize(JSON::Value& localValue) -> Result
{
    RefPtr object = localValue.asObject();
    if (!object)
        return invalidArgument("LocalValue must be an object."_s);

    if (!m_vm.isSafeToRecurse()) [[unlikely]]
        return invalidArgument("LocalValue is nested too deeply."_s);

    // A complete RemoteValue can also be a RemoteReference. A shared ID takes precedence over a handle.
    if (RefPtr sharedId = object->getValue("sharedId"_s)) {
        if (!sharedId->asString())
            return invalidArgument("sharedId must be a string."_s);
        return deserializeSharedReference(sharedId->asString());
    }
    if (RefPtr handle = object->getValue("handle"_s)) {
        if (!handle->asString())
            return invalidArgument("handle must be a string."_s);
        return deserializeHandle(handle->asString());
    }

    String type = object->getString("type"_s);
    if (type == "undefined"_s)
        return JSC::jsUndefined();
    if (type == "null"_s)
        return JSC::jsNull();

    RefPtr value = object->getValue("value"_s);
    if (!value)
        return invalidArgument("LocalValue must have a value."_s);

    if (type == "string"_s) {
        String string = value->asString();
        if (string.isNull())
            return invalidArgument("Invalid string LocalValue."_s);
        return JSC::jsString(m_vm, string.impl());
    }
    if (type == "boolean"_s) {
        auto boolean = value->asBoolean();
        if (!boolean)
            return invalidArgument("Invalid boolean LocalValue."_s);
        return JSC::jsBoolean(*boolean);
    }
    if (type == "number"_s)
        return deserializeNumber(*value);
    if (type == "bigint"_s) {
        String string = value->asString();
        if (string.isNull())
            return invalidArgument("Invalid bigint LocalValue."_s);
        return deserializeBigInt(string);
    }
    if (type == "date"_s) {
        String string = value->asString();
        if (string.isNull())
            return invalidArgument("Invalid date LocalValue."_s);
        return deserializeDate(string);
    }
    if (type == "regexp"_s)
        return deserializeRegExp(*value);
    if (type == "array"_s)
        return deserializeArray(*value);
    if (type == "set"_s)
        return deserializeSet(*value);
    if (type == "map"_s)
        return deserializeMap(*value);
    if (type == "object"_s)
        return deserializeObject(*value);
    if (type == "channel"_s)
        return deserializeChannel(*value);

    return invalidArgument("Unsupported LocalValue type."_s);
}

} // namespace

std::expected<JSC::JSValue, WebAutomationScriptError> deserializeBidiLocalValue(WebAutomationScriptState& state, JSON::Value& localValue, const BidiChannelCreator& createChannel)
{
    BidiLocalValueDeserializer deserializer { state, createChannel };
    return deserializer.deserialize(localValue);
}

// The spec converts primitives with ToString(), and leaves the text for objects to the implementation. This is the text
// that Chromium uses, except that an error gets the text of an uncaught exception, as in Firefox. Only primitives are
// converted, so none of it runs page script. FIXME: <https://webkit.org/b/282976> Apply format specifiers in the first argument.
static String consoleTextForBidiRemoteValue(JSC::JSGlobalObject& globalObject, const JSON::Object& remoteValue, JSC::JSValue value)
{
    if (!value.isObject())
        return stringForValue(globalObject, value);

    String type = remoteValue.getString("type"_s);
    auto withLength = [&](ASCIILiteral name) {
        RefPtr list = remoteValue.getArray("value"_s);
        return makeString(name, '(', list ? String::number(list->length()) : emptyString(), ')');
    };
    if (type == "array"_s)
        return withLength("Array"_s);
    if (type == "object"_s)
        return withLength("Object"_s);
    if (type == "map"_s)
        return withLength("Map"_s);
    if (type == "set"_s)
        return withLength("Set"_s);
    if (type == "regexp"_s) {
        // Serialization can have failed, leaving only the type.
        if (RefPtr regExp = remoteValue.getObject("value"_s))
            return makeString('/', String { regExp->getString("pattern"_s) }, '/', String { regExp->getString("flags"_s) });
        return type;
    }
    if (type == "date"_s) {
        String date = remoteValue.getString("value"_s);
        return date.isNull() ? type : date;
    }
    if (type == "error"_s) {
        auto text = textForError(globalObject, value);
        return text.isNull() ? type : text;
    }
    return type;
}

String serializeBidiConsoleArguments(WebAutomationScriptState& state, std::span<const JSC::JSValue> arguments)
{
    auto serializedArguments = JSON::Array::create();
    StringBuilder text;
    for (auto& argument : arguments) {
        // Each argument gets its own serialization internal map.
        auto serializedArgument = serializeBidiRemoteValueWithoutFailing(state, argument, { });
        if (serializedArguments->length())
            text.append(' ');
        text.append(consoleTextForBidiRemoteValue(state.globalObject(), serializedArgument, argument));
        serializedArguments->pushObject(WTF::move(serializedArgument));
    }

    auto result = JSON::Object::create();
    result->setArray("args"_s, WTF::move(serializedArguments));
    result->setString("text"_s, text.toString().impl());
    return result->toJSONString();
}

#endif // ENABLE(WEBDRIVER_BIDI)

namespace {

// Replaces the objects that stand for nodes in a parsed argument with the nodes, as a JSON.parse() reviver would.
class ClassicArgumentReviver {
    WTF_FORBID_HEAP_ALLOCATION;
public:
    ClassicArgumentReviver(WebAutomationScriptState& state, const String& sessionNodePropertyName)
        : m_state(state)
        , m_globalObject(state.globalObject())
        , m_vm(state.globalObject().vm())
        , m_sessionNodePropertyName(JSC::Identifier::fromString(m_vm, sessionNodePropertyName.impl()))
    {
    }

    // The JSON parser only creates plain objects and arrays, with own data properties.
    std::expected<JSC::JSValue, WebAutomationScriptError> revive(JSC::JSValue);

private:
    std::expected<void, WebAutomationScriptError> reviveProperty(JSC::JSValue, NOESCAPE const Function<void(JSC::JSValue)>& replace);

    WebAutomationScriptState& m_state;
    JSC::JSGlobalObject& m_globalObject;
    JSC::VM& m_vm;
    JSC::Identifier m_sessionNodePropertyName;
};

std::expected<void, WebAutomationScriptError> ClassicArgumentReviver::reviveProperty(JSC::JSValue property, NOESCAPE const Function<void(JSC::JSValue)>& replace)
{
    auto revivedProperty = revive(property);
    if (!revivedProperty)
        return makeUnexpected(WTF::move(revivedProperty.error()));
    if (*revivedProperty != property)
        replace(*revivedProperty);
    return { };
}

std::expected<JSC::JSValue, WebAutomationScriptError> ClassicArgumentReviver::revive(JSC::JSValue value)
{
    auto* object = value.getObject();
    if (!object)
        return value;

    if (!m_vm.isSafeToRecurse()) [[unlikely]]
        return makeUnexpected(WebAutomationScriptError { ErrorMessage::InvalidParameter, "The arguments are nested too deeply."_s });

    auto scope = DECLARE_TOP_EXCEPTION_SCOPE(m_vm);
    auto internalError = [&] {
        scope.clearExceptionExceptTermination();
        return makeUnexpected(WebAutomationScriptError { ErrorMessage::InternalError, { } });
    };

    if (auto* array = dynamicDowncast<JSC::JSArray>(object)) {
        for (unsigned i = 0; i < array->length(); ++i) {
            auto item = array->getDirectIndex(&m_globalObject, i);
            if (scope.exception()) [[unlikely]]
                return internalError();
            auto result = reviveProperty(item, [&](JSC::JSValue revivedItem) {
                array->putDirectIndex(&m_globalObject, i, revivedItem);
            });
            if (!result)
                return makeUnexpected(WTF::move(result.error()));
            if (scope.exception()) [[unlikely]]
                return internalError();
        }
        return value;
    }

    auto nodeHandleValue = object->getDirect(m_vm, m_sessionNodePropertyName);
    if (nodeHandleValue && nodeHandleValue.toBoolean(&m_globalObject)) {
        String nodeHandle = nodeHandleValue.isString() ? asString(nodeHandleValue)->tryGetValue()->get() : nullptr;
        auto node = m_state.nodeForNodeHandle(nodeHandle);
        if (!node)
            return makeUnexpected(WebAutomationScriptError { node.error(), WebAutomationScriptState::messageForNodeHandleError(node.error(), nodeHandle) });
        return *node;
    }

    JSC::PropertyNameArrayBuilder keys(m_vm, JSC::PropertyNameMode::Strings, JSC::PrivateSymbolMode::Exclude);
    object->methodTable()->getOwnPropertyNames(object, &m_globalObject, keys, JSC::DontEnumPropertiesMode::Exclude);
    if (scope.exception()) [[unlikely]]
        return internalError();
    for (auto& key : keys) {
        // JSON.parse() keeps keys that are array indices, such as "0", in the object's indexed storage.
        auto index = JSC::parseIndex(key);
        auto property = index ? object->getDirectIndex(&m_globalObject, *index) : object->getDirect(m_vm, key);
        if (scope.exception()) [[unlikely]]
            return internalError();
        if (!property)
            continue;
        auto result = reviveProperty(property, [&](JSC::JSValue revivedProperty) {
            object->putDirectMayBeIndex(&m_globalObject, key, revivedProperty);
        });
        if (!result)
            return makeUnexpected(WTF::move(result.error()));
        if (scope.exception()) [[unlikely]]
            return internalError();
    }
    return value;
}

// https://w3c.github.io/webdriver/#dfn-json-clone. The clone is made of objects and arrays without a prototype, so that
// page script can't change it through Object.prototype or Array.prototype, and the built-in JSON.stringify() serializes it.
// FIXME: Write the JSON text directly, without this clone, so that there are no objects to allocate or to keep page script
// out of. Only a value that toJSON() returns would still need JSON.stringify().
class ClassicJSONCloner {
    WTF_FORBID_HEAP_ALLOCATION;
public:
    ClassicJSONCloner(WebAutomationScriptState& state, const String& sessionNodePropertyName)
        : m_state(state)
        , m_globalObject(state.globalObject())
        , m_vm(state.globalObject().vm())
        , m_sessionNodePropertyName(JSC::Identifier::fromString(m_vm, sessionNodePropertyName.impl()))
        , m_callerDocument(state.document())
    {
    }

    // Returns the empty value with an exception in the VM if page script throws.
    std::expected<JSC::JSValue, WebAutomationScriptError> clone(JSC::JSValue);

private:
    using Result = std::expected<JSC::JSValue, WebAutomationScriptError>;
    Result cloneCollection(JSC::JSObject&);
    Result cloneObject(JSC::JSObject&);
    Result cloneNode(WebCore::JSNode&);
    bool isCollection(JSC::JSObject&);

    // https://w3c.github.io/webdriver/#dfn-clone-an-object fails for a value that's already being cloned.
    std::expected<void, WebAutomationScriptError> enter(JSC::JSObject&);
    void leave(JSC::JSObject&);

    WebAutomationScriptState& m_state;
    JSC::JSGlobalObject& m_globalObject;
    JSC::VM& m_vm;
    JSC::Identifier m_sessionNodePropertyName;
    RefPtr<WebCore::Document> m_callerDocument;
    JSC::MarkedArgumentBuffer m_seen;
};

// IsArray(), which looks through a proxy to its target. A revoked proxy isn't an array here; cloning it throws anyway.
static bool isArrayOrProxyOfArray(JSC::JSObject& object)
{
    auto* target = &object;
    while (auto* proxy = dynamicDowncast<JSC::ProxyObject>(target)) {
        if (proxy->handler().isNull())
            return false;
        target = proxy->target();
    }
    return target->inherits<JSC::JSArray>();
}

// https://w3c.github.io/webdriver/#dfn-collection. Page script can't change the result, for example with Symbol.toStringTag,
// and it doesn't depend on the collection's realm.
bool ClassicJSONCloner::isCollection(JSC::JSObject& object)
{
    switch (object.type()) {
    case JSC::DirectArgumentsType:
    case JSC::ScopedArgumentsType:
    case JSC::ClonedArgumentsType:
        return true;
    default:
        break;
    }
    if (isArrayOrProxyOfArray(object))
        return true;
    // HTMLAllCollection is the only interface whose objects masquerade as undefined.
    if (object.structure()->typeInfo().masqueradesAsUndefined())
        return true;
    // This includes HTMLFormControlsCollection and HTMLOptionsCollection.
    return WebCore::JSHTMLCollection::toWrapped(m_vm, &object) || WebCore::JSNodeList::toWrapped(m_vm, &object) || WebCore::JSFileList::toWrapped(m_vm, &object);
}

std::expected<void, WebAutomationScriptError> ClassicJSONCloner::enter(JSC::JSObject& object)
{
    for (unsigned i = 0; i < m_seen.size(); ++i) {
        if (m_seen.at(i) == &object)
            return makeUnexpected(WebAutomationScriptError { ErrorMessage::JavaScriptError, "cannot serialize cyclic structures."_s });
    }
    m_seen.append(&object);
    if (m_seen.hasOverflowed())
        return makeUnexpected(WebAutomationScriptError { ErrorMessage::InternalError, "The value is too large to serialize."_s });
    return { };
}

void ClassicJSONCloner::leave(JSC::JSObject& object)
{
    ASSERT_UNUSED(object, m_seen.size() && m_seen.last() == &object);
    m_seen.removeLast();
}

auto ClassicJSONCloner::cloneNode(WebCore::JSNode& wrapper) -> Result
{
    // https://w3c.github.io/webdriver/#dfn-internal-json-clone. A document has no owner document, and a node of another
    // document, such as one in another frame, is stale here.
    Ref node = wrapper.wrapped();
    if (node->isDocumentNode() || !m_callerDocument || &node->document() != m_callerDocument.get() || !node->isConnected()) {
        if (is<WebCore::Element>(node))
            return makeUnexpected(WebAutomationScriptError { ErrorMessage::StaleNode, "Stale element found when trying to create the node handle"_s });
        return makeUnexpected(WebAutomationScriptError { ErrorMessage::NodeNotFound, "Stale node found when trying to create the node handle"_s });
    }

    auto* reference = JSC::constructEmptyObject(m_vm, m_globalObject.nullPrototypeObjectStructure());
    reference->putDirect(m_vm, m_sessionNodePropertyName, JSC::jsString(m_vm, m_state.nodeHandleForNode(wrapper).releaseImpl()));
    return reference;
}

auto ClassicJSONCloner::cloneCollection(JSC::JSObject& collection) -> Result
{
    auto scope = DECLARE_THROW_SCOPE(m_vm);
    JSC::MarkedArgumentBuffer items;
    if (RefPtr nodeList = WebCore::JSNodeList::toWrapped(m_vm, &collection))
        appendItemWrappers(m_globalObject, collection, *nodeList, items);
    else if (RefPtr htmlCollection = WebCore::JSHTMLCollection::toWrapped(m_vm, &collection))
        appendItemWrappers(m_globalObject, collection, *htmlCollection, items);
    else if (RefPtr fileList = WebCore::JSFileList::toWrapped(m_vm, &collection))
        appendItemWrappers(m_globalObject, collection, *fileList, items);
    else {
        // Arrays, arguments objects and document.all.
        auto lengthValue = collection.get(&m_globalObject, JSC::Identifiers::lengthAtom());
        RETURN_IF_EXCEPTION(scope, JSC::JSValue());
        // ToLength(), as for any array-like object: page script can make the length of an arguments object, or of a proxy of
        // an array, negative or not a number.
        double length = lengthValue.toIntegerPreserveNaN(&m_globalObject);
        RETURN_IF_EXCEPTION(scope, JSC::JSValue());
        uint64_t itemCount = length > 0 ? static_cast<uint64_t>(std::min(length, JSC::maxSafeInteger())) : 0;
        for (uint64_t i = 0; i < itemCount && !items.hasOverflowed(); ++i) {
            auto item = collection.get(&m_globalObject, i);
            RETURN_IF_EXCEPTION(scope, JSC::JSValue());
            items.append(item);
        }
    }
    RETURN_IF_EXCEPTION(scope, JSC::JSValue());
    if (items.hasOverflowed())
        return makeUnexpected(WebAutomationScriptError { ErrorMessage::InternalError, "The value is too large to serialize."_s });

    auto* array = JSC::constructEmptyArray(&m_globalObject, nullptr);
    RETURN_IF_EXCEPTION(scope, JSC::JSValue());
    array->setPrototypeDirect(m_vm, JSC::jsNull());
    for (unsigned i = 0; i < items.size(); ++i) {
        auto clonedItem = clone(items.at(i));
        RETURN_IF_EXCEPTION(scope, JSC::JSValue());
        if (!clonedItem)
            return clonedItem;
        array->putDirectIndex(&m_globalObject, i, *clonedItem);
        RETURN_IF_EXCEPTION(scope, JSC::JSValue());
    }
    return array;
}

auto ClassicJSONCloner::cloneObject(JSC::JSObject& object) -> Result
{
    auto scope = DECLARE_THROW_SCOPE(m_vm);
    auto* clonedObject = JSC::constructEmptyObject(m_vm, m_globalObject.nullPrototypeObjectStructure());

    // The keys of a for-in loop: the enumerable string keys, own and inherited.
    JSC::PropertyNameArrayBuilder keys(m_vm, JSC::PropertyNameMode::Strings, JSC::PrivateSymbolMode::Exclude);
    object.getPropertyNames(&m_globalObject, keys, JSC::DontEnumPropertiesMode::Exclude);
    RETURN_IF_EXCEPTION(scope, JSC::JSValue());
    for (auto& key : keys) {
        auto propertyValue = object.get(&m_globalObject, key);
        RETURN_IF_EXCEPTION(scope, JSC::JSValue());
        auto clonedValue = clone(propertyValue);
        RETURN_IF_EXCEPTION(scope, JSC::JSValue());
        if (!clonedValue)
            return clonedValue;
        clonedObject->putDirectMayBeIndex(&m_globalObject, key, *clonedValue);
        RETURN_IF_EXCEPTION(scope, JSC::JSValue());
    }
    return clonedObject;
}

auto ClassicJSONCloner::clone(JSC::JSValue value) -> Result
{
    auto scope = DECLARE_THROW_SCOPE(m_vm);
    if (value.isUndefinedOrNull())
        return JSC::jsNull();
    if (value.isBoolean() || value.isNumber() || value.isString())
        return value;

    // A value nested too deeply to clone throws a RangeError, as a recursive clone in JavaScript would.
    if (!m_vm.isSafeToRecurse()) [[unlikely]] {
        JSC::throwStackOverflowError(&m_globalObject, scope);
        return JSC::JSValue();
    }

    auto* object = value.getObject();
    if (object && isCollection(*object)) {
        if (auto result = enter(*object); !result)
            return makeUnexpected(WTF::move(result.error()));
        auto clonedCollection = cloneCollection(*object);
        leave(*object);
        RELEASE_AND_RETURN(scope, clonedCollection);
    }

    if (auto* node = object ? dynamicDowncast<WebCore::JSNode>(object) : nullptr)
        return cloneNode(*node);

    // FIXME: Serialize window proxies as web window and web frame references.

    // The spec only calls an own toJSON(), but this calls an inherited one too, such as Date.prototype.toJSON().
    // https://github.com/w3c/webdriver/pull/1732 proposes that, also for collections, which are cloned above. What
    // toJSON() returns is left to JSON.stringify().
    auto toJSON = value.get(&m_globalObject, JSC::Identifiers::toJSONAtom());
    RETURN_IF_EXCEPTION(scope, JSC::JSValue());
    auto toJSONCallData = JSC::getCallData(toJSON);
    if (toJSONCallData.type != JSC::CallData::Type::None)
        RELEASE_AND_RETURN(scope, JSC::call(&m_globalObject, toJSON, toJSONCallData, value, JSC::MarkedArgumentBuffer { }));

    if (!object)
        return JSC::constructEmptyObject(m_vm, m_globalObject.nullPrototypeObjectStructure());

    if (auto result = enter(*object); !result)
        return makeUnexpected(WTF::move(result.error()));
    auto clonedObject = cloneObject(*object);
    leave(*object);
    RELEASE_AND_RETURN(scope, clonedObject);
}

} // namespace

std::expected<JSC::JSValue, WebAutomationScriptError> parseClassicScriptArgument(WebAutomationScriptState& state, const String& sessionNodePropertyName, const String& json)
{
    if (json.isEmpty())
        return JSC::jsUndefined();

    auto& globalObject = state.globalObject();
    SUPPRESS_UNCOUNTED_LOCAL JSC::VM& vm = globalObject.vm();
    auto scope = DECLARE_TOP_EXCEPTION_SCOPE(vm);
    auto value = JSC::JSONParse(&globalObject, json);
    if (scope.exception() || !value) {
        scope.clearExceptionExceptTermination();
        return makeUnexpected(WebAutomationScriptError { ErrorMessage::JavaScriptError, "The script arguments aren't valid JSON."_s });
    }

    ClassicArgumentReviver reviver { state, sessionNodePropertyName };
    return reviver.revive(value);
}

WebAutomationScriptError classicScriptErrorForException(JSC::JSGlobalObject& globalObject, JSC::JSValue exception)
{
    if (!exception.isObject())
        return { ErrorMessage::JavaScriptError, stringForValue(globalObject, exception) };

    // An object can name the error, as the atoms do for errors such as an element that can't be cleared.
    static constexpr std::array errorsThatScriptsCanName {
        ErrorMessage::JavaScriptTimeout,
        ErrorMessage::InternalError,
        ErrorMessage::NodeNotFound,
        ErrorMessage::StaleNode,
        ErrorMessage::InvalidNodeIdentifier,
        ErrorMessage::InvalidElementState,
        ErrorMessage::InvalidParameter,
        ErrorMessage::InvalidSelector,
        ErrorMessage::ElementNotInteractable,
    };
    auto type = Inspector::Protocol::AutomationHelpers::parseEnumValueFromString<ErrorMessage>(propertyAsStringIgnoringExceptions(globalObject, exception, JSC::Identifiers::nameAtom()));
    if (!type || std::ranges::find(errorsThatScriptsCanName, *type) == errorsThatScriptsCanName.end())
        type = ErrorMessage::JavaScriptError;
    return { *type, propertyAsStringIgnoringExceptions(globalObject, exception, JSC::Identifiers::messageAtom()) };
}

std::expected<String, WebAutomationScriptError> serializeClassicScriptResult(WebAutomationScriptState& state, const String& sessionNodePropertyName, JSC::JSValue value)
{
    auto& globalObject = state.globalObject();
    SUPPRESS_UNCOUNTED_LOCAL JSC::VM& vm = globalObject.vm();
    auto scope = DECLARE_TOP_EXCEPTION_SCOPE(vm);

    // The name and message of what a getter or toJSON() threw are read once the exception is cleared.
    auto errorForException = [&] -> std::unexpected<WebAutomationScriptError> {
        auto exception = scope.exception()->value();
        if (!scope.clearExceptionExceptTermination())
            return makeUnexpected(WebAutomationScriptError { ErrorMessage::InternalError, { } });
        return makeUnexpected(classicScriptErrorForException(globalObject, exception));
    };

    ClassicJSONCloner cloner { state, sessionNodePropertyName };
    auto clone = cloner.clone(value);
    if (scope.exception())
        return errorForException();
    if (!clone)
        return makeUnexpected(WTF::move(clone.error()));

    String json = JSC::JSONStringify(&globalObject, *clone, 0);
    if (scope.exception())
        return errorForException();
    // JSON.stringify() returns undefined for a value with no JSON representation, such as a function that toJSON() returned.
    if (json.isNull())
        return makeUnexpected(WebAutomationScriptError { ErrorMessage::InternalError, { } });
    return json;
}

} // namespace WebKit
