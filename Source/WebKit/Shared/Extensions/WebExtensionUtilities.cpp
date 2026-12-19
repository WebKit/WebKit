/*
 * Copyright (C) 2022 Apple Inc. All rights reserved.
 * Copyright (C) 2024-2026 Igalia S.L. All rights reserved.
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
#include "WebExtensionUtilities.h"

#include "Logging.h"
#include "WebExtensionConstants.h"
#include "WebExtensionMessage.h"
#include <wtf/Borrow.h>
#include <wtf/text/MakeString.h>

#if ENABLE(WK_WEB_EXTENSIONS)

namespace WebKit {

Ref<JSON::Array> filterObjects(const JSON::Array& array, NOESCAPE const WTF::Function<bool(const JSON::Value&)>& lambda)
{
    auto result = JSON::Array::create();

    for (Ref value : array) {
        if (!value)
            continue;

        if (lambda(value))
            result->pushValue(WTF::move(value));
    }

    return result;
}

Vector<String> makeStringVector(const JSON::Array& array)
{
    size_t count = array.length();
    Vector<String> vector(ReserveCapacityTag { }, count);

    for (Ref value : array) {
        if (String string = value->asString(); !string.isNull())
            vector.append(WTF::move(string));
    }

    vector.shrinkToFit();
    return vector;
}

double largestDisplayScale()
{
    auto largestDisplayScale = 1.0;

    for (double scale : availableScreenScales()) {
        if (scale > largestDisplayScale)
            largestDisplayScale = scale;
    }

    return largestDisplayScale;
}

RefPtr<JSON::Object> jsonWithLowercaseKeys(RefPtr<JSON::Object> json)
{
    if (!json)
        return json;

    Ref newObject = JSON::Object::create();
    for (auto& key : json->keys())
        newObject->setValue(convertToASCIILowercase(key), *json->getValue(key));

    return newObject;
}

RefPtr<JSON::Object> mergeJSON(RefPtr<JSON::Object> jsonA, RefPtr<JSON::Object> jsonB)
{
    if (!jsonA || !jsonB)
        return jsonA ?: jsonB;

    RefPtr mergedObject = jsonA.copyRef();
    for (auto& key : jsonB->keys()) {
        if (!mergedObject->getValue(key))
            mergedObject->setValue(key, *jsonB->getValue(key));
    }

    return mergedObject;
}

void serializeToMultipleJSONStrings(Ref<JSON::Object> jsonObject, NOESCAPE const Function<void(String&&)>& chunkCallback)
{
    // StringBuilder is limited to INT_MAX characters and JSON chars may expand up to 6x to account for escaping (\uNNNN).
    // We can assume memoryCost() ≈ total bytes of string storage, so a threshold cap of INT_MAX / 6
    // will ensure we don't hit the overflow when creating the JSON string.
    static constexpr size_t memoryCostThreshold =
        static_cast<size_t>(std::numeric_limits<int32_t>::max()) / 6;

    if (jsonObject->memoryCost() <= memoryCostThreshold) {
        chunkCallback(jsonObject->toJSONString());
        return;
    }

    size_t currentMemoryCost = 0;
    Ref<JSON::Object> currentJSON = JSON::Object::create();

    for (auto& key : jsonObject->keys()) {
        RefPtr value = jsonObject->getValue(key);
        if (!value)
            continue;

        size_t entryMemoryCost = sizeInBytes(key) + value->memoryCost();

        // If we've hit the threshold, then create a new JSON string to avoid an overflow.
        if (currentMemoryCost + entryMemoryCost > memoryCostThreshold) {
            chunkCallback(currentJSON->toJSONString());
            currentJSON = JSON::Object::create();
            currentMemoryCost = 0;
        }

        currentJSON->setValue(key, *value);
        currentMemoryCost += entryMemoryCost;
    }

    if (currentJSON->size())
        chunkCallback(currentJSON->toJSONString());
}

size_t storageMaximumBytesPerCall(bool inTestingMode)
{
    return inTestingMode ? webExtensionStorageAreaMaximumBytesPerCallForTesting : webExtensionStorageAreaMaximumBytesPerCall;
}

size_t storageSizeOf(const String& keyOrValue)
{
    // The size of a key is the length of the key string.
    // The size of a value is the length of the JSON representation of the value.
    // If keyOrValue represents a value we assume that the string is the JSON representation.
    return utf8Length(keyOrValue);
}

size_t storageSizeOf(RefPtr<JSON::Object> keysAndValues)
{
    if (!keysAndValues)
        return 0;

    double storageSize = 0;
    for (const auto& item : *keysAndValues)
        storageSize += storageSizeOf(item.key.get()) + storageSizeOf(item.value->asString());

    return storageSize;
}

bool anyItemsExceedQuota(RefPtr<JSON::Object> items, size_t quota, String& outKeyWithError)
{
    if (!items)
        return false;

    bool itemExceededQuota = false;
    String keyWithError = nullString();

    for (const auto& item : *items) {
        size_t sizeOfCurrentItem = storageSizeOf(item.key.get()) + storageSizeOf(item.value->asString());
        if (sizeOfCurrentItem > quota) {
            itemExceededQuota = true;
            keyWithError = item.key.get();
            break;
        }
    }

    ASSERT(!itemExceededQuota || !keyWithError.isNull());

    outKeyWithError = keyWithError;

    return itemExceededQuota;
}

static inline String lowercaseFirst(const String& input)
{
    return !input.isEmpty() ? makeString(input.left(1).convertToASCIILowercase(), input.substring(1, input.length())) : input;
}

static inline String uppercaseFirst(const String& input)
{
    return !input.isEmpty() ? makeString(input.left(1).convertToASCIIUppercase(), input.substring(1, input.length())) : input;
}

String toErrorString(const String& callingAPIName, const String& sourceKey, const String& underlyingErrorString)
{
    ASSERT(!underlyingErrorString.isEmpty());

    String formattedUnderlyingErrorString = underlyingErrorString.trim([](char16_t character) -> bool {
        return character == '.';
    });

    String source = sourceKey;

    if (!callingAPIName.isEmpty() && !sourceKey.isEmpty() && formattedUnderlyingErrorString.contains("value is invalid"_s)) [[unlikely]] {
        ASSERT_NOT_REACHED_WITH_MESSAGE("Overly nested error string, use a `nullString()` sourceKey for this call instead.");
        source = nullString();
    }

    if (!callingAPIName.isEmpty() && !source.isEmpty())
        return makeString("Invalid call to "_s, callingAPIName, ". The '"_s, source, "' value is invalid, because "_s, lowercaseFirst(formattedUnderlyingErrorString), "."_s);

    if (callingAPIName.isEmpty() && !source.isEmpty())
        return makeString("The '"_s, source, "' value is invalid, because "_s, lowercaseFirst(formattedUnderlyingErrorString), "."_s);

    if (!callingAPIName.isEmpty())
        return makeString("Invalid call to "_s, callingAPIName, ". "_s, uppercaseFirst(formattedUnderlyingErrorString), "."_s);

    return formattedUnderlyingErrorString;
}

bool parseMessageSerializationOption(const String& value, const String& sourceKey, bool& usesStructuredClone, String& outExceptionString)
{
    if (value.isNull())
        return true;

    if (value == apiMessageSerializationStructuredClone) {
        usesStructuredClone = true;
        return true;
    }

    if (value == messageSerializationJSON) {
        usesStructuredClone = false;
        return true;
    }

    outExceptionString = toErrorString(nullString(), sourceKey, makeString("it must be either '"_s, messageSerializationJSON, "' or '"_s, apiMessageSerializationStructuredClone, '\''));
    return false;
}

String toString(JSStringRef string)
{
    if (!string)
        return nullString();

    return String { utf8CString(string) };
}

JSValueRef toJSValueRef(JSContextRef context, const String& string, NullOrEmptyString nullOrEmptyString)
{
    ASSERT(context);

    switch (nullOrEmptyString) {
    case NullOrEmptyString::NullStringAsNull:
        if (string.isEmpty())
            return JSValueMakeNull(context);
        [[fallthrough]];

    case NullOrEmptyString::NullStringAsEmptyString:
        if (RefPtr stringRef = toJSString(string))
            return JSValueMakeString(context, stringRef.get());

        return JSValueMakeNull(context);
    }
}

JSObjectRef toJSError(JSContextRef context, const String& string)
{
    ASSERT(context);

    RELEASE_LOG_ERROR(Extensions, "Exception thrown: %" PUBLIC_LOG_STRING, string);

    JSValueRef messageArgument = toJSValueRef(context, string, NullOrEmptyString::NullStringAsEmptyString);

    return JSObjectMakeError(context, 1, &messageArgument, nullptr);
}

String serializeJSObject(JSContextRef context, JSValueRef value, JSValueRef* exception)
{
    ASSERT(context);

    if (!value)
        return nullString();

    RefPtr string = adoptRef(JSValueCreateJSONString(context, value, 0, exception));

    return toString(string.get());
}

String toJSONString(JSContextRef context, JSValueRef value)
{
    if (!context)
        return nullString();

    return serializeJSObject(context, value, nullptr);
}

bool isFunction(JSContextRef context, JSValueRef value)
{
    if (!context || !value || !JSValueIsObject(context, value))
        return false;

    JSObjectRef functionRef = JSValueToObject(context, value, nullptr);
    return functionRef && JSObjectIsFunction(context, functionRef);
}

bool isDictionary(JSContextRef context, JSValueRef value)
{
    // Equivalent to JavaScript: this.__proto__ === Object.prototype
    if (!context || !JSValueIsObject(context, value))
        return false;

    if (isThenable(context, value))
        return false;

    RefPtr protoString = toJSString("__proto__"_s);
    RefPtr objectString = toJSString("Object"_s);
    RefPtr prototypeString = toJSString("prototype"_s);

    JSObjectRef thisObject = JSValueToObject(context, value, nullptr);
    JSObjectRef globalObject = JSContextGetGlobalObject(context);

    JSValueRef protoObject = JSObjectGetProperty(context, thisObject, protoString.get(), nullptr);
    JSObjectRef contextObject = JSValueToObject(context, JSObjectGetProperty(context, globalObject, objectString.get(), nullptr), nullptr);
    JSValueRef prototypeObject = JSObjectGetProperty(context, contextObject, prototypeString.get(), nullptr);

    return JSValueIsStrictEqual(context, protoObject, prototypeObject);
}

bool isRegularExpression(JSContextRef context, JSValueRef value)
{
    if (!context || !JSValueIsObject(context, value))
        return false;

    RefPtr regexpString = toJSString("RegExp"_s);
    JSObjectRef globalObject = JSContextGetGlobalObject(context);
    JSObjectRef regexpValue = JSValueToObject(context, JSObjectGetProperty(context, globalObject, regexpString.get(), nullptr), nullptr);

    return JSValueIsInstanceOfConstructor(context, value, regexpValue, nullptr);
}

bool isThenable(JSContextRef context, JSValueRef value)
{
    if (!context || !JSValueIsObject(context, value))
        return false;

    RefPtr thenableString = toJSString("then"_s);
    JSObjectRef valueObject = JSValueToObject(context, value, nullptr);
    JSValueRef thenableObject = JSObjectGetProperty(context, valueObject, thenableString.get(), nullptr);

    return isFunction(context, thenableObject);
}

JSObjectRef toJSError(JSContextRef context, const String& callingAPIName, const String& sourceKey, const String& underlyingErrorString)
{
    return toJSError(context, toErrorString(callingAPIName, sourceKey, underlyingErrorString));
}

static String classToClassString(JSON::Value::Type classType, bool plural = false)
{
    switch (classType) {
    case JSON::Value::Type::Integer:
    case JSON::Value::Type::Double:
        return plural ? "numbers"_s : "a number"_s;
    case JSON::Value::Type::Null:
        return plural ? "null values"_s : "null"_s;
    case JSON::Value::Type::Boolean:
        return plural ? "booleans"_s : "a boolean"_s;
    case JSON::Value::Type::Object:
        return plural ? "objects"_s : "an object"_s;
    case JSON::Value::Type::String:
        return plural ? "strings"_s : "a string"_s;
    case JSON::Value::Type::Array:
        return plural ? "arrays"_s : "an array"_s;
    default:
        return plural ? "values"_s : "a value"_s;
    }

    ASSERT_NOT_REACHED();
    return "unknown"_s;
}

static String valueToTypeString(RefPtr<JSON::Value> value)
{
    if (auto number = value->asDouble(); (value->type() == JSON::Value::Type::Double || value->type() == JSON::Value::Type::Integer)) {
        if (std::isnan(number.value_or(0)))
            return "NaN"_s;

        if (std::isinf(number.value_or(0)))
            return "Infinity"_s;
    }

    return classToClassString(value->type());
}

static String constructExpectedMessage(const String& key, const String& expected, const String& found, bool inArray = false)
{
    ASSERT(expected);
    ASSERT(found);

    if (inArray && !key.isEmpty())
        return makeString("'"_s, key, "' is expected to be "_s, expected, " but "_s, found, " was provided in the array"_s);
    if (inArray)
        return makeString(expected, " is expected, but "_s, found, " was provided in the array"_s);

    if (!key.isEmpty())
        return makeString("'"_s, key, "' is expected to be "_s, expected, ", but "_s, found, " was provided"_s);
    return makeString(expected, " is expected, but "_s, found, " was provided"_s);
}

static bool validate(const String& key, RefPtr<JSON::Value> value, JSON::Value::Type expectedValueType, String& outExceptionString)
{
    auto number = value->asDouble();

    if (number && std::isnan(number.value_or(0))) {
        outExceptionString = constructExpectedMessage(key, classToClassString(expectedValueType), valueToTypeString(value));
        return false;
    }

    if (number && std::isinf(number.value_or(0))) {
        outExceptionString = constructExpectedMessage(key, classToClassString(expectedValueType), valueToTypeString(value));
        return false;
    }

    if (!(value->type() == expectedValueType)) {
        outExceptionString = constructExpectedMessage(key, classToClassString(expectedValueType), valueToTypeString(value));
        return false;
    }

    if (number && expectedValueType != JSON::Value::Type::Boolean && value->asBoolean()) {
        outExceptionString = constructExpectedMessage(key, classToClassString(expectedValueType), valueToTypeString(value));
        return false;
    }

    return true;
}

static String formatList(Vector<String>& list)
{
    auto count = list.size();
    if (!count)
        return emptyString();

    if (count == 1)
        return makeString("'"_s, list.first(), "'"_s);

    if (count == 2)
        return makeString("'"_s, list.first(), "' and '"_s, list.last(), "'"_s);

    const auto allButLast = list.subvector(0, count - 1);
    auto formattedInitialItems = makeStringByJoining(allButLast, "', '"_s);
    return makeString("'"_s, formattedInitialItems, "' and '"_s, list.last(), "'"_s);
}

bool validateDictionary(RefPtr<JSON::Value> dictionary, const String& sourceKey, const Vector<String>& requiredKeys, HashMap<String, JSON::Value::Type> keyTypes, String& outExceptionString)
{
    ASSERT(!keyTypes.isEmpty());

    RefPtr<JSON::Object> object = dictionary->asObject();
    if (!object) {
        outExceptionString = toErrorString(nullString(), sourceKey, "an object is expected"_s);
        return false;
    }

    Vector<String> remainingRequiredKeys = requiredKeys;
    HashSet<String> requiredKeysSet;
    for (auto& key : borrow(requiredKeys))
        requiredKeysSet.addVoid(key);
    HashSet<String> optionalKeysSet;
    for (auto& key : borrow(keyTypes).keys())
        optionalKeysSet.addVoid(key);
    optionalKeysSet.formDifference(requiredKeysSet);

    String errorString;

    for (auto& key : object->keys()) {
        if (!requiredKeysSet.contains(key.get()) && !optionalKeysSet.contains(key.get()))
            continue;

        JSON::Value::Type expectedValueType = keyTypes.get(key.get());
        auto value = object->getValue(key);

        if (!validate(key.get(), value, expectedValueType, errorString))
            break;

        if (requiredKeysSet.contains(key.get())) {
            remainingRequiredKeys.removeFirstMatching([&key](auto& k) -> bool {
                return equal(k.impl(), key.get());
            });
        }
    }

    // Prioritize type errors over missing required key errors, since the dictionary *might* actually have
    // all the required keys, but we stopped checking. We do know for sure that the type is wrong though.
    if (!remainingRequiredKeys.isEmpty() && errorString.isEmpty())
        errorString = makeString("it is missing required keys: "_s, formatList(remainingRequiredKeys));

    if (!errorString.isEmpty())
        outExceptionString = toErrorString(nullString(), sourceKey, errorString);

    return errorString.isEmpty();
}

static bool validateArray(const String& sourceKey, RefPtr<JSON::Value> value, Vector<JSON::Value::Type> expectedArrayType, String& outExceptionString)
{
    ASSERT(expectedArrayType.size() == 1);

    if (!value || !value->asArray()) {
        outExceptionString = constructExpectedMessage(sourceKey, makeString("an array of "_s, classToClassString(expectedArrayType.first())), valueToTypeString(value));
        return false;
    }

    RefPtr array = value->asArray();
    for (auto& element : *array) {
        String errorString;
        if (!validate(emptyString(), element.get(), expectedArrayType.first(), errorString)) {
            outExceptionString = constructExpectedMessage(sourceKey, makeString("an array of "_s, classToClassString(expectedArrayType.first())), valueToTypeString(element.get()), true);
            return false;
        }
    }

    return true;
}

static bool validateSet(const String& sourceKey, RefPtr<JSON::Value> value, Vector<JSON::Value::Type> expectedValueType, Vector<JSON::Value::Type> expectedArrayTypes, String& outExceptionString)
{
    if (expectedValueType.contains(value->type()) && (value->type() != JSON::Value::Type::Array))
        return true;

    StringBuilder expectedValuesString;

    auto addExpectedValueString = [&](JSON::Value::Type expectedType, std::optional<JSON::Value::Type> expectedSubtype) {
        if (expectedValuesString.length())
            expectedValuesString.append(" or "_s);

        expectedValuesString.append(classToClassString(expectedType));

        if (!expectedSubtype)
            return;

        expectedValuesString.append(" of "_s);
        expectedValuesString.append(classToClassString(expectedSubtype.value(), true));
    };

    bool arrayIsValid = false;
    String exception;
    for (auto type : expectedValueType) {
        if (type == JSON::Value::Type::Array) {
            arrayIsValid = true;
            addExpectedValueString(JSON::Value::Type::Array, expectedArrayTypes.first());
            if (validateArray(sourceKey, value, expectedArrayTypes, exception))
                return true;
            continue;
        }

        addExpectedValueString(type, { });

        if (validate(sourceKey, value, type, exception))
            return true;
    }

    auto foundString = arrayIsValid && value->asArray() ? "an array of other values"_s : valueToTypeString(value);
    outExceptionString = constructExpectedMessage(sourceKey, expectedValuesString.toString(), foundString);

    return false;
}

bool validateObject(RefPtr<JSON::Value> value, const String& sourceKey, Vector<JSON::Value::Type> expectedValueType, Vector<JSON::Value::Type> expectedArrayType, String& outExceptionString)
{
    ASSERT(!expectedValueType.isEmpty());

    String errorString;
    validateSet(nullString(), value, expectedValueType, expectedArrayType, errorString);

    if (!errorString.isEmpty())
        outExceptionString = toErrorString(nullString(), sourceKey, errorString);

    return errorString.isEmpty();
}

void callAfterRandomDelay(Function<void()>&& callback)
{
    // Random delay between 100 and 500 milliseconds.
    auto delay = Seconds::fromMilliseconds(100) + Seconds::fromMilliseconds((weakRandomNumber<uint32_t>() / static_cast<double>(UINT32_MAX)) * 400);
    RunLoop::mainSingleton().dispatchAfter(delay, [callback = WTF::move(callback)]() {
        callback();
    });
}

} // namespace WebKit

#endif // ENABLE(WK_WEB_EXTENSIONS)
