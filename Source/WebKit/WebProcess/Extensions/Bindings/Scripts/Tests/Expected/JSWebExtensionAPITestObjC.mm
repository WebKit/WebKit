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

#if !__has_feature(objc_arc)
#error This file requires ARC. Add the "-fobjc-arc" compiler flag for this file.
#endif

#include "config.h"

#if ENABLE(WK_WEB_EXTENSIONS)

#include "JSWebExtensionAPIAction.h"
#include "JSWebExtensionAPIEvent.h"
#include "JSWebExtensionAPITestObjC.h"
#include "Logging.h"
#include "WebExtensionAPIAction.h"
#include "WebExtensionAPIEvent.h"
#include "WebExtensionAPITestObjC.h"
#include "WebExtensionUtilities.h"
#include "WebFrame.h"
#include "WebPage.h"
#include <wtf/GetPtr.h>

namespace WebKit {

WebExtensionAPITestObjC* toWebExtensionAPITestObjC(JSContextRef context, JSValueRef value)
{
    if (!context || !value || !JSWebExtensionAPITestObjC::testObjCClassSingleton() || !JSValueIsObjectOfClass(context, value, JSWebExtensionAPITestObjC::testObjCClassSingleton()))
        return nullptr;
    return downcast<WebExtensionAPITestObjC>(JSWebExtensionWrapper::unwrap(context, value));
}

JSClassRef JSWebExtensionAPITestObjC::testObjCClassSingleton()
{
    SUPPRESS_UNCOUNTED_LOCAL static JSClassRef jsClass;
    if (!jsClass) {
        JSClassDefinition definition = kJSClassDefinitionEmpty;
        definition.className = "TestObjC";
        definition.parentClass = nullptr;
        definition.staticValues = staticValues();
        definition.staticFunctions = staticFunctions();
        definition.initialize = initialize;
        definition.finalize = finalize;
        definition.getPropertyNames = getPropertyNames;
        definition.hasProperty = hasProperty;
        definition.getProperty = getProperty;
        jsClass = JSClassCreate(&definition);
    }

    return jsClass;
}

JSClassRef JSWebExtensionAPITestObjC::testObjCGlobalObjectClassSingleton()
{
    SUPPRESS_UNCOUNTED_LOCAL static JSClassRef jsClass;
    if (!jsClass) {
        JSClassDefinition definition = kJSClassDefinitionEmpty;
        definition.className = "TestObjC";
        definition.staticValues = staticConstants();
        definition.hasInstance = hasInstance;
        jsClass = JSClassCreate(&definition);
    }

    return jsClass;
}

const JSStaticFunction* JSWebExtensionAPITestObjC::staticFunctions()
{
    static const JSStaticFunction functions[] = {
        { "setDictionary", setDictionary, kJSPropertyAttributeNone },
        { "getNullableDictionary", getNullableDictionary, kJSPropertyAttributeNone },
        { "enable", enable, kJSPropertyAttributeNone },
        { "registerScripts", registerScripts, kJSPropertyAttributeNone },
        { "create", create, kJSPropertyAttributeNone },
        { "get", get, kJSPropertyAttributeNone },
        { "getManifest", getManifest, kJSPropertyAttributeNone },
        { "postMessage", postMessage, kJSPropertyAttributeNone },
        { "getMessage", getMessage, kJSPropertyAttributeNone },
        { "runTests", runTests, kJSPropertyAttributeNone },
        { "openPopup", openPopup, kJSPropertyAttributeNone },
        { "createMenu", createMenu, kJSPropertyAttributeNone },
        #if ENABLE(WK_WEB_EXTENSIONS_NOTIFICATIONS)
        { "notify", notify, kJSPropertyAttributeNone },
        #endif
        { "addListener", addListener, kJSPropertyAttributeNone },
        { "removeListener", removeListener, kJSPropertyAttributeNone },
        { "hasListener", hasListener, kJSPropertyAttributeNone },
        { nullptr, nullptr, kJSPropertyAttributeNone },
    };

    return functions;
}

const JSStaticValue* JSWebExtensionAPITestObjC::staticValues()
{
    static const JSStaticValue values[] = {
        { "onChanged", onChanged, nullptr, kJSPropertyAttributeNone },
        { "tabId", tabId, nullptr, kJSPropertyAttributeNone },
        { "ROOT_NODE_ID", rootNodeIdentifier, nullptr, kJSPropertyAttributeNone },
        { nullptr, nullptr, nullptr, kJSPropertyAttributeNone },
    };

    return values;
}

const JSStaticValue* JSWebExtensionAPITestObjC::staticConstants()
{
    return nullptr;
}

bool JSWebExtensionAPITestObjC::hasInstance(JSContextRef ctx, JSObjectRef constructor, JSValueRef possibleInstance, JSValueRef* exception)
{
    return JSValueIsObjectOfClass(ctx, possibleInstance, testObjCClassSingleton());
}

void JSWebExtensionAPITestObjC::getPropertyNames(JSContextRef context, JSObjectRef thisObject, JSPropertyNameAccumulatorRef propertyNames)
{
    RefPtr impl = toWebExtensionAPITestObjC(context, thisObject);
    if (!impl) [[unlikely]]
        return;

    RefPtr page = toWebPage(context);
    bool isForMainWorld = impl->isForMainWorld();

    if (impl->isPropertyAllowed("getURL"_s, page.get()))
        SUPPRESS_UNCOUNTED_ARG JSPropertyNameAccumulatorAddName(propertyNames, toJSString("getURL"_si).get());

    if (isForMainWorld)
        SUPPRESS_UNCOUNTED_ARG JSPropertyNameAccumulatorAddName(propertyNames, toJSString("getBackgroundPage"_si).get());

#if PLATFORM(COCOA)
    if (isForMainWorld && impl->isPropertyAllowed("action"_s, page.get()))
        SUPPRESS_UNCOUNTED_ARG JSPropertyNameAccumulatorAddName(propertyNames, toJSString("action"_si).get());
#endif // PLATFORM(COCOA)

}

bool JSWebExtensionAPITestObjC::hasProperty(JSContextRef context, JSObjectRef thisObject, JSStringRef propertyName)
{
    RefPtr impl = toWebExtensionAPITestObjC(context, thisObject);
    if (!impl) [[unlikely]]
        return false;

    RefPtr page = toWebPage(context);
    bool isForMainWorld = impl->isForMainWorld();

    if (JSStringIsEqualToUTF8CString(propertyName, "getURL"))
        return impl->isPropertyAllowed("getURL"_s, page.get());

    if (JSStringIsEqualToUTF8CString(propertyName, "getBackgroundPage"))
        return isForMainWorld;

#if PLATFORM(COCOA)
    if (JSStringIsEqualToUTF8CString(propertyName, "action"))
        return isForMainWorld && impl->isPropertyAllowed("action"_s, page.get());
#endif // PLATFORM(COCOA)

    return false;
}

JSValueRef JSWebExtensionAPITestObjC::getProperty(JSContextRef context, JSObjectRef thisObject, JSStringRef propertyName, JSValueRef* exception)
{
    RefPtr impl = toWebExtensionAPITestObjC(context, thisObject);
    if (!impl) [[unlikely]]
        return JSValueMakeUndefined(context);

    RefPtr page = toWebPage(context);
    bool isForMainWorld = impl->isForMainWorld();

#if PLATFORM(COCOA)
    if (isForMainWorld && JSStringIsEqualToUTF8CString(propertyName, "action") && impl->isPropertyAllowed("action"_s, page.get()))
        return action(context, thisObject, propertyName, exception);
#endif // PLATFORM(COCOA)

    if (JSStringIsEqualToUTF8CString(propertyName, "getURL") && impl->isPropertyAllowed("getURL"_s, page.get()))
        return JSObjectMakeFunctionWithCallback(context, propertyName, getURL);

    if (isForMainWorld && JSStringIsEqualToUTF8CString(propertyName, "getBackgroundPage"))
        return JSObjectMakeFunctionWithCallback(context, propertyName, getBackgroundPage);

    return JSValueMakeUndefined(context);
}

// Functions

JSValueRef JSWebExtensionAPITestObjC::setDictionary(JSContextRef context, JSObjectRef, JSObjectRef thisObject, size_t argumentCount, const JSValueRef unsafeArguments[], JSValueRef* exception)
{
    RefPtr impl = toWebExtensionAPITestObjC(context, thisObject);
    if (!impl || !impl->isForMainWorld()) [[unlikely]]
        return JSValueMakeUndefined(context);

    RELEASE_LOG_DEBUG(Extensions, "Called function testObjC.setDictionary() (%" PUBLIC_LOG "lu %" PUBLIC_LOG_STRING ") in %" PUBLIC_LOG_STRING " world", argumentCount, argumentCount == 1 ? "argument" : "arguments", makeUTF8CString(toDebugString(impl->contentWorldType())));

    auto arguments = unsafeMakeSpan(unsafeArguments, argumentCount);

    constexpr size_t requiredArgumentCount = 1;
    if (argumentCount < requiredArgumentCount) [[unlikely]] {
        *exception = toJSError(context, "testObjC.setDictionary()"_si, nullptr, "a required argument is missing"_si);
        return JSValueMakeUndefined(context);
    }

    NSDictionary *options;
    RefPtr<WebExtensionCallbackHandler> callback;

    if (argumentCount == 2) {
        if (!(isDictionary(context, arguments[0]))) [[unlikely]] {
            *exception = toJSError(context, "testObjC.setDictionary()"_si, "options"_si, "an object is expected"_si);
            return JSValueMakeUndefined(context);
        }

        if (!((JSValueIsObject(context, arguments[1]) && JSObjectIsFunction(context, JSValueToObject(context, arguments[1], nullptr))) || JSValueIsNull(context, arguments[1]) || JSValueIsUndefined(context, arguments[1]))) [[unlikely]] {
            *exception = toJSError(context, "testObjC.setDictionary()"_si, "callback"_si, "a function is expected"_si);
            return JSValueMakeUndefined(context);
        }

        options = toNSDictionary(context, arguments[0], NullValuePolicy::NotAllowed);
        callback = toJSCallbackHandler(context, arguments[1], protect(impl->runtime()));
    } else if (argumentCount == 1) {
        if (!(isDictionary(context, arguments[0]))) [[unlikely]] {
            *exception = toJSError(context, "testObjC.setDictionary()"_si, "options"_si, "an object is expected"_si);
            return JSValueMakeUndefined(context);
        }

        options = toNSDictionary(context, arguments[0], NullValuePolicy::NotAllowed);
    }

    if (!options) [[unlikely]] {
        *exception = toJSError(context, "testObjC.setDictionary()"_si, "options"_si, "an object is expected"_si);
        return JSValueMakeUndefined(context);
    }

    JSObjectRef promiseResult = nullptr;
    if (!callback) {
        JSObjectRef resolveFunction, rejectFunction = nullptr;
        promiseResult = JSObjectMakeDeferredPromise(context, &resolveFunction, &rejectFunction, nullptr);
        callback = toJSPromiseCallbackHandler(context, resolveFunction, rejectFunction);
    }

    NSString *exceptionString;
    impl->setDictionary(options, callback.releaseNonNull(), &exceptionString);

    if (exceptionString) [[unlikely]] {
        *exception = toJSError(context, "testObjC.setDictionary()"_si, nullptr, StringImpl::create(exceptionString).get());
        return JSValueMakeUndefined(context);
    }

    return promiseResult ?: JSValueMakeUndefined(context);
}

JSValueRef JSWebExtensionAPITestObjC::getNullableDictionary(JSContextRef context, JSObjectRef, JSObjectRef thisObject, size_t argumentCount, const JSValueRef unsafeArguments[], JSValueRef* exception)
{
    RefPtr impl = toWebExtensionAPITestObjC(context, thisObject);
    if (!impl || !impl->isForMainWorld()) [[unlikely]]
        return JSValueMakeUndefined(context);

    RELEASE_LOG_DEBUG(Extensions, "Called function testObjC.getNullableDictionary() (%" PUBLIC_LOG "lu %" PUBLIC_LOG_STRING ") in %" PUBLIC_LOG_STRING " world", argumentCount, argumentCount == 1 ? "argument" : "arguments", makeUTF8CString(toDebugString(impl->contentWorldType())));

    auto arguments = unsafeMakeSpan(unsafeArguments, argumentCount);

    NSDictionary *details;
    RefPtr<WebExtensionCallbackHandler> callback;

    if (argumentCount == 2) {
        if (!(isDictionary(context, arguments[0]) || JSValueIsNull(context, arguments[0]) || JSValueIsUndefined(context, arguments[0]))) [[unlikely]] {
            *exception = toJSError(context, "testObjC.getNullableDictionary()"_si, "details"_si, "an object is expected"_si);
            return JSValueMakeUndefined(context);
        }

        if (!((JSValueIsObject(context, arguments[1]) && JSObjectIsFunction(context, JSValueToObject(context, arguments[1], nullptr))) || JSValueIsNull(context, arguments[1]) || JSValueIsUndefined(context, arguments[1]))) [[unlikely]] {
            *exception = toJSError(context, "testObjC.getNullableDictionary()"_si, "callback"_si, "a function is expected"_si);
            return JSValueMakeUndefined(context);
        }

        details = toNSDictionary(context, arguments[0], NullValuePolicy::Allowed);
        callback = toJSCallbackHandler(context, arguments[1], protect(impl->runtime()));
    } else if (argumentCount == 1 && !((JSValueIsObject(context, arguments[0]) && JSObjectIsFunction(context, JSValueToObject(context, arguments[0], nullptr))) || JSValueIsNull(context, arguments[0]) || JSValueIsUndefined(context, arguments[0]))) {
        if (!(isDictionary(context, arguments[0]) || JSValueIsNull(context, arguments[0]) || JSValueIsUndefined(context, arguments[0]))) [[unlikely]] {
            *exception = toJSError(context, "testObjC.getNullableDictionary()"_si, "details"_si, "an object is expected"_si);
            return JSValueMakeUndefined(context);
        }

        details = toNSDictionary(context, arguments[0], NullValuePolicy::Allowed);
    } else if (argumentCount == 1) {
        if (!((JSValueIsObject(context, arguments[0]) && JSObjectIsFunction(context, JSValueToObject(context, arguments[0], nullptr))) || JSValueIsNull(context, arguments[0]) || JSValueIsUndefined(context, arguments[0]))) [[unlikely]] {
            *exception = toJSError(context, "testObjC.getNullableDictionary()"_si, "callback"_si, "a function is expected"_si);
            return JSValueMakeUndefined(context);
        }

        callback = toJSCallbackHandler(context, arguments[0], protect(impl->runtime()));
    }

    JSObjectRef promiseResult = nullptr;
    if (!callback) {
        JSObjectRef resolveFunction, rejectFunction = nullptr;
        promiseResult = JSObjectMakeDeferredPromise(context, &resolveFunction, &rejectFunction, nullptr);
        callback = toJSPromiseCallbackHandler(context, resolveFunction, rejectFunction);
    }

    RefPtr<StringImpl> exceptionString;
    impl->getNullableDictionary(details, callback.releaseNonNull(), exceptionString);

    if (!isEmpty(exceptionString)) [[unlikely]] {
        *exception = toJSError(context, "testObjC.getNullableDictionary()"_si, nullptr, exceptionString);
        return JSValueMakeUndefined(context);
    }

    return promiseResult ?: JSValueMakeUndefined(context);
}

JSValueRef JSWebExtensionAPITestObjC::enable(JSContextRef context, JSObjectRef, JSObjectRef thisObject, size_t argumentCount, const JSValueRef unsafeArguments[], JSValueRef* exception)
{
    RefPtr impl = toWebExtensionAPITestObjC(context, thisObject);
    if (!impl || !impl->isForMainWorld()) [[unlikely]]
        return JSValueMakeUndefined(context);

    RELEASE_LOG_DEBUG(Extensions, "Called function testObjC.enable() (%" PUBLIC_LOG "lu %" PUBLIC_LOG_STRING ") in %" PUBLIC_LOG_STRING " world", argumentCount, argumentCount == 1 ? "argument" : "arguments", makeUTF8CString(toDebugString(impl->contentWorldType())));

    auto arguments = unsafeMakeSpan(unsafeArguments, argumentCount);

    NSObject *details;
    RefPtr<WebExtensionCallbackHandler> callback;

    if (argumentCount == 2) {
        if (!((JSValueIsObject(context, arguments[1]) && JSObjectIsFunction(context, JSValueToObject(context, arguments[1], nullptr))) || JSValueIsNull(context, arguments[1]) || JSValueIsUndefined(context, arguments[1]))) [[unlikely]] {
            *exception = toJSError(context, "testObjC.enable()"_si, "callback"_si, "a function is expected"_si);
            return JSValueMakeUndefined(context);
        }

        details = toNSObject(context, arguments[0], Nil, NullValuePolicy::Allowed);
        callback = toJSCallbackHandler(context, arguments[1], protect(impl->runtime()));
    } else if (argumentCount == 1 && !((JSValueIsObject(context, arguments[0]) && JSObjectIsFunction(context, JSValueToObject(context, arguments[0], nullptr))) || JSValueIsNull(context, arguments[0]) || JSValueIsUndefined(context, arguments[0]))) {
        details = toNSObject(context, arguments[0], Nil, NullValuePolicy::Allowed);
    } else if (argumentCount == 1) {
        if (!((JSValueIsObject(context, arguments[0]) && JSObjectIsFunction(context, JSValueToObject(context, arguments[0], nullptr))) || JSValueIsNull(context, arguments[0]) || JSValueIsUndefined(context, arguments[0]))) [[unlikely]] {
            *exception = toJSError(context, "testObjC.enable()"_si, "callback"_si, "a function is expected"_si);
            return JSValueMakeUndefined(context);
        }

        callback = toJSCallbackHandler(context, arguments[0], protect(impl->runtime()));
    }

    JSObjectRef promiseResult = nullptr;
    if (!callback) {
        JSObjectRef resolveFunction, rejectFunction = nullptr;
        promiseResult = JSObjectMakeDeferredPromise(context, &resolveFunction, &rejectFunction, nullptr);
        callback = toJSPromiseCallbackHandler(context, resolveFunction, rejectFunction);
    }

    NSString *exceptionString;
    impl->enable(details, callback.releaseNonNull(), &exceptionString);

    if (exceptionString) [[unlikely]] {
        *exception = toJSError(context, "testObjC.enable()"_si, nullptr, StringImpl::create(exceptionString).get());
        return JSValueMakeUndefined(context);
    }

    return promiseResult ?: JSValueMakeUndefined(context);
}

JSValueRef JSWebExtensionAPITestObjC::registerScripts(JSContextRef context, JSObjectRef, JSObjectRef thisObject, size_t argumentCount, const JSValueRef unsafeArguments[], JSValueRef* exception)
{
    RefPtr impl = toWebExtensionAPITestObjC(context, thisObject);
    if (!impl || !impl->isForMainWorld()) [[unlikely]]
        return JSValueMakeUndefined(context);

    RELEASE_LOG_DEBUG(Extensions, "Called function testObjC.registerScripts() (%" PUBLIC_LOG "lu %" PUBLIC_LOG_STRING ") in %" PUBLIC_LOG_STRING " world", argumentCount, argumentCount == 1 ? "argument" : "arguments", makeUTF8CString(toDebugString(impl->contentWorldType())));

    auto arguments = unsafeMakeSpan(unsafeArguments, argumentCount);

    constexpr size_t requiredArgumentCount = 1;
    if (argumentCount < requiredArgumentCount) [[unlikely]] {
        *exception = toJSError(context, "testObjC.registerScripts()"_si, nullptr, "a required argument is missing"_si);
        return JSValueMakeUndefined(context);
    }

    NSArray *scripts;
    RefPtr<WebExtensionCallbackHandler> callback;

    if (argumentCount == 2) {
        if (!(JSValueIsArray(context, arguments[0]))) [[unlikely]] {
            *exception = toJSError(context, "testObjC.registerScripts()"_si, "scripts"_si, "an array is expected"_si);
            return JSValueMakeUndefined(context);
        }

        if (!((JSValueIsObject(context, arguments[1]) && JSObjectIsFunction(context, JSValueToObject(context, arguments[1], nullptr))) || JSValueIsNull(context, arguments[1]) || JSValueIsUndefined(context, arguments[1]))) [[unlikely]] {
            *exception = toJSError(context, "testObjC.registerScripts()"_si, "callback"_si, "a function is expected"_si);
            return JSValueMakeUndefined(context);
        }

        scripts = toNSArray(context, arguments[0], NSDictionary.class);
        callback = toJSCallbackHandler(context, arguments[1], protect(impl->runtime()));
    } else if (argumentCount == 1) {
        if (!(JSValueIsArray(context, arguments[0]))) [[unlikely]] {
            *exception = toJSError(context, "testObjC.registerScripts()"_si, "scripts"_si, "an array is expected"_si);
            return JSValueMakeUndefined(context);
        }

        scripts = toNSArray(context, arguments[0], NSDictionary.class);
    }

    if (!scripts) [[unlikely]] {
        *exception = toJSError(context, "testObjC.registerScripts()"_si, "scripts"_si, "an array is expected"_si);
        return JSValueMakeUndefined(context);
    }

    JSObjectRef promiseResult = nullptr;
    if (!callback) {
        JSObjectRef resolveFunction, rejectFunction = nullptr;
        promiseResult = JSObjectMakeDeferredPromise(context, &resolveFunction, &rejectFunction, nullptr);
        callback = toJSPromiseCallbackHandler(context, resolveFunction, rejectFunction);
    }

    NSString *exceptionString;
    impl->registerScripts(scripts, callback.releaseNonNull(), &exceptionString);

    if (exceptionString) [[unlikely]] {
        *exception = toJSError(context, "testObjC.registerScripts()"_si, nullptr, StringImpl::create(exceptionString).get());
        return JSValueMakeUndefined(context);
    }

    return promiseResult ?: JSValueMakeUndefined(context);
}

JSValueRef JSWebExtensionAPITestObjC::create(JSContextRef context, JSObjectRef, JSObjectRef thisObject, size_t argumentCount, const JSValueRef unsafeArguments[], JSValueRef* exception)
{
    RefPtr impl = toWebExtensionAPITestObjC(context, thisObject);
    if (!impl || !impl->isForMainWorld()) [[unlikely]]
        return JSValueMakeUndefined(context);

    RELEASE_LOG_DEBUG(Extensions, "Called function testObjC.create() (%" PUBLIC_LOG "lu %" PUBLIC_LOG_STRING ") in %" PUBLIC_LOG_STRING " world", argumentCount, argumentCount == 1 ? "argument" : "arguments", makeUTF8CString(toDebugString(impl->contentWorldType())));

    auto arguments = unsafeMakeSpan(unsafeArguments, argumentCount);

    ssize_t argumentIndex = -1;
    constexpr size_t requiredArgumentCount = 1;
    if (argumentCount < requiredArgumentCount) [[unlikely]] {
        *exception = toJSError(context, "testObjC.create()"_si, nullptr, "a required argument is missing"_si);
        return JSValueMakeUndefined(context);
    }

    RefPtr<StringImpl> name;
    RefPtr<JSON::Value> info;
    RefPtr<WebExtensionCallbackHandler> callback;

    if (argumentCount == 3) {
        if (!(JSValueIsString(context, arguments[0]) || JSValueIsNull(context, arguments[0]) || JSValueIsUndefined(context, arguments[0]))) [[unlikely]] {
            *exception = toJSError(context, "testObjC.create()"_si, "name"_si, "a string is expected"_si);
            return JSValueMakeUndefined(context);
        }

        if (!(isDictionary(context, arguments[1]))) [[unlikely]] {
            *exception = toJSError(context, "testObjC.create()"_si, "info"_si, "an object is expected"_si);
            return JSValueMakeUndefined(context);
        }

        if (!((JSValueIsObject(context, arguments[2]) && JSObjectIsFunction(context, JSValueToObject(context, arguments[2], nullptr))) || JSValueIsNull(context, arguments[2]) || JSValueIsUndefined(context, arguments[2]))) [[unlikely]] {
            *exception = toJSError(context, "testObjC.create()"_si, "callback"_si, "a function is expected"_si);
            return JSValueMakeUndefined(context);
        }

        name = toString(context, arguments[0], NullStringPolicy::NullAndUndefinedAsNullString);
        info = toJSONValue(context, arguments[1], NullValuePolicy::NotAllowed);
        callback = toJSCallbackHandler(context, arguments[2], protect(impl->runtime()));
    } else {
        JSValueRef currentArgument = nullptr;
        size_t allowedOptionalArgumentCount = argumentCount - requiredArgumentCount;
        size_t processedOptionalArgumentCount = 0;
        argumentIndex = argumentCount - 1;

        if (argumentIndex >= 0 && processedOptionalArgumentCount < allowedOptionalArgumentCount && (currentArgument = arguments[argumentIndex])) {
            if ((JSValueIsObject(context, currentArgument) && JSObjectIsFunction(context, JSValueToObject(context, currentArgument, nullptr))) || JSValueIsNull(context, currentArgument) || JSValueIsUndefined(context, currentArgument)) {
                callback = toJSCallbackHandler(context, currentArgument, protect(impl->runtime()));
                ++processedOptionalArgumentCount;
                --argumentIndex;
            }
        }

        if (argumentIndex >= 0 && (currentArgument = arguments[argumentIndex])) {
            if (!(isDictionary(context, currentArgument))) [[unlikely]] {
                *exception = toJSError(context, "testObjC.create()"_si, "info"_si, "an object is expected"_si);
                return JSValueMakeUndefined(context);
            }

            info = toJSONValue(context, currentArgument, NullValuePolicy::NotAllowed);
            --argumentIndex;
        }

        if (argumentIndex >= 0 && processedOptionalArgumentCount < allowedOptionalArgumentCount && (currentArgument = arguments[argumentIndex])) {
            if (JSValueIsString(context, currentArgument) || JSValueIsNull(context, currentArgument) || JSValueIsUndefined(context, currentArgument)) {
                name = toString(context, currentArgument, NullStringPolicy::NullAndUndefinedAsNullString);
                ++processedOptionalArgumentCount;
                --argumentIndex;
            }
        }
    }

    if (!info) [[unlikely]] {
        *exception = toJSError(context, "testObjC.create()"_si, "info"_si, "an object is expected"_si);
        return JSValueMakeUndefined(context);
    }

    if (argumentIndex >= 0) [[unlikely]] {
        *exception = toJSError(context, "testObjC.create()"_si, nullptr, "an unknown argument was provided"_si);
        return JSValueMakeUndefined(context);
    }

    JSObjectRef promiseResult = nullptr;
    if (!callback) {
        JSObjectRef resolveFunction, rejectFunction = nullptr;
        promiseResult = JSObjectMakeDeferredPromise(context, &resolveFunction, &rejectFunction, nullptr);
        callback = toJSPromiseCallbackHandler(context, resolveFunction, rejectFunction);
    }

    RefPtr<StringImpl> exceptionString;
    impl->createItem(createNSString(name).get(), info, callback.releaseNonNull(), exceptionString);

    if (!isEmpty(exceptionString)) [[unlikely]] {
        *exception = toJSError(context, "testObjC.create()"_si, nullptr, exceptionString);
        return JSValueMakeUndefined(context);
    }

    return promiseResult ?: JSValueMakeUndefined(context);
}

JSValueRef JSWebExtensionAPITestObjC::get(JSContextRef context, JSObjectRef, JSObjectRef thisObject, size_t argumentCount, const JSValueRef unsafeArguments[], JSValueRef* exception)
{
    RefPtr impl = toWebExtensionAPITestObjC(context, thisObject);
    if (!impl || !impl->isForMainWorld()) [[unlikely]]
        return JSValueMakeUndefined(context);

    RELEASE_LOG_DEBUG(Extensions, "Called function testObjC.get() (%" PUBLIC_LOG "lu %" PUBLIC_LOG_STRING ") in %" PUBLIC_LOG_STRING " world", argumentCount, argumentCount == 1 ? "argument" : "arguments", makeUTF8CString(toDebugString(impl->contentWorldType())));

    auto arguments = unsafeMakeSpan(unsafeArguments, argumentCount);

    RefPtr<JSON::Value> items;
    RefPtr<WebExtensionCallbackHandler> callback;

    if (argumentCount == 2) {
        if (!((JSValueIsObject(context, arguments[1]) && JSObjectIsFunction(context, JSValueToObject(context, arguments[1], nullptr))) || JSValueIsNull(context, arguments[1]) || JSValueIsUndefined(context, arguments[1]))) [[unlikely]] {
            *exception = toJSError(context, "testObjC.get()"_si, "callback"_si, "a function is expected"_si);
            return JSValueMakeUndefined(context);
        }

        items = fromJSValue(context, arguments[0], NullValuePolicy::Allowed, ValuePolicy::StopAtTopLevel);
        callback = toJSCallbackHandler(context, arguments[1], protect(impl->runtime()));
    } else if (argumentCount == 1 && !((JSValueIsObject(context, arguments[0]) && JSObjectIsFunction(context, JSValueToObject(context, arguments[0], nullptr))) || JSValueIsNull(context, arguments[0]) || JSValueIsUndefined(context, arguments[0]))) {
        items = fromJSValue(context, arguments[0], NullValuePolicy::Allowed, ValuePolicy::StopAtTopLevel);
    } else if (argumentCount == 1) {
        if (!((JSValueIsObject(context, arguments[0]) && JSObjectIsFunction(context, JSValueToObject(context, arguments[0], nullptr))) || JSValueIsNull(context, arguments[0]) || JSValueIsUndefined(context, arguments[0]))) [[unlikely]] {
            *exception = toJSError(context, "testObjC.get()"_si, "callback"_si, "a function is expected"_si);
            return JSValueMakeUndefined(context);
        }

        callback = toJSCallbackHandler(context, arguments[0], protect(impl->runtime()));
    }

    JSObjectRef promiseResult = nullptr;
    if (!callback) {
        JSObjectRef resolveFunction, rejectFunction = nullptr;
        promiseResult = JSObjectMakeDeferredPromise(context, &resolveFunction, &rejectFunction, nullptr);
        callback = toJSPromiseCallbackHandler(context, resolveFunction, rejectFunction);
    }

    RefPtr<StringImpl> exceptionString;
    impl->get(items, callback.releaseNonNull(), exceptionString);

    if (!isEmpty(exceptionString)) [[unlikely]] {
        *exception = toJSError(context, "testObjC.get()"_si, nullptr, exceptionString);
        return JSValueMakeUndefined(context);
    }

    return promiseResult ?: JSValueMakeUndefined(context);
}

JSValueRef JSWebExtensionAPITestObjC::getManifest(JSContextRef context, JSObjectRef, JSObjectRef thisObject, size_t argumentCount, const JSValueRef unsafeArguments[], JSValueRef* exception)
{
    RefPtr impl = toWebExtensionAPITestObjC(context, thisObject);
    if (!impl || !impl->isForMainWorld()) [[unlikely]]
        return JSValueMakeUndefined(context);

    RELEASE_LOG_DEBUG(Extensions, "Called function testObjC.getManifest() (%" PUBLIC_LOG "lu %" PUBLIC_LOG_STRING ") in %" PUBLIC_LOG_STRING " world", argumentCount, argumentCount == 1 ? "argument" : "arguments", makeUTF8CString(toDebugString(impl->contentWorldType())));

    SUPPRESS_UNCOUNTED_ARG return toJSValueRefOrJSNull(context, impl->getManifest());
}

JSValueRef JSWebExtensionAPITestObjC::postMessage(JSContextRef context, JSObjectRef, JSObjectRef thisObject, size_t argumentCount, const JSValueRef unsafeArguments[], JSValueRef* exception)
{
    RefPtr impl = toWebExtensionAPITestObjC(context, thisObject);
    if (!impl || !impl->isForMainWorld()) [[unlikely]]
        return JSValueMakeUndefined(context);

    RELEASE_LOG_DEBUG(Extensions, "Called function testObjC.postMessage() (%" PUBLIC_LOG "lu %" PUBLIC_LOG_STRING ") in %" PUBLIC_LOG_STRING " world", argumentCount, argumentCount == 1 ? "argument" : "arguments", makeUTF8CString(toDebugString(impl->contentWorldType())));

    auto arguments = unsafeMakeSpan(unsafeArguments, argumentCount);

    constexpr size_t requiredArgumentCount = 1;
    if (argumentCount < requiredArgumentCount) [[unlikely]] {
        *exception = toJSError(context, "testObjC.postMessage()"_si, nullptr, "a required argument is missing"_si);
        return JSValueMakeUndefined(context);
    }

    if (!((!JSValueIsNull(context, arguments[0]) && !JSValueIsUndefined(context, arguments[0]) && !JSObjectIsFunction(context, JSValueToObject(context, arguments[0], nullptr))))) [[unlikely]] {
        *exception = toJSError(context, "testObjC.postMessage()"_si, "message"_si, "an object is expected"_si);
        return JSValueMakeUndefined(context);
    }

    std::optional<WebExtensionMessage> message = serializeMessage(context, arguments[0], impl->usesStructuredCloneMessageSerialization(), exception);

    if (*exception) [[unlikely]]
        return JSValueMakeUndefined(context);

    if (!message) [[unlikely]] {
        *exception = toJSError(context, "testObjC.postMessage()"_si, "message"_si, impl->usesStructuredCloneMessageSerialization() ? "a serializable value is expected"_si : "a JSON serializable value is expected"_si);
        return JSValueMakeUndefined(context);
    }

    RefPtr frame = toWebFrame(context);
    if (!frame) [[unlikely]] {
        RELEASE_LOG_ERROR(Extensions, "Frame could not be found for JSContextRef");
        return JSValueMakeUndefined(context);
    }

    NSString *exceptionString;
    impl->postMessage(*frame, *message, &exceptionString);

    if (exceptionString) [[unlikely]] {
        *exception = toJSError(context, "testObjC.postMessage()"_si, nullptr, StringImpl::create(exceptionString).get());
        return JSValueMakeUndefined(context);
    }

    return JSValueMakeUndefined(context);
}

JSValueRef JSWebExtensionAPITestObjC::getMessage(JSContextRef context, JSObjectRef, JSObjectRef thisObject, size_t argumentCount, const JSValueRef unsafeArguments[], JSValueRef* exception)
{
    RefPtr impl = toWebExtensionAPITestObjC(context, thisObject);
    if (!impl || !impl->isForMainWorld()) [[unlikely]]
        return JSValueMakeUndefined(context);

    RELEASE_LOG_DEBUG(Extensions, "Called function testObjC.getMessage() (%" PUBLIC_LOG "lu %" PUBLIC_LOG_STRING ") in %" PUBLIC_LOG_STRING " world", argumentCount, argumentCount == 1 ? "argument" : "arguments", makeUTF8CString(toDebugString(impl->contentWorldType())));

    auto arguments = unsafeMakeSpan(unsafeArguments, argumentCount);

    constexpr size_t requiredArgumentCount = 1;
    if (argumentCount < requiredArgumentCount) [[unlikely]] {
        *exception = toJSError(context, "testObjC.getMessage()"_si, nullptr, "a required argument is missing"_si);
        return JSValueMakeUndefined(context);
    }

    RefPtr<StringImpl> name;
    JSValue *substitutions;

    if (argumentCount == 2) {
        if (!(JSValueIsString(context, arguments[0]))) [[unlikely]] {
            *exception = toJSError(context, "testObjC.getMessage()"_si, "name"_si, "a string is expected"_si);
            return JSValueMakeUndefined(context);
        }

        name = toString(context, arguments[0], NullStringPolicy::NullAndUndefinedAsNullString);
        substitutions = toJSValue(context, arguments[1]);
    } else if (argumentCount == 1) {
        if (!(JSValueIsString(context, arguments[0]))) [[unlikely]] {
            *exception = toJSError(context, "testObjC.getMessage()"_si, "name"_si, "a string is expected"_si);
            return JSValueMakeUndefined(context);
        }

        name = toString(context, arguments[0], NullStringPolicy::NullAndUndefinedAsNullString);
    }

    if (isEmpty(name)) [[unlikely]] {
        *exception = toJSError(context, "testObjC.getMessage()"_si, "name"_si, "it cannot be empty"_si);
        return JSValueMakeUndefined(context);
    }

    SUPPRESS_UNCOUNTED_ARG return toJSValueRef(context, StringImpl::create(impl->getMessage(createNSString(name).get(), substitutions)).get(), NullOrEmptyString::NullStringAsEmptyString);
}

JSValueRef JSWebExtensionAPITestObjC::getURL(JSContextRef context, JSObjectRef, JSObjectRef thisObject, size_t argumentCount, const JSValueRef unsafeArguments[], JSValueRef* exception)
{
    RefPtr impl = toWebExtensionAPITestObjC(context, thisObject);
    if (!impl || !impl->isForMainWorld()) [[unlikely]]
        return JSValueMakeUndefined(context);

    RELEASE_LOG_DEBUG(Extensions, "Called function testObjC.getURL() (%" PUBLIC_LOG "lu %" PUBLIC_LOG_STRING ") in %" PUBLIC_LOG_STRING " world", argumentCount, argumentCount == 1 ? "argument" : "arguments", makeUTF8CString(toDebugString(impl->contentWorldType())));

    auto arguments = unsafeMakeSpan(unsafeArguments, argumentCount);

    constexpr size_t requiredArgumentCount = 1;
    if (argumentCount < requiredArgumentCount) [[unlikely]] {
        *exception = toJSError(context, "testObjC.getURL()"_si, nullptr, "a required argument is missing"_si);
        return JSValueMakeUndefined(context);
    }

    if (!(JSValueIsString(context, arguments[0]))) [[unlikely]] {
        *exception = toJSError(context, "testObjC.getURL()"_si, "resourcePath"_si, "a string is expected"_si);
        return JSValueMakeUndefined(context);
    }

    RefPtr<StringImpl> resourcePath = toString(context, arguments[0], NullStringPolicy::NullAndUndefinedAsNullString);

    NSString *exceptionString;
    JSValueRef result = toJSValueRef(context, impl->getURL(createNSString(resourcePath).get(), &exceptionString), NullOrEmptyString::NullStringAsNull);

    if (exceptionString) [[unlikely]] {
        *exception = toJSError(context, "testObjC.getURL()"_si, nullptr, StringImpl::create(exceptionString).get());
        return JSValueMakeUndefined(context);
    }

    return result;
}

JSValueRef JSWebExtensionAPITestObjC::runTests(JSContextRef context, JSObjectRef, JSObjectRef thisObject, size_t argumentCount, const JSValueRef unsafeArguments[], JSValueRef* exception)
{
    RefPtr impl = toWebExtensionAPITestObjC(context, thisObject);
    if (!impl || !impl->isForMainWorld()) [[unlikely]]
        return JSValueMakeUndefined(context);

    RELEASE_LOG_DEBUG(Extensions, "Called function testObjC.runTests() (%" PUBLIC_LOG "lu %" PUBLIC_LOG_STRING ") in %" PUBLIC_LOG_STRING " world", argumentCount, argumentCount == 1 ? "argument" : "arguments", makeUTF8CString(toDebugString(impl->contentWorldType())));

    auto arguments = unsafeMakeSpan(unsafeArguments, argumentCount);

    constexpr size_t requiredArgumentCount = 1;
    if (argumentCount < requiredArgumentCount) [[unlikely]] {
        *exception = toJSError(context, "testObjC.runTests()"_si, nullptr, "a required argument is missing"_si);
        return JSValueMakeUndefined(context);
    }

    if (!(JSValueIsArray(context, arguments[0]))) [[unlikely]] {
        *exception = toJSError(context, "testObjC.runTests()"_si, "tests"_si, "an array is expected"_si);
        return JSValueMakeUndefined(context);
    }

    NSArray tests = toNSArray(context, arguments[0]);

    SUPPRESS_UNCOUNTED_ARG return toJSValueRefOrJSNull(context, impl->runTests(context, tests));
}

JSValueRef JSWebExtensionAPITestObjC::openPopup(JSContextRef context, JSObjectRef, JSObjectRef thisObject, size_t argumentCount, const JSValueRef unsafeArguments[], JSValueRef* exception)
{
    RefPtr impl = toWebExtensionAPITestObjC(context, thisObject);
    if (!impl || !impl->isForMainWorld()) [[unlikely]]
        return JSValueMakeUndefined(context);

    RELEASE_LOG_DEBUG(Extensions, "Called function testObjC.openPopup() (%" PUBLIC_LOG "lu %" PUBLIC_LOG_STRING ") in %" PUBLIC_LOG_STRING " world", argumentCount, argumentCount == 1 ? "argument" : "arguments", makeUTF8CString(toDebugString(impl->contentWorldType())));

    auto arguments = unsafeMakeSpan(unsafeArguments, argumentCount);

    NSDictionary *options;
    RefPtr<WebExtensionCallbackHandler> callback;

    if (argumentCount == 2) {
        if (!(isDictionary(context, arguments[0]) || JSValueIsNull(context, arguments[0]) || JSValueIsUndefined(context, arguments[0]))) [[unlikely]] {
            *exception = toJSError(context, "testObjC.openPopup()"_si, "options"_si, "an object is expected"_si);
            return JSValueMakeUndefined(context);
        }

        if (!((JSValueIsObject(context, arguments[1]) && JSObjectIsFunction(context, JSValueToObject(context, arguments[1], nullptr))) || JSValueIsNull(context, arguments[1]) || JSValueIsUndefined(context, arguments[1]))) [[unlikely]] {
            *exception = toJSError(context, "testObjC.openPopup()"_si, "callback"_si, "a function is expected"_si);
            return JSValueMakeUndefined(context);
        }

        options = toNSDictionary(context, arguments[0], NullValuePolicy::Allowed);
        callback = toJSCallbackHandler(context, arguments[1], protect(impl->runtime()));
    } else if (argumentCount == 1 && !((JSValueIsObject(context, arguments[0]) && JSObjectIsFunction(context, JSValueToObject(context, arguments[0], nullptr))) || JSValueIsNull(context, arguments[0]) || JSValueIsUndefined(context, arguments[0]))) {
        if (!(isDictionary(context, arguments[0]) || JSValueIsNull(context, arguments[0]) || JSValueIsUndefined(context, arguments[0]))) [[unlikely]] {
            *exception = toJSError(context, "testObjC.openPopup()"_si, "options"_si, "an object is expected"_si);
            return JSValueMakeUndefined(context);
        }

        options = toNSDictionary(context, arguments[0], NullValuePolicy::Allowed);
    } else if (argumentCount == 1) {
        if (!((JSValueIsObject(context, arguments[0]) && JSObjectIsFunction(context, JSValueToObject(context, arguments[0], nullptr))) || JSValueIsNull(context, arguments[0]) || JSValueIsUndefined(context, arguments[0]))) [[unlikely]] {
            *exception = toJSError(context, "testObjC.openPopup()"_si, "callback"_si, "a function is expected"_si);
            return JSValueMakeUndefined(context);
        }

        callback = toJSCallbackHandler(context, arguments[0], protect(impl->runtime()));
    }

    JSObjectRef promiseResult = nullptr;
    if (!callback) {
        JSObjectRef resolveFunction, rejectFunction = nullptr;
        promiseResult = JSObjectMakeDeferredPromise(context, &resolveFunction, &rejectFunction, nullptr);
        callback = toJSPromiseCallbackHandler(context, resolveFunction, rejectFunction);
    }

    RefPtr page = toWebPage(context);
    if (!page) [[unlikely]] {
        RELEASE_LOG_ERROR(Extensions, "Page could not be found for JSContextRef");
        if (promiseResult)
            promiseResult = toJSRejectedPromise(context, "testObjC.openPopup()"_si, nullptr, "an unknown error occurred"_si);
        return promiseResult ?: JSValueMakeUndefined(context);
    }

    NSString *exceptionString;
    impl->openPopup(page->webPageProxyIdentifier(), options, callback.releaseNonNull(), &exceptionString);

    if (exceptionString) [[unlikely]] {
        *exception = toJSError(context, "testObjC.openPopup()"_si, nullptr, StringImpl::create(exceptionString).get());
        return JSValueMakeUndefined(context);
    }

    return promiseResult ?: JSValueMakeUndefined(context);
}

JSValueRef JSWebExtensionAPITestObjC::createMenu(JSContextRef context, JSObjectRef, JSObjectRef thisObject, size_t argumentCount, const JSValueRef unsafeArguments[], JSValueRef* exception)
{
    RefPtr impl = toWebExtensionAPITestObjC(context, thisObject);
    if (!impl || !impl->isForMainWorld()) [[unlikely]]
        return JSValueMakeUndefined(context);

    RELEASE_LOG_DEBUG(Extensions, "Called function testObjC.createMenu() (%" PUBLIC_LOG "lu %" PUBLIC_LOG_STRING ") in %" PUBLIC_LOG_STRING " world", argumentCount, argumentCount == 1 ? "argument" : "arguments", makeUTF8CString(toDebugString(impl->contentWorldType())));

    auto arguments = unsafeMakeSpan(unsafeArguments, argumentCount);

    constexpr size_t requiredArgumentCount = 1;
    if (argumentCount < requiredArgumentCount) [[unlikely]] {
        *exception = toJSError(context, "testObjC.createMenu()"_si, nullptr, "a required argument is missing"_si);
        return JSValueMakeUndefined(context);
    }

    NSDictionary *properties;
    RefPtr<WebExtensionCallbackHandler> callback;

    if (argumentCount == 2) {
        if (!(isDictionary(context, arguments[0]))) [[unlikely]] {
            *exception = toJSError(context, "testObjC.createMenu()"_si, "properties"_si, "an object is expected"_si);
            return JSValueMakeUndefined(context);
        }

        if (!((JSValueIsObject(context, arguments[1]) && JSObjectIsFunction(context, JSValueToObject(context, arguments[1], nullptr))) || JSValueIsNull(context, arguments[1]) || JSValueIsUndefined(context, arguments[1]))) [[unlikely]] {
            *exception = toJSError(context, "testObjC.createMenu()"_si, "callback"_si, "a function is expected"_si);
            return JSValueMakeUndefined(context);
        }

        properties = toNSDictionary(context, arguments[0], NullValuePolicy::Allowed);
        callback = toJSCallbackHandler(context, arguments[1], protect(impl->runtime()));
    } else if (argumentCount == 1) {
        if (!(isDictionary(context, arguments[0]))) [[unlikely]] {
            *exception = toJSError(context, "testObjC.createMenu()"_si, "properties"_si, "an object is expected"_si);
            return JSValueMakeUndefined(context);
        }

        properties = toNSDictionary(context, arguments[0], NullValuePolicy::Allowed);
    }

    if (!properties) [[unlikely]] {
        *exception = toJSError(context, "testObjC.createMenu()"_si, "properties"_si, "an object is expected"_si);
        return JSValueMakeUndefined(context);
    }

    JSObjectRef promiseResult = nullptr;
    if (!callback) {
        JSObjectRef resolveFunction, rejectFunction = nullptr;
        promiseResult = JSObjectMakeDeferredPromise(context, &resolveFunction, &rejectFunction, nullptr);
        callback = toJSPromiseCallbackHandler(context, resolveFunction, rejectFunction);
    }

    RefPtr page = toWebPage(context);
    if (!page) [[unlikely]] {
        RELEASE_LOG_ERROR(Extensions, "Page could not be found for JSContextRef");
        if (promiseResult)
            promiseResult = toJSRejectedPromise(context, "testObjC.createMenu()"_si, nullptr, "an unknown error occurred"_si);
        return promiseResult ?: JSValueMakeUndefined(context);
    }

    RefPtr frame = toWebFrame(context);
    if (!frame) [[unlikely]] {
        RELEASE_LOG_ERROR(Extensions, "Frame could not be found for JSContextRef");
        if (promiseResult)
            promiseResult = toJSRejectedPromise(context, "testObjC.createMenu()"_si, nullptr, "an unknown error occurred"_si);
        return promiseResult ?: JSValueMakeUndefined(context);
    }

    NSString *exceptionString;
    impl->createMenu(*page, *frame, properties, callback.releaseNonNull(), &exceptionString);

    if (exceptionString) [[unlikely]] {
        *exception = toJSError(context, "testObjC.createMenu()"_si, nullptr, StringImpl::create(exceptionString).get());
        return JSValueMakeUndefined(context);
    }

    return promiseResult ?: JSValueMakeUndefined(context);
}

#if ENABLE(WK_WEB_EXTENSIONS_NOTIFICATIONS)
JSValueRef JSWebExtensionAPITestObjC::notify(JSContextRef context, JSObjectRef, JSObjectRef thisObject, size_t argumentCount, const JSValueRef unsafeArguments[], JSValueRef* exception)
{
    RefPtr impl = toWebExtensionAPITestObjC(context, thisObject);
    if (!impl || !impl->isForMainWorld()) [[unlikely]]
        return JSValueMakeUndefined(context);

    RELEASE_LOG_DEBUG(Extensions, "Called function testObjC.notify() (%" PUBLIC_LOG "lu %" PUBLIC_LOG_STRING ") in %" PUBLIC_LOG_STRING " world", argumentCount, argumentCount == 1 ? "argument" : "arguments", makeUTF8CString(toDebugString(impl->contentWorldType())));

    auto arguments = unsafeMakeSpan(unsafeArguments, argumentCount);

    size_t argumentIndex = argumentCount;
    constexpr size_t requiredArgumentCount = 1;
    if (argumentCount < requiredArgumentCount) [[unlikely]] {
        *exception = toJSError(context, "testObjC.notify()"_si, nullptr, "a required argument is missing"_si);
        return JSValueMakeUndefined(context);
    }

    RefPtr<StringImpl> notificationId;
    NSDictionary *options;
    RefPtr<WebExtensionCallbackHandler> callback;

    if (argumentCount == 3) {
        if (!(JSValueIsString(context, arguments[0]) || JSValueIsNull(context, arguments[0]) || JSValueIsUndefined(context, arguments[0]))) [[unlikely]] {
            *exception = toJSError(context, "testObjC.notify()"_si, "notificationId"_si, "a string is expected"_si);
            return JSValueMakeUndefined(context);
        }

        if (!(isDictionary(context, arguments[1]))) [[unlikely]] {
            *exception = toJSError(context, "testObjC.notify()"_si, "options"_si, "an object is expected"_si);
            return JSValueMakeUndefined(context);
        }

        if (!((JSValueIsObject(context, arguments[2]) && JSObjectIsFunction(context, JSValueToObject(context, arguments[2], nullptr))) || JSValueIsNull(context, arguments[2]) || JSValueIsUndefined(context, arguments[2]))) [[unlikely]] {
            *exception = toJSError(context, "testObjC.notify()"_si, "callback"_si, "a function is expected"_si);
            return JSValueMakeUndefined(context);
        }

        notificationId = toString(context, arguments[0], NullStringPolicy::NullAndUndefinedAsNullString);
        options = toNSDictionary(context, arguments[1], NullValuePolicy::NotAllowed);
        callback = toJSCallbackHandler(context, arguments[2], protect(impl->runtime()));
    } else {
        JSValueRef currentArgument = nullptr;
        size_t allowedOptionalArgumentCount = argumentCount - requiredArgumentCount;
        size_t processedOptionalArgumentCount = 0;
        argumentIndex = 0;

        if (allowedOptionalArgumentCount && (currentArgument = arguments[argumentCount - 1]) && ((JSValueIsObject(context, currentArgument) && JSObjectIsFunction(context, JSValueToObject(context, currentArgument, nullptr))) || JSValueIsNull(context, currentArgument) || JSValueIsUndefined(context, currentArgument))) {
            callback = toJSCallbackHandler(context, currentArgument, protect(impl->runtime()));
            --allowedOptionalArgumentCount;
            if (argumentCount)
                --argumentCount;
        }

        if (argumentIndex < argumentCount && processedOptionalArgumentCount < allowedOptionalArgumentCount && (currentArgument = arguments[argumentIndex])) {
            if (JSValueIsString(context, currentArgument) || JSValueIsNull(context, currentArgument) || JSValueIsUndefined(context, currentArgument)) {
                notificationId = toString(context, currentArgument, NullStringPolicy::NullAndUndefinedAsNullString);
                ++processedOptionalArgumentCount;
                ++argumentIndex;
            }
        }

        if (argumentIndex < argumentCount && (currentArgument = arguments[argumentIndex])) {
            if (!(isDictionary(context, currentArgument))) [[unlikely]] {
                *exception = toJSError(context, "testObjC.notify()"_si, "options"_si, "an object is expected"_si);
                return JSValueMakeUndefined(context);
            }

            options = toNSDictionary(context, currentArgument, NullValuePolicy::NotAllowed);
            ++argumentIndex;
        }
    }

    if (!options) [[unlikely]] {
        *exception = toJSError(context, "testObjC.notify()"_si, "options"_si, "an object is expected"_si);
        return JSValueMakeUndefined(context);
    }

    if (argumentIndex < argumentCount) [[unlikely]] {
        *exception = toJSError(context, "testObjC.notify()"_si, nullptr, "an unknown argument was provided"_si);
        return JSValueMakeUndefined(context);
    }

    JSObjectRef promiseResult = nullptr;
    if (!callback) {
        JSObjectRef resolveFunction, rejectFunction = nullptr;
        promiseResult = JSObjectMakeDeferredPromise(context, &resolveFunction, &rejectFunction, nullptr);
        callback = toJSPromiseCallbackHandler(context, resolveFunction, rejectFunction);
    }

    NSString *exceptionString;
    impl->notify(createNSString(notificationId).get(), options, callback.releaseNonNull(), &exceptionString);

    if (exceptionString) [[unlikely]] {
        *exception = toJSError(context, "testObjC.notify()"_si, nullptr, StringImpl::create(exceptionString).get());
        return JSValueMakeUndefined(context);
    }

    return promiseResult ?: JSValueMakeUndefined(context);
}
#endif // ENABLE(WK_WEB_EXTENSIONS_NOTIFICATIONS)

JSValueRef JSWebExtensionAPITestObjC::getBackgroundPage(JSContextRef context, JSObjectRef, JSObjectRef thisObject, size_t argumentCount, const JSValueRef unsafeArguments[], JSValueRef* exception)
{
    RefPtr impl = toWebExtensionAPITestObjC(context, thisObject);
    if (!impl || !impl->isForMainWorld()) [[unlikely]]
        return JSValueMakeUndefined(context);

    RELEASE_LOG_DEBUG(Extensions, "Called function testObjC.getBackgroundPage() (%" PUBLIC_LOG "lu %" PUBLIC_LOG_STRING ") in %" PUBLIC_LOG_STRING " world", argumentCount, argumentCount == 1 ? "argument" : "arguments", makeUTF8CString(toDebugString(impl->contentWorldType())));

    SUPPRESS_UNCOUNTED_ARG return toJSValueRefOrJSNull(context, impl->getBackgroundPage(context));
}

JSValueRef JSWebExtensionAPITestObjC::addListener(JSContextRef context, JSObjectRef, JSObjectRef thisObject, size_t argumentCount, const JSValueRef unsafeArguments[], JSValueRef* exception)
{
    RefPtr impl = toWebExtensionAPITestObjC(context, thisObject);
    if (!impl || !impl->isForMainWorld()) [[unlikely]]
        return JSValueMakeUndefined(context);

    RELEASE_LOG_DEBUG(Extensions, "Called function testObjC.addListener() (%" PUBLIC_LOG "lu %" PUBLIC_LOG_STRING ") in %" PUBLIC_LOG_STRING " world", argumentCount, argumentCount == 1 ? "argument" : "arguments", makeUTF8CString(toDebugString(impl->contentWorldType())));

    auto arguments = unsafeMakeSpan(unsafeArguments, argumentCount);

    constexpr size_t requiredArgumentCount = 1;
    if (argumentCount < requiredArgumentCount) [[unlikely]] {
        *exception = toJSError(context, "testObjC.addListener()"_si, nullptr, "a required argument is missing"_si);
        return JSValueMakeUndefined(context);
    }

    if (!((JSValueIsObject(context, arguments[0]) && JSObjectIsFunction(context, JSValueToObject(context, arguments[0], nullptr))))) [[unlikely]] {
        *exception = toJSError(context, "testObjC.addListener()"_si, "listener"_si, "a function is expected"_si);
        return JSValueMakeUndefined(context);
    }

    RefPtr<WebExtensionCallbackHandler> listener = toJSCallbackHandler(context, arguments[0], protect(impl->runtime()));

    if (!listener) [[unlikely]] {
        *exception = toJSError(context, "testObjC.addListener()"_si, "listener"_si, "a function is expected"_si);
        return JSValueMakeUndefined(context);
    }

    RefPtr frame = toWebFrame(context);
    if (!frame) [[unlikely]] {
        RELEASE_LOG_ERROR(Extensions, "Frame could not be found for JSContextRef");
        return JSValueMakeUndefined(context);
    }

    impl->addListener(frame->frameID(), listener);

    return JSValueMakeUndefined(context);
}

JSValueRef JSWebExtensionAPITestObjC::removeListener(JSContextRef context, JSObjectRef, JSObjectRef thisObject, size_t argumentCount, const JSValueRef unsafeArguments[], JSValueRef* exception)
{
    RefPtr impl = toWebExtensionAPITestObjC(context, thisObject);
    if (!impl || !impl->isForMainWorld()) [[unlikely]]
        return JSValueMakeUndefined(context);

    RELEASE_LOG_DEBUG(Extensions, "Called function testObjC.removeListener() (%" PUBLIC_LOG "lu %" PUBLIC_LOG_STRING ") in %" PUBLIC_LOG_STRING " world", argumentCount, argumentCount == 1 ? "argument" : "arguments", makeUTF8CString(toDebugString(impl->contentWorldType())));

    auto arguments = unsafeMakeSpan(unsafeArguments, argumentCount);

    constexpr size_t requiredArgumentCount = 1;
    if (argumentCount < requiredArgumentCount) [[unlikely]] {
        *exception = toJSError(context, "testObjC.removeListener()"_si, nullptr, "a required argument is missing"_si);
        return JSValueMakeUndefined(context);
    }

    if (!((JSValueIsObject(context, arguments[0]) && JSObjectIsFunction(context, JSValueToObject(context, arguments[0], nullptr))))) [[unlikely]] {
        *exception = toJSError(context, "testObjC.removeListener()"_si, "listener"_si, "a function is expected"_si);
        return JSValueMakeUndefined(context);
    }

    RefPtr<WebExtensionCallbackHandler> listener = toJSCallbackHandler(context, arguments[0], protect(impl->runtime()));

    if (!listener) [[unlikely]] {
        *exception = toJSError(context, "testObjC.removeListener()"_si, "listener"_si, "a function is expected"_si);
        return JSValueMakeUndefined(context);
    }

    RefPtr frame = toWebFrame(context);
    if (!frame) [[unlikely]] {
        RELEASE_LOG_ERROR(Extensions, "Frame could not be found for JSContextRef");
        return JSValueMakeUndefined(context);
    }

    impl->removeListener(frame->frameID(), listener);

    return JSValueMakeUndefined(context);
}

JSValueRef JSWebExtensionAPITestObjC::hasListener(JSContextRef context, JSObjectRef, JSObjectRef thisObject, size_t argumentCount, const JSValueRef unsafeArguments[], JSValueRef* exception)
{
    RefPtr impl = toWebExtensionAPITestObjC(context, thisObject);
    if (!impl || !impl->isForMainWorld()) [[unlikely]]
        return JSValueMakeUndefined(context);

    RELEASE_LOG_DEBUG(Extensions, "Called function testObjC.hasListener() (%" PUBLIC_LOG "lu %" PUBLIC_LOG_STRING ") in %" PUBLIC_LOG_STRING " world", argumentCount, argumentCount == 1 ? "argument" : "arguments", makeUTF8CString(toDebugString(impl->contentWorldType())));

    auto arguments = unsafeMakeSpan(unsafeArguments, argumentCount);

    constexpr size_t requiredArgumentCount = 1;
    if (argumentCount < requiredArgumentCount) [[unlikely]] {
        *exception = toJSError(context, "testObjC.hasListener()"_si, nullptr, "a required argument is missing"_si);
        return JSValueMakeUndefined(context);
    }

    if (!((JSValueIsObject(context, arguments[0]) && JSObjectIsFunction(context, JSValueToObject(context, arguments[0], nullptr))))) [[unlikely]] {
        *exception = toJSError(context, "testObjC.hasListener()"_si, "listener"_si, "a function is expected"_si);
        return JSValueMakeUndefined(context);
    }

    RefPtr<WebExtensionCallbackHandler> listener = toJSCallbackHandler(context, arguments[0], protect(impl->runtime()));

    if (!listener) [[unlikely]] {
        *exception = toJSError(context, "testObjC.hasListener()"_si, "listener"_si, "a function is expected"_si);
        return JSValueMakeUndefined(context);
    }

    SUPPRESS_UNCOUNTED_ARG return JSValueMakeBoolean(context, impl->hasListener(listener));
}

// Attributes

JSValueRef JSWebExtensionAPITestObjC::onChanged(JSContextRef context, JSObjectRef object, JSStringRef propertyName, JSValueRef* exception)
{
    UNUSED_PARAM(propertyName);

    RefPtr impl = toWebExtensionAPITestObjC(context, object);
    if (!impl || !impl->isForMainWorld()) [[unlikely]]
        return JSValueMakeUndefined(context);

    RELEASE_LOG_DEBUG(Extensions, "Called getter testObjC.onChanged in %" PUBLIC_LOG_STRING " world", makeUTF8CString(toDebugString(impl->contentWorldType())));

    SUPPRESS_UNCOUNTED_ARG return toJS(context, getPtr(impl->onChanged()));
}

JSValueRef JSWebExtensionAPITestObjC::tabId(JSContextRef context, JSObjectRef object, JSStringRef propertyName, JSValueRef* exception)
{
    UNUSED_PARAM(propertyName);

    RefPtr impl = toWebExtensionAPITestObjC(context, object);
    if (!impl || !impl->isForMainWorld()) [[unlikely]]
        return JSValueMakeUndefined(context);

    RELEASE_LOG_DEBUG(Extensions, "Called getter testObjC.tabId in %" PUBLIC_LOG_STRING " world", makeUTF8CString(toDebugString(impl->contentWorldType())));

    RefPtr page = toWebPage(context);
    if (!page) [[unlikely]] {
        RELEASE_LOG_ERROR(Extensions, "Page could not be found for JSContextRef");
        return JSValueMakeUndefined(context);
    }

    SUPPRESS_UNCOUNTED_ARG return JSValueMakeNumber(context, impl->tabId(*page));
}

JSValueRef JSWebExtensionAPITestObjC::rootNodeIdentifier(JSContextRef context, JSObjectRef object, JSStringRef propertyName, JSValueRef* exception)
{
    UNUSED_PARAM(propertyName);

    RefPtr impl = toWebExtensionAPITestObjC(context, object);
    if (!impl || !impl->isForMainWorld()) [[unlikely]]
        return JSValueMakeUndefined(context);

    RELEASE_LOG_DEBUG(Extensions, "Called getter testObjC.ROOT_NODE_ID in %" PUBLIC_LOG_STRING " world", makeUTF8CString(toDebugString(impl->contentWorldType())));

    SUPPRESS_UNCOUNTED_ARG return toJSValueRef(context, StringImpl::create(impl->rootNodeIdentifier()).get(), NullOrEmptyString::NullStringAsEmptyString);
}

#if PLATFORM(COCOA)
JSValueRef JSWebExtensionAPITestObjC::action(JSContextRef context, JSObjectRef object, JSStringRef propertyName, JSValueRef* exception)
{
    UNUSED_PARAM(propertyName);

    RefPtr impl = toWebExtensionAPITestObjC(context, object);
    if (!impl || !impl->isForMainWorld()) [[unlikely]]
        return JSValueMakeUndefined(context);

    RELEASE_LOG_DEBUG(Extensions, "Called getter testObjC.action in %" PUBLIC_LOG_STRING " world", makeUTF8CString(toDebugString(impl->contentWorldType())));

    SUPPRESS_UNCOUNTED_ARG return toJS(context, getPtr(impl->action()));
}
#endif // PLATFORM(COCOA)

} // namespace WebKit

#endif // ENABLE(WK_WEB_EXTENSIONS)
