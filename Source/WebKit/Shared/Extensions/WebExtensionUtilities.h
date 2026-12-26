/*
 * Copyright (C) 2022 Apple Inc. All rights reserved.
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

#include "Protected.h"
#include "WebExtensionError.h"
#include "WebKitSharedExportMacros.h"
#if PLATFORM(COCOA)
#include <JavaScriptCore/JavaScriptCore.h>
#else
#include <JavaScriptCore/JavaScript.h>
#endif
#include <JavaScriptCore/JSStringRefCPP.h>
#include <wtf/Borrow.h>
#include <wtf/Function.h>
#include <wtf/JSONValues.h>
#include <wtf/Markable.h>
#include <wtf/UUID.h>
#include <wtf/Vector.h>

#ifdef __OBJC__
#import <wtf/RetainPtr.h>
#import <wtf/cocoa/VectorCocoa.h>
#endif

namespace WebKit {

WEBKIT_SHARED_EXPORT Ref<JSON::Array> filterObjects(const JSON::Array&, NOESCAPE const WTF::Function<bool(const JSON::Value&)>&);

WEBKIT_SHARED_EXPORT Vector<String> makeStringVector(const JSON::Array&);

WEBKIT_SHARED_EXPORT Vector<double> availableScreenScales();
double largestDisplayScale();

RefPtr<JSON::Object> jsonWithLowercaseKeys(RefPtr<JSON::Object>);
WEBKIT_SHARED_EXPORT RefPtr<JSON::Object> mergeJSON(RefPtr<JSON::Object>, RefPtr<JSON::Object>);

/// Returns a concatenated error string that combines the provided information into a single, descriptive message.
WEBKIT_SHARED_EXPORT String toErrorString(const String& callingAPIName, const String& sourceKey, const String& underlyingErrorString);

/// Parses the "serialization" option of a messaging call. An empty value keeps the default.
WEBKIT_SHARED_EXPORT bool parseMessageSerializationOption(const String& value, const String& sourceKey, bool& usesStructuredClone, String& outExceptionString);

/// Returns "'a'", "'a' and 'b'" or "'a', 'b' and 'c'" for a list of keys.
String formatList(const Vector<String>&);

/// Returns a message like "'key' is expected to be a number, but a string was provided".
String constructExpectedMessage(const String& key, const String& expected, const String& found, bool inArray = false);

/// Returns an error for Expected results in CompletionHandler.
inline std::unexpected<WebExtensionError> toWebExtensionError(const String& callingAPIName, const String& sourceKey, const String& underlyingErrorString)
{
    return makeUnexpected(toErrorString(callingAPIName, sourceKey, underlyingErrorString));
}

/// Returns an error object that combines the provided information into a single, descriptive message.
WEBKIT_SHARED_EXPORT JSObjectRef toJSError(JSContextRef, const String& callingAPIName, const String& sourceKey, const String& underlyingErrorString);

enum class NullOrEmptyString : bool {
    NullStringAsNull,
    NullStringAsEmptyString
};

inline RefPtr<OpaqueJSString> toJSString(const String& string)
{
    return createJSString(string.impl());
}

WEBKIT_SHARED_EXPORT String toString(JSStringRef);

WEBKIT_SHARED_EXPORT JSValueRef toJSValueRef(JSContextRef, const String&, NullOrEmptyString = NullOrEmptyString::NullStringAsEmptyString);

JSObjectRef toJSError(JSContextRef, const String&);

WEBKIT_SHARED_EXPORT String serializeJSObject(JSContextRef, JSValueRef, JSValueRef* exception);
WEBKIT_SHARED_EXPORT String toJSONString(JSContextRef, JSValueRef);

WEBKIT_SHARED_EXPORT bool isFunction(JSContextRef, JSValueRef);
WEBKIT_SHARED_EXPORT bool isDictionary(JSContextRef, JSValueRef);
WEBKIT_SHARED_EXPORT bool isRegularExpression(JSContextRef, JSValueRef);
WEBKIT_SHARED_EXPORT bool isThenable(JSContextRef, JSValueRef);

/// Serializes large data to JSON chunks to avoid StringBuilder overflow.
WEBKIT_SHARED_EXPORT void serializeToMultipleJSONStrings(Ref<JSON::Object>, NOESCAPE const Function<void(String&&)>&);

/// Returns the maximum number of bytes that can be set or retrieved in a single storage call. Returns a lower limit for tests to avoid a timeout.
WEBKIT_SHARED_EXPORT size_t storageMaximumBytesPerCall(bool inTestingMode);

enum class UseNullValue : bool { No, Yes };

template<typename T>
JSValueRef toWebAPI(JSContextRef context, const std::optional<T>& result, UseNullValue useNull = UseNullValue::Yes)
{
    if (!result)
        return useNull == UseNullValue::Yes ? JSValueMakeNull(context) : JSValueMakeUndefined(context);
    return toWebAPI(context, result.value());
}

template <typename T>
JSObjectRef toWebAPI(JSContextRef context, const Vector<T>& data)
{
    if (data.isEmpty())
        return JSObjectMakeArray(context, 0, nullptr, nullptr);

    auto globalContext = JSContextGetGlobalContext(context);
    Vector<Protected<JSValueRef>> convertedData;
    for (auto& value : borrow(data))
        convertedData.append(Protected(globalContext, toWebAPI(context, value)));

    auto rawData = convertedData.map([](const Protected<JSValueRef>& ptr) {
        return ptr.get();
    });

    JSObjectRef array = JSObjectMakeArray(context, rawData.size(), borrow(rawData)->span().data(), nullptr);
    return array;
}

WEBKIT_SHARED_EXPORT bool validateObject(RefPtr<JSON::Value> dictionary, const String& sourceKey, Vector<JSON::Value::Type> validationType, Vector<JSON::Value::Type> arrayValidationType, String& outExceptionString);

WEBKIT_SHARED_EXPORT bool validateDictionary(RefPtr<JSON::Value> dictionary, const String& sourceKey, const Vector<String>& requiredKeys, HashMap<String, JSON::Value::Type> keyTypes, String& outExceptionString);

/// Returns a rejected Promise object that combines the provided information into a single, descriptive error message.
WEBKIT_SHARED_EXPORT JSObjectRef toJSRejectedPromise(JSContextRef, const String& callingAPIName, const String& sourceKey, const String& underlyingErrorString);

WEBKIT_SHARED_EXPORT void callAfterRandomDelay(Function<void()>&&);

WEBKIT_SHARED_EXPORT size_t storageMaximumBytesPerCall(bool inTestingMode);

/// Returns the storage size of a string.
size_t storageSizeOf(const String&);

/// Returns the storage size of all of the key value pairs in a dictionary.
WEBKIT_SHARED_EXPORT size_t storageSizeOf(RefPtr<JSON::Object>);

/// Returns true if the size of any item in the dictionary exceeds the given quota.
WEBKIT_SHARED_EXPORT bool anyItemsExceedQuota(RefPtr<JSON::Object>, size_t quota, String& outKeyWithError);

#ifdef __OBJC__

WEBKIT_SHARED_EXPORT JSContext *toJSContext(JSContextRef);
WEBKIT_SHARED_EXPORT JSValue *toJSValue(JSContextRef, JSValueRef);

/// Verifies that a dictionary:
///  - Contains a required set of string keys, as listed in `requiredKeys`, all other types specified in `keyTypes` are optional keys.
///  - Has values that are the appropriate type for each key, as specified by `keyTypes`. The keys in this dictionary
///    correspond to keys in the original dictionary being validated, and the values in `keyTypes` may be:
///     - A `Class`, that the value in the original dictionary must be a kind of.
///     - An `NSArray` containing one class, specifying that the value in the original dictionary must be an array with elements that are a kind of the specified class.
///     - An `NSOrderedSet` containing one or more classes or arrays, specifying the value in the dictionary should be of any classes in the set or their subclasses.
///  - The `callingAPIName` and `sourceKey` parameters are used to reference the object within a larger context. When an error occurs, this key helps identify the source of the problem in the `outExceptionString`.
/// If the dictionary is valid, returns `YES`. Otherwise returns `NO` and sets `outExceptionString` to a message describing what validation failed.
WEBKIT_SHARED_EXPORT bool validateDictionary(NSDictionary<NSString *, id> *, NSString *sourceKey, NSArray<NSString *> *requiredKeys, NSDictionary<NSString *, id> *keyTypes, NSString **outExceptionString);

/// Verifies a single object against a certain type criteria:
///  - Checks that the object matches the type defined in `valueTypes`. The `valueTypes` can be:
///     - A `Class`, indicating the object should be of this class or its subclass.
///     - An `NSArray` containing one class, meaning the object must be an array with elements that are a kind of the specified class.
///     - An `NSOrderedSet` containing one or more classes or arrays, specifying that the object should be of any class in the set or their subclasses.
///  - The `callingAPIName` and `sourceKey` parameters are used to reference the object within a larger context. When an error occurs, this key helps identify the source of the problem in the `outExceptionString`.
/// If the object is valid, returns `YES`. Otherwise returns `NO` and sets `outExceptionString` to a message describing what validation failed.
WEBKIT_SHARED_EXPORT bool validateObject(NSObject *, NSString *sourceKey, id valueTypes, NSString **outExceptionString);

WEBKIT_SHARED_EXPORT NSString *toWebAPI(NSLocale *);

template<typename T>
id toWebAPI(const std::optional<T>& result, UseNullValue useNull = UseNullValue::Yes)
{
    if (!result)
        return useNull == UseNullValue::Yes ? NSNull.null : nil;
    return toWebAPI(result.value());
}

inline NSDictionary *toWebAPI(const JSON::Object& object)
{
    auto jsonString = object.toJSONString();
    RetainPtr jsonData = [jsonString.createNSString() dataUsingEncoding:NSUTF8StringEncoding];
    NSDictionary *dictionary = [NSJSONSerialization JSONObjectWithData:jsonData.get() options:0 error:nil];
    return dictionary;
}

template<typename T>
NSArray *toWebAPI(const Vector<T>& items)
{
    return createNSArray(items, [](const T& item) {
        return toWebAPI(item);
    }).get();
}

inline NSNumber *toWebAPI(size_t index)
{
    return index != notFound ? @(index) : @(std::numeric_limits<double>::quiet_NaN());
}

#endif // __OBJC__

} // namespace WebKit

#endif // ENABLE(WK_WEB_EXTENSIONS)
